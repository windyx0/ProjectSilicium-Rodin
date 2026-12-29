package com.silicium.sicommand.core

import android.content.Context
import android.net.Uri
import java.io.File
import java.io.FileOutputStream

enum class PartitionType(
    val displayName: String,
    val fsLabel: String,
    val mountPoint: String,
    val byNameCandidates: List<String>,
    val fallbackBlockPath: String,
    val expectedFs: String
) {
    ESP(
        displayName = "EFI System (ESP)",
        fsLabel = "FAT32",
        mountPoint = "/mnt/sicommander/esp",
        byNameCandidates = listOf("esp", "ESP"),
        fallbackBlockPath = "/dev/block/sdc94",
        expectedFs = "vfat"
    ),
    WINDOWS(
        displayName = "Windows 11 ARM64",
        fsLabel = "NTFS",
        mountPoint = "/mnt/sicommander/windows",
        byNameCandidates = listOf("windows", "win"),
        fallbackBlockPath = "/dev/block/sdc96",
        expectedFs = "ntfs"
    ),
    UBUNTU(
        displayName = "Ubuntu ARM64",
        fsLabel = "EXT4",
        mountPoint = "/mnt/sicommander/ubuntu",
        byNameCandidates = listOf("ubuntu"),
        fallbackBlockPath = "/dev/block/sdc95",
        expectedFs = "ext4"
    )
}

data class PartitionInfo(
    val type: PartitionType,
    val devicePath: String? = null,
    val detectedFs: String? = null,
    val isMounted: Boolean = false,
    val isReadOnly: Boolean = false,
    val mountMethod: String? = null,
    val totalMb: Long? = null,
    val freeMb: Long? = null
)

/**
 * Discovers, mounts, unmounts, and copies files to ESP / Windows / Ubuntu partitions.
 * Uses bundled libntfs3g.so inside the APK (with system fallbacks) and runs in global
 * mount namespace via RootShell (`su -M -c`).
 * Strictly ignores and refuses to touch userdata (sdc92).
 */
class PartitionManager(
    private val context: Context
) {

    private val chrootWindowsMount = "/mnt/sicommander/ubuntu/mnt/windows"
    private val tmpBundledNtfs3g = "/data/local/tmp/sicommand_ntfs3g"

    suspend fun discoverPartitions(): List<PartitionInfo> {
        val mountsText = RootShell.exec("cat /proc/mounts", logToConsole = false).stdout
        val dfText = RootShell.exec("df -k", logToConsole = false).stdout

        return PartitionType.values().map { type ->
            val device = findDeviceFor(type)
            val detectedFs = if (device != null) detectFsType(device) else null

            val mountLine = mountsText.lineSequence().firstOrNull { line ->
                val parts = line.split(' ')
                parts.size >= 4 && parts[1] == type.mountPoint
            }
            val isMounted = mountLine != null
            val mountParts = mountLine?.split(' ')
            val fsUsed = mountParts?.getOrNull(2)
            val opts = mountParts?.getOrNull(3) ?: ""
            val isRo = opts.split(',').contains("ro")

            val (totalMb, freeMb) = if (isMounted) parseDfFor(dfText, type.mountPoint) else Pair(null, null)

            PartitionInfo(
                type = type,
                devicePath = device,
                detectedFs = detectedFs ?: fsUsed,
                isMounted = isMounted,
                isReadOnly = isRo,
                mountMethod = if (isMounted) fsUsed else null,
                totalMb = totalMb,
                freeMb = freeMb
            )
        }
    }

    suspend fun mountPartition(type: PartitionType, readOnly: Boolean): Result<String> {
        if (isPathMounted(type.mountPoint)) {
            return Result.success("${type.displayName} уже смонтирован в ${type.mountPoint}")
        }

        val device = findDeviceFor(type)
            ?: return Result.failure(IllegalStateException("Раздел ${type.displayName} не найден."))

        val resolved = resolveRealPath(device)
        val guard = SafetyGuard.validateResolvedBlockTarget(resolved)
        if (guard.isFailure) {
            return Result.failure(guard.exceptionOrNull()!!)
        }

        val mode = if (readOnly) "ro" else "rw"
        val qDev = RootShell.shellQuote(device)
        val qMnt = RootShell.shellQuote(type.mountPoint)

        RootShell.exec("mkdir -p $qMnt", logToConsole = false)

        return when (type) {
            PartitionType.ESP -> {
                val res = RootShell.exec("mount -t vfat -o $mode,umask=000 $qDev $qMnt")
                if (res.isSuccess && isPathMounted(type.mountPoint)) {
                    Result.success("ESP смонтирован ($mode) в ${type.mountPoint}")
                } else {
                    Result.failure(
                        IllegalStateException(
                            "Не удалось смонтировать ESP (rc=${res.exitCode}): ${res.combined.ifBlank { "точка монтирования не появилась в /proc/mounts" }}"
                        )
                    )
                }
            }

            PartitionType.UBUNTU -> {
                val res = RootShell.exec("mount -t ext4 -o $mode $qDev $qMnt")
                if (res.isSuccess && isPathMounted(type.mountPoint)) {
                    Result.success("Ubuntu смонтирован ($mode) в ${type.mountPoint}")
                } else {
                    Result.failure(
                        IllegalStateException(
                            "Не удалось смонтировать Ubuntu (rc=${res.exitCode}): ${res.combined.ifBlank { "точка монтирования не появилась в /proc/mounts" }}"
                        )
                    )
                }
            }

            PartitionType.WINDOWS -> mountWindowsSmart(device, resolved, mode)
        }
    }

    private suspend fun resolveNtfs3gBinary(): Pair<String, String>? {
        // 1. Prefer bundled libntfs3g.so shipped inside APK jniLibs/arm64-v8a
        val bundled = File(context.applicationInfo.nativeLibraryDir, "libntfs3g.so")
        val bundledPath = bundled.absolutePath
        if (bundled.exists()) {
            val qBundled = RootShell.shellQuote(bundledPath)
            val directTest = RootShell.exec("$qBundled --version </dev/null >/dev/null 2>&1", logToConsole = false)
            if (directTest.isSuccess) {
                return bundledPath to "встроенный ntfs-3g"
            }

            // Fallback copy to /data/local/tmp in case nativeLibraryDir is blocked by noexec/SELinux
            val qTmp = RootShell.shellQuote(tmpBundledNtfs3g)
            val copyCmd = "cp $qBundled $qTmp && chmod 755 $qTmp && $qTmp --version </dev/null >/dev/null 2>&1"
            if (RootShell.exec(copyCmd, logToConsole = false).isSuccess) {
                return tmpBundledNtfs3g to "встроенный ntfs-3g (tmp)"
            }
        }

        // 2. Fallback to system or manually placed binaries
        val whichNtfs = RootShell.exec("which ntfs-3g 2>/dev/null", logToConsole = false).stdout.trim()
        val whichMountNtfs = RootShell.exec("which mount.ntfs 2>/dev/null", logToConsole = false).stdout.trim()
        val candidates = listOf(
            "/system_ext/bin/ntfs-3g" to "системный /system_ext/bin/ntfs-3g",
            "/system/bin/ntfs-3g" to "системный /system/bin/ntfs-3g",
            whichNtfs to "системный $whichNtfs",
            whichMountNtfs to "системный $whichMountNtfs",
            "/data/local/tmp/ntfs-3g" to "/data/local/tmp/ntfs-3g"
        )
        for ((path, label) in candidates) {
            if (path.isBlank()) continue
            val qPath = RootShell.shellQuote(path)
            if (RootShell.exec("test -x $qPath && $qPath --version </dev/null >/dev/null 2>&1", logToConsole = false).isSuccess) {
                return path to label
            }
        }
        return null
    }

    private suspend fun cleanupOrphanedNtfs3gForWindows(devicePath: String, resolvedPath: String) {
        val devBase = devicePath.substringAfterLast('/')
        val resBase = resolvedPath.substringAfterLast('/')
        val cmd = """
            for pid in $(ps -eo pid,args 2>/dev/null | grep -i 'ntfs-3g' | grep -v grep | grep -E "sicommander/windows|$devBase|$resBase" | awk '{print $1}'); do
              nsenter -t "${'$'}pid" -m -- umount /mnt/sicommander/windows 2>/dev/null || nsenter -t "${'$'}pid" -m -- umount -l /mnt/sicommander/windows 2>/dev/null || true
              kill "${'$'}pid" 2>/dev/null || true
            done
            sleep 0.3
        """.trimIndent()
        RootShell.exec(cmd, logToConsole = false)
    }

    private suspend fun mountWindowsSmart(device: String, resolved: String, mode: String): Result<String> {
        val qDev = RootShell.shellQuote(device)
        val qMnt = RootShell.shellQuote(PartitionType.WINDOWS.mountPoint)
        val attemptErrors = mutableListOf<String>()

        if (!isPathMounted(PartitionType.WINDOWS.mountPoint)) {
            cleanupOrphanedNtfs3gForWindows(device, resolved)
        }

        // Strategy 1: Kernel ntfs3 driver (if built into kernel)
        val fsCheck = RootShell.exec("grep -qw ntfs3 /proc/filesystems", logToConsole = false)
        if (fsCheck.isSuccess) {
            val res = RootShell.exec(
                "mount -t ntfs3 -o $mode,uid=0,gid=0,fmask=0000,dmask=0000 $qDev $qMnt"
            )
            if (res.isSuccess && isPathMounted(PartitionType.WINDOWS.mountPoint)) {
                return Result.success("Windows смонтирован через ntfs3 ($mode)")
            }
            attemptErrors.add("ntfs3 (rc=${res.exitCode}): ${res.combined.ifBlank { "не появилось в /proc/mounts" }}")
        }

        // Strategy 2: Bundled libntfs3g.so or system ntfs-3g (pipe-safe daemon invocation)
        val ntfsBin = resolveNtfs3gBinary()
        if (ntfsBin != null) {
            val (binPath, label) = ntfsBin
            val qBin = RootShell.shellQuote(binPath)
            val opts = if (mode == "ro") "ro,umask=000" else "rw,umask=000,big_writes,noatime"
            val cmd = """
                errf=/data/local/tmp/.sicommand_ntfs_err
                rm -f "${'$'}errf"
                $qBin -o $opts $qDev $qMnt </dev/null >"${'$'}errf" 2>&1
                rc=${'$'}?
                cat "${'$'}errf" 2>/dev/null
                rm -f "${'$'}errf"
                exit ${'$'}rc
            """.trimIndent()
            val res = RootShell.exec(cmd)
            if (res.isSuccess && isPathMounted(PartitionType.WINDOWS.mountPoint)) {
                return Result.success("Windows смонтирован через $label ($mode)")
            }
            val rawErr = res.combined.ifBlank { "не появилось в /proc/mounts" }
            val hint = if (mode == "rw" && (
                    rawErr.contains("hibernat", ignoreCase = true) ||
                        rawErr.contains("unsafe state", ignoreCase = true) ||
                        rawErr.contains("unclean", ignoreCase = true)
                    )
            ) {
                "\nПодсказка: Windows в гибернации / Fast Startup — откройте в RO или полностью выключите Windows."
            } else ""
            attemptErrors.add("$label (rc=${res.exitCode}): $rawErr$hint")
        } else {
            attemptErrors.add("ntfs-3g не найден (ни встроенный libntfs3g.so, ни системный)")
        }

        // Strategy 3: Ubuntu chroot ntfs-3g fallback (only if no direct ntfs-3g worked)
        if (ntfsBin == null) {
            val ubuntuDev = findDeviceFor(PartitionType.UBUNTU)
            if (ubuntuDev != null) {
                val ubuntuMounted = isPathMounted(PartitionType.UBUNTU.mountPoint)
                if (!ubuntuMounted) {
                    val mntRes = mountPartition(PartitionType.UBUNTU, readOnly = true)
                    if (mntRes.isFailure) {
                        attemptErrors.add("Ubuntu chroot: ${mntRes.exceptionOrNull()?.message}")
                    }
                }
                if (isPathMounted(PartitionType.UBUNTU.mountPoint)) {
                    val chrootNtfs = listOf("/bin/ntfs-3g", "/usr/bin/ntfs-3g").firstOrNull { bin ->
                        RootShell.exec(
                            "test -x ${RootShell.shellQuote(PartitionType.UBUNTU.mountPoint + bin)}",
                            logToConsole = false
                        ).isSuccess
                    }
                    if (chrootNtfs != null) {
                        val qUbuntu = RootShell.shellQuote(PartitionType.UBUNTU.mountPoint)
                        val qChrootWin = RootShell.shellQuote(chrootWindowsMount)
                        val setupCmd = "mkdir -p $qChrootWin && " +
                            "mount --bind /dev $qUbuntu/dev 2>/dev/null || true; " +
                            "mount --bind /proc $qUbuntu/proc 2>/dev/null || true; " +
                            "chroot $qUbuntu $chrootNtfs -o $mode,umask=000 $qDev /mnt/windows </dev/null >/data/local/tmp/.sicommand_ntfs_err 2>&1 && " +
                            "mount --bind $qChrootWin $qMnt; rc=$?; cat /data/local/tmp/.sicommand_ntfs_err 2>/dev/null; rm -f /data/local/tmp/.sicommand_ntfs_err; exit ${'$'}rc"
                        val res = RootShell.exec(setupCmd)
                        if (res.isSuccess && isPathMounted(PartitionType.WINDOWS.mountPoint)) {
                            return Result.success("Windows смонтирован через Ubuntu chroot ntfs-3g ($mode)")
                        }
                        attemptErrors.add("Ubuntu chroot ntfs-3g (rc=${res.exitCode}): ${res.combined}")
                    }
                }
            }
        }

        return Result.failure(
            IllegalStateException("Не удалось смонтировать NTFS:\n${attemptErrors.joinToString("\n")}")
        )
    }

    suspend fun unmountPartition(type: PartitionType): Result<String> {
        val qMnt = RootShell.shellQuote(type.mountPoint)
        if (!isPathMounted(type.mountPoint)) {
            if (type == PartitionType.WINDOWS) {
                val dev = findDeviceFor(PartitionType.WINDOWS)
                if (dev != null) cleanupOrphanedNtfs3gForWindows(dev, resolveRealPath(dev))
            }
            return Result.success("${type.displayName} уже размонтирован")
        }

        RootShell.exec("sync", logToConsole = false)
        val res = RootShell.exec("umount $qMnt")
        if (res.isSuccess) {
            cleanupChrootIfNeeded(type)
            return Result.success("${type.displayName} размонтирован")
        }

        val lazyRes = RootShell.exec("umount -l $qMnt")
        return if (lazyRes.isSuccess) {
            cleanupChrootIfNeeded(type)
            Result.success("${type.displayName} размонтирован (lazy — был занят)")
        } else {
            Result.failure(IllegalStateException("Ошибка размонтирования ${type.displayName}: ${lazyRes.combined}"))
        }
    }

    private suspend fun cleanupChrootIfNeeded(type: PartitionType) {
        if (type == PartitionType.WINDOWS) {
            if (isPathMounted(chrootWindowsMount)) {
                RootShell.exec("umount ${RootShell.shellQuote(chrootWindowsMount)} 2>/dev/null || true", logToConsole = false)
            }
            val dev = findDeviceFor(PartitionType.WINDOWS)
            if (dev != null) cleanupOrphanedNtfs3gForWindows(dev, resolveRealPath(dev))
        }
    }

    suspend fun unmountAll(): Result<String> {
        val errors = mutableListOf<String>()
        listOf(PartitionType.WINDOWS, PartitionType.ESP, PartitionType.UBUNTU).forEach { type ->
            val r = unmountPartition(type)
            if (r.isFailure) errors.add(r.exceptionOrNull()?.message ?: type.displayName)
        }
        return if (errors.isEmpty()) {
            Result.success("Все разделы размонтированы")
        } else {
            Result.failure(IllegalStateException(errors.joinToString("\n")))
        }
    }

    suspend fun listDirectory(path: String): Result<List<String>> {
        val res = RootShell.exec("ls -la ${RootShell.shellQuote(path)}", logToConsole = false)
        if (!res.isSuccess) {
            return Result.failure(IllegalStateException(res.combined.ifBlank { "Не удалось прочитать каталог" }))
        }
        return Result.success(res.stdout.lines().filter { it.isNotBlank() })
    }

    suspend fun copyToWindowsInbox(
        context: Context,
        uri: Uri,
        displayName: String
    ): Result<String> {
        val safeName = displayName.replace(Regex("[^a-zA-Z0-9._ -]"), "_").ifBlank { "file.bin" }
        val tempFile = File(context.cacheDir, "inbox_tmp_$safeName")
        return try {
            context.contentResolver.openInputStream(uri)?.use { input ->
                FileOutputStream(tempFile).use { output -> input.copyTo(output) }
            } ?: return Result.failure(IllegalStateException("Не удалось открыть выбранный файл"))

            val winInfo = discoverPartitions().first { it.type == PartitionType.WINDOWS }
            if (!winInfo.isMounted || winInfo.isReadOnly) {
                if (winInfo.isMounted) unmountPartition(PartitionType.WINDOWS)
                val mnt = mountPartition(PartitionType.WINDOWS, readOnly = false)
                if (mnt.isFailure) return mnt
            }

            val inboxDir = "${PartitionType.WINDOWS.mountPoint}/SiCommander_Inbox"
            val dst = "$inboxDir/$safeName"
            val cmd = "mkdir -p ${RootShell.shellQuote(inboxDir)} && " +
                "cp ${RootShell.shellQuote(tempFile.absolutePath)} ${RootShell.shellQuote(dst)} && sync"
            val res = RootShell.exec(cmd)
            if (res.isSuccess) {
                Result.success("Скопировано в C:\\SiCommander_Inbox\\$safeName")
            } else {
                Result.failure(IllegalStateException("Ошибка копирования: ${res.combined}"))
            }
        } finally {
            tempFile.delete()
        }
    }

    suspend fun updateBootManagerEfi(context: Context, uri: Uri): Result<String> {
        val tempFile = File(context.cacheDir, "bootaa64_new.efi")
        return try {
            context.contentResolver.openInputStream(uri)?.use { input ->
                FileOutputStream(tempFile).use { output -> input.copyTo(output) }
            } ?: return Result.failure(IllegalStateException("Не удалось открыть .efi файл"))

            if (!BootImageInspector.isPeEfiFile(tempFile)) {
                return Result.failure(
                    IllegalArgumentException("Файл не является корректным PE/EFI образом (нет сигнатуры MZ).")
                )
            }

            val espInfo = discoverPartitions().first { it.type == PartitionType.ESP }
            if (!espInfo.isMounted || espInfo.isReadOnly) {
                if (espInfo.isMounted) unmountPartition(PartitionType.ESP)
                val mnt = mountPartition(PartitionType.ESP, readOnly = false)
                if (mnt.isFailure) return mnt
            }

            val bootDir = "${PartitionType.ESP.mountPoint}/EFI/Boot"
            val target = "$bootDir/BOOTAA64.EFI"
            val bak = "$bootDir/BOOTAA64.EFI.bak"
            val prevBak = "$bootDir/BOOTAA64.EFI.prev.bak"

            val cmd = "mkdir -p ${RootShell.shellQuote(bootDir)} && " +
                "if [ -f ${RootShell.shellQuote(target)} ]; then " +
                "  if [ ! -f ${RootShell.shellQuote(bak)} ]; then " +
                "    cp ${RootShell.shellQuote(target)} ${RootShell.shellQuote(bak)}; " +
                "  else " +
                "    cp ${RootShell.shellQuote(target)} ${RootShell.shellQuote(prevBak)}; " +
                "  fi; " +
                "fi && " +
                "cp ${RootShell.shellQuote(tempFile.absolutePath)} ${RootShell.shellQuote(target)} && sync"

            val res = RootShell.exec(cmd)
            if (res.isSuccess) {
                Result.success("BOOTAA64.EFI обновлён на ESP (старый файл сохранён в .bak).")
            } else {
                Result.failure(IllegalStateException("Ошибка обновления BOOTAA64.EFI: ${res.combined}"))
            }
        } finally {
            tempFile.delete()
        }
    }

    private suspend fun findDeviceFor(type: PartitionType): String? {
        for (name in type.byNameCandidates) {
            val candidate = "/dev/block/by-name/$name"
            val check = RootShell.exec("test -e ${RootShell.shellQuote(candidate)}", logToConsole = false)
            if (check.isSuccess) {
                val resolved = resolveRealPath(candidate)
                if (!SafetyGuard.isForbiddenPartitionPath(resolved)) {
                    return candidate
                }
            }
        }

        val fb = type.fallbackBlockPath
        if (RootShell.exec("test -b ${RootShell.shellQuote(fb)}", logToConsole = false).isSuccess) {
            val resolved = resolveRealPath(fb)
            if (!SafetyGuard.isForbiddenPartitionPath(resolved)) {
                val fs = detectFsType(fb)
                if (fs != null && fs.equals(type.expectedFs, ignoreCase = true)) {
                    return fb
                }
            }
        }
        return null
    }

    private suspend fun detectFsType(device: String): String? {
        val out = RootShell.exec("blkid -s TYPE -o value ${RootShell.shellQuote(device)} 2>/dev/null", logToConsole = false).stdout.trim()
        if (out.isNotBlank()) return out
        val full = RootShell.exec("blkid ${RootShell.shellQuote(device)} 2>/dev/null", logToConsole = false).stdout
        val match = Regex("""TYPE="([^"]+)"""").find(full)
        return match?.groupValues?.get(1)
    }

    private suspend fun resolveRealPath(path: String): String {
        val out = RootShell.exec("readlink -f ${RootShell.shellQuote(path)} 2>/dev/null", logToConsole = false).stdout.trim()
        return out.ifBlank { path }
    }

    private suspend fun isPathMounted(mountPoint: String): Boolean {
        val mounts = RootShell.exec("cat /proc/mounts", logToConsole = false).stdout
        return mounts.lineSequence().any { line ->
            val parts = line.split(' ')
            parts.size >= 2 && parts[1] == mountPoint
        }
    }

    private fun parseDfFor(dfText: String, mountPoint: String): Pair<Long?, Long?> {
        val line = dfText.lineSequence().firstOrNull { it.trimEnd().endsWith(" $mountPoint") }
            ?: return Pair(null, null)
        val cols = line.trim().split(Regex("\\s+"))
        if (cols.size < 4) return Pair(null, null)
        val totalKb = cols[1].toLongOrNull() ?: return Pair(null, null)
        val availKb = cols[3].toLongOrNull() ?: return Pair(null, null)
        return Pair(totalKb / 1024L, availKb / 1024L)
    }
}
