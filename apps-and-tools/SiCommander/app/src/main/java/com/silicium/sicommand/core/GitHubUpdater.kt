package com.silicium.sicommand.core

import android.content.Context
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest

data class GitHubReleaseInfo(
    val tagName: String,
    val title: String,
    val publishedAt: String,
    val body: String,
    val assetName: String,
    val assetSizeBytes: Long,
    val downloadUrl: String
)

data class DownloadResult(
    val file: File,
    val sizeBytes: Long,
    val sha256: String
)

/**
 * Lightweight GitHub Releases client using standard HttpURLConnection + org.json.
 */
object GitHubUpdater {

    suspend fun fetchLatestRelease(
        repo: String,
        assetNameFilter: String
    ): Result<GitHubReleaseInfo> = withContext(Dispatchers.IO) {
        val cleanRepo = repo.trim().trim('/')
        if (!cleanRepo.matches(Regex("^[A-Za-z0-9._-]+/[A-Za-z0-9._-]+$"))) {
            return@withContext Result.failure(
                IllegalArgumentException("Укажите репозиторий в формате owner/repo (например: user/rodin-uefi).")
            )
        }

        var conn: HttpURLConnection? = null
        try {
            val url = URL("https://api.github.com/repos/$cleanRepo/releases/latest")
            conn = (url.openConnection() as HttpURLConnection).apply {
                requestMethod = "GET"
                connectTimeout = 15_000
                readTimeout = 20_000
                setRequestProperty("Accept", "application/vnd.github+json")
                setRequestProperty("User-Agent", "SiCommander-rodin/1.0")
            }

            val code = conn.responseCode
            val stream = if (code in 200..299) conn.inputStream else conn.errorStream
            val bodyText = stream?.bufferedReader()?.use { it.readText() } ?: ""
            if (code !in 200..299) {
                return@withContext Result.failure(
                    IllegalStateException("GitHub API вернул HTTP $code: ${bodyText.take(200)}")
                )
            }

            val json = JSONObject(bodyText)
            val assets = json.optJSONArray("assets")
                ?: return@withContext Result.failure(IllegalStateException("В релизе нет прикреплённых файлов."))

            val needle = assetNameFilter.trim().lowercase()
            var matched: JSONObject? = null
            for (i in 0 until assets.length()) {
                val obj = assets.getJSONObject(i)
                val name = obj.optString("name", "")
                if (name.lowercase() == needle) {
                    matched = obj
                    break
                }
            }
            if (matched == null && needle.isNotEmpty()) {
                for (i in 0 until assets.length()) {
                    val obj = assets.getJSONObject(i)
                    val name = obj.optString("name", "")
                    if (name.lowercase().contains(needle)) {
                        matched = obj
                        break
                    }
                }
            }
            if (matched == null) {
                val available = (0 until assets.length()).joinToString(", ") {
                    assets.getJSONObject(it).optString("name")
                }
                return@withContext Result.failure(
                    IllegalStateException("Файл '$assetNameFilter' не найден в релизе. Доступные: $available")
                )
            }

            Result.success(
                GitHubReleaseInfo(
                    tagName = json.optString("tag_name", "unknown"),
                    title = json.optString("name", json.optString("tag_name", "Release")),
                    publishedAt = json.optString("published_at", "").take(10),
                    body = json.optString("body", ""),
                    assetName = matched.optString("name"),
                    assetSizeBytes = matched.optLong("size", 0L),
                    downloadUrl = matched.optString("browser_download_url")
                )
            )
        } catch (e: Exception) {
            Result.failure(e)
        } finally {
            conn?.disconnect()
        }
    }

    suspend fun downloadAsset(
        context: Context,
        release: GitHubReleaseInfo,
        onProgress: (downloadedBytes: Long, totalBytes: Long) -> Unit
    ): Result<DownloadResult> = withContext(Dispatchers.IO) {
        val dir = File(context.cacheDir, "downloads").apply { mkdirs() }
        val safeName = release.assetName.replace(Regex("[^A-Za-z0-9._-]"), "_")
        val outFile = File(dir, safeName)

        var conn: HttpURLConnection? = null
        try {
            var currentUrl = release.downloadUrl
            var redirects = 0
            while (redirects < 5) {
                conn = (URL(currentUrl).openConnection() as HttpURLConnection).apply {
                    instanceFollowRedirects = true
                    connectTimeout = 15_000
                    readTimeout = 30_000
                    setRequestProperty("User-Agent", "SiCommander-rodin/1.0")
                }
                val code = conn.responseCode
                if (code in 301..308) {
                    val loc = conn.getHeaderField("Location") ?: break
                    conn.disconnect()
                    currentUrl = loc
                    redirects++
                } else {
                    break
                }
            }

            val finalConn = conn ?: return@withContext Result.failure(IllegalStateException("Нет соединения"))
            if (finalConn.responseCode !in 200..299) {
                return@withContext Result.failure(
                    IllegalStateException("Ошибка скачивания HTTP ${finalConn.responseCode}")
                )
            }

            val total = finalConn.contentLengthLong.takeIf { it > 0 } ?: release.assetSizeBytes
            val md = MessageDigest.getInstance("SHA-256")
            var downloaded = 0L

            finalConn.inputStream.use { input ->
                FileOutputStream(outFile).use { output ->
                    val buf = ByteArray(32 * 1024)
                    while (true) {
                        val n = input.read(buf)
                        if (n <= 0) break
                        output.write(buf, 0, n)
                        md.update(buf, 0, n)
                        downloaded += n
                        onProgress(downloaded, total)
                    }
                }
            }

            val sha = md.digest().joinToString("") { "%02x".format(it) }
            Result.success(DownloadResult(outFile, downloaded, sha))
        } catch (e: Exception) {
            outFile.delete()
            Result.failure(e)
        } finally {
            conn?.disconnect()
        }
    }
}
