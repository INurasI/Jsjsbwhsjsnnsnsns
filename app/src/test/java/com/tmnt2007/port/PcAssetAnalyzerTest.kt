package com.tmnt2007.port

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class PcAssetAnalyzerTest {
    @Test fun classifiesGameFilesWithoutTreatingExtensionsAsProof() {
        assertEquals(PcAssetAnalyzer.Category.CODE, PcAssetAnalyzer.category("Bin/TMNT.exe"))
        assertEquals(PcAssetAnalyzer.Category.MODEL, PcAssetAnalyzer.category("Data/hero.gao"))
        assertEquals(PcAssetAnalyzer.Category.AUDIO, PcAssetAnalyzer.category("Sound/theme.ogg"))
        assertEquals(PcAssetAnalyzer.Category.SCRIPT, PcAssetAnalyzer.category("Scripts/level.lua"))
        assertEquals(PcAssetAnalyzer.Category.ARCHIVE, PcAssetAnalyzer.category("data.virtus"))
        assertEquals(PcAssetAnalyzer.Category.DATA, PcAssetAnalyzer.category("unknown.qx"))
        assertTrue(PcAssetAnalyzer.isProbeCandidate("Data/level.dat"))
        assertTrue(!PcAssetAnalyzer.isProbeCandidate("misc/unknown.qx"))
        assertTrue(PcAssetAnalyzer.probePriority("turtles.bf") < PcAssetAnalyzer.probePriority("TMNTGame.exe"))
        assertTrue(PcAssetAnalyzer.probePriority("Sound/sound.big") < PcAssetAnalyzer.probePriority("d3dx9_32.dll"))
    }

    @Test fun recognizesInstallShieldAndReportsOnlyBoundedHeaderFields() {
        val bytes = ByteArray(20)
        put32(bytes, 0, 0x28635349)
        put32(bytes, 4, 0x020004b0)
        put32(bytes, 12, 512)
        put32(bytes, 16, 15068)

        val probe = PcAssetAnalyzer.inspect("data1.hdr", bytes, 34288, false)

        assertEquals("InstallShield ISc(", probe.signature)
        assertTrue(probe.details.contains("cab_descriptor_offset=512"))
        assertTrue(probe.details.contains("cab_descriptor_size=15068"))
        assertTrue(probe.details.contains("file_bytes=34288"))
    }

    @Test fun readsPeMachineAndOptionalKindWithoutExecuting() {
        val bytes = ByteArray(0x300)
        bytes[0] = 'M'.code.toByte(); bytes[1] = 'Z'.code.toByte()
        put32(bytes, 0x3c, 0x80)
        bytes[0x80] = 'P'.code.toByte(); bytes[0x81] = 'E'.code.toByte()
        bytes[0x84] = 0x4c; bytes[0x85] = 0x01 // IMAGE_FILE_MACHINE_I386
        bytes[0x86] = 1
        bytes[0x94] = 0xe0.toByte() // optional header size
        bytes[0x98] = 0x0b; bytes[0x99] = 0x01 // PE32
        put32(bytes, 0xf4, 16) // number of data directories
        put32(bytes, 0x100, 0x1000) // import table RVA
        put32(bytes, 0x104, 40)
        put32(bytes, 0x180, 0x100) // section virtual size
        put32(bytes, 0x184, 0x1000) // section RVA
        put32(bytes, 0x188, 0x100) // section raw size
        put32(bytes, 0x18c, 0x200) // section raw offset
        put32(bytes, 0x20c, 0x1040) // import DLL name RVA
        "D3D9.dll".toByteArray().copyInto(bytes, 0x240)

        val probe = PcAssetAnalyzer.inspect("TMNT.exe", bytes, 100_000, true)

        assertEquals("MZ executable", probe.signature)
        assertTrue(probe.details.any { it.contains("x86 PE32 sections=1") && it.contains("imports=D3D9.dll") })
        assertTrue(probe.details.contains("probe_limited=true"))
    }

    @Test fun reportsBigVersionWordsAndBinkSignatureAsCandidates() {
        val bigHeader = ByteArray(64)
        bigHeader[0] = 'B'.code.toByte(); bigHeader[1] = 'I'.code.toByte()
        bigHeader[2] = 'G'.code.toByte(); bigHeader[3] = 0
        put32(bigHeader, 4, 42)
        put32(bigHeader, 8, 1855)
        put32(bigHeader, 12, 5)
        val big = PcAssetAnalyzer.inspect("turtles.bf", bigHeader, 757_573_632, true)
        assertTrue(big.details.any { it.contains("4:0x2a") && it.contains("8:0x73f") })
        assertTrue(big.details.any { it.startsWith("header_hex_64=") })

        val video = PcAssetAnalyzer.inspect("Intro_01.bik", "BIKi".toByteArray(), 10_000, true)
        assertEquals("Bink-family BIK signature candidate", video.signature)
    }

    @Test fun identifiesAudioAndScriptSignaturesWithoutReturningSourceText() {
        val audio = PcAssetAnalyzer.inspect("theme.ogg", "OggS".toByteArray(), 20_000, true)
        assertEquals("Ogg container", audio.signature)
        val script = PcAssetAnalyzer.inspect("level.lua", "local x = 1\nfunction start() return x end".toByteArray(), 100, true)
        assertTrue(script.details.any { it.contains("script-like tokens") })
        assertTrue(script.details.none { it.contains("function start") })
    }

    private fun put32(bytes: ByteArray, offset: Int, value: Int) {
        repeat(4) { i -> bytes[offset + i] = (value ushr (i * 8)).toByte() }
    }
}
