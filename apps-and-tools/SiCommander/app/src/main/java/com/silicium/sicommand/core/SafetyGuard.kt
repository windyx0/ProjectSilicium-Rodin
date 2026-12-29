package com.silicium.sicommand.core

/**
 * Hard safety guards protecting critical POCO X7 Pro (rodin) partitions
 * from accidental writes or corruption.
 */
object SafetyGuard {

    const val ALLOWED_UEFI_TARGET = "/dev/block/by-name/boot_b"

    val FORBIDDEN_WRITE_NAMES: Set<String> = setOf(
        "userdata",
        "sdc92",
        "boot_a",
        "sdc38",
        "persist",
        "nvram",
        "nvdata",
        "nvcfg",
        "protect1",
        "protect2",
        "proinfo",
        "seccfg",
        "efuse",
        "preloader_raw_a",
        "preloader_raw_b",
        "lk_a",
        "lk_b",
        "super",
        "misc",
        "para",
        "vbmeta_a",
        "vbmeta_b"
    )

    fun isForbiddenPartitionPath(path: String): Boolean {
        val normalized = path.trim().replace('\\', '/').lowercase()
        if (normalized.isEmpty()) return true
        val segments = normalized.split('/').filter { it.isNotEmpty() }
        return segments.any { it in FORBIDDEN_WRITE_NAMES }
    }

    /**
     * Only allows flashing UEFI to /dev/block/by-name/boot_b when currently booted
     * in Android Slot A ("_a"), ensuring boot_a and the active slot are never touched.
     */
    fun validateFlashTarget(targetPath: String, currentSlotSuffix: String): Result<Unit> {
        val trimmedTarget = targetPath.trim().replace('\\', '/')
        val normalizedSlot = currentSlotSuffix.trim().lowercase()

        if (normalizedSlot != "_a") {
            return Result.failure(
                SecurityException(
                    "Запись разрешена только при загрузке в Slot A (_a). Текущий слот: '${currentSlotSuffix.ifBlank { "неизвестно" }}'."
                )
            )
        }

        if (trimmedTarget != ALLOWED_UEFI_TARGET) {
            return Result.failure(
                SecurityException(
                    "Разрешённый целевой раздел — только $ALLOWED_UEFI_TARGET (получено: '$trimmedTarget')."
                )
            )
        }

        if (isForbiddenPartitionPath(trimmedTarget)) {
            return Result.failure(
                SecurityException("Целевой раздел '$trimmedTarget' находится в чёрном списке безопасности.")
            )
        }

        return Result.success(Unit)
    }

    fun validateResolvedBlockTarget(resolvedPath: String): Result<Unit> {
        if (isForbiddenPartitionPath(resolvedPath)) {
            return Result.failure(
                SecurityException("Раздел указывает на защищённый блок: '$resolvedPath'.")
            )
        }
        return Result.success(Unit)
    }
}
