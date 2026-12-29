package com.silicium.sicommand.ui.screens

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CloudDownload
import androidx.compose.material.icons.rounded.FileOpen
import androidx.compose.material.icons.rounded.Save
import androidx.compose.material.icons.rounded.Security
import androidx.compose.material.icons.rounded.SystemUpdateAlt
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.silicium.sicommand.core.GitHubReleaseInfo
import com.silicium.sicommand.core.UefiAndBackupManager
import com.silicium.sicommand.ui.AppSettings
import com.silicium.sicommand.ui.SiUiState
import com.silicium.sicommand.ui.theme.SiColors

@Composable
fun UefiScreen(
    state: SiUiState,
    onPickLocalUefi: () -> Unit,
    onBackupSlot: (String) -> Unit,
    onUpdateSettings: ((AppSettings) -> AppSettings) -> Unit,
    onCheckGitHub: () -> Unit,
    onDownloadRelease: (GitHubReleaseInfo) -> Unit
) {
    val hasRoot = state.deviceStatus.hasRoot
    val onSlotA = state.deviceStatus.activeSlotSuffix == "_a"
    var repoDraft by remember(state.settings.githubRepo) { mutableStateOf(state.settings.githubRepo) }
    var assetDraft by remember(state.settings.uefiAssetName) { mutableStateOf(state.settings.uefiAssetName) }
    val scroll = rememberScrollState()

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(scroll)
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        // Safety Banner
        Card(
            colors = CardDefaults.cardColors(containerColor = SiColors.EmeraldDark.copy(alpha = 0.7f)),
            border = BorderStroke(1.dp, SiColors.Emerald.copy(alpha = 0.45f)),
            shape = RoundedCornerShape(16.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Row(modifier = Modifier.padding(14.dp), verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Rounded.Security, contentDescription = null, tint = SiColors.Emerald, modifier = Modifier.size(22.dp))
                Spacer(Modifier.width(10.dp))
                Text(
                    "Запись разрешена только в boot_b (Slot B) и только при работе из Slot A. " +
                        "Перед каждой прошивкой выполняется авто-бэкап и SHA-256 проверка обратным чтением.",
                    style = MaterialTheme.typography.bodySmall,
                    color = SiColors.TextPrimary
                )
            }
        }

        // Local Flash Card
        Card(
            colors = CardDefaults.cardColors(containerColor = SiColors.Card),
            border = BorderStroke(1.dp, SiColors.Border),
            shape = RoundedCornerShape(16.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text("Прошивка UEFI из файла", style = MaterialTheme.typography.titleSmall)
                Button(
                    onClick = onPickLocalUefi,
                    enabled = hasRoot && onSlotA,
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(12.dp),
                    colors = ButtonDefaults.buttonColors(containerColor = SiColors.Cyan, contentColor = Color(0xFF04131E))
                ) {
                    Icon(Icons.Rounded.FileOpen, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(8.dp))
                    Text("Выбрать Mu-rodin.img → boot_b", fontWeight = FontWeight.SemiBold)
                }
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Column(modifier = Modifier.weight(1f)) {
                        Text("Строгая проверка заголовка UEFI", style = MaterialTheme.typography.bodyMedium, fontSize = 13.sp)
                        Text("Блокирует ядра Android и повреждённые образы", style = MaterialTheme.typography.bodySmall)
                    }
                    Switch(
                        checked = state.settings.strictUefiValidation,
                        onCheckedChange = { checked -> onUpdateSettings { it.copy(strictUefiValidation = checked) } }
                    )
                }
            }
        }

        // GitHub Releases Card
        Card(
            colors = CardDefaults.cardColors(containerColor = SiColors.Card),
            border = BorderStroke(1.dp, SiColors.Border),
            shape = RoundedCornerShape(16.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text("Обновление UEFI с GitHub Releases", style = MaterialTheme.typography.titleSmall)
                OutlinedTextField(
                    value = repoDraft,
                    onValueChange = { repoDraft = it },
                    label = { Text("Репозиторий (owner/repo)") },
                    placeholder = { Text("user/rodin-uefi") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth()
                )
                OutlinedTextField(
                    value = assetDraft,
                    onValueChange = { assetDraft = it },
                    label = { Text("Имя файла релиза") },
                    placeholder = { Text("Mu-rodin.img") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth()
                )
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedButton(
                        onClick = {
                            onUpdateSettings { it.copy(githubRepo = repoDraft, uefiAssetName = assetDraft) }
                        },
                        shape = RoundedCornerShape(10.dp),
                        border = BorderStroke(1.dp, SiColors.Border)
                    ) {
                        Icon(Icons.Rounded.Save, contentDescription = null, modifier = Modifier.size(16.dp), tint = SiColors.TextSecondary)
                        Spacer(Modifier.width(4.dp))
                        Text("Сохранить", color = SiColors.TextPrimary, fontSize = 12.sp)
                    }
                    Button(
                        onClick = {
                            onUpdateSettings { it.copy(githubRepo = repoDraft, uefiAssetName = assetDraft) }
                            onCheckGitHub()
                        },
                        shape = RoundedCornerShape(10.dp),
                        colors = ButtonDefaults.buttonColors(containerColor = SiColors.Cyan, contentColor = Color(0xFF04131E))
                    ) {
                        Icon(Icons.Rounded.CloudDownload, contentDescription = null, modifier = Modifier.size(16.dp))
                        Spacer(Modifier.width(6.dp))
                        Text("Проверить релиз", fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
                    }
                }

                if (state.downloadProgress != null) {
                    LinearProgressIndicator(
                        progress = { state.downloadProgress },
                        modifier = Modifier.fillMaxWidth(),
                        color = SiColors.Cyan
                    )
                }

                state.latestRelease?.let { rel ->
                    Card(
                        colors = CardDefaults.cardColors(containerColor = SiColors.CardElevated),
                        border = BorderStroke(1.dp, SiColors.Cyan.copy(alpha = 0.4f)),
                        shape = RoundedCornerShape(12.dp),
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        Column(modifier = Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                            Text("${rel.tagName} — ${rel.title}", style = MaterialTheme.typography.titleSmall, color = SiColors.Cyan)
                            Text(
                                "${rel.assetName} • ${rel.assetSizeBytes / 1024} KB • ${rel.publishedAt}",
                                style = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace)
                            )
                            Button(
                                onClick = { onDownloadRelease(rel) },
                                enabled = hasRoot && onSlotA,
                                modifier = Modifier.fillMaxWidth(),
                                shape = RoundedCornerShape(10.dp),
                                colors = ButtonDefaults.buttonColors(containerColor = SiColors.Emerald, contentColor = Color(0xFF04180C))
                            ) {
                                Icon(Icons.Rounded.SystemUpdateAlt, contentDescription = null, modifier = Modifier.size(18.dp))
                                Spacer(Modifier.width(6.dp))
                                Text("Скачать и проверить", fontWeight = FontWeight.Bold)
                            }
                        }
                    }
                }
            }
        }

        // Backups Card
        Card(
            colors = CardDefaults.cardColors(containerColor = SiColors.Card),
            border = BorderStroke(1.dp, SiColors.Border),
            shape = RoundedCornerShape(16.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text("Резервные копии boot", style = MaterialTheme.typography.titleSmall)
                Text(
                    UefiAndBackupManager.BACKUP_DIR,
                    style = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace, fontSize = 11.sp),
                    color = SiColors.TextMuted
                )
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedButton(
                        onClick = { onBackupSlot("boot_a") },
                        enabled = hasRoot,
                        modifier = Modifier.weight(1f),
                        shape = RoundedCornerShape(10.dp),
                        border = BorderStroke(1.dp, SiColors.Border),
                        contentPadding = PaddingValues(vertical = 8.dp)
                    ) {
                        Text("Бэкап boot_a", fontSize = 12.sp, color = SiColors.TextPrimary)
                    }
                    OutlinedButton(
                        onClick = { onBackupSlot("boot_b") },
                        enabled = hasRoot,
                        modifier = Modifier.weight(1f),
                        shape = RoundedCornerShape(10.dp),
                        border = BorderStroke(1.dp, SiColors.Border),
                        contentPadding = PaddingValues(vertical = 8.dp)
                    ) {
                        Text("Бэкап boot_b", fontSize = 12.sp, color = SiColors.TextPrimary)
                    }
                }

                Spacer(Modifier.height(2.dp))
                if (state.backups.isEmpty()) {
                    Text("Бэкапов пока нет.", style = MaterialTheme.typography.bodySmall)
                } else {
                    state.backups.take(8).forEach { b ->
                        Column(modifier = Modifier.padding(vertical = 2.dp)) {
                            Text(
                                b.name,
                                style = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace, color = SiColors.TextPrimary)
                            )
                            Text(
                                "${b.sizeBytes / (1024 * 1024)} MB • SHA: ${b.sha256?.take(16) ?: "—"}",
                                style = MaterialTheme.typography.bodySmall.copy(fontSize = 11.sp),
                                color = SiColors.TextMuted
                            )
                        }
                    }
                }
            }
        }
    }
}
