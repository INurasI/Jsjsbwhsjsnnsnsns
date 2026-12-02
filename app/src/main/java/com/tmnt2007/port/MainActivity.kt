package com.tmnt2007.port

import android.app.AlertDialog
import android.app.ProgressDialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.os.Build
import android.util.Log
import android.text.Editable
import android.text.InputType
import android.text.TextWatcher
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.opengl.GLSurfaceView
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.widget.FrameLayout
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.EditText
import android.widget.ListView
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.result.contract.ActivityResultContracts
import androidx.documentfile.provider.DocumentFile
import com.github.junrar.Archive
import java.io.File
import java.util.Locale
import java.util.concurrent.Executors

/**
 * Native Android foundation + user-provided asset inspection tools.
 * Game assets stay outside the APK. RAR inspection remains metadata-only; the
 * Legacy PS2-only tools (not the active PC port target) can inspect one BF entry and export one raw child FileEntry; they never execute it.
 */
class MainActivity : ComponentActivity() {

    private lateinit var reportView: TextView
    private lateinit var exportLogButton: Button
    private lateinit var fullPs2ScanButton: Button
    private lateinit var folderAnalysisButton: Button
    private lateinit var folderProgressBar: ProgressBar
    private lateinit var folderProgressText: TextView
    private lateinit var homeLayout: LinearLayout
    private var gameSurface: NativeGameSurface? = null
    private var gameControls: NativeControlsOverlay? = null
    private var folderScanInProgress = false
    @Volatile private var latestScanLog: String? = null
    private var pendingDiagnosticLog: String? = null
    @Volatile private var latestFpsSample = Float.NaN
    private val diagnosticEvents = java.util.ArrayDeque<String>()
    private var pendingPs2ResourceIndex = -1
    private var pendingPs2ResourceIso: Uri? = null
    private var pendingJadeResourceIndex = -1
    private var pendingJadeGameObjectIndex = -1
    private var pendingJadeIso: Uri? = null
    // Inventory-confirmed Turtle GEO candidate (resource 35); parser support is
    // still verified per ISO at import time, so keep the values editable.
    private var pendingGeoResourceIndex = Ps2LoadDefaults.TURTLE_RESOURCE_CANDIDATE
    private var pendingGeoFileEntryKey = Ps2LoadDefaults.TURTLE_GEO_KEY_CANDIDATE
    private var pendingLevelResourceIndex = Ps2LoadDefaults.FIRST_MAP_RESOURCE_CANDIDATE
    private val scanExecutor = Executors.newSingleThreadExecutor()
    private val heldMoveKeys = HashSet<Int>()

    private data class FolderScanOutput(val screenText: String, val fullLog: String)
    private data class Ps2Document(val relativePath: String, val document: DocumentFile)
    private data class PcBig42Entry(val index: Int, val payloadSize: Long, val path: String)

    private val exportScanLog = registerForActivityResult(
        ActivityResultContracts.CreateDocument("text/plain")
    ) { destination ->
        if (destination == null) {
            Log.i(TAG, "SAF log-save picker cancelled")
        } else {
            val snapshot = latestScanLog
            if (snapshot == null) {
                appendReport("Нет готового отчёта для сохранения.")
            } else {
                scanExecutor.execute {
                    try {
                        val stream = contentResolver.openOutputStream(destination, "wt")
                            ?: throw IllegalStateException("Android could not create the selected text document")
                        stream.bufferedWriter(Charsets.UTF_8).use { it.write(snapshot) }
                        Log.i(TAG, "SAF scan report exported (${snapshot.length} chars)")
                        runOnUiThread {
                            if (!isFinishing && !isDestroyed) appendReport("Отчёт сохранён через системный выбор файла.")
                        }
                    } catch (e: Exception) {
                        Log.e(TAG, "Could not export scan report", e)
                        runOnUiThread {
                            if (!isFinishing && !isDestroyed) appendReport("Не удалось сохранить отчёт: ${e.javaClass.simpleName}: ${e.message}")
                        }
                    }
                }
            }
        }
    }

    private val exportDiagnosticLog = registerForActivityResult(
        ActivityResultContracts.CreateDocument("text/plain")
    ) { destination ->
        val snapshot = pendingDiagnosticLog
        pendingDiagnosticLog = null
        if (destination == null) {
            recordDiagnosticEvent("Diagnostic log export cancelled")
        } else if (snapshot == null) {
            recordDiagnosticEvent("Diagnostic log export skipped: no snapshot")
        } else {
            scanExecutor.execute {
                try {
                    val stream = contentResolver.openOutputStream(destination, "wt")
                        ?: throw IllegalStateException("Android could not create the selected text document")
                    stream.bufferedWriter(Charsets.UTF_8).use { it.write(snapshot) }
                    recordDiagnosticEvent("Diagnostic log exported (${snapshot.length} chars)")
                    runOnUiThread {
                        if (!isFinishing && !isDestroyed) Toast.makeText(this, "Журнал сохранён", Toast.LENGTH_SHORT).show()
                    }
                } catch (e: Exception) {
                    Log.e(TAG, "Could not export diagnostic log", e)
                    recordDiagnosticEvent("Diagnostic log export failed: ${e.javaClass.simpleName}")
                    runOnUiThread {
                        if (!isFinishing && !isDestroyed) Toast.makeText(this, "Не удалось сохранить журнал", Toast.LENGTH_LONG).show()
                    }
                }
            }
        }
    }

    private val pickGameFolder = registerForActivityResult(
        ActivityResultContracts.OpenDocumentTree()
    ) { uri ->
        if (uri == null) {
            folderScanInProgress = false
            if (::folderAnalysisButton.isInitialized) folderAnalysisButton.isEnabled = true
            Log.i(TAG, "SAF folder picker cancelled")
            appendReport("Выбор папки отменён.")
        } else {
            reportView.text = "Инвентаризирую PC-папку и читаю только ограниченные заголовки кандидатов… Ничего не скачивается, не запускается и не извлекается."
            setFolderProgress(null, "Идёт обход локальной папки…")
            Log.i(TAG, "SAF tree selected (URI redacted)")
            recordDiagnosticEvent("Folder analysis started (SAF URI redacted)")
            scanExecutor.execute {
                var failed = false
                val output = try {
                    scanGameFolder(uri)
                } catch (e: Exception) {
                    failed = true
                    Log.e(TAG, "SAF scan failed unexpectedly", e)
                    val message = "Folder scan stopped safely: ${e.javaClass.simpleName}: ${e.message ?: "no details"}"
                    FolderScanOutput(message, "TMNT folder scan failed\n${e.stackTraceToString()}\n")
                }
                runOnUiThread {
                    if (!isFinishing && !isDestroyed) {
                        folderScanInProgress = false
                        folderAnalysisButton.isEnabled = true
                        latestScanLog = output.fullLog
                        exportLogButton.isEnabled = true
                        reportView.text = output.screenText
                        recordDiagnosticEvent("Folder analysis finished: ${output.screenText.lineSequence().firstOrNull().orEmpty()}")
                        when {
                            failed || output.screenText.startsWith("Folder scan stopped safely") ->
                                setFolderProgress(0, "Анализ завершился с ошибкой")
                            output.screenText.contains("Item errors=") ||
                                output.screenText.contains("Traversal limits reached") ||
                                output.screenText.contains("SAF root was unavailable") ->
                                setFolderProgress(100, "Завершено с предупреждениями")
                            else -> setFolderProgress(100, "Анализ завершён")
                        }
                    }
                }
            }
        }
    }

    private val pickInstallerFolder = registerForActivityResult(
        ActivityResultContracts.OpenDocumentTree()
    ) { uri ->
        if (uri == null) {
            appendReport("Выбор папки установщика отменён.")
        } else {
            reportView.text = "Безопасно проверяю заголовок data1.hdr. Полный разбор CAB пока отключён…"
            scanExecutor.execute {
                val result = inspectInstallShieldFolder(uri)
                runOnUiThread {
                    if (!isFinishing && !isDestroyed) {
                        latestScanLog = result
                        exportLogButton.isEnabled = true
                        reportView.text = result
                    }
                }
            }
        }
    }

    private val pickPs2Iso = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri == null) {
            appendReport("Выбор ISO отменён.")
        } else {
            reportView.text = "Исследую ISO9660 и полный индекс TURTLES.BF. ISO не распаковывается; из каждого ресурса читаются только первые 16 байт…"
            scanExecutor.execute {
                val result = try {
                    contentResolver.openFileDescriptor(uri, "r")?.use { pfd ->
                        nativeInspectPs2IsoFd(pfd.fd, pfd.statSize)
                    } ?: "Не удалось открыть выбранный ISO-файл."
                } catch (e: Exception) {
                    Log.e(TAG, "PS2 ISO scan failed", e)
                    "Ошибка чтения ISO: ${e.javaClass.simpleName}: ${e.message ?: "нет подробностей"}"
                }
                runOnUiThread {
                    if (!isFinishing && !isDestroyed) {
                        latestScanLog = result
                        exportLogButton.isEnabled = true
                        reportView.text = result
                    }
                }
            }
        }
    }

    private val pickAllPs2Iso = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri == null) {
            appendReport("Толық PS2 ISO сканері тоқтатылды: ISO таңдалмады.")
        } else {
            fullPs2ScanButton.isEnabled = false
            exportLogButton.isEnabled = false
            reportView.text = "ISO ішіндегі барлық TURTLES.BF ресурсын бір өтуде зерттеп жатырмын. Бір ресурс қана жадта ашылады; ISO өзгертілмейді. Бұл бірнеше минут алуы мүмкін…"
            scanExecutor.execute {
                val result = try {
                    contentResolver.openFileDescriptor(uri, "r")?.use { pfd ->
                        nativeScanAllPs2ResourcesFd(pfd.fd, pfd.statSize)
                    } ?: "Толық PS2 ISO сканері: файл ашылмады."
                } catch (e: Exception) {
                    Log.e(TAG, "Full PS2 ISO scan failed", e)
                    "Толық PS2 ISO сканеріндегі қате: ${e.javaClass.simpleName}: ${e.message ?: "толық мәлімет жоқ"}"
                }
                runOnUiThread {
                    if (!isFinishing && !isDestroyed) {
                        latestScanLog = result
                        exportLogButton.isEnabled = true
                        fullPs2ScanButton.isEnabled = true
                        reportView.text = fullPs2ScanPreview(result)
                    }
                }
            }
        }
    }

    private val pickOriginalGeo = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri -> if (uri == null) appendReport("Импорт оригинального PS2 GEO отменён.") else loadOriginalAsset(uri, true) }

    private val pickOriginalObj = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri -> if (uri == null) appendReport("Импорт OBJ отменён.") else loadOriginalAsset(uri, false) }

    private val pickOriginalPs2Iso = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri == null) appendReport("Импорт GEO из PS2 ISO отменён.") else {
            reportView.text = "Читаю один ресурс из ISO, декодирую FileEntry 0x${pendingGeoFileEntryKey.toString(16)} и GEO…"
            scanExecutor.execute {
                val result = try {
                    contentResolver.openFileDescriptor(uri, "r")?.use { pfd ->
                        nativeLoadPs2GeoFd(pfd.fd, pfd.statSize, pendingGeoResourceIndex, pendingGeoFileEntryKey)
                    } ?: "GEO import failed: ISO не открылся."
                } catch (e: Exception) {
                    Log.e(TAG, "PS2 ISO GEO import failed", e)
                    "GEO import failed: ${e.javaClass.simpleName}: ${e.message ?: "нет подробностей"}"
                }
                runOnUiThread {
                    if (!isFinishing && !isDestroyed) {
                        reportView.text = result
                        if (result.startsWith(LOADED_PS2_GEO)) showOriginalMeshViewer()
                    }
                }
            }
        }
    }

    private val pickOriginalPs2Level = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri == null) appendReport("Запуск оригинального уровня отменён.") else {
            reportView.text = "Читаю сцену и модель из выбранного ISO. Образ не копируется; чтение может занять некоторое время…"
            reportView.post { (reportView.parent as? ScrollView)?.fullScroll(View.FOCUS_UP) }
            val loading = ProgressDialog.show(
                this, "Загрузка сцены PS2",
                "Читаю и декодирую выбранные ресурсы ISO…", true, false
            )
            scanExecutor.execute {
                val result = try {
                    contentResolver.openFileDescriptor(uri, "r")?.use { pfd ->
                        nativeLoadPs2LevelFd(pfd.fd, pfd.statSize, pendingLevelResourceIndex,
                            pendingGeoResourceIndex, pendingGeoFileEntryKey)
                    } ?: "Level import failed: ISO не открылся."
                } catch (e: Exception) {
                    Log.e(TAG, "PS2 level load failed", e)
                    "Level import failed: ${e.javaClass.simpleName}: ${e.message ?: "нет подробностей"}"
                }
                runOnUiThread {
                    if (!isFinishing && !isDestroyed) {
                        if (loading.isShowing) loading.dismiss()
                        reportView.text = result
                        reportView.post { (reportView.parent as? ScrollView)?.fullScroll(View.FOCUS_UP) }
                        if (result.startsWith(LOADED_PS2_SCENE)) {
                            showOriginalMeshViewer()
                        } else {
                            AlertDialog.Builder(this)
                                .setTitle("Сценаны жүктеу аяқталмады")
                                .setMessage(result)
                                .setPositiveButton("Жабу", null)
                                .show()
                        }
                    } else if (loading.isShowing) {
                        loading.dismiss()
                    }
                }
            }
        }
    }

    private fun requestFirstMapQuickPlay() {
        // Inventory-derived candidate only: this selects the known Training
        // Grounds resource and inventory-derived Turtle GEO candidate without asking
        // the player to discover indices before the first attempt.
        pendingLevelResourceIndex = Ps2LoadDefaults.FIRST_MAP_RESOURCE_CANDIDATE
        pendingGeoResourceIndex = Ps2LoadDefaults.TURTLE_RESOURCE_CANDIDATE
        pendingGeoFileEntryKey = Ps2LoadDefaults.TURTLE_GEO_KEY_CANDIDATE
        pickOriginalPs2Level.launch(arrayOf("*/*"))
    }

    private fun requestOriginalPs2Level() {
        val resourceField = EditText(this).apply {
            inputType = InputType.TYPE_CLASS_NUMBER
            setText(pendingLevelResourceIndex.toString())
            hint = "Индекс ресурса уровня"
        }
        val turtleResourceField = EditText(this).apply {
            inputType = InputType.TYPE_CLASS_NUMBER
            setText(pendingGeoResourceIndex.toString())
            hint = "Ресурс TURTLES.BF с персонажем"
        }
        val turtleKeyField = EditText(this).apply {
            inputType = InputType.TYPE_CLASS_TEXT
            setText("0x${pendingGeoFileEntryKey.toString(16)}")
            hint = "GEO FileEntry key"
        }
        val fields = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(24, 8, 24, 0)
            addView(resourceField)
            addView(turtleResourceField)
            addView(turtleKeyField)
        }
        AlertDialog.Builder(this)
            .setTitle("Загрузить исходную сцену PS2")
            .setMessage("Ресурс 1245 — кандидат Training Grounds, не подтверждённый полный уровень. Укажите также ресурс и GEO key персонажа. Для уже проверенного Black Gator используйте ресурс 13 и key 0x8100020f (33 candidate clips). ISO читается напрямую; загрузка покажет индикатор.")
            .setView(fields)
            .setNegativeButton("Отмена", null)
            .setPositiveButton("Выбрать PS2 ISO") { _, _ ->
                val index = resourceField.text.toString().trim().toIntOrNull()
                val turtleResource = turtleResourceField.text.toString().trim().toIntOrNull()
                val rawKey = turtleKeyField.text.toString().trim().removePrefix("0x").removePrefix("0X")
                val turtleKey = rawKey.toLongOrNull(16)
                if (index == null || index !in 0..99_999 ||
                    turtleResource == null || turtleResource !in 0..99_999 ||
                    turtleKey == null || turtleKey !in 0..0xffffffffL) {
                    appendReport("Неверный индекс уровня, ресурс персонажа или GEO key.")
                } else {
                    pendingLevelResourceIndex = index
                    pendingGeoResourceIndex = turtleResource
                    pendingGeoFileEntryKey = turtleKey
                    pickOriginalPs2Level.launch(arrayOf("*/*"))
                }
            }
            .show()
    }

    private fun requestOriginalPs2GeoImport() {
        val resourceField = EditText(this).apply {
            inputType = InputType.TYPE_CLASS_NUMBER
            setText(pendingGeoResourceIndex.toString())
            hint = "Номер ресурса TURTLES.BF"
        }
        val keyField = EditText(this).apply {
            inputType = InputType.TYPE_CLASS_TEXT
            setText("0x${pendingGeoFileEntryKey.toString(16)}")
            hint = "GEO FileEntry key"
        }
        val fields = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(24, 8, 24, 0)
            addView(resourceField)
            addView(keyField)
        }
        AlertDialog.Builder(this)
            .setTitle("Импортировать GEO из собственной PS2 ISO")
            .setMessage("ISO читается непосредственно через выбранный SAF-дескриптор: образ не копируется в files/ приложения. Укажите ресурс TURTLES.BF и ключ GEO FileEntry. По каталогу текущего ISO подставлен кандидат Turtle: ресурс 35, GEO key 0x890008d1; поддержка конкретного GEO парсером проверяется при загрузке.")
            .setView(fields)
            .setNegativeButton("Отмена", null)
            .setPositiveButton("Выбрать ISO") { _, _ ->
                val index = resourceField.text.toString().trim().toIntOrNull()
                val rawKey = keyField.text.toString().trim().removePrefix("0x").removePrefix("0X")
                val key = rawKey.toLongOrNull(16)
                if (index == null || index !in 0..99_999 || key == null || key !in 0..0xffffffffL) {
                    appendReport("Неверный индекс ресурса или FileEntry key. Проверьте значения и повторите импорт.")
                } else {
                    pendingGeoResourceIndex = index
                    pendingGeoFileEntryKey = key
                    pickOriginalPs2Iso.launch(arrayOf("*/*"))
                }
            }
            .show()
    }

    private fun fullPs2ScanPreview(fullReport: String): String {
        val resourceSection = fullReport.indexOf("\nRESOURCE rows:")
        if (fullReport.length <= 24_000) return fullReport
        val summary = if (resourceSection >= 0) fullReport.substring(0, resourceSection)
            else fullReport.take(24_000)
        val omittedNotice = fullReport.lineSequence()
            .firstOrNull { it.startsWith("REPORT_LISTING_LIMIT") }
            ?.let { "\n\n$it" } ?: ""
        return "$summary$omittedNotice\n\nТолық каталог (${fullReport.length} таңба) дайын. Барлық ресурс, FileEntry, .gao және GEO жолдарын сақтау үшін «Соңғы есепті сақтау» түймесін басыңыз."
    }

    private fun loadOriginalAsset(uri: Uri, isPs2Geo: Boolean) {
        reportView.text = if (isPs2Geo) "Декодирую PS2 GEO и загружаю оригинальную геометрию в GLES…"
            else "Проверяю OBJ и загружаю геометрию в нативный GLES renderer…"
        scanExecutor.execute {
            val result = try {
                contentResolver.openFileDescriptor(uri, "r")?.use { pfd ->
                    if (isPs2Geo) nativeLoadOriginalGeoFd(pfd.fd, pfd.statSize)
                    else nativeLoadOriginalObjFd(pfd.fd, pfd.statSize)
                } ?: (if (isPs2Geo) "GEO import failed: файл не открылся."
                      else "OBJ import failed: файл не открылся.")
            } catch (e: Exception) {
                Log.e(TAG, "Original mesh import failed", e)
                // the loader that was about to run owns the message shape, even when the throw happened
                // before it: one lead-in per native entry, so the text says which import did not happen
                val lead = if (isPs2Geo) "GEO import failed" else "OBJ import failed"
                "$lead: ${e.javaClass.simpleName}: ${e.message ?: "нет подробностей"}"
            }
            runOnUiThread {
                if (!isFinishing && !isDestroyed) {
                    recordDiagnosticEvent("Asset import: ${result.lineSequence().firstOrNull().orEmpty()}")
                    reportView.text = result
                    if (result.startsWith(LOADED_PS2_GEO) || result.startsWith(LOADED_ORIGINAL_MESH))
                        showOriginalMeshViewer()
                }
            }
        }
    }

    private val pickPs2ResourceIso = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri == null) {
            appendReport("Выбор ISO для чтения ресурса отменён.")
        } else {
            pendingPs2ResourceIso = uri
            createPs2ResourceDocument.launch("tmnt-bf-entry-${pendingPs2ResourceIndex}.bin")
        }
    }

    private val analyzePs2ResourceIso = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri == null) {
            appendReport("Выбор ISO для LZO-анализа отменён.")
        } else {
            val entryIndex = pendingPs2ResourceIndex
            pendingPs2ResourceIndex = -1
            reportView.text = "Читаю и распаковываю только выбранный ресурс; весь ISO не распаковывается…"
            scanExecutor.execute {
                val result = try {
                    contentResolver.openFileDescriptor(uri, "r")?.use { pfd ->
                        nativeProbePs2ResourceFd(pfd.fd, pfd.statSize, entryIndex)
                    } ?: "Не удалось открыть выбранный ISO."
                } catch (e: Exception) {
                    Log.e(TAG, "PS2 resource probe failed", e)
                    "Ошибка анализа ресурса: ${e.javaClass.simpleName}: ${e.message ?: "нет подробностей"}"
                }
                runOnUiThread {
                    if (!isFinishing && !isDestroyed) {
                        latestScanLog = result
                        exportLogButton.isEnabled = true
                        reportView.text = result
                    }
                }
            }
        }
    }

    private val pickJadeGameObjectIso = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri == null) {
            appendReport("Выбор ISO для извлечения .gao отменён.")
        } else {
            pendingJadeIso = uri
            createJadeGameObjectDocument.launch(
                "tmnt-resource-${pendingJadeResourceIndex}-gao-${pendingJadeGameObjectIndex}.entry.bin"
            )
        }
    }

    private val createJadeGameObjectDocument = registerForActivityResult(
        ActivityResultContracts.CreateDocument("application/octet-stream")
    ) { destination ->
        val source = pendingJadeIso
        val resourceIndex = pendingJadeResourceIndex
        val gameObjectIndex = pendingJadeGameObjectIndex
        pendingJadeIso = null
        pendingJadeResourceIndex = -1
        pendingJadeGameObjectIndex = -1
        if (source == null || destination == null) {
            appendReport("Сохранение .gao FileEntry отменено.")
        } else {
            reportView.text = "Повторно читаю только выбранный ресурс и сохраняю одну .gao-запись…"
            scanExecutor.execute {
                val result = try {
                    contentResolver.openFileDescriptor(source, "r")?.use { sourceFd ->
                        contentResolver.openFileDescriptor(destination, "w")?.use { outputFd ->
                            nativeExtractJadeGameObjectFd(sourceFd.fd, sourceFd.statSize,
                                resourceIndex, gameObjectIndex, outputFd.fd)
                        } ?: "Не удалось создать выходной файл."
                    } ?: "Не удалось повторно открыть выбранный ISO."
                } catch (e: Exception) {
                    Log.e(TAG, "Jade .gao extraction failed", e)
                    "Ошибка извлечения .gao: ${e.javaClass.simpleName}: ${e.message ?: "нет подробностей"}"
                }
                runOnUiThread {
                    if (!isFinishing && !isDestroyed) {
                        appendReport(result)
                        latestScanLog = (latestScanLog.orEmpty() + "\n" + result).trim()
                        exportLogButton.isEnabled = true
                    }
                }
            }
        }
    }

    private val createPs2ResourceDocument = registerForActivityResult(
        ActivityResultContracts.CreateDocument("application/octet-stream")
    ) { destination ->
        val source = pendingPs2ResourceIso
        val entryIndex = pendingPs2ResourceIndex
        pendingPs2ResourceIso = null
        pendingPs2ResourceIndex = -1
        if (source == null || destination == null) {
            appendReport("Сохранение ресурса отменено.")
        } else {
            reportView.text = "Копирую только выбранный ресурс из ISO; полный образ не распаковывается…"
            scanExecutor.execute {
                val result = try {
                    contentResolver.openFileDescriptor(source, "r")?.use { sourceFd ->
                        contentResolver.openFileDescriptor(destination, "w")?.use { outputFd ->
                            nativeExtractPs2ResourceFd(sourceFd.fd, sourceFd.statSize, entryIndex, outputFd.fd)
                        } ?: "Не удалось создать выходной файл."
                    } ?: "Не удалось повторно открыть выбранный ISO."
                } catch (e: Exception) {
                    Log.e(TAG, "PS2 resource export failed", e)
                    "Ошибка сохранения ресурса: ${e.javaClass.simpleName}: ${e.message ?: "нет подробностей"}"
                }
                runOnUiThread {
                    if (!isFinishing && !isDestroyed) {
                        appendReport(result)
                        latestScanLog = (latestScanLog.orEmpty() + "\n" + result).trim()
                        exportLogButton.isEnabled = true
                    }
                }
            }
        }
    }

    private val pickPs2Folder = registerForActivityResult(
        ActivityResultContracts.OpenDocumentTree()
    ) { uri ->
        if (uri == null) {
            appendReport("Выбор папки PS2 отменён.")
        } else {
            reportView.text = "Проверяю файлы PS2 и индекс SOUNDPS2.FAT. Исполняемый файл PS2 не запускается…"
            scanExecutor.execute {
                val result = inspectPs2Folder(uri)
                runOnUiThread {
                    if (!isFinishing && !isDestroyed) {
                        latestScanLog = result
                        exportLogButton.isEnabled = true
                        reportView.text = result
                    }
                }
            }
        }
    }

    private lateinit var gameMenuLayout: LinearLayout
    private lateinit var gameMenuArchiveText: TextView
    // Set when «Играть» had to ask for turtles.bf first: the picked archive then starts the level directly.
    private var autoPlayAfterPick = false
    private val gamePrefs by lazy { getSharedPreferences("tmnt_game", MODE_PRIVATE) }

    private fun rememberBfArchive(uri: Uri) {
        try {
            contentResolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION)
        } catch (e: SecurityException) {
            Log.w(TAG, "turtles.bf grant could not be persisted; it will be asked for again", e)
        }
        gamePrefs.edit().putString("bf_uri", uri.toString()).apply()
    }

    /** The remembered archive, if the app still holds read access to it; otherwise null. */
    private fun savedBfArchive(): Uri? {
        val text = gamePrefs.getString("bf_uri", null) ?: return null
        val uri = Uri.parse(text)
        val held = contentResolver.persistedUriPermissions.any { it.uri == uri && it.isReadPermission }
        if (!held) gamePrefs.edit().remove("bf_uri").apply()
        return if (held) uri else null
    }

    private fun showGameMenu() {
        val saved = savedBfArchive()
        gameMenuArchiveText.text = if (saved == null) {
            "Архив turtles.bf не выбран. Выбери файл один раз — приложение его запомнит."
        } else {
            "Архив выбран: ${saved.lastPathSegment ?: "turtles.bf"}"
        }
        setContentView(gameMenuLayout)
    }

    private fun buildGameMenu(): LinearLayout {
        gameMenuArchiveText = TextView(this).apply {
            textSize = 14f
            setPadding(8, 0, 8, 16)
        }
        val title = TextView(this).apply {
            text = "TMNT 2007 — PC-порт"
            textSize = 26f
            setPadding(8, 24, 8, 4)
        }
        val version = TextView(this).apply {
            text = "v${BuildConfig.VERSION_NAME} · build ${BuildConfig.VERSION_CODE}"
            textSize = 13f
            setPadding(8, 0, 8, 16)
        }
        val play = Button(this).apply {
            text = "Играть"
            textSize = 20f
            setOnClickListener {
                val saved = savedBfArchive()
                if (saved == null) {
                    autoPlayAfterPick = true
                    pickBfArchive.launch(arrayOf("*/*"))
                } else {
                    openBfArchive(saved, autoPlay = true)
                }
            }
        }
        val levels = Button(this).apply {
            text = "Выбрать уровень"
            setOnClickListener {
                // The list of levels the walk measured; it needs the archive, so it asks for one when none is saved.
                val saved = savedBfArchive()
                if (saved == null) pickBfArchive.launch(arrayOf("*/*")) else openBfArchive(saved)
            }
        }
        val choose = Button(this).apply {
            text = "Выбрать turtles.bf"
            setOnClickListener { pickBfArchive.launch(arrayOf("*/*")) }
        }
        val tools = Button(this).apply {
            text = "Инструменты разработчика"
            setOnClickListener { setContentView(homeLayout) }
        }
        val quit = Button(this).apply {
            text = "Выход"
            setOnClickListener { finishAffinity() }
        }
        return LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(24, 24, 24, 24)
            addView(title)
            addView(version)
            addView(gameMenuArchiveText)
            addView(play)
            addView(levels)
            addView(choose)
            addView(tools)
            addView(quit)
        }
    }

    private val pickRarArchive = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri == null) {
            appendReport("Выбор архива отменён.")
            Log.i(TAG, "RAR picker cancelled")
        } else {
            reportView.text = "Архив выбран. Читаю список файлов…"
            Thread {
                val report = inspectRarArchive(uri)
                runOnUiThread { reportView.text = report }
            }.start()
        }
    }

    private val pickBfArchive = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri == null) {
            autoPlayAfterPick = false
            Log.i(TAG, "BF picker cancelled")
        } else {
            rememberBfArchive(uri)
            val autoPlay = autoPlayAfterPick
            autoPlayAfterPick = false
            openBfArchive(uri, autoPlay)
        }
    }

    private fun openBfArchive(uri: Uri, autoPlay: Boolean = false) {
        gameMenuArchiveText.text = "Читаю индекс архива…"
        reportView.text = "Проверяю индекс BIG v42 и составляю список ресурсов…"
            scanExecutor.execute {
                val result = try {
                    contentResolver.openFileDescriptor(uri, "r")?.use { pfd ->
                        nativeInspectBfFd(pfd.fd, pfd.statSize) to
                            nativeListPcBig42Resources(pfd.fd, pfd.statSize)
                    } ?: ("Не удалось открыть выбранный BF архив." to "error:open failed")
                } catch (e: Exception) {
                    Log.e(TAG, "PC BIG v42 inspection failed", e)
                    ("BF open failed: ${e.javaClass.simpleName}: ${e.message}" to "error:inspection failed")
                }
                val entries = parsePcBig42Entries(result.second)
                // The CI walk over this exact archive recorded which of its level resources the shipped
                // decoder assembles into walkable geometry. Filtering the picker to those is not cosmetic:
                // every other entry in the list is a refusal the app can only explain after the tap.
                val levelIndexes = pcBig42GroundedLevelIndexes(uri)
                val levelEntries = levelIndexes?.let { wanted ->
                    entries.filter { wanted.contains(it.index) }
                }?.takeIf { it.isNotEmpty() }
                runOnUiThread {
                    if (!isFinishing && !isDestroyed) {
                        reportView.text = result.first
                        recordDiagnosticEvent(
                            "PC BIG v42 index inspected: ${entries.size} entries; ${levelEntries?.size ?: 0} " +
                                "manifest-grounded levels matched"
                        )
                        if (entries.isEmpty()) {
                            setContentView(homeLayout)
                            appendReport("\nСписок ресурсов недоступен: ${result.second.take(400)}")
                        } else if (autoPlay && levelEntries != null) {
                            playLevel(uri, levelEntries, entries)
                        } else if (levelEntries != null) {
                            showPcBig42ResourcePicker(uri, levelEntries, entries, true)
                        } else {
                            showPcBig42ResourcePicker(uri, entries)
                        }
                    }
                }
            }

    }

    /**
     * «Играть»: walk the last level played, or the first grounded level when nothing was played yet. The level
     * list is the one the CI walk measured, so every entry here decodes to walkable geometry. A failure goes back
     * to the level list rather than to a dead end.
     */
    private fun playLevel(archive: Uri, levels: List<PcBig42Entry>, all: List<PcBig42Entry>) {
        val remembered = gamePrefs.getInt("last_level_index", -1)
        // A level with a spawn point in the manifest is the one a first run should land in.
        val spawn = pcBig42SpawnLevelIndexes()
        val candidates = levels.filter { spawn.contains(it.index) }.ifEmpty { levels }
        val entry = candidates.firstOrNull { it.index == remembered } ?: candidates.first()
        gamePrefs.edit().putInt("last_level_index", entry.index).apply()
        recordDiagnosticEvent("Играть: уровень #${entry.index} ${entry.path}")
        loadPcBig42SceneWalkable(archive, entry) { result ->
            AlertDialog.Builder(this)
                .setTitle("Уровень не запустился")
                .setMessage(result)
                .setPositiveButton("К списку уровней") { _, _ -> showPcBig42ResourcePicker(archive, levels, all, true) }
                .setNegativeButton("Главное меню") { _, _ -> showGameMenu() }
                .show()
        }
    }

    /** The levels whose manifest entry records a spawn point; empty if the manifest cannot be read. */
    private fun pcBig42SpawnLevelIndexes(): Set<Int> {
        return try {
            val text = assets.open("pc_big42_levels.json").bufferedReader().use { it.readText() }
            val levels = org.json.JSONObject(text).optJSONArray("levels") ?: return emptySet()
            val indexes = mutableSetOf<Int>()
            for (i in 0 until levels.length()) {
                val level = levels.optJSONObject(i) ?: continue
                if (level.optBoolean("has_spawn", false)) indexes += level.optInt("index", -1)
            }
            indexes
        } catch (e: Exception) {
            Log.i(TAG, "PC level spawn list unavailable: ${e.javaClass.simpleName}")
            emptySet()
        }
    }

    /**
     * The indices of the level resources the CI walk measured as grounded, from a manifest bundled in this APK.
     * This build bundles none (the APK is code only), so this returns null and the full index is shown. Non-null only when the chosen archive is the one the walk measured: the comparison is the
     * file's byte size against the manifest's, which is a coarse identity check and is labelled as such — a
     * differently sized build of `turtles.bf` makes this return null, and the picker falls back to the whole
     * index rather than to a list that might not apply.
     */
    private fun pcBig42GroundedLevelIndexes(archive: Uri): Set<Int>? {
        var length = -1L
        try {
            val descriptor = contentResolver.openAssetFileDescriptor(archive, "r")
            if (descriptor != null) {
                length = descriptor.length
                descriptor.close()
            }
        } catch (e: Exception) {
            Log.i(TAG, "PC archive size unreadable: ${e.javaClass.simpleName}")
        }
        if (length <= 0L) return null
        return try {
            val text = assets.open("pc_big42_levels.json").bufferedReader().use { it.readText() }
            val manifest = org.json.JSONObject(text)
            if (manifest.optLong("archive_bytes") != length) return null
            val levels = manifest.optJSONArray("levels") ?: return null
            val indexes = mutableSetOf<Int>()
            for (i in 0 until levels.length()) {
                val index = levels.optJSONObject(i)?.optInt("index", -1) ?: -1
                if (index >= 0) indexes += index
            }
            indexes
        } catch (e: Exception) {
            Log.i(TAG, "PC level manifest unavailable: ${e.javaClass.simpleName}")
            null
        }
    }

    private fun parsePcBig42Entries(serialized: String): List<PcBig42Entry> {
        if (serialized.startsWith("error:")) return emptyList()
        return serialized.lineSequence().mapNotNull { line ->
            val fields = line.split('\t', limit = 4)
            if (fields.size != 4 || fields[2] != "1") return@mapNotNull null
            val index = fields[0].toIntOrNull() ?: return@mapNotNull null
            val size = fields[1].toLongOrNull() ?: return@mapNotNull null
            if (index < 0 || size < 0L || fields[3].isBlank()) return@mapNotNull null
            PcBig42Entry(index, size, fields[3])
        }.toList()
    }

    private fun showPcBig42ResourcePicker(
        archive: Uri,
        entries: List<PcBig42Entry>,
        fullList: List<PcBig42Entry> = entries,
        levelsOnly: Boolean = false
    ) {
        // Use a dedicated full-screen page instead of an AlertDialog list: the
        // report page made the archive look as if inspection had ended, and a
        // 1,855-row modal chooser was too easy to miss/dismiss.
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(16, 12, 16, 8)
        }
        val title = TextView(this).apply {
            text = "Ресурсы PC BIG v42 — ${entries.size}"
            textSize = 20f
            setPadding(4, 8, 4, 8)
        }
        val explanation = TextView(this).apply {
            text = if (levelsOnly) {
                "Это уровни, которые нативный декодер собирает в пригодную для ходьбы геометрию с полом — " +
                    "список составлен прогоном CI по архиву того же размера. Остальные записи turtles.bf не " +
                    "являются уровнями со статической геометрией; полный список открывается кнопкой внизу."
            } else {
                "Это список записей turtles.bf. Для просмотра выбирай .bin, например файл с _wow в имени. " +
                    "Не выбирай сам архив в OBJ-просмотрщике."
            }
            textSize = 14f
            setPadding(4, 4, 4, 8)
        }
        val search = EditText(this).apply {
            hint = "Поиск по имени или номеру, например 0708_Jungle"
            setSingleLine(true)
            inputType = InputType.TYPE_CLASS_TEXT
        }
        val count = TextView(this).apply {
            textSize = 12f
            setPadding(4, 2, 4, 6)
        }
        val list = ListView(this)
        var visibleEntries = entries
        val adapter = ArrayAdapter(this, android.R.layout.simple_list_item_1, ArrayList<String>())
        fun entryLabel(entry: PcBig42Entry): String {
            val large = entry.payloadSize > MAX_PC_RESOURCE_BYTES
            return "#${entry.index}  ${entry.path}  (${formatBytes(entry.payloadSize)})" +
                if (large) " — больше лимита ${MAX_PC_RESOURCE_BYTES / (1024 * 1024)} MiB" else ""
        }
        fun applyFilter(query: String) {
            val normalized = query.trim().lowercase(Locale.ROOT)
            visibleEntries = if (normalized.isEmpty()) entries else entries.filter { entry ->
                entry.path.lowercase(Locale.ROOT).contains(normalized) ||
                    entry.index.toString().contains(normalized)
            }
            adapter.clear()
            adapter.addAll(visibleEntries.map(::entryLabel))
            adapter.notifyDataSetChanged()
            count.text = "Показано ${visibleEntries.size} из ${entries.size}. Нажми на строку, чтобы продолжить."
        }
        list.adapter = adapter
        applyFilter("")
        search.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) = Unit
            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) = Unit
            override fun afterTextChanged(s: Editable?) = applyFilter(s?.toString().orEmpty())
        })
        list.setOnItemClickListener { _, _, position, _ ->
            val entry = visibleEntries.getOrNull(position) ?: return@setOnItemClickListener
            selectPcBig42Entry(archive, entry, entries)
        }
        val back = Button(this).apply {
            text = "← Главное меню"
            setOnClickListener { showGameMenu() }
        }
        if (levelsOnly) title.text = "Уровни BIG v42, собранные нативным декодером — ${entries.size}"
        root.addView(title)
        root.addView(explanation)
        root.addView(search)
        root.addView(count)
        root.addView(list, LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f
        ))
        root.addView(back)
        if (levelsOnly) {
            // The filtered list is the honest default, not the only view: someone checking whether the
            // manifest is stale has to be able to reach the raw index without leaving the app.
            root.addView(Button(this).apply {
                text = "Показать все ${fullList.size} записей архива"
                setOnClickListener { showPcBig42ResourcePicker(archive, fullList) }
            })
        }
        setContentView(root)
    }

    private fun selectPcBig42Entry(
        archive: Uri,
        entry: PcBig42Entry,
        allEntries: List<PcBig42Entry>
    ) {
        if (entry.payloadSize > MAX_PC_RESOURCE_BYTES) {
            AlertDialog.Builder(this)
                .setTitle("Ресурс слишком большой")
                .setMessage("Один ресурс ограничен ${MAX_PC_RESOURCE_BYTES / (1024 * 1024)} MiB — это " +
                    "бюджет памяти на загрузку, а не свойство формата; целый уровень больше этого размера " +
                    "потребуется читать блоками. Выбери другую запись в списке.")
                .setPositiveButton("К списку", null)
                .show()
        } else if (entry.path.endsWith(".obj", ignoreCase = true)) {
            AlertDialog.Builder(this)
                .setTitle(entry.path)
                .setMessage("Имя указывает на Wavefront OBJ. Данные будут прочитаны в память и показаны в GLES; файл не сохраняется. Это не означает поддержку полного формата модели или сцены игры.")
                .setPositiveButton("Показать в GLES") { _, _ -> loadPcBig42Obj(archive, entry) }
                .setNegativeButton("К списку", null)
                .show()
        } else if (entry.path.endsWith(".bin", ignoreCase = true)) {
            AlertDialog.Builder(this)
                .setTitle("Статическая геометрия PC")
                .setMessage("Ограниченно распаковать .bin и попытаться показать поддерживаемую геометрию? Возможные текстуры пока диагностические; файлы не экспортируются, это не игровой запуск.")
                .setPositiveButton("Показать геометрию") { _, _ ->
                    loadPcBig42Scene(archive, entry) { result ->
                        AlertDialog.Builder(this)
                            .setTitle("Геометрию не удалось показать")
                            .setMessage(result)
                            .setPositiveButton("К списку") { _, _ -> showPcBig42ResourcePicker(archive, allEntries) }
                            .setNegativeButton("Главное меню") { _, _ -> showGameMenu() }
                            .show()
                    }
                }
                .setNeutralButton("Пройтись по уровню") { _, _ ->
                    loadPcBig42SceneWalkable(archive, entry) { result ->
                        AlertDialog.Builder(this)
                            .setTitle("По полу пройти не удалось")
                            .setMessage(result)
                            .setPositiveButton("К списку") { _, _ -> showPcBig42ResourcePicker(archive, allEntries) }
                            .setNegativeButton("Главное меню") { _, _ -> showGameMenu() }
                            .show()
                    }
                }
                .setNegativeButton("К списку", null)
                .show()
        } else {
            AlertDialog.Builder(this)
                .setTitle("Нет просмотрщика для этого типа")
                .setMessage("${entry.path}\n\nЭтот тип записи пока можно только увидеть в каталоге.")
                .setPositiveButton("К списку", null)
                .show()
        }
    }

    private fun loadPcBig42Scene(archive: Uri, entry: PcBig42Entry, onFailure: ((String) -> Unit)? = null) {
        reportView.text = "Ограниченно декодирую PC-ресурс и ищу поддерживаемую статическую геометрию…"
        scanExecutor.execute {
            val result = try {
                contentResolver.openFileDescriptor(archive, "r")?.use { pfd ->
                    nativeLoadPcBig42Scene(pfd.fd, pfd.statSize, entry.index)
                } ?: "PC scene preview failed: архив не открылся"
            } catch (e: Exception) {
                Log.e(TAG, "PC BIG v42 static scene preview failed", e)
                "PC scene preview failed: ${e.javaClass.simpleName}: ${e.message ?: "нет подробностей"}"
            }
            runOnUiThread {
                if (!isFinishing && !isDestroyed) {
                    reportView.text = result
                    recordDiagnosticEvent("PC static geometry: ${result.lineSequence().firstOrNull().orEmpty()}")
                    if (result.startsWith(LOADED_PC_SCENE)) {
                        showOriginalMeshViewer()
                    } else if (onFailure != null) {
                        onFailure(result)
                    } else {
                        showGameMenu()
                    }
                }
            }
        }
    }

    /**
     * Same bounded decode as loadPcBig42Scene, then walk on it: the level's walkable triangles become the
     * collision floor and the player starts on them, with a placeholder box for a body. This is a movement
     * test on decoded PC geometry, not a game launch — the diagnostics string from native says which parts
     * of the level were understood well enough to stand on and which were skipped.
     */
    private fun loadPcBig42SceneWalkable(
        archive: Uri,
        entry: PcBig42Entry,
        onFailure: ((String) -> Unit)? = null
    ) {
        reportView.text = "Распознаю пол в декодированной PC-сцене…\n" +
            "Ось «вверх» берётся из геометрии, спавн — из самой большой площади пола; тело — временный кубик."
        scanExecutor.execute {
            val result = try {
                contentResolver.openFileDescriptor(archive, "r")?.use { pfd ->
                    nativeLoadPcBig42SceneWalkable(pfd.fd, pfd.statSize, entry.index)
                } ?: "PC walkable level failed: архив не открылся"
            } catch (e: Exception) {
                Log.e(TAG, "PC BIG v42 walkable level load failed", e)
                "PC walkable level failed: ${e.javaClass.simpleName}: ${e.message ?: "нет подробностей"}"
            }
            runOnUiThread {
                if (!isFinishing && !isDestroyed) {
                    reportView.text = result
                    recordDiagnosticEvent("PC walkable level: ${result.lineSequence().firstOrNull().orEmpty()}")
                    if (result.startsWith(LOADED_PC_WALKABLE)) {
                        showOriginalMeshViewer()
                    } else if (onFailure != null) {
                        onFailure(result)
                    } else {
                        showGameMenu()
                    }
                }
            }
        }
    }

    private fun loadPcBig42Obj(archive: Uri, entry: PcBig42Entry) {
        reportView.text = "Проверяю OBJ-геометрию и загружаю её в GLES…"
        scanExecutor.execute {
            val result = try {
                contentResolver.openFileDescriptor(archive, "r")?.use { pfd ->
                    nativeLoadPcBig42Obj(pfd.fd, pfd.statSize, entry.index)
                } ?: "PC OBJ import failed: could not open BIG archive"
            } catch (e: Exception) {
                Log.e(TAG, "PC BIG v42 OBJ import failed", e)
                "PC OBJ import failed: ${e.javaClass.simpleName}: ${e.message ?: "нет подробностей"}"
            }
            runOnUiThread {
                if (!isFinishing && !isDestroyed) {
                    reportView.text = result
                    recordDiagnosticEvent("PC BIG v42 OBJ import: ${result.lineSequence().firstOrNull().orEmpty()}")
                    if (result.startsWith(LOADED_ORIGINAL_MESH)) showOriginalMeshViewer()
                }
            }
        }
    }

    private fun requestPs2ResourceAnalysis() {
        val indexInput = EditText(this).apply {
            inputType = InputType.TYPE_CLASS_NUMBER
            setText("13")
            selectAll()
        }
        AlertDialog.Builder(this)
            .setTitle("Анализировать один ресурс Jade")
            .setMessage("Введите номер записи из отчёта (0–1846). №13 в вашем образе — r_wow_ff04152c.bin. Приложение попытается распаковать LZO1X-чанки и показать внутренние типы и имена .gao; это анализ выбранного блока, не запуск игры.")
            .setView(indexInput)
            .setNegativeButton("Отмена", null)
            .setPositiveButton("Выбрать ISO") { _, _ ->
                val index = indexInput.text.toString().toIntOrNull()
                if (index == null || index !in 0..1846) {
                    appendReport("Номер записи должен быть от 0 до 1846.")
                } else {
                    pendingPs2ResourceIndex = index
                    analyzePs2ResourceIso.launch(arrayOf("*/*"))
                }
            }
            .show()
    }

    private fun requestPs2GameObjectExport() {
        val resourceInput = EditText(this).apply {
            hint = "Номер ресурса TURTLES.BF"
            inputType = InputType.TYPE_CLASS_NUMBER
            setText("13")
            selectAll()
        }
        val gameObjectInput = EditText(this).apply {
            hint = "Индекс .gao из отчёта"
            inputType = InputType.TYPE_CLASS_NUMBER
            setText("0")
        }
        val fields = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(24, 0, 24, 0)
            addView(resourceInput)
            addView(gameObjectInput)
        }
        AlertDialog.Builder(this)
            .setTitle("Сохранить одну .gao FileEntry")
            .setMessage("Сначала выполните LZO/FileEntry-анализ. Введите номер ресурса и индекс .gao из его списка (нумерация .gao начинается с 0). В отчёте для №13 .gao #0 — ACT_Enemy_BlackGator.gao. Сохранится точная запись с 12-байтовой оболочкой; это сырой бинарный фрагмент, не готовая модель.")
            .setView(fields)
            .setNegativeButton("Отмена", null)
            .setPositiveButton("Выбрать ISO") { _, _ ->
                val resourceIndex = resourceInput.text.toString().toIntOrNull()
                val gameObjectIndex = gameObjectInput.text.toString().toIntOrNull()
                if (resourceIndex == null || resourceIndex !in 0..1846 ||
                    gameObjectIndex == null || gameObjectIndex < 0) {
                    appendReport("Введите ресурс от 0 до 1846 и неотрицательный индекс .gao из отчёта.")
                } else {
                    pendingJadeResourceIndex = resourceIndex
                    pendingJadeGameObjectIndex = gameObjectIndex
                    pickJadeGameObjectIso.launch(arrayOf("*/*"))
                }
            }
            .show()
    }

    private fun requestPs2ResourceExport() {
        val indexInput = EditText(this).apply {
            inputType = InputType.TYPE_CLASS_NUMBER
            setText("13")
            selectAll()
        }
        AlertDialog.Builder(this)
            .setTitle("Сохранить один ресурс BF")
            .setMessage("Введите номер записи из отчёта (0–1846). Для первого исследования подойдёт №13: 485 376 байт, имя r_wow_ff04152c.bin. Сохраняется только выбранный сырой блок, без распаковки ISO; файл читается и записывается частями.")
            .setView(indexInput)
            .setNegativeButton("Отмена", null)
            .setPositiveButton("Выбрать ISO") { _, _ ->
                val index = indexInput.text.toString().toIntOrNull()
                if (index == null || index !in 0..1846) {
                    appendReport("Номер записи должен быть от 0 до 1846.")
                } else {
                    pendingPs2ResourceIndex = index
                    pickPs2ResourceIso.launch(arrayOf("*/*"))
                }
            }
            .show()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val version = try {
            nativeGetVersion()
        } catch (e: UnsatisfiedLinkError) {
            Log.e(TAG, "native library unavailable", e)
            "native load failed: ${e.message}"
        }

        Log.i(TAG, "TMNT2007 native foundation: $version")
        recordDiagnosticEvent("Application created; $version")

        reportView = TextView(this).apply {
            text = """
                TMNT (2007) — нативный Android-порт Windows PC-релиза
                Активная цель — PC; PS2 не входит в scope. Играбельного PC-порта пока нет.
                Что уже работает на PC-данных: ходьба и прыжки по декодированной статической геометрии —
                пол отобран по площадям граней, вместо черепашки временный кубик. Материалов, стен,
                скриптов уровня и персонажей нет; ни одна миссия не пройдена.

                $version

                Кнопка анализа папки строит полный в пределах лимитов список файлов, группирует code/archive/model/audio/video/script,
                читает ограниченные заголовки и пробует безопасный индекс только для поддерживаемых BF/Virtus кандидатов.
                CAB не извлекается, installer и игровые executable не запускаются. Это не полная декодировка моделей,
                музыки или сценариев. Полный InstallShield индекс пока отключён до проверки всех границ Unshield.
                Публичные сведения об EXE, Jade и архивах — гипотезы до проверки на локальных PC-файлах.

                Кнопки старых PS2-инструментов скрыты: их код и результаты не являются доказательством
                совместимости с PC-версией или текущими milestone. Пользовательские файлы не встраиваются в APK.
            """.trimIndent()
            textSize = 13f
            setTextIsSelectable(true)
            setPadding(24, 24, 24, 24)
        }

        val isoButton = Button(this).apply {
            text = "Собрать подробный каталог ISO PS2"
            setOnClickListener { pickPs2Iso.launch(arrayOf("*/*")) }
        }

        val firstMapButton = Button(this).apply {
            text = "Играть: Training Grounds (кандидат первой карты)"
            setOnClickListener { requestFirstMapQuickPlay() }
        }

        fullPs2ScanButton = Button(this).apply {
            text = "Полный анализ всех ресурсов PS2 ISO"
            setOnClickListener { pickAllPs2Iso.launch(arrayOf("*/*")) }
        }

        val extractResourceButton = Button(this).apply {
            text = "Сохранить один сырой ресурс TURTLES.BF"
            setOnClickListener { requestPs2ResourceExport() }
        }

        val analyzeResourceButton = Button(this).apply {
            text = "LZO/FileEntry-анализ одного ресурса"
            setOnClickListener { requestPs2ResourceAnalysis() }
        }

        val extractGameObjectButton = Button(this).apply {
            text = "Сохранить одну .gao FileEntry из ресурса"
            setOnClickListener { requestPs2GameObjectExport() }
        }

        val originalPs2LevelButton = Button(this).apply {
            text = "Загрузить исходную сцену из PS2 ISO (проверка)"
            setOnClickListener { requestOriginalPs2Level() }
        }

        val originalPs2IsoGeoButton = Button(this).apply {
            text = "Просмотр одной GEO-модели из PS2 ISO"
            setOnClickListener { requestOriginalPs2GeoImport() }
        }

        val originalGeoButton = Button(this).apply {
            text = "Декодировать уже извлечённый GEO payload"
            setOnClickListener { pickOriginalGeo.launch(arrayOf("*/*")) }
        }

        val originalMeshButton = Button(this).apply {
            text = "Предпросмотр PC OBJ-модели с нативным управлением"
            setOnClickListener { pickOriginalObj.launch(arrayOf("*/*")) }
        }

        folderAnalysisButton = Button(this).apply {
            text = "Полный анализ папки Windows PC (инвентарь + заголовки)"
            setOnClickListener {
                if (folderScanInProgress) return@setOnClickListener
                folderScanInProgress = true
                isEnabled = false
                pickGameFolder.launch(null)
            }
        }

        exportLogButton = Button(this).apply {
            text = "Сохранить последний отчёт"
            isEnabled = false
            setOnClickListener {
                if (latestScanLog == null) {
                    appendReport("Сначала выполните сканирование, затем сохраните отчёт.")
                } else {
                    exportScanLog.launch("tmnt-report-${System.currentTimeMillis()}.txt")
                }
            }
        }

        val cabButton = Button(this).apply {
            text = "Проверить набор установщика PC (только заголовок)"
            setOnClickListener { pickInstallerFolder.launch(null) }
        }

        val ps2Button = Button(this).apply {
            text = "Просмотреть файлы PS2 в папке"
            setOnClickListener { pickPs2Folder.launch(null) }
        }

        val rarButton = Button(this).apply {
            text = "Просмотреть архив RAR (ПК)"
            setOnClickListener {
                pickRarArchive.launch(arrayOf(
                    "application/vnd.rar",
                    "application/x-rar-compressed",
                    "application/octet-stream",
                    "*/*"
                ))
            }
        }

        val backToGameMenu = Button(this).apply {
            text = "← Игровое меню"
            setOnClickListener { showGameMenu() }
        }
        val bfButton = Button(this).apply {
            text = "PC BIG v42: выбрать turtles.bf"
            setOnClickListener {
                pickBfArchive.launch(arrayOf("*/*"))
            }
        }
        val bfHint = TextView(this).apply {
            text = "После выбора архива откроется отдельный экран со списком ресурсов. Не выбирай turtles.bf в OBJ-просмотрщике."
            textSize = 13f
            setPadding(8, 0, 8, 8)
        }

        folderProgressText = TextView(this).apply {
            text = "Анализ папки ещё не запускался"
            textSize = 13f
            setPadding(8, 8, 8, 4)
        }
        folderProgressBar = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal).apply {
            max = 100
            progress = 0
            isIndeterminate = false
            visibility = View.GONE
        }
        val scroll = ScrollView(this).apply {
            addView(reportView)
        }
        homeLayout = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(12, 12, 12, 12)
            addView(backToGameMenu)
            addView(bfButton)
            addView(bfHint)
            addView(folderAnalysisButton)
            addView(folderProgressText)
            addView(folderProgressBar, LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT
            ))
            addView(cabButton)
            addView(originalMeshButton)
            addView(rarButton)
            addView(exportLogButton)
            addView(scroll, LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f
            ))
        }
        gameMenuLayout = buildGameMenu()
        showGameMenu()

        val dm = resources.displayMetrics
        try { nativeInputSetScreen(dm.widthPixels, dm.heightPixels) }
        catch (_: UnsatisfiedLinkError) { }

        try { nativeInit() }
        catch (e: UnsatisfiedLinkError) { Log.e(TAG, "nativeInit failed", e) }
    }

    private fun showOriginalMeshViewer() {
        recordDiagnosticEvent("Native GLES viewer opened")
        nativeInputReset()
        latestFpsSample = Float.NaN
        val fpsOverlay = TextView(this).apply {
            text = "FPS —"
            setTextColor(Color.rgb(150, 255, 170))
            textSize = 13f
            typeface = android.graphics.Typeface.create("sans-serif-medium", android.graphics.Typeface.BOLD)
            setPadding(10, 5, 10, 5)
            setBackgroundColor(0x99000000.toInt())
            isClickable = false
        }
        val surface = NativeGameSurface { fps ->
            runOnUiThread {
                latestFpsSample = fps
                if (fpsOverlay.isAttachedToWindow && !isFinishing && !isDestroyed) {
                    fpsOverlay.text = "FPS ${String.format(Locale.US, "%.0f", fps)}"
                    fpsOverlay.setTextColor(when {
                        fps >= 50f -> Color.rgb(150, 255, 170)
                        fps >= 30f -> Color.rgb(255, 225, 125)
                        else -> Color.rgb(255, 145, 145)
                    })
                }
            }
        }
        gameSurface = surface
        val controls = NativeControlsOverlay()
        gameControls = controls
        var touchControlsVisible = true
        val touchControlsButton = Button(this).apply {
            text = "Сенсор: вкл."
            setOnClickListener {
                touchControlsVisible = !touchControlsVisible
                controls.visibility = if (touchControlsVisible) View.VISIBLE else View.GONE
                if (!touchControlsVisible) controls.clearActiveTouches()
                text = if (touchControlsVisible) "Сенсор: вкл." else "Сенсор: выкл."
                recordDiagnosticEvent("Touch controls ${if (touchControlsVisible) "shown" else "hidden"}")
            }
        }
        val diagnosticsButton = Button(this).apply {
            text = "Журнал"
            setOnClickListener { showDiagnosticsDialog(touchControlsVisible) }
        }
        val back = Button(this).apply {
            text = "← Меню"
            setOnClickListener { leaveNativePrototype(surface) }
        }
        var bindSkinVisible = false
        val bindSkinDelta = nativeGameGetBindSkinningMaxDelta()
        val candidateClipCount = nativeGameGetCandidateAnimationClipCount()
        var candidateAnimationVisible = false
        val bindSkinToggle = Button(this).apply {
            isEnabled = bindSkinDelta >= 0f
            text = if (isEnabled) "CPU skin: выкл." else "CPU skin: недоступно"
            setOnClickListener {
                val requested = !bindSkinVisible
                bindSkinVisible = nativeGameSetBindSkinning(requested)
                val delta = nativeGameGetBindSkinningMaxDelta()
                text = if (bindSkinVisible) {
                    "CPU skin: вкл. (Δ ${String.format(java.util.Locale.US, "%.3g", delta)})"
                } else "CPU skin: выкл."
            }
        }
        nativeGameSetBindSkinning(false)
        var skeletonVisible = false
        val skeletonToggle = Button(this).apply {
            text = "Скелет: выкл."
            setOnClickListener {
                skeletonVisible = !skeletonVisible
                text = if (skeletonVisible) "Скелет: вкл." else "Скелет: выкл."
                nativeGameSetSkeletonOverlay(skeletonVisible)
            }
        }
        nativeGameSetSkeletonOverlay(false)
        nativeGameSetCandidateAnimation(false)
        val candidateAnimationToggle = Button(this).apply {
            isEnabled = candidateClipCount > 0
            text = if (isEnabled) "EVE candidate: выкл. ($candidateClipCount)" else "EVE candidate: недоступно"
            setOnClickListener {
                candidateAnimationVisible = nativeGameSetCandidateAnimation(!candidateAnimationVisible)
                text = if (candidateAnimationVisible) "EVE candidate: вкл." else "EVE candidate: выкл."
            }
        }
        val candidateClipButton = Button(this).apply {
            isEnabled = candidateClipCount > 1
            text = if (candidateClipCount > 0) "Следующий клип (1/$candidateClipCount)" else "Клипы недоступны"
            setOnClickListener {
                val index = nativeGameCycleCandidateAnimationClip()
                candidateAnimationVisible = nativeGameSetCandidateAnimation(true)
                text = "Клип ${index + 1}/$candidateClipCount"
                candidateAnimationToggle.text = if (candidateAnimationVisible)
                    "EVE candidate: вкл." else "EVE candidate: выкл."
            }
        }
        val buildStamp = TextView(this).apply {
            text = "v${BuildConfig.VERSION_NAME} · build ${BuildConfig.VERSION_CODE}"
            setTextColor(Color.WHITE)
            textSize = 11f
            setPadding(8, 5, 8, 5)
            setBackgroundColor(0x99000000.toInt())
            isClickable = false
        }
        val screen = FrameLayout(this).apply {
            addView(surface, FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT
            ))
            addView(controls, FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT
            ))
            addView(buildStamp, FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT,
                android.view.Gravity.TOP or android.view.Gravity.CENTER_HORIZONTAL
            ).apply {
                topMargin = (8 * resources.displayMetrics.density).toInt()
            })
            addView(fpsOverlay, FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT,
                android.view.Gravity.TOP or android.view.Gravity.CENTER_HORIZONTAL
            ).apply {
                topMargin = (42 * resources.displayMetrics.density).toInt()
            })
            addView(back, FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT,
                android.view.Gravity.TOP or android.view.Gravity.START
            ))
            addView(touchControlsButton, FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT,
                android.view.Gravity.TOP or android.view.Gravity.START
            ).apply {
                topMargin = (48 * resources.displayMetrics.density).toInt()
            })
            addView(diagnosticsButton, FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT,
                android.view.Gravity.TOP or android.view.Gravity.START
            ).apply {
                topMargin = (96 * resources.displayMetrics.density).toInt()
            })
            addView(skeletonToggle, FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT,
                android.view.Gravity.TOP or android.view.Gravity.END
            ))
            addView(bindSkinToggle, FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT,
                android.view.Gravity.TOP or android.view.Gravity.END
            ).apply {
                topMargin = (48 * resources.displayMetrics.density).toInt()
            })
            addView(candidateAnimationToggle, FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT,
                android.view.Gravity.TOP or android.view.Gravity.END
            ).apply {
                topMargin = (96 * resources.displayMetrics.density).toInt()
            })
            addView(candidateClipButton, FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT,
                android.view.Gravity.TOP or android.view.Gravity.END
            ).apply {
                topMargin = (144 * resources.displayMetrics.density).toInt()
            })
        }
        setContentView(screen)
        surface.onResume()
    }

    private fun leaveNativePrototype(surface: NativeGameSurface) {
        recordDiagnosticEvent("Native viewer closed; last render FPS=${latestFpsSample}")
        try { recordDiagnosticEvent("Viewer session: ${nativeGameSessionReport()}") }
        catch (_: UnsatisfiedLinkError) { }
        gameControls?.clearActiveTouches()
        gameControls = null
        nativeGameSetSkeletonOverlay(false)
        nativeGameSetBindSkinning(false)
        nativeGameSetCandidateAnimation(false)
        nativeInputReset()
        heldMoveKeys.clear()
        surface.onPause()
        gameSurface = null
        try { nativeGameResetSession() }
        catch (_: UnsatisfiedLinkError) { }
        showGameMenu()
    }

    override fun onPause() {
        gameControls?.clearActiveTouches()
        nativeInputReset()
        heldMoveKeys.clear()
        gameSurface?.onPause()
        super.onPause()
    }

    override fun onResume() {
        super.onResume()
        gameSurface?.onResume()
    }

    private inner class NativeGameSurface(
        private val onFpsSample: (Float) -> Unit,
    ) : GLSurfaceView(this@MainActivity) {
        private val fpsSampler = FrameRateSampler()

        init {
            setEGLContextClientVersion(2)
            preserveEGLContextOnPause = true
            setRenderer(object : GLSurfaceView.Renderer {
                override fun onSurfaceCreated(gl: javax.microedition.khronos.opengles.GL10?, config: javax.microedition.khronos.egl.EGLConfig?) {
                    nativeGameSurfaceCreated()
                }
                override fun onSurfaceChanged(gl: javax.microedition.khronos.opengles.GL10?, width: Int, height: Int) {
                    nativeGameSurfaceChanged(width, height)
                }
                override fun onDrawFrame(gl: javax.microedition.khronos.opengles.GL10?) {
                    nativeGameFrame()
                    fpsSampler.onFrame(System.nanoTime())?.let(onFpsSample)
                }
            })
            renderMode = RENDERMODE_CONTINUOUSLY
            keepScreenOn = true
        }

        override fun onPause() {
            fpsSampler.reset()
            super.onPause()
        }

        override fun onResume() {
            fpsSampler.reset()
            super.onResume()
        }

        override fun onGenericMotionEvent(event: MotionEvent): Boolean {
            return if (handleGamepadMotion(event)) true else super.onGenericMotionEvent(event)
        }
    }

    /** Visible multitouch controls; coordinates are kept aligned with InputConfig in input.h. */
    private inner class NativeControlsOverlay : View(this@MainActivity) {
        private val fill = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.argb(110, 15, 25, 31)
            style = Paint.Style.FILL
        }
        private val rim = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.argb(210, 190, 220, 220)
            style = Paint.Style.STROKE
            strokeWidth = resources.displayMetrics.density * 2f
        }
        private val knob = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.argb(190, 196, 226, 204)
            style = Paint.Style.FILL
        }
        private val label = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.WHITE
            textAlign = Paint.Align.CENTER
            textSize = resources.displayMetrics.scaledDensity * 12f
            typeface = android.graphics.Typeface.create("sans-serif-medium", android.graphics.Typeface.BOLD)
        }
        private val activePointers = HashMap<Int, Pair<Float, Float>>()
        private val paletteModePointerIds = HashSet<Int>()
        // Two entries, not four: the archive measurement (docs/artifacts/pc_big42_walk_host.json,
        // `palette_channels`) puts the constant near-0xFF channel at the LAST byte of each palette entry, so the
        // alpha-first readings (ARGB, ABGR) contradict the bytes and are not offered. RGBA vs BGRA — whether
        // byte 0 is R or B — is still undecided, which is why the toggle exists.
        private val paletteModeLabels = arrayOf("RGBA", "BGRA")
        private var paletteMode = 0

        init {
            isClickable = true
            setWillNotDraw(false)
        }

        override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
            super.onSizeChanged(w, h, oldw, oldh)
            nativeInputSetScreen(w, h)
        }

        fun clearActiveTouches() {
            activePointers.clear()
            paletteModePointerIds.clear()
            nativeInputResetTouches()
            invalidate()
        }

        override fun onDraw(canvas: Canvas) {
            super.onDraw(canvas)
            val w = width.toFloat()
            val h = height.toFloat()
            val short = minOf(w, h)
            val leftR = short * 0.15f
            val rightR = short * 0.12f
            drawStick(canvas, w * 0.18f, h * 0.78f, leftR, "ХОД")
            drawStick(canvas, w * 0.80f, h * 0.36f, rightR, "КАМЕРА")
            drawAction(canvas, w * 0.87f, h * 0.78f, short * 0.095f, "УДАР")
            drawAction(canvas, w * 0.66f, h * 0.78f, short * 0.095f, "ПРЫЖОК")
            drawAction(canvas, w * 0.72f, h * 0.56f, short * 0.088f, "УКЛОН")
            drawAction(canvas, w * 0.91f, h * 0.56f, short * 0.088f, "СУПЕР")
            drawAction(canvas, w * 0.94f, h * 0.13f, short * 0.070f, "ПАУЗА")
            drawAction(canvas, w * 0.12f, h * 0.13f, short * 0.070f, paletteModeLabels[paletteMode])
        }

        private fun drawAction(canvas: Canvas, cx: Float, cy: Float, radius: Float, text: String) {
            canvas.drawCircle(cx, cy, radius, fill)
            canvas.drawCircle(cx, cy, radius, rim)
            label.textSize = resources.displayMetrics.scaledDensity * 9f
            canvas.drawText(text, cx, cy + label.textSize * 0.35f, label)
        }

        private fun drawStick(canvas: Canvas, cx: Float, cy: Float, radius: Float, text: String) {
            canvas.drawCircle(cx, cy, radius, fill)
            canvas.drawCircle(cx, cy, radius, rim)
            var kx = cx
            var ky = cy
            val limit = radius * 0.62f
            for ((_, point) in activePointers) {
                val dx = point.first - cx
                val dy = point.second - cy
                val distance = kotlin.math.sqrt(dx * dx + dy * dy)
                if (distance <= radius * 1.25f) {
                    val scale = if (distance > limit && distance > 0f) limit / distance else 1f
                    kx = cx + dx * scale
                    ky = cy + dy * scale
                    break
                }
            }
            canvas.drawCircle(kx, ky, radius * 0.36f, knob)
            label.textSize = resources.displayMetrics.scaledDensity * 10f
            canvas.drawText(text, cx, cy + radius + label.textSize * 1.35f, label)
        }

        override fun onTouchEvent(event: MotionEvent): Boolean {
            if (event.pointerCount == 0) {
                if (event.actionMasked == MotionEvent.ACTION_CANCEL) {
                    activePointers.clear()
                    paletteModePointerIds.clear()
                    nativeInputResetTouches()
                    invalidate()
                }
                return true
            }
            val actionIndex = event.actionIndex.coerceIn(0, event.pointerCount - 1)
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                    sendDown(event, actionIndex)
                }
                MotionEvent.ACTION_MOVE -> {
                    for (i in 0 until event.pointerCount) sendMove(event, i)
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> {
                    val id = event.getPointerId(actionIndex)
                    if (paletteModePointerIds.remove(id)) {
                        invalidate()
                    } else {
                        if (id in 0 until 32) nativeInputTouchUp(id)
                        activePointers.remove(id)
                        invalidate()
                    }
                }
                MotionEvent.ACTION_CANCEL -> {
                    activePointers.clear()
                    paletteModePointerIds.clear()
                    nativeInputResetTouches()
                    invalidate()
                }
            }
            return true
        }

        private fun sendDown(event: MotionEvent, index: Int) {
            val id = event.getPointerId(index)
            if (id !in 0 until 32) return
            val px = event.getX(index)
            val py = event.getY(index)
            val cx = width * 0.12f
            val cy = height * 0.13f
            val radius = minOf(width, height) * 0.078f
            val dx = px - cx
            val dy = py - cy
            if (dx * dx + dy * dy <= radius * radius) {
                paletteModePointerIds.add(id)
                val selected = nativeGameCyclePaletteMode()
                if (selected in paletteModeLabels.indices) paletteMode = selected
                invalidate()
                return
            }
            val nx = px / width.coerceAtLeast(1)
            val ny = py / height.coerceAtLeast(1)
            activePointers[id] = px to py
            nativeInputTouchDown(id, nx, ny)
            invalidate()
        }

        private fun sendMove(event: MotionEvent, index: Int) {
            val id = event.getPointerId(index)
            if (id in paletteModePointerIds || id !in 0 until 32) return
            val px = event.getX(index)
            val py = event.getY(index)
            activePointers[id] = px to py
            nativeInputTouchMove(id, px / width.coerceAtLeast(1), py / height.coerceAtLeast(1))
            invalidate()
        }
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (gameSurface != null && handleGameKey(event)) return true
        return super.dispatchKeyEvent(event)
    }

    override fun onGenericMotionEvent(event: MotionEvent): Boolean {
        if (gameSurface != null && handleGamepadMotion(event)) return true
        return super.onGenericMotionEvent(event)
    }

    private fun handleGamepadMotion(event: MotionEvent): Boolean {
        val joystickSource = event.source and InputDevice.SOURCE_JOYSTICK == InputDevice.SOURCE_JOYSTICK
        if (!joystickSource || event.action != MotionEvent.ACTION_MOVE) return false
        nativeInputGamepadStick(true, event.getAxisValue(MotionEvent.AXIS_X), event.getAxisValue(MotionEvent.AXIS_Y))
        val rightX = event.getAxisValue(MotionEvent.AXIS_Z).let { if (kotlin.math.abs(it) > 0.01f) it else event.getAxisValue(MotionEvent.AXIS_RX) }
        val rightY = event.getAxisValue(MotionEvent.AXIS_RZ).let { if (kotlin.math.abs(it) > 0.01f) it else event.getAxisValue(MotionEvent.AXIS_RY) }
        nativeInputGamepadStick(false, rightX, rightY)
        return true
    }

    private fun handleGameKey(event: KeyEvent): Boolean {
        if (event.action != KeyEvent.ACTION_DOWN && event.action != KeyEvent.ACTION_UP) return false
        val pressed = event.action == KeyEvent.ACTION_DOWN
        when (event.keyCode) {
            KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_A -> { setMoveKey(event.keyCode, pressed); return true }
            KeyEvent.KEYCODE_DPAD_RIGHT, KeyEvent.KEYCODE_D -> { setMoveKey(event.keyCode, pressed); return true }
            KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_W -> { setMoveKey(event.keyCode, pressed); return true }
            KeyEvent.KEYCODE_DPAD_DOWN, KeyEvent.KEYCODE_S -> { setMoveKey(event.keyCode, pressed); return true }
        }
        val action = when (event.keyCode) {
            KeyEvent.KEYCODE_BUTTON_X, KeyEvent.KEYCODE_J -> 1 // attack
            KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_SPACE -> 2 // jump
            KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_K -> 3 // dodge
            KeyEvent.KEYCODE_BUTTON_Y, KeyEvent.KEYCODE_L -> 4 // special
            KeyEvent.KEYCODE_BUTTON_L1 -> 3
            KeyEvent.KEYCODE_BUTTON_R1 -> 4
            KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_ESCAPE -> 5 // pause
            else -> return false
        }
        nativeInputGamepadButton(action, pressed)
        return true
    }

    private fun setMoveKey(keyCode: Int, pressed: Boolean) {
        if (pressed) heldMoveKeys.add(keyCode) else heldMoveKeys.remove(keyCode)
        val x = (if (KeyEvent.KEYCODE_DPAD_RIGHT in heldMoveKeys || KeyEvent.KEYCODE_D in heldMoveKeys) 1f else 0f) -
                (if (KeyEvent.KEYCODE_DPAD_LEFT in heldMoveKeys || KeyEvent.KEYCODE_A in heldMoveKeys) 1f else 0f)
        val y = (if (KeyEvent.KEYCODE_DPAD_DOWN in heldMoveKeys || KeyEvent.KEYCODE_S in heldMoveKeys) 1f else 0f) -
                (if (KeyEvent.KEYCODE_DPAD_UP in heldMoveKeys || KeyEvent.KEYCODE_W in heldMoveKeys) 1f else 0f)
        nativeInputDpad(x, y)
    }

    /** Read PS2 ELF/FAT metadata from a user-selected tree; never execute the PS2 ELF or read BIG payloads. */
    private fun inspectPs2Folder(uri: Uri): String {
        try {
            try {
                contentResolver.takePersistableUriPermission(
                    uri,
                    android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION
                )
            } catch (e: Exception) {
                Log.w(TAG, "PS2 SAF grant is temporary: ${e.javaClass.simpleName}")
            }
            val root = DocumentFile.fromTreeUri(this, uri)
                ?: return "Папка PS2 недоступна."
            val stack = java.util.ArrayDeque<Pair<DocumentFile, String>>()
            val visited = HashSet<String>()
            val found = ArrayList<Ps2Document>()
            val presentFolders = HashSet<String>()
            stack.add(root to "")
            var visitedCount = 0
            var fileCount = 0
            var directoryCount = 0
            while (stack.isNotEmpty() && visitedCount < MAX_PS2_SCAN_NODES) {
                val (directory, parentPath) = stack.removeLast()
                if (!visited.add(directory.uri.toString())) continue
                visitedCount++
                val children = try {
                    directory.listFiles().toList()
                } catch (e: Exception) {
                    Log.w(TAG, "PS2 SAF enumeration failed: ${e.javaClass.simpleName}")
                    continue
                }
                for (child in children) {
                    visitedCount++
                    val name = child.name ?: continue
                    val path = if (parentPath.isEmpty()) name else "$parentPath/$name"
                    val lower = name.lowercase(Locale.ROOT)
                    val canonicalName = lower.substringBefore(';')
                    if (child.isDirectory) {
                        directoryCount++
                        if (canonicalName == "data" || canonicalName == "modules" || canonicalName == "video") presentFolders.add(canonicalName.uppercase(Locale.ROOT))
                        if (path.count { it == '/' } < MAX_PS2_SCAN_DEPTH) stack.add(child to path)
                    } else {
                        fileCount++
                        if (canonicalName.startsWith("slus_") || canonicalName == "soundps2.fat" ||
                            canonicalName == "soundps2.big" || canonicalName == "system.cnf") {
                            found.add(Ps2Document(path, child))
                        }
                    }
                    if (visitedCount >= MAX_PS2_SCAN_NODES) break
                }
            }
            val elf = found.firstOrNull { it.document.name?.substringBefore(';')?.lowercase(Locale.ROOT)?.startsWith("slus_") == true }
            val fat = found.firstOrNull { it.document.name?.substringBefore(';')?.equals("soundps2.fat", true) == true }
            val big = found.firstOrNull { it.document.name?.substringBefore(';')?.equals("soundps2.big", true) == true }
            val cnf = found.firstOrNull { it.document.name?.substringBefore(';')?.equals("system.cnf", true) == true }
            val report = StringBuilder()
            report.appendLine("Список ресурсов PS2 — только метаданные, ELF не запускается")
            report.appendLine("Файлов: $fileCount; каталогов: $directoryCount; проверено записей: $visitedCount")
            report.appendLine("DATA=${if ("DATA" in presentFolders) "найдено" else "не найдено"}  MODULES=${if ("MODULES" in presentFolders) "найдено" else "не найдено"}  VIDEO=${if ("VIDEO" in presentFolders) "найдено" else "не найдено"}")
            report.appendLine("Исполняемый файл SLUS: ${elf?.relativePath ?: "не найден"}")
            report.appendLine("SOUNDPS2.FAT: ${fat?.relativePath ?: "не найден"} (${fat?.document?.length()?.let(::formatBytes) ?: "—"})")
            report.appendLine("SOUNDPS2.BIG: ${big?.relativePath ?: "не найден"} (${big?.document?.length()?.let(::formatBytes) ?: "—"})")
            report.appendLine("SYSTEM.CNF: ${cnf?.relativePath ?: "не найден"}")

            if (elf != null) {
                val bytes = readDocumentPrefix(elf.document, 52)
                if (bytes.size >= 52 && bytes[0] == 0x7f.toByte() && bytes[1] == 'E'.code.toByte() &&
                    bytes[2] == 'L'.code.toByte() && bytes[3] == 'F'.code.toByte()) {
                    val elfClass = bytes[4].toInt() and 0xff
                    val dataEncoding = bytes[5].toInt() and 0xff
                    val machine = readLe16(bytes, 18)
                    val entry = readLe32(bytes, 24)
                    report.appendLine("Проверка ELF: класс=$elfClass, кодировка=$dataEncoding, машина=$machine, точка входа=0x${entry?.toString(16) ?: "?"}")
                    if (elfClass == 1 && dataEncoding == 1 && machine == 8) report.appendLine("Архитектура: PS2 MIPS ELF32 little-endian")
                } else {
                    report.appendLine("Проверка ELF: неверный или обрезанный заголовок")
                }
            }
            if (cnf != null) {
                val text = readDocumentPrefix(cnf.document, 4096).toString(Charsets.US_ASCII)
                    .replace('\u0000', ' ').trim()
                if (text.isNotEmpty()) report.appendLine("Содержимое SYSTEM.CNF:\n$text")
            }
            if (fat != null) {
                val fatSize = fat.document.length()
                if (fatSize in 20..MAX_PS2_FAT_BYTES) {
                    try {
                        contentResolver.openFileDescriptor(fat.document.uri, "r")?.use { pfd ->
                            report.appendLine(nativeInspectPs2FatFd(pfd.fd, fatSize, big?.document?.length() ?: -1L))
                        } ?: report.appendLine("Индекс FAT не открыт: Android не предоставил доступ к файлу.")
                    } catch (e: Exception) {
                        Log.e(TAG, "PS2 FAT index parse failed", e)
                        report.appendLine("Ошибка чтения FAT: ${e.javaClass.simpleName}: ${e.message}")
                    }
                } else {
                    report.appendLine("Разбор FAT пропущен: размер индекса неизвестен или превышает лимит.")
                }
            }
            if (visitedCount >= MAX_PS2_SCAN_NODES) report.appendLine("Достигнут лимит обхода; часть файлов могла не попасть в список.")
            return report.toString()
        } catch (e: Exception) {
            Log.e(TAG, "PS2 inventory failed", e)
            return "Ошибка проверки файлов PS2\n${e.javaClass.simpleName}: ${e.message ?: "нет подробностей"}"
        }
    }

    private fun readDocumentPrefix(document: DocumentFile, maxBytes: Int): ByteArray {
        val out = java.io.ByteArrayOutputStream(maxBytes)
        contentResolver.openInputStream(document.uri)?.use { input ->
            val buffer = ByteArray(4096)
            while (out.size() < maxBytes) {
                val count = input.read(buffer, 0, minOf(buffer.size, maxBytes - out.size()))
                if (count < 0) break
                if (count > 0) out.write(buffer, 0, count)
            }
        }
        return out.toByteArray()
    }

    private fun readLe16(bytes: ByteArray, offset: Int): Int? {
        if (bytes.size < offset + 2) return null
        return (bytes[offset].toInt() and 0xff) or ((bytes[offset + 1].toInt() and 0xff) shl 8)
    }

    private fun readLe32(bytes: ByteArray, offset: Int): Long? {
        if (bytes.size < offset + 4) return null
        return (bytes[offset].toLong() and 0xff) or
            ((bytes[offset + 1].toLong() and 0xff) shl 8) or
            ((bytes[offset + 2].toLong() and 0xff) shl 16) or
            ((bytes[offset + 3].toLong() and 0xff) shl 24)
    }

    /** Bounded InstallShield prefix diagnostic. CAB payloads remain unopened until the native indexer passes full bounds review. */
    private fun inspectInstallShieldFolder(uri: Uri): String {
        try {
            try {
                contentResolver.takePersistableUriPermission(
                    uri,
                    android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION
                )
            } catch (e: Exception) {
                Log.w(TAG, "InstallShield SAF grant is temporary: ${e.javaClass.simpleName}")
            }
            val root = DocumentFile.fromTreeUri(this, uri)
                ?: return "Не удалось открыть выбранную папку установщика."
            val grouped = LinkedHashMap<String, MutableList<DocumentFile>>()
            val visited = HashSet<String>()
            val stack = java.util.ArrayDeque<Pair<DocumentFile, Int>>()
            stack.add(root to 0)
            var visitedCount = 0
            while (stack.isNotEmpty() && visitedCount < MAX_INSTALLER_SCAN_NODES) {
                val (directory, depth) = stack.removeLast()
                if (!visited.add(directory.uri.toString())) continue
                visitedCount++
                val children = try {
                    directory.listFiles().toList()
                } catch (e: Exception) {
                    Log.w(TAG, "InstallShield folder enumeration failed: ${e.javaClass.simpleName}")
                    continue
                }
                val local = grouped.getOrPut(directory.uri.toString()) { ArrayList() }
                for (child in children) {
                    visitedCount++
                    val name = child.name ?: continue
                    val lower = name.lowercase(Locale.ROOT)
                    if (child.isDirectory && depth < MAX_INSTALLER_SCAN_DEPTH) {
                        stack.add(child to depth + 1)
                    } else if (lower == "data1.hdr" || INSTALLSHIELD_CAB_NAME.matches(lower)) {
                        local.add(child)
                    }
                    if (visitedCount >= MAX_INSTALLER_SCAN_NODES) break
                }
            }
            val set = grouped.values.firstOrNull { files ->
                val names = files.mapNotNull { it.name?.lowercase(Locale.ROOT) }.toSet()
                "data1.hdr" in names && "data1.cab" in names
            } ?: return "Не найдена пара data1.hdr + data1.cab. Выберите папку, где они лежат рядом."
            val header = set.firstOrNull { it.name.equals("data1.hdr", true) }
                ?: return "Не найден data1.hdr."
            val size = header.length()
            if (size < 0L) return "Размер data1.hdr неизвестен; безопасную проверку выполнить нельзя."
            if (size > MAX_INSTALLSHIELD_HEADER_BYTES) {
                return "data1.hdr слишком велик (${formatBytes(size)}); проверка остановлена."
            }

            val prefix = ByteArray(256)
            var bytesRead = 0
            contentResolver.openInputStream(header.uri)?.use { stream ->
                while (bytesRead < prefix.size) {
                    val n = stream.read(prefix, bytesRead, prefix.size - bytesRead)
                    if (n < 0) break
                    if (n == 0) continue
                    bytesRead += n
                }
            } ?: return "Android не смог открыть data1.hdr. Проверьте доступ к выбранной папке."

            fun readLe32(offset: Int): Long? {
                if (bytesRead < offset + 4) return null
                return (prefix[offset].toLong() and 0xff) or
                    ((prefix[offset + 1].toLong() and 0xff) shl 8) or
                    ((prefix[offset + 2].toLong() and 0xff) shl 16) or
                    ((prefix[offset + 3].toLong() and 0xff) shl 24)
            }
            val signature = if (bytesRead >= 4) String(prefix, 0, 4, Charsets.US_ASCII) else "<truncated>"
            val hex = prefix.take(bytesRead.coerceAtMost(64)).joinToString(" ") { "%02x".format(it.toInt() and 0xff) }
            return buildString {
                appendLine("Проверка заголовка InstallShield — безопасно прочитан только начальный фрагмент")
                appendLine("Размер data1.hdr: $size байт; прочитано: $bytesRead байт")
                appendLine("Подпись: $signature")
                appendLine("Версия: 0x${readLe32(4)?.toString(16) ?: "данных недостаточно"}")
                appendLine("Информация о томе: 0x${readLe32(8)?.toString(16) ?: "данных недостаточно"}")
                appendLine("Смещение описателя CAB: ${readLe32(12) ?: "данных недостаточно"}")
                appendLine("Размер описателя CAB: ${readLe32(16) ?: "данных недостаточно"}")
                appendLine("Начальные байты (hex): $hex")
                appendLine("Данные CAB не открывались. Полный индекс Unshield пока отключён до завершения проверки границ и регрессионных тестов.")
            }
        } catch (e: Exception) {
            Log.e(TAG, "InstallShield header check failed", e)
            return "InstallShield header check failed\n${e.javaClass.simpleName}: ${e.message ?: "no details"}"
        }
    }

    /**
     * Copies the selected document to app cache (streaming, bounded memory),
     * then asks Junrar to read its directory. No member data is extracted.
     */
    private fun inspectRarArchive(uri: Uri): String {
        var temp: File? = null
        try {
            val input = contentResolver.openInputStream(uri)
                ?: return "ERROR: Android could not open this document."

            val tempFile = File.createTempFile("tmnt-inspect-", ".rar", cacheDir)
            temp = tempFile
            input.use { source ->
                tempFile.outputStream().buffered().use { sink ->
                    val buffer = ByteArray(64 * 1024)
                    var total = 0L
                    while (true) {
                        val count = source.read(buffer)
                        if (count < 0) break
                        total += count
                        if (total > MAX_ARCHIVE_BYTES) {
                            throw IllegalArgumentException("Archive exceeds the 4 GiB inspection limit.")
                        }
                        sink.write(buffer, 0, count)
                    }
                }
            }

            val lines = ArrayList<String>()
            var exe = 0
            var bf = 0
            var big = 0
            var fat = 0
            var dll = 0
            var crackFix = 0
            var other = 0

            Archive(tempFile).use { archive ->
                val headers = archive.fileHeaders
                lines += "RAR opened successfully"
                lines += "Entries: ${headers.size}"
                lines += "Archive size: ${formatBytes(tempFile.length())}"
                lines += "---- CONTENTS ----"

                headers.forEachIndexed { index, header ->
                    val path = (header.fileName ?: "<unnamed>")
                        .replace('\n', ' ').replace('\r', ' ')
                    val lower = path.lowercase(Locale.ROOT)
                    val isDirectory = header.isDirectory
                    val size = header.fullUnpackSize
                    val packed = header.fullPackSize

                    if (lower.endsWith(".exe")) exe++
                    if (lower.endsWith(".bf")) bf++
                    if (lower.endsWith(".big")) big++
                    if (lower.endsWith(".fat")) fat++
                    if (lower.endsWith(".dll")) dll++
                    if (lower.contains("crackfix")) crackFix++
                    if (!isDirectory && !lower.endsWith(".exe") &&
                        !lower.endsWith(".bf") && !lower.endsWith(".big") &&
                        !lower.endsWith(".fat") && !lower.endsWith(".dll")) other++

                    val line = String.format(
                        Locale.ROOT,
                        "%04d  %s%s  unpacked=%s  packed=%s",
                        index + 1,
                        path,
                        if (isDirectory) "/" else "",
                        formatBytes(size),
                        formatBytes(packed)
                    )
                    Log.i(TAG, "RAR_ENTRY $line")
                    if (index < MAX_VISIBLE_ENTRIES) lines += line
                }

                if (headers.size > MAX_VISIBLE_ENTRIES) {
                    lines += "… ${headers.size - MAX_VISIBLE_ENTRIES} more entries are in Logcat (TMNT2007)."
                }
                lines += "---- TMNT CANDIDATES ----"
                lines += "EXE=$exe  BF=$bf  BIG=$big  FAT=$fat  DLL=$dll"
                lines += "CrackFIX path matches=$crackFix  other files=$other"
                lines += "No files were extracted or executed."
                Log.i(TAG, "RAR_SUMMARY entries=${headers.size} exe=$exe bf=$bf big=$big fat=$fat dll=$dll crackFix=$crackFix")
            }

            return lines.joinToString("\n")
        } catch (e: Exception) {
            Log.e(TAG, "RAR inspection failed", e)
            return "RAR INSPECTION FAILED\n${e.javaClass.simpleName}: ${e.message ?: "no details"}\n\nIf the archive is split, damaged, or password-protected, this build may not be able to list it."
        } finally {
            temp?.delete()
        }
    }

    private class DocumentFileNode(private val document: DocumentFile) : SafTreeNode {
        override val uri: String get() = document.uri.toString()
        override val name: String? get() = document.name
        override val isDirectory: Boolean get() = document.isDirectory
        override val isFile: Boolean get() = document.isFile
        override val sizeBytes: Long get() = document.length()
        override fun listChildren(): List<SafTreeNode> =
            document.listFiles().map { child -> DocumentFileNode(child) }
    }

    private fun setFolderProgress(percent: Int?, message: String) {
        runOnUiThread {
            if (!::folderProgressBar.isInitialized || isFinishing || isDestroyed) return@runOnUiThread
            folderProgressBar.visibility = View.VISIBLE
            folderProgressBar.isIndeterminate = percent == null
            if (percent != null) folderProgressBar.progress = percent.coerceIn(0, 100)
            folderProgressText.text = if (percent == null) message else "$percent% — $message"
        }
    }

    /** Traverse the user-selected PC game folder and perform bounded, read-only asset/header probes. */
    private fun scanGameFolder(uri: Uri): FolderScanOutput {
        try {
            contentResolver.takePersistableUriPermission(
                uri,
                android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION
            )
            Log.i(TAG, "SAF read permission persisted")
        } catch (e: Exception) {
            // Some providers do not offer persistable grants; the immediate picker grant may still work.
            Log.w(TAG, "Could not persist SAF permission; trying current grant: ${e.javaClass.simpleName}: ${e.message}")
        }

        val root = try {
            DocumentFile.fromTreeUri(this, uri)
        } catch (e: Exception) {
            Log.e(TAG, "Cannot create SAF root document", e)
            null
        }
        var lastProgressFiles = -1
        var lastProgressDirectories = -1
        val scan = SafTreeScanner.scan(root?.let { DocumentFileNode(it) }) { filesFound, directoriesVisited ->
            if (lastProgressFiles < 0 || filesFound - lastProgressFiles >= 128 ||
                directoriesVisited - lastProgressDirectories >= 16) {
                lastProgressFiles = filesFound
                lastProgressDirectories = directoriesVisited
                setFolderProgress(null, "Обход папки: $filesFound файлов, $directoriesVisited папок…")
            }
        }
        setFolderProgress(35, "Инвентарь готов: ${scan.files.size} файлов; анализ заголовков…")

        for (issue in scan.issues) {
            Log.e(TAG, "SAF_SCAN_ERROR operation=${issue.operation} path=${issue.path} message=${issue.message}")
        }
        if (scan.suppressedIssueCount > 0) {
            Log.w(TAG, "SAF_SCAN_ERROR ${scan.suppressedIssueCount} further item errors suppressed")
        }

        // Metadata goes to Logcat; content probes are bounded and only cover candidate file headers.
        for (entry in scan.files) {
            Log.i(TAG, "SAF_FILE path=${entry.path} name=${entry.name} size=${entry.sizeBytes} " +
                "extension=${entry.extension.ifEmpty { "<none>" }} kind=${folderEntryKind(entry)}")
        }
        val nativeReports = ArrayList<String>()
        val nativeBatches = scan.files.chunked(NATIVE_SCAN_BATCH_SIZE)
        nativeBatches.forEachIndexed { batchIndex, batch ->
            val payload = batch.joinToString("\n") { "${it.path}|${it.sizeBytes}" }
            try {
                nativeReports += nativeScanFolderEntries(payload)
            } catch (e: UnsatisfiedLinkError) {
                Log.e(TAG, "SAF JNI scanner unavailable at batch $batchIndex", e)
            } catch (e: Exception) {
                Log.e(TAG, "SAF JNI batch $batchIndex failed; continuing", e)
            }
            val percent = 35 + ((batchIndex + 1) * 30 / nativeBatches.size.coerceAtLeast(1))
            setFolderProgress(percent, "Индексирование файлов: ${batchIndex + 1}/${nativeBatches.size} пакетов…")
        }
        nativeReports += probePcFolderCandidates(scan.files) { completed, total ->
            if (completed % 8 == 0 || completed == total) {
                val percent = 65 + (completed * 34 / total.coerceAtLeast(1))
                setFolderProgress(percent, "Проверка ограниченных заголовков: $completed/$total кандидатов…")
            }
        }

        val categoryCounts = scan.files.groupingBy { PcAssetAnalyzer.category(it.path).label }.eachCount().toSortedMap()
        val output = ArrayList<String>()
        output += "PC game folder analysis complete — read-only; no executable launched and no archive extracted"
        output += "Files=${scan.files.size}, folders=${scan.directoryCount}, duplicate URIs skipped=${scan.duplicateCount}"
        output += "Categories: ${categoryCounts.entries.joinToString(" | ") { "${it.key}=${it.value}" }}"
        output += "Candidate headers/signatures probed=${nativeReports.count { it.startsWith("PROBE\t") }}; native archive indexes=${nativeReports.count { it.startsWith("INDEX\t") }}"
        output += "Per-file prefix reads are capped; full model/audio/script payload decoding is not claimed."
        if (scan.truncated) output += "Traversal limits reached; remaining items were not visited."
        if (scan.issues.isNotEmpty()) output += "Item errors=${scan.issues.size + scan.suppressedIssueCount}; see exported report/Logcat $TAG."
        if (scan.files.isEmpty()) output += "No files listed (empty, inaccessible, or unsupported folder)."

        scan.files.take(MAX_VISIBLE_FOLDER_ENTRIES).forEach { entry ->
            output += "[${folderEntryKind(entry)}] ${entry.path} — ${formatBytes(entry.sizeBytes)} — .${entry.extension.ifEmpty { "?" }}"
        }
        if (scan.files.size > MAX_VISIBLE_FOLDER_ENTRIES) {
            output += "… ${scan.files.size - MAX_VISIBLE_FOLDER_ENTRIES} more inventory rows are in the exported report."
        }
        nativeReports.filter { it.startsWith("PROBE\t") || it.startsWith("INDEX\t") }
            .take(MAX_VISIBLE_PROBES).forEach(output::add)
        if (nativeReports.size > MAX_VISIBLE_PROBES) output += "… more bounded probe results are in the exported report."
        if (root == null) output += "SAF root was unavailable; check the selected folder permission."
        return FolderScanOutput(
            screenText = output.joinToString("\n"),
            fullLog = SafTreeScanner.formatLog(scan, nativeReports),
        )
    }

    private fun probePcFolderCandidates(
        entries: List<SafFileEntry>,
        onProgress: (completed: Int, total: Int) -> Unit,
    ): List<String> {
        val reports = ArrayList<String>()
        var bytesRead = 0L
        var probes = 0
        var indexedArchives = 0
        val candidates = entries.filter { PcAssetAnalyzer.isProbeCandidate(it.path) }
            .sortedWith(compareBy<SafFileEntry>({ PcAssetAnalyzer.probePriority(it.path) }, { it.path.lowercase(Locale.ROOT) }))
        for ((candidateIndex, entry) in candidates.withIndex()) {
            if (probes >= MAX_FOLDER_PROBES || bytesRead >= MAX_FOLDER_PROBE_BYTES) break
            onProgress(candidateIndex + 1, candidates.size)
            val maxPrefix = when (PcAssetAnalyzer.category(entry.path)) {
                PcAssetAnalyzer.Category.CODE -> if (entry.name.equals("TMNTGame.exe", true)) MAX_PRIMARY_PE_PREFIX_BYTES else MAX_PE_PREFIX_BYTES
                PcAssetAnalyzer.Category.SCRIPT -> MAX_TEXT_PREFIX_BYTES
                else -> MAX_ASSET_PREFIX_BYTES
            }
            val allowed = minOf(maxPrefix.toLong(), MAX_FOLDER_PROBE_BYTES - bytesRead).toInt()
            if (allowed <= 0 || entry.documentUri.isBlank()) continue
            try {
                val prefix = contentResolver.openInputStream(Uri.parse(entry.documentUri))?.use { readPrefix(it, allowed) }
                    ?: throw IllegalStateException("provider did not open document")
                bytesRead += prefix.size
                probes++
                val probe = PcAssetAnalyzer.inspect(entry.path, prefix, entry.sizeBytes, entry.sizeBytes < 0 || entry.sizeBytes > prefix.size)
                reports += "PROBE\t${entry.path}\t${probe.oneLine()}"

                if ((entry.extension == "bf" || entry.extension == "virtus") && indexedArchives < MAX_ARCHIVE_INDEX_PROBES) {
                    indexedArchives++
                    val index = contentResolver.openFileDescriptor(Uri.parse(entry.documentUri), "r")?.use { pfd ->
                        nativeInspectBfFd(pfd.fd, pfd.statSize)
                    } ?: "archive index unavailable: SAF descriptor could not be opened"
                    reports += "INDEX\t${entry.path}\n${index.replace("\r", " ")}"
                }
            } catch (e: Exception) {
                Log.w(TAG, "PC candidate probe failed path=${entry.path}: ${e.javaClass.simpleName}: ${e.message}")
                reports += "PROBE\t${entry.path}\tprobe_error=${e.javaClass.simpleName}: ${e.message ?: "no details"}"
            }
        }
        if (probes >= MAX_FOLDER_PROBES) reports += "PROBE_LIMIT\tmaximum candidate count reached: $MAX_FOLDER_PROBES"
        if (bytesRead >= MAX_FOLDER_PROBE_BYTES) reports += "PROBE_LIMIT\tmaximum aggregate prefix reads reached: ${MAX_FOLDER_PROBE_BYTES} bytes"
        return reports
    }

    private fun readPrefix(input: java.io.InputStream, limit: Int): ByteArray {
        val out = java.io.ByteArrayOutputStream(minOf(limit, 8192))
        val buffer = ByteArray(minOf(limit, 8192).coerceAtLeast(1))
        while (out.size() < limit) {
            val wanted = minOf(buffer.size, limit - out.size())
            val n = input.read(buffer, 0, wanted)
            if (n < 0) break
            if (n == 0) {
                val one = input.read()
                if (one < 0) break
                out.write(one)
            } else out.write(buffer, 0, n)
        }
        return out.toByteArray()
    }

    private fun folderEntryKind(entry: SafFileEntry): String {
        val category = PcAssetAnalyzer.category(entry.path).label
        return when {
            entry.extension == "cab" -> "installer cabinet (header probe only)"
            entry.extension == "hdr" -> "installer header"
            entry.extension == "exe" && (entry.name.equals("setup.exe", true) || entry.name.equals("launch.exe", true)) -> "installer executable candidate (not run)"
            else -> category
        }
    }

    override fun onDestroy() {
        scanExecutor.shutdownNow()
        super.onDestroy()
    }

    private fun appendReport(message: String) {
        reportView.text = reportView.text.toString() + "\n\n" + message
        recordDiagnosticEvent(message)
    }

    private fun recordDiagnosticEvent(message: String) {
        val safeMessage = message.replace(Regex("[\\r\\n]+"), " ").take(240)
        val timestamp = android.text.format.DateFormat.format("HH:mm:ss", System.currentTimeMillis())
        val entry = "$timestamp $safeMessage"
        synchronized(diagnosticEvents) {
            diagnosticEvents.addLast(entry)
            while (diagnosticEvents.size > MAX_DIAGNOSTIC_EVENTS) diagnosticEvents.removeFirst()
        }
        Log.i(TAG, "APP_EVENT $safeMessage")
    }

    private fun buildDiagnosticLog(touchControlsVisible: Boolean): String {
        val events = synchronized(diagnosticEvents) { diagnosticEvents.toList() }
        val scanSummary = latestScanLog.orEmpty().lineSequence()
            .filter { line ->
                line.startsWith("files=") || line.startsWith("entries_listed=") ||
                    line.startsWith("payload_semantics=") || line.startsWith("Candidate headers/")
            }
            .take(12)
            .toList()
        val fps = latestFpsSample
        val fpsText = if (fps.isFinite()) String.format(Locale.US, "%.1f", fps) else "measuring"
        val nativeVersion = runCatching { nativeGetVersion() }.getOrDefault("unavailable")
        return buildString {
            appendLine("TMNT Android diagnostics")
            appendLine("app=${BuildConfig.VERSION_NAME} (${BuildConfig.VERSION_CODE})")
            appendLine("device=${Build.MANUFACTURER} ${Build.MODEL}; Android API ${Build.VERSION.SDK_INT}")
            appendLine("native=$nativeVersion")
            appendLine("render_callback_fps=$fpsText")
            appendLine("touch_controls=${if (touchControlsVisible) "visible" else "hidden"}")
            appendLine("log_scope=recent app events and scan summary; not full Android logcat")
            if (scanSummary.isNotEmpty()) {
                appendLine()
                appendLine("Last scan summary:")
                scanSummary.forEach { appendLine(it) }
            }
            appendLine()
            appendLine("Recent app events:")
            if (events.isEmpty()) appendLine("(no events yet)") else events.forEach { appendLine(it) }
        }
    }

    private fun showDiagnosticsDialog(touchControlsVisible: Boolean) {
        val snapshot = buildDiagnosticLog(touchControlsVisible)
        val logText = TextView(this).apply {
            text = snapshot
            textSize = 12f
            typeface = android.graphics.Typeface.MONOSPACE
            setTextIsSelectable(true)
            setPadding(20, 12, 20, 12)
        }
        val scroll = ScrollView(this).apply {
            addView(logText)
            layoutParams = FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                (resources.displayMetrics.heightPixels * 0.62f).toInt().coerceAtLeast(240)
            )
        }
        AlertDialog.Builder(this)
            .setTitle("Журнал и диагностика")
            .setView(scroll)
            .setNegativeButton("Закрыть", null)
            .setNeutralButton("Копировать") { _, _ ->
                val clipboard = getSystemService(CLIPBOARD_SERVICE) as ClipboardManager
                clipboard.setPrimaryClip(ClipData.newPlainText("TMNT diagnostics", snapshot))
                Toast.makeText(this, "Журнал скопирован", Toast.LENGTH_SHORT).show()
            }
            .setPositiveButton("Сохранить…") { _, _ ->
                pendingDiagnosticLog = snapshot
                exportDiagnosticLog.launch("tmnt-diagnostics-${System.currentTimeMillis()}.txt")
            }
            .show()
    }

    private fun formatBytes(value: Long): String {
        if (value < 0L) return "unknown size"
        if (value < 1024L) return "$value B"
        val units = arrayOf("KiB", "MiB", "GiB", "TiB")
        var amount = value.toDouble()
        var unit = -1
        do {
            amount /= 1024.0
            unit++
        } while (amount >= 1024.0 && unit < units.lastIndex)
        return String.format(Locale.ROOT, "%.2f %s", amount, units[unit])
    }

    // JNI — implemented in app/src/main/cpp/tmnt_jni.cpp
    external fun nativeGetVersion(): String
    external fun nativeInit()
    external fun nativeOnGameFolderPicked(uri: String): String
    external fun nativeScanFolderEntries(entries: String): String
    external fun nativeInspectBfFd(fd: Int, size: Long): String
    external fun nativeListPcBig42Resources(fd: Int, size: Long): String
    external fun nativeLoadPcBig42Scene(fd: Int, size: Long, entryIndex: Int): String
    external fun nativeLoadPcBig42SceneWalkable(fd: Int, size: Long, entryIndex: Int): String
    external fun nativeLoadPcBig42Obj(fd: Int, size: Long, entryIndex: Int): String
    external fun nativeInspectInstallShield(data1HeaderPath: String): String
    external fun nativeInspectPs2FatFd(fd: Int, size: Long, bigSize: Long): String
    external fun nativeInspectPs2IsoFd(fd: Int, imageBytes: Long): String
    external fun nativeExtractPs2ResourceFd(sourceFd: Int, imageBytes: Long, entryIndex: Int, outputFd: Int): String
    external fun nativeProbePs2ResourceFd(sourceFd: Int, imageBytes: Long, entryIndex: Int): String
    external fun nativeScanAllPs2ResourcesFd(sourceFd: Int, imageBytes: Long): String
    external fun nativeExtractJadeGameObjectFd(sourceFd: Int, imageBytes: Long, resourceIndex: Int, gameObjectIndex: Int, outputFd: Int): String
    external fun nativeResize(w: Int, h: Int)
    external fun nativeRender()
    external fun nativeRendererInfo(): String
    external fun nativeGameSurfaceCreated()
    external fun nativeGameCyclePaletteMode(): Int
    external fun nativeGameSetSkeletonOverlay(enabled: Boolean)
    external fun nativeGameSetBindSkinning(enabled: Boolean): Boolean
    external fun nativeGameGetBindSkinningMaxDelta(): Float
    external fun nativeGameGetCandidateAnimationClipCount(): Int
    external fun nativeGameSetCandidateAnimation(enabled: Boolean): Boolean
    external fun nativeGameCycleCandidateAnimationClip(): Int
    external fun nativeLoadOriginalObjFd(fd: Int, size: Long): String
    external fun nativeLoadOriginalGeoFd(fd: Int, size: Long): String
    external fun nativeLoadPs2GeoFd(fd: Int, imageBytes: Long, resourceIndex: Int, geoKey: Long): String
    external fun nativeLoadPs2LevelFd(fd: Int, imageBytes: Long, levelResource: Int, turtleResource: Int, turtleGeoKey: Long): String
    external fun nativeGameSurfaceChanged(width: Int, height: Int)
    external fun nativeGameFrame()
    external fun nativeGameSessionReport(): String
    external fun nativeGameResetSession()
    external fun nativeGameSurfaceDestroyed()

    // Stage 10 — input
    external fun nativeInputSetScreen(w: Int, h: Int)
    external fun nativeInputTouchDown(id: Int, nx: Float, ny: Float)
    external fun nativeInputTouchMove(id: Int, nx: Float, ny: Float)
    external fun nativeInputTouchUp(id: Int)
    external fun nativeInputReset()
    external fun nativeInputResetTouches()
    external fun nativeInputDpad(x: Float, y: Float)
    external fun nativeInputGamepadButton(act: Int, pressed: Boolean)
    external fun nativeInputGamepadStick(left: Boolean, x: Float, y: Float)
    external fun nativeInputTick(): String

    // Stage 12 — main game loop
    external fun nativeLoopInit(): Boolean
    external fun nativeLoopStep()
    external fun nativeLoopPerfReport(): String
    external fun nativeLoopSetSavePath(path: String, levelId: String, intervalFrames: Int)
    external fun nativeLoopSetAudio(jumpSoundId: Int, attackSoundId: Int)
    external fun nativeLoopLoadSave(path: String): Boolean

    // Stage 13 — test runner
    external fun nativeRunTests(): String

    // Save system
    external fun nativeSaveGame(path: String, levelId: String, x: Float, y: Float, turtle: Int): String
    external fun nativeLoadGame(path: String): String
    external fun nativeOpenBfFromFolder(folder: String): String
    external fun nativeOpenSoundPair(folder: String): String

    // Audio engine
    external fun nativeAudioInit(sampleRate: Int, channels: Int, volume: Float): Boolean
    external fun nativeAudioLoad(id: Int, sampleRate: Int, channels: Int, pcm: ByteArray, loop: Boolean): Boolean
    external fun nativeAudioPlay(id: Int): Boolean
    external fun nativeAudioStop(id: Int): Boolean
    external fun nativeAudioActiveCount(): Int

    companion object {
        private const val TAG = "TMNT2007"

        // Success sentinels the native loaders compose, used to decide whether a load produced a view to
        // show. Each one must be a prefix of the message its JNI entry begins with: the sentences after the
        // prefix are prose and get reworded, and when the two ends drift apart the UI silently takes the
        // failure branch on a successful load — exactly what had happened to the PC scene path, whose check
        // demanded a colon the native message never emitted until "#N" was inserted in front of it.
        // tests/test_pc_load_sentinel.py pins every constant against app/src/main/cpp/tmnt_jni.cpp.
        private const val LOADED_PC_SCENE = "Loaded PC static-geometry preview from BIG v42 #"
        private const val LOADED_PC_WALKABLE = "Loaded PC walkable level preview from BIG v42 #"
        private const val LOADED_ORIGINAL_MESH = "Loaded original mesh: "
        private const val LOADED_PS2_GEO = "Loaded original PS2 GEO"
        private const val LOADED_PS2_SCENE = "Loaded original PS2 scene candidate"
        private const val MAX_DIAGNOSTIC_EVENTS = 200
        private const val MAX_ARCHIVE_BYTES = 4L * 1024L * 1024L * 1024L
        private const val MAX_VISIBLE_ENTRIES = 2500
        private const val MAX_VISIBLE_FOLDER_ENTRIES = 500
        private const val MAX_INSTALLER_SCAN_NODES = 20000
        private const val MAX_INSTALLER_SCAN_DEPTH = 32
        private const val MAX_PS2_SCAN_NODES = 20000
        private const val MAX_PS2_SCAN_DEPTH = 32
        private const val MAX_PS2_FAT_BYTES = 64L * 1024L * 1024L
        private const val MAX_INSTALLSHIELD_HEADER_BYTES = 64L * 1024L * 1024L
        private val INSTALLSHIELD_CAB_NAME = Regex("data\\d+\\.cab", RegexOption.IGNORE_CASE)
        private const val NATIVE_SCAN_BATCH_SIZE = 128
        private const val MAX_FOLDER_PROBES = 1024
        // Must equal TmntBig42Reader::kMaxResourceBytes: the UI refusing a resource the native side would
        // happily read is a difference of opinion, and it looks like the format being unsupported.
        private const val MAX_PC_RESOURCE_BYTES = 64L * 1024L * 1024L
        private const val MAX_FOLDER_PROBE_BYTES = 16L * 1024L * 1024L
        private const val MAX_PE_PREFIX_BYTES = 1024 * 1024
        private const val MAX_PRIMARY_PE_PREFIX_BYTES = 8 * 1024 * 1024
        private const val MAX_TEXT_PREFIX_BYTES = 8 * 1024
        private const val MAX_ASSET_PREFIX_BYTES = 4 * 1024
        private const val MAX_ARCHIVE_INDEX_PROBES = 8
        private const val MAX_VISIBLE_PROBES = 80
        private val INSTALLER_EXTENSIONS = setOf("cab", "hdr", "inx", "isn", "ini", "bin")

        init {
            System.loadLibrary("tmnt2007")
        }
    }
}
