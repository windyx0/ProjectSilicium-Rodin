package com.silicium.sicommand

import com.silicium.sicommand.core.SafetyGuard
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class SafetyGuardTest {

    @Test
    fun allowsBootBWhenOnSlotA() {
        val res = SafetyGuard.validateFlashTarget("/dev/block/by-name/boot_b", "_a")
        assertTrue(res.isSuccess)
    }

    @Test
    fun blocksBootBWhenOnSlotB() {
        val res = SafetyGuard.validateFlashTarget("/dev/block/by-name/boot_b", "_b")
        assertTrue(res.isFailure)
    }

    @Test
    fun blocksBootBWhenSlotUnknown() {
        val res = SafetyGuard.validateFlashTarget("/dev/block/by-name/boot_b", "")
        assertTrue(res.isFailure)
    }

    @Test
    fun blocksCriticalPartitions() {
        val blockedTargets = listOf(
            "/dev/block/by-name/boot_a",
            "/dev/block/sdc38",
            "/dev/block/by-name/userdata",
            "/dev/block/sdc92",
            "/dev/block/by-name/nvram",
            "/dev/block/by-name/nvdata",
            "/dev/block/by-name/nvcfg",
            "/dev/block/by-name/protect1",
            "/dev/block/by-name/protect2",
            "/dev/block/by-name/misc",
            "/dev/block/by-name/super"
        )
        blockedTargets.forEach { target ->
            assertTrue("Should block $target", SafetyGuard.validateFlashTarget(target, "_a").isFailure)
            assertTrue("Should mark forbidden $target", SafetyGuard.isForbiddenPartitionPath(target))
        }
    }

    @Test
    fun permitsNonForbiddenDataPartitions() {
        assertFalse(SafetyGuard.isForbiddenPartitionPath("/dev/block/sdc94"))
        assertFalse(SafetyGuard.isForbiddenPartitionPath("/dev/block/sdc95"))
        assertFalse(SafetyGuard.isForbiddenPartitionPath("/dev/block/sdc96"))
    }
}
