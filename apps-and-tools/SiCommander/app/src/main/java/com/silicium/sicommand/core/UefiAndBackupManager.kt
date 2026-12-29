package com.silicium.sicommand.core

import org.json.JSONObject
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

data class BackupEntry(
    val name: String,
    val path: String,
    val sizeBytes: Long,
    val sha256: String?
)

/**
 * Handles boot_a / boot_b backups, strictly validated UEFI flashing to boot_b,
 * and read-only MediaTek NVRAM/calibration snapshots for future mt6899modem use.
 */
class UefiAndBackupManager(
    private val partitionManager: PartitionManager
) {

    companion object {
        const val BACKUP_DIR = "/sdcard/SiCommander/backups"
        const val NVRAM_DIR = "/sdcard/SiCommander/modem_nvram"
        const val MIN_FLASH_BYTES = 100L * 1024L
        const val MAX_FLASH_BYTES = 64L * 1024L * 1024L
    }

    suspend fun listBackups(): List<BackupEntry> {
        val cmd = "mkdir -p ${RootShell.shellQuote(BACKUP_DIR)} && ls -1t ${RootShell.shellQuote(BACKUP_DIR)}/*.img 2>/dev/null"
        val res = RootShell.exec(cmd, logToConsole = false)
        if (!res.isSuccess || res.stdout.isBlank()) return emptyList()

        return res.stdout.lines()
            .map { it.trim() }
            .filter { it.isNotEmpty() }
            .map { imgPath ->
                val sizeStr = RootShell.exec("stat -c %s ${RootShell.shellQuote(imgPath)} 2>/dev/null", logToConsole = false).stdout.trim()
                val shaPath = "$imgPath.sha256"
                val shaOut = RootShell.exec("cat ${RootShell.shellQuote(shaPath)} 2>/dev/null", logToConsole = false)
                    .stdout.trim().split(Regex("\\s+")).firstOrNull()?.takeIf { it.length == 64 }
                BackupEntry(
                    name = imgPath.substringAfterLast('/'),
                    path = imgPath,
                    sizeBytes = sizeStr.toLongOrNull() ?: 0L,
                    sha256 = shaOut
                )
            }
    }

    suspend fun backupBootPartition(slot: String): Result<BackupEntry> {
        if (slot != "boot_a" && slot != "boot_b") {
            return Result.failure(IllegalArgumentException("Недопустимый слот для бэкапа: $slot"))
        }
        val ts = SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(Date())
        val src = "/dev/block/by-name/$slot"
        val outPath = "$BACKUP_DIR/${slot}_${ts}.img"
        val shaPath = "$outPath.sha256"

        val cmd = "mkdir -p ${RootShell.shellQuote(BACKUP_DIR)} && " +
            "dd if=${RootShell.shellQuote(src)} of=${RootShell.shellQuote(outPath)} bs=4096 conv=fsync && " +
            "sha256sum ${RootShell.shellQuote(outPath)} > ${RootShell.shellQuote(shaPath)} && sync"
        val res = RootShell.exec(cmd)
        if (!res.isSuccess) {
            return Result.failure(IllegalStateException("Ошибка бэкапа $slot: ${res.combined}"))
        }

        val size = RootShell.exec("stat -c %s ${RootShell.shellQuote(outPath)}", logToConsole = false)
            .stdout.trim().toLongOrNull() ?: 0L
        val sha = RootShell.exec("cat ${RootShell.shellQuote(shaPath)}", logToConsole = false)
            .stdout.trim().split(Regex("\\s+")).firstOrNull()

        return Result.success(
            BackupEntry(
                name = outPath.substringAfterLast('/'),
                path = outPath,
                sizeBytes = size,
                sha256 = sha
            )
        )
    }

    suspend fun flashUefiToBootB(
        imageFile: File,
        currentSlotSuffix: String,
        strictValidation: Boolean,
        onProgress: (String) -> Unit
    ): Result<String> {
        val target = SafetyGuard.ALLOWED_UEFI_TARGET
        val guard = SafetyGuard.validateFlashTarget(target, currentSlotSuffix)
        if (guard.isFailure) return Result.failure(guard.exceptionOrNull()!!)

        if (!imageFile.exists() || imageFile.length() !in MIN_FLASH_BYTES..MAX_FLASH_BYTES) {
            return Result.failure(
                IllegalArgumentException(
                    "Некорректный размер файла: ${imageFile.length()} байт (ожидается 100 KB .. 64 MB)."
                )
            )
        }

        onProgress("Проверка заголовка образа…")
        val info = BootImageInspector.inspect(imageFile)
        if (strictValidation && info.kind != BootImageKind.SILICIUM_UEFI) {
            return Result.failure(
                SecurityException(
                    "Строгая проверка отклонила файл!\n" +
                        "Тип: ${info.kind.label}, hdr=v${info.headerVersion}, kernel=${info.kernelSize} B, osVer=${info.osVersion}.\n" +
                        "Разрешены только валидные образы Project Silicium UEFI (Mu-rodin.img)."
                )
            )
        }

        onProgress("Авто-бэкап текущего boot_b…")
        val backupRes = backupBootPartition("boot_b")
        if (backupRes.isFailure) {
            return Result.failure(
                IllegalStateException("Прервано: не удалось сделать авто-бэкап boot_b (${backupRes.exceptionOrNull()?.message})")
            )
        }

        val fileSize = imageFile.length()
        val srcSha = BootImageInspector.sha256Hex(imageFile)
        onProgress("Запись в $target ($fileSize B)…")

        val writeCmd = "dd if=${RootShell.shellQuote(imageFile.absolutePath)} of=${RootShell.shellQuote(target)} bs=4096 conv=fsync && sync"
        val writeRes = RootShell.exec(writeCmd)
        if (!writeRes.isSuccess) {
            return Result.failure(IllegalStateException("Ошибка записи в boot_b: ${writeRes.combined}"))
        }

        onProgress("Проверка SHA-256 обратным чтением…")
        val verifyCmd = "head -c $fileSize ${RootShell.shellQuote(target)} | sha256sum"
        val verifyRes = RootShell.exec(verifyCmd, logToConsole = true)
        val readBackSha = verifyRes.stdout.trim().split(Regex("\\s+")).firstOrNull()?.lowercase()

        if (!verifyRes.isSuccess || readBackSha != srcSha.lowercase()) {
            return Result.failure(
                IllegalStateException(
                    "ОШИБКА ВЕРИФИКАЦИИ SHA-256!\n" +
                        "Ожидалось: $srcSha\n" +
                        "Прочитано: ${readBackSha ?: "пусто"}\n" +
                        "Бэкап сохранён: ${backupRes.getOrNull()?.name}"
                )
            )
        }

        return Result.success(
            "UEFI успешно прошит в boot_b и верифицирован!\n" +
                "SHA-256: ${srcSha.take(16)}…\n" +
                "Авто-бэкап: ${backupRes.getOrNull()?.name}"
        )
    }

    suspend fun exportModemNvramSnapshot(
        copyToWindowsIfMounted: Boolean,
        onProgress: (String) -> Unit
    ): Result<String> {
        val ts = SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(Date())
        val outDir = "$NVRAM_DIR/$ts"
        val qOut = RootShell.shellQuote(outDir)

        onProgress("Создание папки снимка NVRAM…")
        val mkRes = RootShell.exec("mkdir -p $qOut", logToConsole = true)
        if (!mkRes.isSuccess) {
            return Result.failure(IllegalStateException("Не удалось создать $outDir: ${mkRes.combined}"))
        }

        val copiedDirs = mutableListOf<String>()
        val sourceDirs = listOf(
            "nvdata" to "/mnt/vendor/nvdata",
            "nvcfg" to "/mnt/vendor/nvcfg",
            "protect_f" to "/mnt/vendor/protect_f",
            "protect_s" to "/mnt/vendor/protect_s"
        )

        for ((name, srcPath) in sourceDirs) {
            onProgress("Копирование (RO) $name…")
            val exists = RootShell.exec("test -d ${RootShell.shellQuote(srcPath)}", logToConsole = false).isSuccess
            if (exists) {
                val res = RootShell.exec(
                    "cp -a ${RootShell.shellQuote(srcPath)} $qOut/${RootShell.shellQuote(name)} 2>/dev/null || cp -r ${RootShell.shellQuote(srcPath)} $qOut/${RootShell.shellQuote(name)}"
                )
                if (res.isSuccess) copiedDirs.add(name)
            }
        }

        onProgress("Дамп (RO) раздела nvram…")
        val nvramBinPath = "$outDir/nvram.bin"
        val ddRes = RootShell.exec(
            "dd if=/dev/block/by-name/nvram of=${RootShell.shellQuote(nvramBinPath)} bs=4096 && sync"
        )
        val nvramSha = if (ddRes.isSuccess) {
            RootShell.exec("sha256sum ${RootShell.shellQuote(nvramBinPath)}", logToConsole = false)
                .stdout.trim().split(Regex("\\s+")).firstOrNull() ?: ""
        } else ""

        val deviceName = RootShell.exec("getprop ro.product.device", logToConsole = false).stdout.trim()
        val manifest = JSONObject().apply {
            put("timestamp", ts)
            put("device", deviceName)
            put("nvram_bin_ok", ddRes.isSuccess)
            put("nvram_bin_sha256", nvramSha)
            put("copied_dirs", copiedDirs.joinToString(","))
            put("read_only_snapshot", true)
        }.toString(2)

        val manifestPath = "$outDir/manifest.json"
        RootShell.exec(
            "cat <<'EOF' > ${RootShell.shellQuote(manifestPath)}\n$manifest\nEOF\nsync",
            logToConsole = false
        )

        var winNote = ""
        if (copyToWindowsIfMounted) {
            val winInfo = partitionManager.discoverPartitions().firstOrNull { it.type == PartitionType.WINDOWS }
            if (winInfo != null && winInfo.isMounted && !winInfo.isReadOnly) {
                onProgress("Копирование снимка в Windows…")
                val winDst = "${PartitionType.WINDOWS.mountPoint}/ProgramData/MT6899Modem/nvram_snapshot/$ts"
                val copyRes = RootShell.exec(
                    "mkdir -p ${RootShell.shellQuote(winDst)} && cp -r $qOut/. ${RootShell.shellQuote(winDst)}/ && sync"
                )
                winNote = if (copyRes.isSuccess) {
                    "\nСкопировано в Windows: C:\\ProgramData\\MT6899Modem\\nvram_snapshot\\$ts"
                } else {
                    "\nНе удалось скопировать в Windows: ${copyRes.combined}"
                }
            } else {
                winNote = "\nWindows не смонтирован в RW — снимок сохранён только в Android."
            }
        }

        return Result.success(
            "Снимок NVRAM создан (только чтение): $outDir\n" +
                "Каталоги: ${copiedDirs.joinToString(", ").ifBlank { "нет" }}\n" +
                "nvram.bin: ${if (ddRes.isSuccess) "OK (${nvramSha.take(12)}…)" else "ошибка"}" +
                winNote
        )
    }
}
