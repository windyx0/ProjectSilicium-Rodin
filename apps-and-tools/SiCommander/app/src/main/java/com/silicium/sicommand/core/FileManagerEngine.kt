package com.silicium.sicommand.core

import android.content.Context
import android.net.Uri
import android.util.Base64
import java.io.File
import java.io.FileOutputStream
import java.util.Locale

data class FileEntry(
    val name: String,
    val path: String,
    val isDirectory: Boolean,
    val isSymlink: Boolean,
    val sizeBytes: Long,
    val modifiedEpochSec: Long,
    val permissions: String
)

enum class FileSortMode(val label: String) {
    NAME_ASC("Имя ↑"),
    NAME_DESC("Имя ↓"),
    SIZE_DESC("Размер ↓"),
    DATE_DESC("Дата ↓")
}

enum class ClipboardMode(val label: String) {
    COPY("Копировать"),
    MOVE("Переместить")
}

data class FileClipboard(
    val mode: ClipboardMode,
    val items: List<FileEntry>
)

data class FileProperties(
    val entry: FileEntry,
    val symlinkTarget: String?,
    val sha256: String?,
    val childCount: Int?
)

data class TextFileContent(
    val path: String,
    val fileName: String,
    val content: String,
    val truncated: Boolean,
    val isReadOnlyFs: Boolean
)

/**
 * Root-backed file manager engine supporting Android (/sdcard), Windows (NTFS),
 * ESP (FAT32), and Root (/) with safe path guards and cross-filesystem moves.
 */
object FileManagerEngine {

    private const val MAX_HASH_SIZE_BYTES = 256L * 1024L * 1024L
    const val DEFAULT_TEXT_MAX_BYTES = 512 * 1024

    private val DANGEROUS_DELETE_PATHS = setOf(
        "/",
        "/system",
        "/vendor",
        "/product",
        "/system_ext",
        "/data",
        "/dev",
        "/proc",
        "/sys",
        "/mnt",
        "/mnt/sicommander",
        "/mnt/sicommander/windows",
        "/mnt/sicommander/esp",
        "/mnt/sicommander/ubuntu",
        "/sdcard",
        "/storage",
        "/storage/emulated",
        "/storage/emulated/0",
        "/storage/self",
        "/storage/self/primary"
    )

    private val TEXT_EXTENSIONS = setOf(
        "txt", "log", "conf", "cfg", "ini", "json", "xml", "yaml", "yml",
        "md", "nsh", "bat", "cmd", "ps1", "sh", "inf", "reg", "csv",
        "properties", "prop", "rc", "kt", "java", "c", "h", "cpp", "py",
        "js", "ts", "html", "css", "toml", "gradle", "kts", "sql"
    )

    fun normalizePath(path: String): String {
        val raw = path.trim().replace('\\', '/')
        if (raw.isEmpty()) return "/"
        val withLeading = if (raw.startsWith("/")) raw else "/$raw"
        val collapsed = withLeading.replace(Regex("/+"), "/")
        return if (collapsed.length > 1 && collapsed.endsWith("/")) {
            collapsed.dropLast(1)
        } else {
            collapsed
        }
    }

    fun parentPathOf(path: String): String {
        val norm = normalizePath(path)
        if (norm == "/") return "/"
        val idx = norm.lastIndexOf('/')
        return if (idx <= 0) "/" else norm.substring(0, idx)
    }

    fun joinPath(dir: String, name: String): String {
        val cleanDir = normalizePath(dir)
        val cleanName = name.trim().trimStart('/').trimEnd('/')
        if (cleanName.isEmpty()) return cleanDir
        return if (cleanDir == "/") "/$cleanName" else "$cleanDir/$cleanName"
    }

    fun isValidEntryName(name: String): Boolean {
        val t = name.trim()
        return t.isNotEmpty() && t != "." && t != ".." && !t.contains('/') && !t.contains('\u0000')
    }

    fun isDangerousDeletePath(path: String): Boolean {
        val norm = normalizePath(path)
        if (norm in DANGEROUS_DELETE_PATHS) return true
        if (norm.startsWith("/dev/block")) return true
        return false
    }

    fun isLikelyTextFile(name: String): Boolean {
        val lower = name.lowercase(Locale.ROOT)
        val ext = lower.substringAfterLast('.', missingDelimiterValue = "")
        if (ext in TEXT_EXTENSIONS) return true
        return lower in setOf("makefile", "dockerfile", "build", "readme", "license", "fstab", "ueventd")
    }

    fun formatFileSize(bytes: Long): String {
        if (bytes < 0L) return "—"
        if (bytes < 1024L) return "$bytes B"
        val kb = bytes / 1024.0
        if (kb < 1024.0) return String.format(Locale.US, "%.1f KB", kb)
        val mb = kb / 1024.0
        if (mb < 1024.0) return String.format(Locale.US, "%.1f MB", mb)
        val gb = mb / 1024.0
        return String.format(Locale.US, "%.2f GB", gb)
    }

    /**
     * Parses `stat -c '%F|%s|%Y|%A|%n'` output.
     * Note: the 5th field (name) is allowed to contain '|' characters because we split with limit=5.
     */
    fun parseStatListing(parentPath: String, rawOutput: String): List<FileEntry> {
        val normParent = normalizePath(parentPath)
        val result = ArrayList<FileEntry>()
        for (line in rawOutput.lineSequence()) {
            if (line.isBlank()) continue
            val parts = line.split('|', limit = 5)
            if (parts.size < 5) continue

            val type = parts[0].trim().lowercase(Locale.ROOT)
            val size = parts[1].trim().toLongOrNull() ?: 0L
            val mtime = parts[2].trim().toLongOrNull() ?: 0L
            val perms = parts[3].trim()
            val rawName = parts[4].removePrefix("./")
            if (rawName.isEmpty() || rawName == "." || rawName == "..") continue

            val isDir = type.contains("directory")
            val isSymlink = type.contains("symbolic link")
            val fullPath = joinPath(normParent, rawName)

            result.add(
                FileEntry(
                    name = rawName,
                    path = fullPath,
                    isDirectory = isDir,
                    isSymlink = isSymlink,
                    sizeBytes = if (isDir) 0L else size,
                    modifiedEpochSec = mtime,
                    permissions = perms
                )
            )
        }
        return result
    }

    fun sortAndFilter(
        entries: List<FileEntry>,
        showHidden: Boolean,
        sortMode: FileSortMode,
        searchQuery: String
    ): List<FileEntry> {
        val query = searchQuery.trim()
        val filtered = entries.filter { entry ->
            val hiddenOk = showHidden || !entry.name.startsWith('.')
            val queryOk = query.isEmpty() || entry.name.contains(query, ignoreCase = true)
            hiddenOk && queryOk
        }

        val comparator = when (sortMode) {
            FileSortMode.NAME_ASC -> compareBy<FileEntry>({ !it.isDirectory }, { it.name.lowercase(Locale.ROOT) })
            FileSortMode.NAME_DESC -> compareBy<FileEntry>({ !it.isDirectory }).thenByDescending { it.name.lowercase(Locale.ROOT) }
            FileSortMode.SIZE_DESC -> compareBy<FileEntry>({ !it.isDirectory }).thenByDescending { it.sizeBytes }.thenBy { it.name.lowercase(Locale.ROOT) }
            FileSortMode.DATE_DESC -> compareBy<FileEntry>({ !it.isDirectory }).thenByDescending { it.modifiedEpochSec }.thenBy { it.name.lowercase(Locale.ROOT) }
        }
        return filtered.sortedWith(comparator)
    }

    suspend fun listDirectory(
        path: String,
        showHidden: Boolean,
        sortMode: FileSortMode,
        searchQuery: String
    ): Result<List<FileEntry>> {
        val norm = normalizePath(path)
        val dirWithSlash = if (norm == "/") "/" else "$norm/"
        val qDir = RootShell.shellQuote(dirWithSlash)

        val checkRes = RootShell.exec("test -d $qDir", logToConsole = false)
        if (!checkRes.isSuccess) {
            return Result.failure(IllegalStateException("Каталог недоступен или не существует: $norm"))
        }

        val cmd = "cd $qDir && find . -maxdepth 1 -mindepth 1 -exec stat -c '%F|%s|%Y|%A|%n' {} + 2>/dev/null"
        val res = RootShell.exec(cmd, logToConsole = false)
        if (!res.isSuccess && res.stdout.isBlank()) {
            // An empty directory or unreadable subdir
            return if (res.stderr.contains("Permission denied", ignoreCase = true)) {
                Result.failure(IllegalStateException("Нет прав на чтение: $norm"))
            } else {
                Result.success(emptyList())
            }
        }

        val parsed = parseStatListing(norm, res.stdout)
        return Result.success(sortAndFilter(parsed, showHidden, sortMode, searchQuery))
    }

    suspend fun isSymlinkDirectory(path: String): Boolean {
        val norm = normalizePath(path)
        val res = RootShell.exec("test -d ${RootShell.shellQuote("$norm/")}", logToConsole = false)
        return res.isSuccess
    }

    suspend fun createFolder(parentDir: String, name: String): Result<String> {
        if (!isValidEntryName(name)) {
            return Result.failure(IllegalArgumentException("Недопустимое имя папки: '$name'"))
        }
        val target = joinPath(parentDir, name.trim())
        val res = RootShell.exec("mkdir -p ${RootShell.shellQuote(target)} && sync")
        return if (res.isSuccess) {
            Result.success("Папка создана: ${name.trim()}")
        } else {
            Result.failure(IllegalStateException("Не удалось создать папку: ${res.combined}"))
        }
    }

    suspend fun createEmptyFile(parentDir: String, name: String): Result<String> {
        if (!isValidEntryName(name)) {
            return Result.failure(IllegalArgumentException("Недопустимое имя файла: '$name'"))
        }
        val target = joinPath(parentDir, name.trim())
        val res = RootShell.exec("touch ${RootShell.shellQuote(target)} && sync")
        return if (res.isSuccess) {
            Result.success("Файл создан: ${name.trim()}")
        } else {
            Result.failure(IllegalStateException("Не удалось создать файл: ${res.combined}"))
        }
    }

    suspend fun rename(entry: FileEntry, newName: String): Result<String> {
        if (isDangerousDeletePath(entry.path)) {
            return Result.failure(SecurityException("Переименование системного пути запрещено: ${entry.path}"))
        }
        if (!isValidEntryName(newName)) {
            return Result.failure(IllegalArgumentException("Недопустимое имя: '$newName'"))
        }
        val trimmed = newName.trim()
        val parent = parentPathOf(entry.path)
        val target = joinPath(parent, trimmed)
        if (target == entry.path) return Result.success("Имя не изменилось")

        val res = RootShell.exec("mv ${RootShell.shellQuote(entry.path)} ${RootShell.shellQuote(target)} && sync")
        return if (res.isSuccess) {
            Result.success("Переименовано: ${entry.name} → $trimmed")
        } else {
            Result.failure(IllegalStateException("Ошибка переименования: ${res.combined}"))
        }
    }

    suspend fun deleteItems(entries: List<FileEntry>): Result<String> {
        if (entries.isEmpty()) return Result.success("Нечего удалять")
        for (entry in entries) {
            if (isDangerousDeletePath(entry.path)) {
                return Result.failure(SecurityException("Удаление защищённого пути запрещено: ${entry.path}"))
            }
        }
        val quotedList = entries.joinToString(" ") { RootShell.shellQuote(it.path) }
        val res = RootShell.exec("rm -rf $quotedList && sync")
        return if (res.isSuccess) {
            Result.success("Удалено элементов: ${entries.size}")
        } else {
            Result.failure(IllegalStateException("Ошибка удаления: ${res.combined}"))
        }
    }

    suspend fun pasteItems(
        clipboard: FileClipboard,
        destDir: String,
        onProgress: (String) -> Unit
    ): Result<String> {
        val normDest = normalizePath(destDir)
        if (clipboard.items.isEmpty()) return Result.success("Буфер пуст")

        for ((idx, item) in clipboard.items.withIndex()) {
            val srcNorm = normalizePath(item.path)
            if (item.isDirectory && (normDest == srcNorm || normDest.startsWith("$srcNorm/"))) {
                return Result.failure(
                    IllegalArgumentException("Нельзя вставить папку '${item.name}' внутрь самой себя.")
                )
            }
            val dst = joinPath(normDest, item.name)
            if (clipboard.mode == ClipboardMode.MOVE && dst == srcNorm) {
                continue
            }

            onProgress("${if (clipboard.mode == ClipboardMode.COPY) "Копирование" else "Перемещение"} ${idx + 1}/${clipboard.items.size}: ${item.name}…")

            val qSrc = RootShell.shellQuote(srcNorm)
            val qDst = RootShell.shellQuote(dst)

            val ok = when (clipboard.mode) {
                ClipboardMode.COPY -> {
                    val res = RootShell.exec("cp -rf $qSrc $qDst && sync")
                    if (!res.isSuccess) {
                        return Result.failure(IllegalStateException("Ошибка копирования '${item.name}': ${res.combined}"))
                    }
                    true
                }

                ClipboardMode.MOVE -> {
                    if (isDangerousDeletePath(srcNorm)) {
                        return Result.failure(SecurityException("Перемещение защищённого пути запрещено: $srcNorm"))
                    }
                    val mvRes = RootShell.exec("mv $qSrc $qDst && sync")
                    if (mvRes.isSuccess) {
                        true
                    } else {
                        // Cross-filesystem fallback (e.g. F2FS <-> NTFS/FAT32): copy first, verify rc=0, then delete source
                        val cpRes = RootShell.exec("cp -rf $qSrc $qDst && sync")
                        if (!cpRes.isSuccess) {
                            return Result.failure(IllegalStateException("Ошибка переноса '${item.name}': ${cpRes.combined}"))
                        }
                        val rmRes = RootShell.exec("rm -rf $qSrc && sync")
                        if (!rmRes.isSuccess) {
                            return Result.failure(
                                IllegalStateException("Файл скопирован, но не удалось удалить исходник '${item.name}': ${rmRes.combined}")
                            )
                        }
                        true
                    }
                }
            }
            if (!ok) return Result.failure(IllegalStateException("Операция прервана на '${item.name}'"))
        }

        val actionWord = if (clipboard.mode == ClipboardMode.COPY) "Скопировано" else "Перемещено"
        return Result.success("$actionWord элементов: ${clipboard.items.size}")
    }

    suspend fun inspectProperties(entry: FileEntry): Result<FileProperties> {
        val qPath = RootShell.shellQuote(entry.path)
        val symlinkTarget = if (entry.isSymlink) {
            RootShell.exec("readlink $qPath 2>/dev/null", logToConsole = false).stdout.trim().ifBlank { null }
        } else null

        val childCount = if (entry.isDirectory) {
            RootShell.exec("ls -1A ${RootShell.shellQuote("${entry.path}/")} 2>/dev/null | wc -l", logToConsole = false)
                .stdout.trim().toIntOrNull()
        } else null

        val sha256 = if (!entry.isDirectory && entry.sizeBytes in 0L..MAX_HASH_SIZE_BYTES) {
            val out = RootShell.exec("sha256sum $qPath 2>/dev/null", logToConsole = false).stdout.trim()
            out.split(Regex("\\s+")).firstOrNull()?.takeIf { it.length == 64 }
        } else null

        return Result.success(
            FileProperties(
                entry = entry,
                symlinkTarget = symlinkTarget,
                sha256 = sha256,
                childCount = childCount
            )
        )
    }

    suspend fun readTextFile(
        entry: FileEntry,
        isReadOnlyMount: Boolean,
        maxBytes: Int = DEFAULT_TEXT_MAX_BYTES
    ): Result<TextFileContent> {
        val qPath = RootShell.shellQuote(entry.path)
        val res = RootShell.exec("head -c $maxBytes $qPath | base64", logToConsole = false)
        if (!res.isSuccess) {
            return Result.failure(IllegalStateException("Не удалось прочитать файл: ${res.combined}"))
        }
        val text = try {
            val cleaned = res.stdout.replace("\\s+".toRegex(), "")
            if (cleaned.isEmpty()) "" else String(Base64.decode(cleaned, Base64.DEFAULT), Charsets.UTF_8)
        } catch (e: Exception) {
            return Result.failure(IllegalStateException("Ошибка декодирования файла: ${e.message}"))
        }

        val writable = if (isReadOnlyMount) {
            false
        } else {
            RootShell.exec("test -w $qPath", logToConsole = false).isSuccess
        }

        return Result.success(
            TextFileContent(
                path = entry.path,
                fileName = entry.name,
                content = text,
                truncated = entry.sizeBytes > maxBytes,
                isReadOnlyFs = !writable
            )
        )
    }

    suspend fun writeTextFile(context: Context, targetPath: String, content: String): Result<String> {
        val norm = normalizePath(targetPath)
        if (isDangerousDeletePath(norm)) {
            return Result.failure(SecurityException("Запись в защищённый путь запрещена: $norm"))
        }
        val tempFile = File(context.cacheDir, "editor_tmp_${System.currentTimeMillis()}.txt")
        return try {
            tempFile.writeText(content, Charsets.UTF_8)
            val res = RootShell.exec("cp ${RootShell.shellQuote(tempFile.absolutePath)} ${RootShell.shellQuote(norm)} && sync")
            if (res.isSuccess) {
                Result.success("Файл сохранён: ${norm.substringAfterLast('/')}")
            } else {
                Result.failure(IllegalStateException("Ошибка сохранения: ${res.combined}"))
            }
        } finally {
            tempFile.delete()
        }
    }

    suspend fun importUriToDir(
        context: Context,
        uri: Uri,
        displayName: String,
        destDir: String
    ): Result<String> {
        val safeName = displayName.replace(Regex("[/\\\\\\u0000]"), "_").ifBlank { "imported.bin" }
        val tempFile = File(context.cacheDir, "import_tmp_$safeName")
        return try {
            context.contentResolver.openInputStream(uri)?.use { input ->
                FileOutputStream(tempFile).use { output -> input.copyTo(output) }
            } ?: return Result.failure(IllegalStateException("Не удалось открыть выбранный файл"))

            val dst = joinPath(destDir, safeName)
            val res = RootShell.exec("cp ${RootShell.shellQuote(tempFile.absolutePath)} ${RootShell.shellQuote(dst)} && sync")
            if (res.isSuccess) {
                Result.success("Импортировано: $safeName")
            } else {
                Result.failure(IllegalStateException("Ошибка импорта: ${res.combined}"))
            }
        } finally {
            tempFile.delete()
        }
    }

    suspend fun exportToDownloads(entry: FileEntry): Result<String> {
        val dst = "/sdcard/Download/${entry.name}"
        val res = RootShell.exec("mkdir -p /sdcard/Download && cp -rf ${RootShell.shellQuote(entry.path)} ${RootShell.shellQuote(dst)} && sync")
        return if (res.isSuccess) {
            Result.success("Сохранено в /sdcard/Download/${entry.name}")
        } else {
            Result.failure(IllegalStateException("Ошибка экспорта: ${res.combined}"))
        }
    }

    suspend fun copyToCache(context: Context, sourcePath: String, cacheFileName: String): Result<File> {
        val norm = normalizePath(sourcePath)
        val outFile = File(context.cacheDir, cacheFileName)
        outFile.delete()
        val res = RootShell.exec("cp ${RootShell.shellQuote(norm)} ${RootShell.shellQuote(outFile.absolutePath)} && chmod 644 ${RootShell.shellQuote(outFile.absolutePath)}")
        return if (res.isSuccess && outFile.exists()) {
            Result.success(outFile)
        } else {
            outFile.delete()
            Result.failure(IllegalStateException("Не удалось прочитать файл для операции: ${res.combined}"))
        }
    }
}
