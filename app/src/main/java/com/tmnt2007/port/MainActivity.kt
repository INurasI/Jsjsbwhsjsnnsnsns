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

    private val pickFolder = registerForActivityResult(
        ActivityResultContracts.OpenDocumentTree()
    ) { uri ->
        if (uri != null) {
            Log.i(TAG, "User picked: $uri")
            val msg = nativeOnGameFolderPicked(uri.toString())
            Toast.makeText(this, msg, Toast.LENGTH_LONG).show()
        } else {
            Log.i(TAG, "Picker cancelled")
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
                • Game files: NOT bundled — tap to pick folder
                • See docs/RESEARCH_FINDINGS.md
            """.trimIndent()
            textSize = 14f
            setPadding(32, 48, 32, 32)
            setOnClickListener { pickFolder.launch(null) }
        }
        setContentView(textView)

        // Log native init (file picker not yet wired to loader)
        try { nativeInit() } catch (_: UnsatisfiedLinkError) {}
    }

    // JNI — implemented in app/src/main/cpp/tmnt_jni.cpp
    external fun nativeGetVersion(): String
    external fun nativeInit()
    external fun nativeOnGameFolderPicked(uri: String): String
    external fun nativeResize(w: Int, h: Int)
    external fun nativeRender()
    external fun nativeRendererInfo(): String

    companion object {
        private const val TAG = "TMNT2007"
        init {
            System.loadLibrary("tmnt2007")
        }
    }
}
