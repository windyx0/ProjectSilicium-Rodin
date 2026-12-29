package com.silicium.sicommand.core

import java.io.File
import java.io.FileInputStream
import java.io.InputStream
import java.security.MessageDigest

enum class BootImageKind(val label: String) {
    SILICIUM_UEFI("Project Silicium UEFI"),
    ANDROID_KERNEL("Android Kernel"),
    EMPTY_OR_UNKNOWN("Неизвестно / Пусто")
}

data class BootImageInfo(
    val kind: BootImageKind,
    val headerVersion: Long,
    val kernelSize: Long,
    val ramdiskSize: Long,
    val osVersion: Long,
    val hasLz4Legacy: Boolean,
    val hasArm64MzHeader: Boolean,
    val sha256Short: String
)

/**
 * Pure-Kotlin parser for Android Boot Image v4 headers used on MT6899 (rodin).
 * Distinguishes Project Silicium UEFI images (Mu-rodin.img) from Android kernels.
 */
object BootImageInspector {

    const val HEADER_READ_SIZE = 4128
    private const val PAGE_SIZE = 4096
    private const val MIN_UEFI_KERNEL_SIZE = 100_000L
    private const val MAX_UEFI_KERNEL_SIZE = 8_000_000L
    private const val ANDROID_KERNEL_MIN_SIZE = 8_000_000L

    private val ANDROID_MAGIC = byteArrayOf(
        'A'.code.toByte(), 'N'.code.toByte(), 'D'.code.toByte(), 'R'.code.toByte(),
        'O'.code.toByte(), 'I'.code.toByte(), 'D'.code.toByte(), '!'.code.toByte()
    )

    // MediaTek LK expects LZ4 legacy frame magic 0x184C2102 (little-endian: 02 21 4C 18)
    private val LZ4_LEGACY_MAGIC = byteArrayOf(
        0x02.toByte(), 0x21.toByte(), 0x4C.toByte(), 0x18.toByte()
    )

    fun inspect(bytes: ByteArray, sha256ShortOverride: String? = null): BootImageInfo {
        val shaShort = sha256ShortOverride ?: sha256Hex(bytes).take(12)

        if (bytes.size < 48 || !matchesAt(bytes, 0, ANDROID_MAGIC)) {
            return BootImageInfo(
                kind = BootImageKind.EMPTY_OR_UNKNOWN,
                headerVersion = 0L,
                kernelSize = 0L,
                ramdiskSize = 0L,
                osVersion = 0L,
                hasLz4Legacy = false,
                hasArm64MzHeader = false,
                sha256Short = shaShort
            )
        }

        val kernelSize = readLeUInt32(bytes, 8)
        val ramdiskSize = readLeUInt32(bytes, 12)
        val osVersion = readLeUInt32(bytes, 16)
        val headerVersion = readLeUInt32(bytes, 40)

        val hasLz4Legacy = bytes.size >= PAGE_SIZE + 4 &&
            matchesAt(bytes, PAGE_SIZE, LZ4_LEGACY_MAGIC)

        // Android ARM64 LZ4-compressed kernel headers expose PE "MZ" right after block size+literal token
        val hasArm64MzHeader = bytes.size >= PAGE_SIZE + 11 &&
            bytes[PAGE_SIZE + 9] == 0x4D.toByte() &&
            bytes[PAGE_SIZE + 10] == 0x5A.toByte()

        val kind = when {
            headerVersion == 4L &&
                kernelSize in MIN_UEFI_KERNEL_SIZE..MAX_UEFI_KERNEL_SIZE &&
                osVersion == 0L &&
                ramdiskSize == 0L &&
                hasLz4Legacy &&
                !hasArm64MzHeader -> BootImageKind.SILICIUM_UEFI

            kernelSize >= ANDROID_KERNEL_MIN_SIZE ||
                osVersion != 0L ||
                ramdiskSize > 0L ||
                hasArm64MzHeader -> BootImageKind.ANDROID_KERNEL

            else -> BootImageKind.EMPTY_OR_UNKNOWN
        }

        return BootImageInfo(
            kind = kind,
            headerVersion = headerVersion,
            kernelSize = kernelSize,
            ramdiskSize = ramdiskSize,
            osVersion = osVersion,
            hasLz4Legacy = hasLz4Legacy,
            hasArm64MzHeader = hasArm64MzHeader,
            sha256Short = shaShort
        )
    }

    fun inspect(file: File): BootImageInfo {
        val header = ByteArray(HEADER_READ_SIZE)
        var readTotal = 0
        FileInputStream(file).use { fis ->
            while (readTotal < header.size) {
                val n = fis.read(header, readTotal, header.size - readTotal)
                if (n <= 0) break
                readTotal += n
            }
        }
        val slice = if (readTotal == header.size) header else header.copyOf(readTotal)
        val fileHash = sha256Hex(file).take(12)
        return inspect(slice, sha256ShortOverride = fileHash)
    }

    fun inspectStream(inputStream: InputStream): BootImageInfo {
        val header = ByteArray(HEADER_READ_SIZE)
        var readTotal = 0
        while (readTotal < header.size) {
            val n = inputStream.read(header, readTotal, header.size - readTotal)
            if (n <= 0) break
            readTotal += n
        }
        val slice = if (readTotal == header.size) header else header.copyOf(readTotal)
        return inspect(slice)
    }

    fun isPeEfiFile(file: File): Boolean {
        if (!file.exists() || file.length() < 64) return false
        FileInputStream(file).use { fis ->
            val b0 = fis.read()
            val b1 = fis.read()
            return b0 == 0x4D && b1 == 0x5A // 'M', 'Z'
        }
    }

    fun sha256Hex(bytes: ByteArray): String {
        val md = MessageDigest.getInstance("SHA-256")
        return md.digest(bytes).joinToString("") { "%02x".format(it) }
    }

    fun sha256Hex(file: File): String {
        val md = MessageDigest.getInstance("SHA-256")
        FileInputStream(file).use { fis ->
            val buf = ByteArray(64 * 1024)
            while (true) {
                val n = fis.read(buf)
                if (n <= 0) break
                md.update(buf, 0, n)
            }
        }
        return md.digest().joinToString("") { "%02x".format(it) }
    }

    private fun matchesAt(data: ByteArray, offset: Int, pattern: ByteArray): Boolean {
        if (offset + pattern.size > data.size) return false
        for (i in pattern.indices) {
            if (data[offset + i] != pattern[i]) return false
        }
        return true
    }

    private fun readLeUInt32(data: ByteArray, offset: Int): Long {
        val b0 = data[offset].toLong() and 0xFFL
        val b1 = data[offset + 1].toLong() and 0xFFL
        val b2 = data[offset + 2].toLong() and 0xFFL
        val b3 = data[offset + 3].toLong() and 0xFFL
        return b0 or (b1 shl 8) or (b2 shl 16) or (b3 shl 24)
    }
}
