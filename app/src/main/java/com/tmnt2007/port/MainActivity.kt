package com.tmnt2007.port

import android.os.Bundle
import android.util.Log
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.result.contract.ActivityResultContracts

/**
 * Stage 3 foundation — native lib load + JNI bridge.
 * Does NOT bundle game data. User picks their own PC install via SAF later.
 * No gameplay, no rendering yet — only verifies arm64-v8a .so loads on device.
 */
class MainActivity : ComponentActivity() {

    private val pickBfArchive = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) {
            val msg = try {
                contentResolver.openFileDescriptor(uri, "r")?.use { pfd ->
                    nativeInspectBfFd(pfd.fd, pfd.statSize)
                } ?: "Could not open selected archive"
            } catch (e: Exception) {
                "BF open failed: ${e.message}"
            }
            Toast.makeText(this, msg, Toast.LENGTH_LONG).show()
            Log.i(TAG, "BF archive inspected: $uri")
        } else {
            Log.i(TAG, "BF picker cancelled")
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val version = try {
            nativeGetVersion()
        } catch (e: UnsatisfiedLinkError) {
            Log.e(TAG, "native lib not loaded", e)
            "native load failed: ${e.message}"
        }

        Log.i(TAG, "TMNT2007 foundation: $version")

        // Minimal UI — we avoid XML layout to keep foundation small.
        // Next stages will add Vulkan SurfaceView + touch overlay.
        val textView = android.widget.TextView(this).apply {
            text = """
                TMNT (2007) — Android Native Port
                Foundation only — no game yet

                $version

                • ABI: arm64-v8a
                • Renderer: Vulkan (planned) / GLES fallback
                • Game files: NOT bundled — tap to select turtles.bf
                • See docs/RESEARCH_FINDINGS.md
            """.trimIndent()
            textSize = 14f
            setPadding(32, 48, 32, 32)
            setOnClickListener { pickBfArchive.launch(arrayOf("*/*")) }
        }
        setContentView(textView)

        // Report screen size to native InputManager (touch coords normalized in listener)
        val dm = resources.displayMetrics
        try { nativeInputSetScreen(dm.widthPixels, dm.heightPixels) } catch (_: UnsatisfiedLinkError) {}

        // Log native init (file picker not yet wired to loader)
        try { nativeInit() } catch (_: UnsatisfiedLinkError) {}

        // Stage 10 — touch input dispatcher.
        // Normalizes screen coords to 0..1 and forwards to native InputManager.
        // Virtual stick zones are laid out per InputConfig (left-bottom stick,
        // right-side buttons) in native code.
        val root = textView
        // Pointer ids currently claimed by the overlay (dragging a stick/button)
        val claimed = mutableSetOf<Int>()
        root.setOnTouchListener { _, event ->
            val w = root.width.coerceAtLeast(1).toFloat()
            val h = root.height.coerceAtLeast(1).toFloat()
            val nx = event.x / w
            val ny = event.y / h
            // Pass taps through to the click listener unless a pointer is
            // already claimed (dragging) or the touch starts on a control zone.
            val inControlZone = nx < 0.6f && ny > 0.55f   // left stick region
                    || nx > 0.45f && ny > 0.75f          // right button row
            when (event.actionMasked) {
                android.view.MotionEvent.ACTION_DOWN,
                android.view.MotionEvent.ACTION_POINTER_DOWN -> {
                    val id = if (event.action == android.view.MotionEvent.ACTION_DOWN)
                        event.getPointerId(0) else event.getPointerId(event.actionIndex)
                    if (inControlZone) {
                        claimed.add(id)
                        nativeInputTouchDown(id, nx, ny)
                    }
                }
                android.view.MotionEvent.ACTION_MOVE -> {
                    for (i in 0 until event.pointerCount) {
                        val id = event.getPointerId(i)
                        if (claimed.contains(id)) {
                            nativeInputTouchMove(id, event.getX(i) / w, event.getY(i) / h)
                        } else if (inControlZone) {
                            claimed.add(id)
                            nativeInputTouchDown(id, nx, ny)
                        }
                    }
                }
                android.view.MotionEvent.ACTION_UP,
                android.view.MotionEvent.ACTION_POINTER_UP,
                android.view.MotionEvent.ACTION_CANCEL -> {
                    val id = if (event.action != android.view.MotionEvent.ACTION_POINTER_UP)
                        event.getPointerId(0) else event.getPointerId(event.actionIndex)
                    if (claimed.remove(id)) nativeInputTouchUp(id)
                }
            }
            claimed.isNotEmpty() // only consume while overlay controls are held
        }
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

    // Stage 13 — test runner (returns structured PASS/FAIL log)
    external fun nativeRunTests(): String

    // Stage 8.13 — save system
    external fun nativeSaveGame(path: String, levelId: String, x: Float, y: Float, turtle: Int): String
    external fun nativeLoadGame(path: String): String

    // Stage 5+scanner — open .bf from picked folder
    external fun nativeOpenBfFromFolder(folder: String): String

    // Stage 5.2 — open sound.big/.fat pair from picked folder
    external fun nativeOpenSoundPair(folder: String): String

    // Stage 9 — audio engine
    external fun nativeAudioInit(sampleRate: Int, channels: Int, volume: Float): Boolean
    external fun nativeAudioLoad(id: Int, sampleRate: Int, channels: Int, pcm: ByteArray, loop: Boolean): Boolean
    external fun nativeAudioPlay(id: Int): Boolean
    external fun nativeAudioStop(id: Int): Boolean
    external fun nativeAudioActiveCount(): Int

    companion object {
        private const val TAG = "TMNT2007"
        init {
            System.loadLibrary("tmnt2007")
        }
    }
}
