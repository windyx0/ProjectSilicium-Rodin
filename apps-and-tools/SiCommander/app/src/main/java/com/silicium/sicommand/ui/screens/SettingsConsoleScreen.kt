package com.silicium.sicommand.ui.screens

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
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
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.DeleteSweep
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.Icon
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
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.silicium.sicommand.core.ConsoleEntry
import com.silicium.sicommand.ui.AppSettings
import com.silicium.sicommand.ui.SiUiState
import com.silicium.sicommand.ui.theme.SiColors

@Composable
fun SettingsConsoleScreen(
    state: SiUiState,
    consoleEntries: List<ConsoleEntry>,
    onUpdateSettings: ((AppSettings) -> AppSettings) -> Unit,
    onRunCommand: (String) -> Unit,
    onClearConsole: () -> Unit
) {
    var cmdInput by remember { mutableStateOf("") }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        // Settings card
        Card(
            colors = CardDefaults.cardColors(containerColor = SiColors.Card),
            border = BorderStroke(1.dp, SiColors.Border),
            shape = RoundedCornerShape(16.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text("Параметры безопасности", style = MaterialTheme.typography.titleSmall)
                SettingToggleRow(
                    title = "Авто-размонтирование перед ребутом",
                    subtitle = "Выполняет sync и umount разделов перед сменой слота",
                    checked = state.settings.autoUnmountBeforeReboot,
                    onCheckedChange = { c -> onUpdateSettings { it.copy(autoUnmountBeforeReboot = c) } }
                )
                SettingToggleRow(
                    title = "Монтировать в RO по умолчанию",
                    subtitle = "Снижает риск повреждения NTFS / EXT4",
                    checked = state.settings.mountReadOnlyDefault,
                    onCheckedChange = { c -> onUpdateSettings { it.copy(mountReadOnlyDefault = c) } }
                )
            }
        }

        // Quick root console bar
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            OutlinedTextField(
                value = cmdInput,
                onValueChange = { cmdInput = it },
                placeholder = { Text("getprop ro.boot.slot_suffix") },
                singleLine = true,
                modifier = Modifier.weight(1f),
                textStyle = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace)
            )
            OutlinedButton(
                onClick = {
                    onRunCommand(cmdInput)
                    cmdInput = ""
                },
                enabled = state.deviceStatus.hasRoot && cmdInput.isNotBlank(),
                shape = RoundedCornerShape(10.dp),
                border = BorderStroke(1.dp, SiColors.Cyan.copy(alpha = 0.6f)),
                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 14.dp)
            ) {
                Icon(Icons.Rounded.PlayArrow, contentDescription = "Выполнить", tint = SiColors.Cyan, modifier = Modifier.size(18.dp))
            }
            OutlinedButton(
                onClick = onClearConsole,
                shape = RoundedCornerShape(10.dp),
                border = BorderStroke(1.dp, SiColors.Border),
                contentPadding = PaddingValues(horizontal = 10.dp, vertical = 14.dp)
            ) {
                Icon(Icons.Rounded.DeleteSweep, contentDescription = "Очистить", tint = SiColors.TextSecondary, modifier = Modifier.size(18.dp))
            }
        }

        // Quick diagnostic chips
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton(
                onClick = { onRunCommand("service call android.hardware.boot.IBootControl/default 1") },
                enabled = state.deviceStatus.hasRoot,
                shape = RoundedCornerShape(8.dp),
                border = BorderStroke(1.dp, SiColors.Border),
                contentPadding = PaddingValues(horizontal = 10.dp, vertical = 4.dp)
            ) {
                Text("Статус слотов", fontSize = 11.sp, color = SiColors.TextSecondary)
            }
            OutlinedButton(
                onClick = { onRunCommand("cat /proc/filesystems") },
                enabled = state.deviceStatus.hasRoot,
                shape = RoundedCornerShape(8.dp),
                border = BorderStroke(1.dp, SiColors.Border),
                contentPadding = PaddingValues(horizontal = 10.dp, vertical = 4.dp)
            ) {
                Text("filesystems", fontSize = 11.sp, color = SiColors.TextSecondary)
            }
        }

        // Log stream
        Card(
            colors = CardDefaults.cardColors(containerColor = SiColors.Surface),
            border = BorderStroke(1.dp, SiColors.Border),
            shape = RoundedCornerShape(14.dp),
            modifier = Modifier
                .fillMaxWidth()
                .weight(1f)
        ) {
            if (consoleEntries.isEmpty()) {
                Column(
                    modifier = Modifier.fillMaxSize().padding(16.dp),
                    verticalArrangement = Arrangement.Center,
                    horizontalAlignment = Alignment.CenterHorizontally
                ) {
                    Text("Журнал команд пуст", style = MaterialTheme.typography.bodySmall)
                }
            } else {
                LazyColumn(
                    modifier = Modifier
                        .fillMaxSize()
                        .padding(10.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    items(consoleEntries.asReversed(), key = { it.id }) { entry ->
                        Column(
                            modifier = Modifier
                                .fillMaxWidth()
                                .background(SiColors.Card, RoundedCornerShape(8.dp))
                                .padding(8.dp)
                        ) {
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.SpaceBetween
                            ) {
                                Text(
                                    "[${entry.timestamp}] $ ${entry.command}",
                                    style = MaterialTheme.typography.bodySmall.copy(
                                        fontFamily = FontFamily.Monospace,
                                        fontSize = 10.sp,
                                        fontWeight = FontWeight.SemiBold
                                    ),
                                    color = SiColors.Cyan,
                                    modifier = Modifier.weight(1f)
                                )
                                Spacer(Modifier.width(6.dp))
                                Text(
                                    "rc=${entry.exitCode}",
                                    style = MaterialTheme.typography.bodySmall.copy(
                                        fontFamily = FontFamily.Monospace,
                                        fontSize = 10.sp
                                    ),
                                    color = if (entry.exitCode == 0) SiColors.Emerald else SiColors.Coral
                                )
                            }
                            if (entry.output.isNotBlank()) {
                                Spacer(Modifier.height(4.dp))
                                Text(
                                    entry.output,
                                    style = MaterialTheme.typography.bodySmall.copy(
                                        fontFamily = FontFamily.Monospace,
                                        fontSize = 10.sp,
                                        lineHeight = 13.sp
                                    ),
                                    color = SiColors.TextSecondary
                                )
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun SettingToggleRow(
    title: String,
    subtitle: String,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Column(modifier = Modifier.weight(1f).padding(end = 10.dp)) {
            Text(title, style = MaterialTheme.typography.bodyMedium, fontSize = 13.sp)
            Text(subtitle, style = MaterialTheme.typography.bodySmall, fontSize = 11.sp)
        }
        Switch(checked = checked, onCheckedChange = onCheckedChange)
    }
}
