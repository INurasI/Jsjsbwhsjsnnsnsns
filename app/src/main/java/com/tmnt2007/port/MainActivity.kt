package com.tmnt2007.port

import android.net.Uri
import android.os.Bundle
import android.util.Log
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import androidx.activity.ComponentActivity
import androidx.activity.result.contract.ActivityResultContracts
import com.github.junrar.Archive
import java.io.File
import java.util.Locale

/**
 * Native Android foundation + read-only user archive inspection.
 * Game assets stay outside the APK. RAR inspection lists metadata only;
 * it does not extract, modify, or execute files from the archive.
 */
class MainActivity : ComponentActivity() {

    private lateinit var reportView: TextView

    private val pickRarArchive = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri == null) {
            appendReport("RAR selection cancelled")
            Log.i(TAG, "RAR picker cancelled")
        } else {
            reportView.text = "RAR selected. Reading archive headers…"
            Thread {
                val report = inspectRarArchive(uri)
                runOnUiThread { reportView.text = report }
            }.start()
        }
    }

    private val pickBfArchive = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) {
            val msg = try {
                contentResolver.openFileDescriptor(uri, "r")?.use { pfd ->
                    nativeInspectBfFd(pfd.fd, pfd.statSize)
                } ?: "Could not open selected BF archive"
            } catch (e: Exception) {
                "BF open failed: ${e.message}"
            }
            appendReport(msg)
            Log.i(TAG, "BF archive inspected: $msg")
        } else {
            Log.i(TAG, "BF picker cancelled")
        }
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

        reportView = TextView(this).apply {
            text = """
                TMNT (2007) — Native Android Port
                Foundation build — full game rendering is not implemented yet

                $version

                Select your PC game RAR to list its contents.
                The app reads archive headers only; it does not extract or run files.
            """.trimIndent()
            textSize = 13f
            setPadding(24, 24, 24, 24)
        }

        val rarButton = Button(this).apply {
            text = "Select RAR — inspect contents"
            setOnClickListener {
                pickRarArchive.launch(arrayOf(
                    "application/vnd.rar",
                    "application/x-rar-compressed",
                    "application/octet-stream",
                    "*/*"
                ))
            }
        }

        val bfButton = Button(this).apply {
            text = "Inspect standalone turtles.bf"
            setOnClickListener {
                pickBfArchive.launch(arrayOf("*/*"))
            }
        }

        val scroll = ScrollView(this).apply {
            addView(reportView)
        }
        val layout = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(12, 12, 12, 12)
            addView(rarButton)
            addView(bfButton)
            addView(scroll, LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f
            ))
        }
        setContentView(layout)

        val dm = resources.displayMetrics
        try { nativeInputSetScreen(dm.widthPixels, dm.heightPixels) }
        catch (_: UnsatisfiedLinkError) { }

        try { nativeInit() }
        catch (e: UnsatisfiedLinkError) { Log.e(TAG, "nativeInit failed", e) }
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

    private fun appendReport(message: String) {
        reportView.text = reportView.text.toString() + "\n\n" + message
    }

    private fun formatBytes(value: Long): String {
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
    external fun nativeInspectBfFd(fd: Int, size: Long): String
    external fun nativeResize(w: Int, h: Int)
    external fun nativeRender()
    external fun nativeRendererInfo(): String

    // Stage 10 — input
    external fun nativeInputSetScreen(w: Int, h: Int)
    external fun nativeInputTouchDown(id: Int, nx: Float, ny: Float)
    external fun nativeInputTouchMove(id: Int, nx: Float, ny: Float)
    external fun nativeInputTouchUp(id: Int)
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
        private const val MAX_ARCHIVE_BYTES = 4L * 1024L * 1024L * 1024L
        private const val MAX_VISIBLE_ENTRIES = 2500

        init {
            System.loadLibrary("tmnt2007")
        }
    }
}
