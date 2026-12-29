package com.silicium.sicommand.core

/**
 * Controls A/B boot slot switching for POCO X7 Pro (rodin / Fenrir LK).
 * Switches active slot to B (1) via IBootControl AIDL binder call first,
 * falling back to bootctl if needed.
 */
object SlotController {

    private const val SWITCH_SLOT_B_BINDER_CMD =
        "service call android.hardware.boot.IBootControl/default 9 i32 1"
    private const val SWITCH_SLOT_B_BOOTCTL_CMD =
        "bootctl set-active-boot-slot 1"

    suspend fun switchToSlotB(
        reboot: Boolean,
        autoUnmountFirst: Boolean,
        partitionManager: PartitionManager
    ): Result<String> {
        if (autoUnmountFirst) {
            partitionManager.unmountAll()
            RootShell.exec("sync", logToConsole = true)
        }

        val binderRes = RootShell.exec(SWITCH_SLOT_B_BINDER_CMD, logToConsole = true)
        val binderOk = binderRes.isSuccess &&
            binderRes.stdout.contains("Parcel(") &&
            !binderRes.combined.contains("Error", ignoreCase = true) &&
            !binderRes.combined.contains("Exception", ignoreCase = true)

        val methodUsed = if (binderOk) {
            "IBootControl binder"
        } else {
            val bootctlRes = RootShell.exec(SWITCH_SLOT_B_BOOTCTL_CMD, logToConsole = true)
            if (!bootctlRes.isSuccess) {
                return Result.failure(
                    IllegalStateException(
                        "Не удалось переключить слот на B.\n" +
                            "IBootControl: ${binderRes.combined}\n" +
                            "bootctl: ${bootctlRes.combined}"
                    )
                )
            }
            "bootctl"
        }

        if (reboot) {
            RootShell.exec("sync; svc power reboot || reboot", logToConsole = true)
            return Result.success("Активный слот переключён на B ($methodUsed). Выполняется перезагрузка в Windows 11…")
        }

        return Result.success("Активный слот переключён на B ($methodUsed). Без перезагрузки.")
    }

    suspend fun rebootToRecovery(): Result<String> {
        val res = RootShell.exec("sync; svc power reboot recovery || reboot recovery", logToConsole = true)
        return if (res.isSuccess) {
            Result.success("Перезагрузка в Recovery…")
        } else {
            Result.failure(IllegalStateException("Ошибка перезагрузки в Recovery: ${res.combined}"))
        }
    }

    suspend fun rebootToFastboot(): Result<String> {
        val res = RootShell.exec("sync; svc power reboot bootloader || reboot bootloader", logToConsole = true)
        return if (res.isSuccess) {
            Result.success("Перезагрузка в Fastboot / Bootloader…")
        } else {
            Result.failure(IllegalStateException("Ошибка перезагрузки в Fastboot: ${res.combined}"))
        }
    }
}
