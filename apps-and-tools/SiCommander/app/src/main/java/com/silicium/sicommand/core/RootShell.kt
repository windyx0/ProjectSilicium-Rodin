package com.silicium.sicommand.core

import android.util.Base64
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import java.io.ByteArrayOutputStream
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

data class ShellResult(
    val command: String,
    val exitCode: Int,
    val stdout: String,
    val stderr: String,
    val durationMs: Long
) {
    val isSuccess: Boolean get() = exitCode == 0
    val combined: String
        get() = buildString {
            if (stdout.isNotBlank()) append(stdout.trimEnd())
            if (stderr.isNotBlank()) {
                if (isNotEmpty()) append('\n')
                append(stderr.trimEnd())
            }
        }
}

data class ConsoleEntry(
    val id: Long,
    val timestamp: String,
    val command: String,
    val exitCode: Int,
    val output: String,
    val durationMs: Long
)

data class DeviceStatus(
    val hasRoot: Boolean = false,
    val rootManager: String = "Не обнаружен",
    val deviceCodename: String = "unknown",
    val model: String = "Unknown",
    val androidVersion: String = "?",
    val sdkInt: Int = 0,
    val kernelVersion: String = "?",
    val activeSlotSuffix: String = "?",
    val bootAInfo: BootImageInfo? = null,
    val bootBInfo: BootImageInfo? = null,
    val isRodin: Boolean = false
)

/**
 * Thread-safe root command executor with live observable console history.
 */
object RootShell {

    private const val MAX_CONSOLE_ENTRIES = 250
    private const val MAX_LOGGED_OUTPUT_CHARS = 4000
    private val mutex = Mutex()
    private var nextId = 1L

    @Volatile
    private var useMountMaster: Boolean? = null

    val isMountMasterActive: Boolean
        get() = useMountMaster == true

    private val _consoleEntries = MutableStateFlow<List<ConsoleEntry>>(emptyList())
    val consoleEntries: StateFlow<List<ConsoleEntry>> = _consoleEntries.asStateFlow()

    private fun buildSuProcess(command: String): Process {
        var mm = useMountMaster
        if (mm == null) {
            mm = try {
                val probe = ProcessBuilder("su", "-M", "-c", "id").start()
                val out = probe.inputStream.bufferedReader().use { it.readText() }
                val rc = probe.waitFor()
                rc == 0 && out.contains("uid=0")
            } catch (_: Exception) {
                false
            }
            useMountMaster = mm
        }
        return if (mm == true) {
            ProcessBuilder("su", "-M", "-c", command).start()
        } else {
            ProcessBuilder("su", "-c", command).start()
        }
    }

    fun shellQuote(value: String): String {
        return "'" + value.replace("'", "'\"'\"'") + "'"
    }

    fun clearConsole() {
        _consoleEntries.value = emptyList()
    }

    suspend fun exec(command: String, logToConsole: Boolean = true): ShellResult =
        withContext(Dispatchers.IO) {
            mutex.withLock {
                val startNs = System.nanoTime()
                val result = try {
                    val process = buildSuProcess(command)

                    val outStream = ByteArrayOutputStream()
                    val errStream = ByteArrayOutputStream()

                    val outThread = Thread {
                        process.inputStream.use { it.copyTo(outStream) }
                    }
                    val errThread = Thread {
                        process.errorStream.use { it.copyTo(errStream) }
                    }
                    outThread.start()
                    errThread.start()

                    val exitCode = process.waitFor()
                    outThread.join(5000)
                    errThread.join(5000)

                    val durationMs = (System.nanoTime() - startNs) / 1_000_000L
                    ShellResult(
                        command = command,
                        exitCode = exitCode,
                        stdout = outStream.toString(Charsets.UTF_8.name()),
                        stderr = errStream.toString(Charsets.UTF_8.name()),
                        durationMs = durationMs
                    )
                } catch (e: Exception) {
                    val durationMs = (System.nanoTime() - startNs) / 1_000_000L
                    ShellResult(
                        command = command,
                        exitCode = -1,
                        stdout = "",
                        stderr = e.message ?: e.javaClass.simpleName,
                        durationMs = durationMs
                    )
                }

                if (logToConsole) {
                    appendLog(result)
                }
                result
            }
        }

    private fun appendLog(result: ShellResult) {
        val ts = SimpleDateFormat("HH:mm:ss", Locale.US).format(Date())
        val raw = result.combined
        val trimmed = if (raw.length > MAX_LOGGED_OUTPUT_CHARS) {
            raw.take(MAX_LOGGED_OUTPUT_CHARS) + "\n… [обрезано]"
        } else {
            raw
        }
        val entry = ConsoleEntry(
            id = nextId++,
            timestamp = ts,
            command = result.command,
            exitCode = result.exitCode,
            output = trimmed,
            durationMs = result.durationMs
        )
        val updated = (_consoleEntries.value + entry).takeLast(MAX_CONSOLE_ENTRIES)
        _consoleEntries.value = updated
    }

    suspend fun probeEnvironment(): DeviceStatus {
        val idRes = exec("id", logToConsole = false)
        val hasRoot = idRes.isSuccess && idRes.stdout.contains("uid=0")

        val modelRes = exec("getprop ro.product.model", logToConsole = false)
        val deviceRes = exec("getprop ro.product.device", logToConsole = false)
        val verRes = exec("getprop ro.build.version.release", logToConsole = false)
        val sdkRes = exec("getprop ro.build.version.sdk", logToConsole = false)
        val kernRes = exec("uname -r", logToConsole = false)
        val slotRes = exec("getprop ro.boot.slot_suffix", logToConsole = false)

        val rootManager = if (hasRoot) {
            val ver = exec("su -v", logToConsole = false).stdout.trim()
            val which = exec("which ksud magisk su 2>/dev/null", logToConsole = false).stdout
            val base = when {
                which.contains("ksud") || ver.contains("KernelSU", ignoreCase = true) || ver.contains("KSUN", ignoreCase = true) ->
                    "KernelSU${if (ver.isNotBlank()) " ($ver)" else ""}"
                which.contains("magisk") || ver.contains("MAGISK", ignoreCase = true) ->
                    "Magisk${if (ver.isNotBlank()) " ($ver)" else ""}"
                else -> "Root${if (ver.isNotBlank()) " ($ver)" else ""}"
            }
            if (isMountMasterActive) "$base • global ns" else base
        } else {
            "Нет root-доступа"
        }

        val codename = deviceRes.stdout.trim().ifBlank { "unknown" }
        val bootAInfo = if (hasRoot) inspectSlotHeader("boot_a") else null
        val bootBInfo = if (hasRoot) inspectSlotHeader("boot_b") else null

        return DeviceStatus(
            hasRoot = hasRoot,
            rootManager = rootManager,
            deviceCodename = codename,
            model = modelRes.stdout.trim().ifBlank { android.os.Build.MODEL },
            androidVersion = verRes.stdout.trim().ifBlank { android.os.Build.VERSION.RELEASE },
            sdkInt = sdkRes.stdout.trim().toIntOrNull() ?: android.os.Build.VERSION.SDK_INT,
            kernelVersion = kernRes.stdout.trim().ifBlank { System.getProperty("os.version") ?: "?" },
            activeSlotSuffix = slotRes.stdout.trim().ifBlank { "?" },
            bootAInfo = bootAInfo,
            bootBInfo = bootBInfo,
            isRodin = codename.equals("rodin", ignoreCase = true)
        )
    }

    private suspend fun inspectSlotHeader(slotName: String): BootImageInfo? {
        val path = "/dev/block/by-name/$slotName"
        val res = exec("dd if=$path bs=4128 count=1 2>/dev/null | base64", logToConsole = false)
        if (!res.isSuccess || res.stdout.isBlank()) return null
        return try {
            val cleaned = res.stdout.replace("\\s+".toRegex(), "")
            val bytes = Base64.decode(cleaned, Base64.DEFAULT)
            BootImageInspector.inspect(bytes)
        } catch (_: Exception) {
            null
        }
    }
}
