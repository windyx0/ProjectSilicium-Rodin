package com.silicium.sicommand

import com.silicium.sicommand.core.BootImageInspector
import com.silicium.sicommand.core.BootImageKind
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class BootImageInspectorTest {

    private fun buildBootHeader(
        magic: String = "ANDROID!",
        kernelSize: Long,
        ramdiskSize: Long = 0L,
        osVersion: Long = 0L,
        headerVersion: Long = 4L,
        page1Bytes: ByteArray = ByteArray(16)
    ): ByteArray {
        val data = ByteArray(BootImageInspector.HEADER_READ_SIZE)
        val m = magic.toByteArray(Charsets.US_ASCII)
        System.arraycopy(m, 0, data, 0, minOf(m.size, 8))
        putLeUInt32(data, 8, kernelSize)
        putLeUInt32(data, 12, ramdiskSize)
        putLeUInt32(data, 16, osVersion)
        putLeUInt32(data, 40, headerVersion)
        System.arraycopy(page1Bytes, 0, data, 4096, minOf(page1Bytes.size, 32))
        return data
    }

    private fun putLeUInt32(buf: ByteArray, offset: Int, value: Long) {
        buf[offset] = (value and 0xFF).toByte()
        buf[offset + 1] = ((value shr 8) and 0xFF).toByte()
        buf[offset + 2] = ((value shr 16) and 0xFF).toByte()
        buf[offset + 3] = ((value shr 24) and 0xFF).toByte()
    }

    @Test
    fun syntheticSiliciumUefiIsDetected() {
        val page1 = byteArrayOf(
            0x02, 0x21, 0x4C, 0x18,
            0x0C, 0x48, 0x0D, 0x00,
            0xF4.toByte(), 0x55, 0xC2.toByte(), 0x03,
            0x00, 0x58, 0x03, 0x40
        )
        val bytes = buildBootHeader(
            kernelSize = 870_420L,
            ramdiskSize = 0L,
            osVersion = 0L,
            headerVersion = 4L,
            page1Bytes = page1
        )
        val info = BootImageInspector.inspect(bytes)
        assertEquals(BootImageKind.SILICIUM_UEFI, info.kind)
        assertTrue(info.hasLz4Legacy)
        assertFalse(info.hasArm64MzHeader)
        assertEquals(4L, info.headerVersion)
    }

    @Test
    fun syntheticAndroidKernelIsDetected() {
        val page1 = byteArrayOf(
            0x02, 0x21, 0x4C, 0x18,
            0xFA.toByte(), 0x73, 0x4A, 0x00,
            0x95.toByte(), 0x4D, 0x5A, 0x40,
            0xFA.toByte(), 0x19, 0xC8.toByte(), 0x77
        )
        val bytes = buildBootHeader(
            kernelSize = 18_733_441L,
            ramdiskSize = 0L,
            osVersion = 0L,
            headerVersion = 4L,
            page1Bytes = page1
        )
        val info = BootImageInspector.inspect(bytes)
        assertEquals(BootImageKind.ANDROID_KERNEL, info.kind)
        assertTrue(info.hasLz4Legacy)
        assertTrue(info.hasArm64MzHeader)
    }

    @Test
    fun garbageBytesReturnUnknown() {
        val info = BootImageInspector.inspect("NOT_A_BOOT_IMAGE_1234567890".toByteArray())
        assertEquals(BootImageKind.EMPTY_OR_UNKNOWN, info.kind)
        assertFalse(info.hasLz4Legacy)
    }

    @Test
    fun truncatedBytesReturnUnknown() {
        val info = BootImageInspector.inspect(ByteArray(12))
        assertEquals(BootImageKind.EMPTY_OR_UNKNOWN, info.kind)
    }

    @Test
    fun realRodinImagesClassifiedCorrectlyWhenPresent() {
        val uefiFile = File("D:\\Downloads\\ProjectSilicium\\Mu-rodin.img")
        if (uefiFile.exists()) {
            val info = BootImageInspector.inspect(uefiFile)
            assertEquals("Mu-rodin.img should be SILICIUM_UEFI", BootImageKind.SILICIUM_UEFI, info.kind)
            assertTrue(info.hasLz4Legacy)
            assertFalse(info.hasArm64MzHeader)
        }

        val androidFile = File("D:\\Downloads\\ProjectSilicium\\stock_boot.img")
        if (androidFile.exists()) {
            val info = BootImageInspector.inspect(androidFile)
            assertEquals("stock_boot.img should be ANDROID_KERNEL", BootImageKind.ANDROID_KERNEL, info.kind)
            assertTrue(info.hasArm64MzHeader)
        }
    }
}
