package com.tmnt2007.port

import java.util.Locale

/**
 * Metadata-only classifier for a user-selected Windows PC game folder.
 * It never executes a file, extracts an archive, or guesses that an extension
 * proves a decoder supports that format.
 */
object PcAssetAnalyzer {
    enum class Category(val label: String) {
        CODE("code/executable"),
        ARCHIVE("archive/container"),
        MODEL("model/animation"),
        TEXTURE("texture/image"),
        AUDIO("audio/music"),
        VIDEO("video"),
        SCRIPT("script/config/text"),
        DATA("other/data"),
    }

    data class Probe(val category: Category, val signature: String, val details: List<String>) {
        fun oneLine(): String = (listOf(category.label, signature) + details).joinToString("; ")
    }

    private val codeExt = setOf("exe", "dll", "com", "sys")
    private val archiveExt = setOf("bf", "big", "fat", "virtus", "jade", "cab", "hdr", "inx", "isn", "zip", "rar", "7z", "iso")
    private val modelExt = setOf("gao", "geo", "obj", "fbx", "mesh", "mdl", "model", "skl", "skel", "anim", "ani")
    private val textureExt = setOf("dds", "tga", "png", "jpg", "jpeg", "bmp", "txd", "tex")
    private val audioExt = setOf("wav", "ogg", "mp3", "flac", "wem", "bnk", "fsb", "sb1", "sb2", "sfx", "aif", "aiff")
    private val videoExt = setOf("bik", "bk2", "avi", "mp4", "mov", "mpeg", "mpg")
    private val scriptExt = setOf("lua", "xml", "ini", "cfg", "conf", "txt", "json", "js", "script", "scr", "bat", "cmd", "py")
    private val opaqueBinaryExt = setOf("dat", "bin", "pak", "res", "pck", "bundle", "rsc", "map")

    fun isProbeCandidate(path: String): Boolean {
        val name = path.substringAfterLast('/').substringAfterLast('\\').lowercase(Locale.ROOT)
        val ext = name.substringAfterLast('.', "")
        return category(path) != Category.DATA || ext in opaqueBinaryExt
    }

    fun category(path: String): Category {
        val name = path.substringAfterLast('/').substringAfterLast('\\').lowercase(Locale.ROOT)
        val ext = name.substringAfterLast('.', "")
        return when {
            (ext == "big" || ext == "fat") && path.contains("sound", true) -> Category.AUDIO
            ext in codeExt -> Category.CODE
            ext in archiveExt -> Category.ARCHIVE
            ext in modelExt -> Category.MODEL
            ext in textureExt -> Category.TEXTURE
            ext in audioExt -> Category.AUDIO
            ext in videoExt -> Category.VIDEO
            ext in scriptExt -> Category.SCRIPT
            else -> Category.DATA
        }
    }

    /** Identify only fixed signatures and bounded header metadata supplied by the caller. */
    fun inspect(path: String, bytes: ByteArray, totalSize: Long, wasTruncated: Boolean): Probe {
        val category = category(path)
        val signature = signature(bytes)
        val details = ArrayList<String>()
        when {
            category == Category.CODE && signature == "MZ executable" -> details += inspectPe(bytes, wasTruncated)
            category == Category.SCRIPT -> details += inspectText(bytes, wasTruncated)
            category == Category.ARCHIVE && signature == "InstallShield ISc(" -> {
                if (bytes.size >= 20) {
                    details += "version=0x${le32(bytes, 4).toString(16)}"
                    details += "cab_descriptor_offset=${le32(bytes, 12)}"
                    details += "cab_descriptor_size=${le32(bytes, 16)}"
                }
            }
        }
        details += "file_bytes=$totalSize"
        if (wasTruncated) details += "probe_limited=true"
        return Probe(category, signature, details)
    }

    private fun signature(b: ByteArray): String {
        fun starts(vararg values: Int): Boolean = b.size >= values.size && values.indices.all { (b[it].toInt() and 0xff) == values[it] }
        return when {
            starts(0x4d, 0x5a) -> "MZ executable"
            starts(0x49, 0x53, 0x63, 0x28) -> "InstallShield ISc("
            starts(0x4d, 0x53, 0x43, 0x46) -> "Microsoft CAB MSCF"
            starts(0x42, 0x49, 0x47, 0x00) -> "BIG\\0 archive candidate"
            starts(0x42, 0x55, 0x47, 0x00) -> "BUG\\0 archive variant"
            starts(0x52, 0x49, 0x46, 0x46) -> "RIFF container"
            starts(0x4f, 0x67, 0x67, 0x53) -> "Ogg container"
            starts(0x49, 0x44, 0x33) -> "ID3-tagged audio"
            starts(0x44, 0x44, 0x53, 0x20) -> "DDS texture"
            starts(0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a) -> "PNG image"
            starts(0x1a, 0x45, 0xdf, 0xa3) -> "Matroska container"
            starts(0x50, 0x4b, 0x03, 0x04) -> "ZIP-family archive"
            starts(0x37, 0x7a, 0xbc, 0xaf, 0x27, 0x1c) -> "7-Zip archive"
            starts(0x52, 0x61, 0x72, 0x21, 0x1a, 0x07) -> "RAR archive"
            bytes.size >= 4 && bytes.take(4).all { (it.toInt() and 0xff) in 0x20..0x7e || it == '\n'.code.toByte() || it == '\r'.code.toByte() || it == '\t'.code.toByte() } -> "printable/text-like"
            bytes.isEmpty() -> "empty or unreadable prefix"
            else -> "unrecognized signature"
        }
    }

    private fun inspectPe(b: ByteArray, wasTruncated: Boolean): String {
        if (b.size < 64) return "PE header unavailable: short DOS header"
        val peOffset = le32(b, 0x3c)
        if (peOffset < 64 || peOffset > b.size - 24) {
            return if (wasTruncated) "PE header lies beyond bounded prefix" else "invalid/truncated PE offset=$peOffset"
        }
        val p = peOffset.toInt()
        if (b[p] != 'P'.code.toByte() || b[p + 1] != 'E'.code.toByte() || b[p + 2] != 0.toByte() || b[p + 3] != 0.toByte()) {
            return "MZ signature present, PE signature missing"
        }
        val machine = le16(b, p + 4)
        val sections = le16(b, p + 6)
        val optionalSize = le16(b, p + 20)
        val optionalMagic = if (optionalSize >= 2 && b.size >= p + 26) le16(b, p + 24) else -1
        val arch = when (machine) {
            0x014c -> "x86"
            0x8664 -> "x86-64"
            0xaa64 -> "ARM64"
            0x01c0, 0x01c4 -> "ARM"
            else -> "unknown"
        }
        val kind = when (optionalMagic) {
            0x10b -> "PE32"
            0x20b -> "PE32+"
            else -> "PE optional-header unknown"
        }
        return "$arch $kind sections=$sections (metadata only; not executed)"
    }

    private fun inspectText(b: ByteArray, wasTruncated: Boolean): String {
        if (b.isEmpty()) return "text probe empty"
        val decoded = b.toString(Charsets.UTF_8).trimStart('\uFEFF')
        val printable = decoded.count { it == '\n' || it == '\r' || it == '\t' || !it.isISOControl() }
        val ratio = printable.toDouble() / decoded.length.coerceAtLeast(1)
        if (ratio < 0.85) return "not plain UTF-8 text (or different encoding)"
        val lower = decoded.lowercase(Locale.ROOT)
        val hints = mutableListOf<String>()
        if ("<" in decoded && ">" in decoded) hints += "markup-like"
        if ("function" in lower || "local " in lower || "return " in lower || "--" in decoded) hints += "script-like tokens"
        if ("[" in decoded && "=" in decoded) hints += "ini/config-like"
        val lines = decoded.count { it == '\n' } + if (decoded.isNotEmpty()) 1 else 0
        return "text-like lines_in_prefix=$lines hints=${hints.joinToString(",").ifEmpty { "none" }}" +
            if (wasTruncated) " prefix_only=true" else ""
    }

    private fun le16(b: ByteArray, p: Int): Int =
        (b[p].toInt() and 0xff) or ((b[p + 1].toInt() and 0xff) shl 8)

    private fun le32(b: ByteArray, p: Int): Long =
        (b[p].toLong() and 0xff) or ((b[p + 1].toLong() and 0xff) shl 8) or
            ((b[p + 2].toLong() and 0xff) shl 16) or ((b[p + 3].toLong() and 0xff) shl 24)
}
