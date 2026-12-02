package com.tmnt2007.port

import java.util.ArrayDeque
import java.util.Locale

/** Minimal metadata-only view of a SAF document; deliberately has no read/open API. */
interface SafTreeNode {
    val uri: String
    val name: String?
    val isDirectory: Boolean
    val isFile: Boolean
    val sizeBytes: Long
    fun listChildren(): List<SafTreeNode>?
}

data class SafFileEntry(
    val path: String,
    val name: String,
    val sizeBytes: Long,
    val extension: String,
    /** Private SAF handle used only for bounded reads; never included in reports. */
    val documentUri: String = "",
)

data class SafScanIssue(val path: String, val operation: String, val message: String)

data class SafScanResult(
    val files: List<SafFileEntry>,
    val issues: List<SafScanIssue>,
    val directoryCount: Int,
    val duplicateCount: Int,
    val truncated: Boolean,
    val suppressedIssueCount: Int,
)

/**
 * Iterative, bounded, cycle-safe SAF traversal. It only requests metadata and
 * directory listings; file contents (including large installer CABs) are never read.
 */
object SafTreeScanner {
    const val MAX_DEPTH = 32
    const val MAX_DIRECTORIES = 4096
    const val MAX_FILES = 20000
    const val MAX_PATH_CHARS = 2048
    private const val MAX_ISSUES = 500

    /** Bounded metadata and signature-probe export; private content:// URIs are never included. */
    fun formatLog(result: SafScanResult, nativeReports: List<String> = emptyList()): String {
        val out = StringBuilder()
        out.appendLine("TMNT 2007 Windows PC folder analysis — bounded/read-only")
        out.appendLine("files=${result.files.size} folders=${result.directoryCount} duplicates_skipped=${result.duplicateCount} truncated=${result.truncated}")
        out.appendLine("No file was executed or extracted. Candidate contents are read only up to explicit prefix limits.")
        val counts = result.files.groupingBy { PcAssetAnalyzer.category(it.path).label }.eachCount().toSortedMap()
        out.appendLine("category_counts=" + counts.entries.joinToString(",") { "${it.key}:${it.value}" })
        out.appendLine()
        out.appendLine("PATH\tNAME\tSIZE_BYTES\tEXTENSION\tCATEGORY")
        var omittedRows = 0
        result.files.forEachIndexed { index, file ->
            val row = "${file.path}\t${file.name}\t${file.sizeBytes}\t${file.extension}\t${PcAssetAnalyzer.category(file.path).label}\n"
            if (out.length + row.length > MAX_EXPORT_CHARS) omittedRows = result.files.size - index
            else if (omittedRows == 0) out.append(row)
        }
        if (omittedRows > 0) out.appendLine("… $omittedRows inventory rows omitted by the ${MAX_EXPORT_CHARS}-character report limit")
        out.appendLine()
        out.appendLine("BOUNDED CONTENT PROBES")
        if (nativeReports.isEmpty()) out.appendLine("No native archive index probe was run.")
        nativeReports.forEach { report ->
            if (out.length + report.length + 1 <= MAX_EXPORT_CHARS) out.appendLine(report)
            else out.appendLine("Further probe output omitted by report size limit.")
        }
        out.appendLine()
        out.appendLine("ERRORS (${result.issues.size + result.suppressedIssueCount})")
        for (issue in result.issues) {
            out.append(issue.operation).append('\t').append(issue.path).append('\t')
                .append(issue.message.replace('\n', ' ').replace('\r', ' ')).appendLine()
        }
        if (result.suppressedIssueCount > 0) out.appendLine("suppressed\t${result.suppressedIssueCount} additional issues")
        return out.toString().take(MAX_EXPORT_CHARS)
    }

    const val MAX_EXPORT_CHARS = 8 * 1024 * 1024

    private data class Pending(val node: SafTreeNode, val relativePath: String, val depth: Int)

    fun scan(root: SafTreeNode?, onProgress: ((filesFound: Int, directoriesVisited: Int) -> Unit)? = null): SafScanResult {
        val files = ArrayList<SafFileEntry>()
        val issues = ArrayList<SafScanIssue>()
        val visitedDirectories = HashSet<String>()
        val visitedFiles = HashSet<String>()
        val stack = ArrayDeque<Pending>()
        var directoryCount = 0
        var duplicateCount = 0
        var truncated = false
        var suppressedIssues = 0

        fun issue(path: String, operation: String, message: String) {
            if (issues.size < MAX_ISSUES) issues += SafScanIssue(path, operation, message)
            else suppressedIssues++
        }

        if (root == null) {
            issue("<root>", "open", "SAF root is unavailable")
            return SafScanResult(files, issues, 0, 0, false, suppressedIssues)
        }

        val rootUri = try { root.uri } catch (e: Exception) {
            issue("<root>", "uri", exceptionText(e))
            return SafScanResult(files, issues, 0, 0, false, suppressedIssues)
        }
        if (rootUri.isBlank()) {
            issue("<root>", "uri", "provider returned an empty root URI")
            return SafScanResult(files, issues, 0, 0, false, suppressedIssues)
        }
        stack.addLast(Pending(root, "", 0))
        visitedDirectories += rootUri

        while (stack.isNotEmpty()) {
            val pending = stack.removeLast()
            val node = pending.node
            val displayPath = pending.relativePath.ifEmpty { "." }
            val directory = try { node.isDirectory } catch (e: Exception) {
                issue(displayPath, "type", exceptionText(e)); continue
            }
            val regularFile = if (directory) false else try { node.isFile } catch (e: Exception) {
                issue(displayPath, "type", exceptionText(e)); continue
            }

            if (directory) {
                if (pending.depth > MAX_DEPTH) {
                    issue(displayPath, "depth", "maximum directory depth $MAX_DEPTH reached")
                    continue
                }
                if (directoryCount >= MAX_DIRECTORIES) {
                    issue(displayPath, "limit", "maximum directory count $MAX_DIRECTORIES reached")
                    truncated = true
                    break
                }
                directoryCount++
                val children = try { node.listChildren() } catch (e: Exception) {
                    issue(displayPath, "listFiles", exceptionText(e)); continue
                }
                if (children == null) {
                    issue(displayPath, "listFiles", "provider returned a null child list")
                    continue
                }
                // Reverse insertion preserves provider order when using a LIFO stack.
                for ((childIndex, child) in children.asReversed().withIndex()) {
                    if (childIndex % 64 == 0) onProgress?.invoke(files.size, directoryCount)
                    val childName = try { child.name } catch (e: Exception) {
                        issue(displayPath, "name", exceptionText(e)); continue
                    }
                    val safeName = sanitizeSegment(childName)
                    if (safeName.isEmpty()) {
                        issue(displayPath, "name", "empty or invalid document name")
                        continue
                    }
                    val childPath = if (pending.relativePath.isEmpty()) safeName
                        else "${pending.relativePath}/$safeName"
                    if (childPath.length > MAX_PATH_CHARS) {
                        issue(childPath.take(MAX_PATH_CHARS), "path", "relative path exceeds $MAX_PATH_CHARS characters")
                        continue
                    }
                    val isDir = try { child.isDirectory } catch (e: Exception) {
                        issue(childPath, "type", exceptionText(e)); continue
                    }
                    val isFile = if (isDir) false else try { child.isFile } catch (e: Exception) {
                        issue(childPath, "type", exceptionText(e)); continue
                    }
                    val childUri = try { child.uri } catch (e: Exception) {
                        issue(childPath, "uri", exceptionText(e)); continue
                    }
                    if (childUri.isBlank()) {
                        issue(childPath, "uri", "provider returned an empty document URI")
                        continue
                    }
                    if (isDir) {
                        if (!visitedDirectories.add(childUri)) {
                            duplicateCount++
                            issue(childPath, "duplicate", "directory URI already visited; skipped")
                            continue
                        }
                        if (pending.depth + 1 > MAX_DEPTH) {
                            issue(childPath, "depth", "maximum directory depth $MAX_DEPTH reached")
                            continue
                        }
                        stack.addLast(Pending(child, childPath, pending.depth + 1))
                    } else if (isFile) {
                        if (!visitedFiles.add(childUri)) {
                            duplicateCount++
                            issue(childPath, "duplicate", "file URI already listed; skipped")
                            continue
                        }
                        if (files.size >= MAX_FILES) {
                            issue(childPath, "limit", "maximum file count $MAX_FILES reached")
                            truncated = true
                            stack.clear()
                            break
                        }
                        val length = try { child.sizeBytes } catch (e: Exception) {
                            issue(childPath, "size", exceptionText(e))
                            -1L
                        }
                        if (length < 0) issue(childPath, "size", "provider returned an invalid size")
                        val baseName = childPath.substringAfterLast('/')
                        val extension = baseName.substringAfterLast('.', "")
                            .lowercase(Locale.ROOT)
                        files += SafFileEntry(childPath, baseName, length, extension, childUri)
                    } else {
                        issue(childPath, "type", "document is neither a directory nor a regular file")
                    }
                }
                onProgress?.invoke(files.size, directoryCount)
            } else if (regularFile) {
                // The supplied root itself may be a file (malformed picker/provider result).
                val name = try { node.name } catch (e: Exception) {
                    issue(displayPath, "name", exceptionText(e)); continue
                }
                val safeName = sanitizeSegment(name)
                if (safeName.isEmpty()) {
                    issue(displayPath, "name", "empty or invalid file name")
                    continue
                }
                val uri = try { node.uri } catch (e: Exception) {
                    issue(safeName, "uri", exceptionText(e)); continue
                }
                if (uri.isBlank()) {
                    issue(safeName, "uri", "provider returned an empty file URI")
                    continue
                }
                if (!visitedFiles.add(uri)) { duplicateCount++; continue }
                val length = try { node.sizeBytes } catch (e: Exception) {
                    issue(safeName, "size", exceptionText(e)); -1L
                }
                val extension = safeName.substringAfterLast('.', "").lowercase(Locale.ROOT)
                files += SafFileEntry(safeName, safeName, length, extension, uri)
            } else {
                issue(displayPath, "type", "document is not a regular file or directory")
            }
        }

        return SafScanResult(files, issues, directoryCount, duplicateCount, truncated, suppressedIssues)
    }

    /** Preserve printable Unicode while preventing the line-based JNI protocol from being forged. */
    fun sanitizeSegment(value: String?): String {
        if (value.isNullOrBlank() || value == "." || value == "..") return ""
        val out = StringBuilder(value.length)
        value.forEach { c ->
            when {
                c == '|' -> out.append("%7C")
                c == '%' -> out.append("%25")
                c == '\n' -> out.append("%0A")
                c == '\r' -> out.append("%0D")
                c == '\t' -> out.append("%09")
                c.code < 0x20 || c.code == 0x7f -> out.append('_')
                c == '/' || c == '\\' -> out.append('_')
                else -> out.append(c)
            }
        }
        return out.toString().takeIf { it.isNotBlank() && it != "." && it != ".." } ?: ""
    }

    private fun exceptionText(e: Exception): String =
        "${e.javaClass.simpleName}: ${e.message ?: "no details"}"
}
