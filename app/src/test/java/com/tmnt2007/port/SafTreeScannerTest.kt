package com.tmnt2007.port

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class SafTreeScannerTest {
    private class FakeNode(
        override val uri: String,
        override val name: String?,
        override val isDirectory: Boolean,
        override val isFile: Boolean = !isDirectory,
        override val sizeBytes: Long = 0,
        private val childProvider: () -> List<SafTreeNode>? = { emptyList() },
    ) : SafTreeNode {
        override fun listChildren(): List<SafTreeNode>? = childProvider()
    }

    @Test fun walksActualChildrenOnceAndKeepsInstallerMetadata() {
        val cab = FakeNode("content://tree/cab", "data1.cab", false, sizeBytes = 650_000_000)
        val setup = FakeNode("content://tree/setup", "setup.exe", false, sizeBytes = 1024)
        val sound = FakeNode("content://tree/sound", "Sound", true) { listOf(cab) }
        val root = FakeNode("content://tree/root", "root", true) { listOf(sound, setup) }

        val result = SafTreeScanner.scan(root)

        assertEquals(2, result.files.size)
        assertEquals(setOf("Sound/data1.cab", "setup.exe"), result.files.map { it.path }.toSet())
        assertEquals("cab", result.files.first { it.name == "data1.cab" }.extension)
        assertEquals(650_000_000L, result.files.first { it.name == "data1.cab" }.sizeBytes)
        assertEquals("content://tree/cab", result.files.first { it.name == "data1.cab" }.documentUri)
        assertFalse(result.truncated)
    }

    @Test fun breaksCyclesAndSkipsDuplicateFileUris() {
        lateinit var root: FakeNode
        val file = FakeNode("content://tree/file", "game.bf", false, sizeBytes = 9)
        val duplicate = FakeNode("content://tree/file", "alias.bf", false, sizeBytes = 9)
        val loopBack = FakeNode("content://tree/root", "root-again", true)
        val loop = FakeNode("content://tree/loop", "loop", true) { listOf(loopBack, file, duplicate) }
        root = FakeNode("content://tree/root", "root", true) { listOf(loop, file) }

        val result = SafTreeScanner.scan(root)

        assertEquals(1, result.files.size)
        assertEquals("game.bf", result.files.single().name)
        assertTrue(result.duplicateCount >= 2)
        assertTrue(result.issues.any { it.operation == "duplicate" })
    }

    @Test fun unreadableDirectoryDoesNotHideReadableSiblings() {
        val denied = FakeNode("content://tree/denied", "Support", true) {
            throw SecurityException("permission revoked")
        }
        val gameFile = FakeNode("content://tree/file", "turtles.bf", false, sizeBytes = 12)
        val root = FakeNode("content://tree/root", "root", true) { listOf(denied, gameFile) }

        val result = SafTreeScanner.scan(root)

        assertEquals("turtles.bf", result.files.single().name)
        assertTrue(result.issues.any { it.operation == "listFiles" && it.path == "Support" })
    }

    @Test fun nullRootNullNamesAndInvalidSizesAreSafe() {
        assertEquals(1, SafTreeScanner.scan(null).issues.size)
        val missingName = FakeNode("content://tree/null", null, false)
        val negativeSize = FakeNode("content://tree/negative", "mystery.bin", false, sizeBytes = -1)
        val root = FakeNode("content://tree/root", "root", true) { listOf(missingName, negativeSize) }

        val result = SafTreeScanner.scan(root)

        assertEquals(1, result.files.size)
        assertEquals(-1L, result.files.single().sizeBytes)
        assertTrue(result.issues.any { it.operation == "name" })
        assertTrue(result.issues.any { it.operation == "size" })
    }

    @Test fun nullChildListIsReportedAndEmptyListIsSuccessful() {
        val unavailable = FakeNode("content://tree/unavailable", "Sound", true) { null }
        val empty = FakeNode("content://tree/empty", "Video", true) { emptyList() }
        val root = FakeNode("content://tree/root", "root", true) { listOf(unavailable, empty) }

        val result = SafTreeScanner.scan(root)

        assertEquals(0, result.files.size)
        assertTrue(result.issues.any { it.operation == "listFiles" && it.message.contains("null") })
        assertEquals(3, result.directoryCount)
    }

    @Test fun reportsInventoryProgressAsFilesAndDirectoriesAreDiscovered() {
        val first = FakeNode("content://tree/first", "one.big", false)
        val second = FakeNode("content://tree/second", "two.bf", false)
        val root = FakeNode("content://tree/root", "root", true) { listOf(first, second) }
        val updates = mutableListOf<Pair<Int, Int>>()

        val result = SafTreeScanner.scan(root) { files, directories -> updates += files to directories }

        assertEquals(2, result.files.size)
        assertTrue(updates.isNotEmpty())
        assertEquals(2 to 1, updates.last())
    }

    @Test fun exportedLogContainsEveryMetadataFieldAndErrorsWithoutTreeUris() {
        val result = SafScanResult(
            files = listOf(SafFileEntry("Sound/sound.big", "sound.big", 1024, "big", "content://private/tree/item")),
            issues = listOf(SafScanIssue("Support", "listFiles", "Permission denied")),
            directoryCount = 3,
            duplicateCount = 1,
            truncated = false,
            suppressedIssueCount = 0,
        )

        val log = SafTreeScanner.formatLog(result, listOf("native batch files=1"))

        assertTrue(log.contains("Sound/sound.big\tsound.big\t1024\tbig"))
        assertTrue(log.contains("listFiles\tSupport\tPermission denied"))
        assertTrue(log.contains("native batch files=1"))
        assertFalse(log.contains("content://"))
    }

    @Test fun escapesLineProtocolDelimitersAndRejectsDotSegments() {
        assertEquals("x%7Cy%25z%0Aw", SafTreeScanner.sanitizeSegment("x|y%z\nw"))
        assertEquals("", SafTreeScanner.sanitizeSegment(".."))
        assertEquals("", SafTreeScanner.sanitizeSegment(null))
    }
}
