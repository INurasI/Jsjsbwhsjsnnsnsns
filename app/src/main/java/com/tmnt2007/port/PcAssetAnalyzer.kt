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
        val name = basename(path).lowercase(Locale.ROOT)
        val ext = name.substringAfterLast('.', "")
        return category(path) != Category.DATA || ext in opaqueBinaryExt
    }

    /** Probe order reserves the byte budget for game archives and primary executable first. */
    fun probePriority(path: String): Int {
        val name = basename(path).lowercase(Locale.ROOT)
        val ext = name.substringAfterLast('.', "")
        return when {
            ext == "bf" || ext == "virtus" -> 0
            name == "tmntgame.exe" || name == "tmnt.exe" -> 1
            ext in setOf("big", "fat", "hdr", "cab") -> 2
            category(path) == Category.MODEL || category(path) == Category.TEXTURE -> 3
            ext in opaqueBinaryExt -> 4
            category(path) == Category.AUDIO -> 5
            category(path) == Category.SCRIPT -> 6
            category(path) == Category.VIDEO -> 7
            category(path) == Category.CODE -> 8
            else -> 9
        }
    }

    fun category(path: String): Category {
        val name = basename(path).lowercase(Locale.ROOT)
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

    /** Identify fixed signatures and bounded header metadata supplied by the caller. */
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
        if (bytes.size >= 64 && bytes[0] == 'B'.code.toByte() && bytes[1] == 'I'.code.toByte() &&
            bytes[2] == 'G'.code.toByte() && bytes[3] == 0.toByte()) {
            details += "big_header_u32_le=" + (0 until 16).joinToString(",") { index ->
                "${index * 4}:0x${le32(bytes, index * 4).toString(16)}"
            }
            details += "header_hex_64=" + bytes.take(64).joinToString("") { "%02x".format(it.toInt() and 0xff) }
        } else if ((category == Category.AUDIO || category == Category.ARCHIVE) && signature == "unrecognized signature") {
            details += "prefix_hex=" + bytes.take(32).joinToString("") { "%02x".format(it.toInt() and 0xff) }
        }
        details += "file_bytes=$totalSize"
        if (wasTruncated) details += "probe_limited=true"
        return Probe(category, signature, details)
    }

    private fun basename(path: String): String = path.substringAfterLast('/').substringAfterLast('\\')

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
            b.size >= 3 && b[0] == 'B'.code.toByte() && b[1] == 'I'.code.toByte() && b[2] == 'K'.code.toByte() -> "Bink-family BIK signature candidate"
            b.size >= 4 && b.take(4).all { (it.toInt() and 0xff) in 0x20..0x7e || it == '\n'.code.toByte() || it == '\r'.code.toByte() || it == '\t'.code.toByte() } -> "printable/text-like"
            b.isEmpty() -> "empty or unreadable prefix"
            else -> "unrecognized signature"
        }
    }

    private fun inspectPe(b: ByteArray, wasTruncated: Boolean): String {
        if (b.size < 64) return "PE header unavailable: short DOS header"
        val peOffsetLong = le32(b, 0x3c)
        if (peOffsetLong < 64 || peOffsetLong > b.size - 24L) {
            return if (wasTruncated) "PE header lies beyond bounded prefix" else "invalid/truncated PE offset=$peOffsetLong"
        }
        val pe = peOffsetLong.toInt()
        if (b[pe] != 'P'.code.toByte() || b[pe + 1] != 'E'.code.toByte() || b[pe + 2] != 0.toByte() || b[pe + 3] != 0.toByte()) {
            return "MZ signature present, PE signature missing"
        }
        val machine = le16(b, pe + 4)
        val sectionCount = le16(b, pe + 6)
        val optionalSize = le16(b, pe + 20)
        val optional = pe + 24
        val optionalMagic = if (optionalSize >= 2 && optional <= b.size - 2) le16(b, optional) else -1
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
        val imports = readImportNames(b, optional, optionalSize, optionalMagic, sectionCount)
        return "$arch $kind sections=$sectionCount $imports (metadata only; not executed)"
    }

    private data class PeSection(val virtualAddress: Long, val virtualSize: Long, val rawOffset: Long, val rawSize: Long)

    private fun readImportNames(b: ByteArray, optional: Int, optionalSize: Int, magic: Int, sectionCount: Int): String {
        val isPe32 = magic == 0x10b
        val isPe64 = magic == 0x20b
        if (!isPe32 && !isPe64) return "imports=unavailable (unknown optional header)"
        val directoryOffset = if (isPe32) 96 else 112
        val countOffset = if (isPe32) 92 else 108
        if (optionalSize < directoryOffset + 16 || optional > b.size - directoryOffset - 16) {
            return "imports=outside bounded optional header"
        }
        if (optional > b.size - countOffset - 4 || le32(b, optional + countOffset) < 2) {
            return "imports=not declared"
        }
        val importRva = le32(b, optional + directoryOffset + 8)
        if (importRva == 0L) return "imports=none"
        if (sectionCount !in 1..96) return "imports=section count unsupported ($sectionCount)"
        val sectionTable = optional + optionalSize
        if (sectionTable > b.size || sectionCount > (b.size - sectionTable) / 40) {
            return "imports=section table outside bounded prefix"
        }
        val sections = ArrayList<PeSection>(sectionCount)
        repeat(sectionCount) { i ->
            val at = sectionTable + i * 40
            sections += PeSection(le32(b, at + 12), le32(b, at + 8), le32(b, at + 20), le32(b, at + 16))
        }
        fun mapRva(rva: Long): Int? {
            for (section in sections) {
                val span = maxOf(section.virtualSize, section.rawSize)
                if (rva >= section.virtualAddress && rva - section.virtualAddress < span) {
                    val delta = rva - section.virtualAddress
                    if (delta >= section.rawSize) return null
                    val offset = section.rawOffset + delta
                    return offset.takeIf { it >= 0 && it <= b.size - 1L }?.toInt()
                }
            }
            return rva.takeIf { it < b.size }?.toInt()
        }
        val importOffset = mapRva(importRva) ?: return "imports=outside bounded file prefix"
        val names = sortedSetOf<String>(String.CASE_INSENSITIVE_ORDER)
        var foundTerminator = false
        for (i in 0 until 64) {
            val descriptor = importOffset + i * 20
            if (descriptor > b.size - 20) break
            val nameRva = le32(b, descriptor + 12)
            val allZero = (0 until 20).all { b[descriptor + it] == 0.toByte() }
            if (allZero) { foundTerminator = true; break }
            val nameOffset = mapRva(nameRva) ?: continue
            val end = (nameOffset until minOf(b.size, nameOffset + 128)).firstOrNull { b[it] == 0.toByte() } ?: continue
            if (end == nameOffset) continue
            val name = String(b, nameOffset, end - nameOffset, Charsets.ISO_8859_1)
            if (name.all { it.code in 0x20..0x7e }) names += name
        }
        return when {
            names.isNotEmpty() -> "imports=${names.joinToString(",")}" + if (!foundTerminator) " (bounded list)" else ""
            foundTerminator -> "imports=empty"
            else -> "imports=not found within bounded prefix"
        }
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
