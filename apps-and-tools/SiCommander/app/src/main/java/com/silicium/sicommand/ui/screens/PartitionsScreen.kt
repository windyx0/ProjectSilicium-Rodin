package com.silicium.sicommand.ui.screens

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Eject
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Storage
import androidx.compose.material.icons.rounded.UploadFile
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.silicium.sicommand.core.PartitionInfo
import com.silicium.sicommand.core.PartitionType
import com.silicium.sicommand.ui.SiUiState
import com.silicium.sicommand.ui.theme.SiColors

@Composable
fun PartitionsScreen(
    state: SiUiState,
    onRefresh: () -> Unit,
    onMount: (PartitionType, Boolean) -> Unit,
    onUnmount: (PartitionType) -> Unit,
    onUnmountAll: () -> Unit,
    onBrowse: (PartitionType) -> Unit,
    onPickWindowsFile: () -> Unit,
    onPickBootEfi: () -> Unit
) {
    val hasRoot = state.deviceStatus.hasRoot
    val scroll = rememberScrollState()

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(scroll)
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Column {
                Text("Разделы UFS", style = MaterialTheme.typography.titleMedium)
                Text("userdata (sdc92) полностью защищён и скрыт", style = MaterialTheme.typography.bodySmall)
            }
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                OutlinedButton(
                    onClick = onRefresh,
                    enabled = hasRoot,
                    shape = RoundedCornerShape(10.dp),
                    border = BorderStroke(1.dp, SiColors.Border),
                    contentPadding = PaddingValues(horizontal = 10.dp, vertical = 6.dp)
                ) {
                    Icon(Icons.Rounded.Refresh, contentDescription = null, modifier = Modifier.size(16.dp), tint = SiColors.Cyan)
                }
                OutlinedButton(
                    onClick = onUnmountAll,
                    enabled = hasRoot && state.partitions.any { it.isMounted },
                    shape = RoundedCornerShape(10.dp),
                    border = BorderStroke(1.dp, SiColors.Amber.copy(alpha = 0.6f)),
                    contentPadding = PaddingValues(horizontal = 10.dp, vertical = 6.dp)
                ) {
                    Icon(Icons.Rounded.Eject, contentDescription = null, modifier = Modifier.size(16.dp), tint = SiColors.Amber)
                    Spacer(Modifier.width(4.dp))
                    Text("Всё", color = SiColors.Amber, fontSize = 12.sp)
                }
            }
        }

        state.partitions.forEach { info ->
            PartitionCard(
                info = info,
                enabled = hasRoot,
                onMount = onMount,
                onUnmount = onUnmount,
                onBrowse = onBrowse
            )
        }

        if (state.partitions.isEmpty()) {
            Card(
                colors = CardDefaults.cardColors(containerColor = SiColors.Card),
                border = BorderStroke(1.dp, SiColors.Border),
                shape = RoundedCornerShape(16.dp),
                modifier = Modifier.fillMaxWidth()
            ) {
                Text(
                    "Нет данных о разделах. Убедитесь, что Root выдан, и нажмите «Обновить».",
                    style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.padding(16.dp)
                )
            }
        }

        Text(
            text = "Быстрые операции",
            style = MaterialTheme.typography.titleSmall,
            color = SiColors.TextSecondary,
            modifier = Modifier.padding(top = 4.dp)
        )
        Card(
            colors = CardDefaults.cardColors(containerColor = SiColors.Card),
            border = BorderStroke(1.dp, SiColors.Border),
            shape = RoundedCornerShape(16.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Button(
                    onClick = onPickWindowsFile,
                    enabled = hasRoot,
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(12.dp),
                    colors = ButtonDefaults.buttonColors(containerColor = SiColors.Cyan, contentColor = Color(0xFF04131E))
                ) {
                    Icon(Icons.Rounded.UploadFile, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(8.dp))
                    Text("Отправить файл в C:\\SiCommander_Inbox", fontWeight = FontWeight.SemiBold, fontSize = 13.sp)
                }
                OutlinedButton(
                    onClick = onPickBootEfi,
                    enabled = hasRoot,
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(12.dp),
                    border = BorderStroke(1.dp, SiColors.Border)
                ) {
                    Icon(Icons.Rounded.Storage, contentDescription = null, modifier = Modifier.size(18.dp), tint = SiColors.Cyan)
                    Spacer(Modifier.width(8.dp))
                    Text("Обновить BOOTAA64.EFI на ESP (с .bak)", color = SiColors.TextPrimary, fontSize = 13.sp)
                }
            }
        }
    }
}

@Composable
private fun PartitionCard(
    info: PartitionInfo,
    enabled: Boolean,
    onMount: (PartitionType, Boolean) -> Unit,
    onUnmount: (PartitionType) -> Unit,
    onBrowse: (PartitionType) -> Unit
) {
    val found = info.devicePath != null
    Card(
        colors = CardDefaults.cardColors(containerColor = SiColors.Card),
        border = BorderStroke(
            width = 1.dp,
            color = if (info.isMounted) SiColors.Emerald.copy(alpha = 0.55f) else SiColors.Border
        ),
        shape = RoundedCornerShape(16.dp),
        modifier = Modifier.fillMaxWidth()
    ) {
        Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Column {
                    Text(info.type.displayName, style = MaterialTheme.typography.titleSmall)
                    Text(
                        text = "${info.devicePath ?: "не найден"} • ${info.detectedFs ?: info.type.fsLabel}",
                        style = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace, fontSize = 11.sp)
                    )
                }
                StatusPill(
                    label = when {
                        !found -> "ОТСУТСТВ."
                        info.isMounted && info.isReadOnly -> "RO"
                        info.isMounted -> "RW"
                        else -> "ОТКЛ."
                    },
                    color = when {
                        !found -> SiColors.TextMuted
                        info.isMounted && info.isReadOnly -> SiColors.Amber
                        info.isMounted -> SiColors.Emerald
                        else -> SiColors.TextSecondary
                    },
                    bg = when {
                        !found -> SiColors.Surface
                        info.isMounted && info.isReadOnly -> SiColors.AmberDark
                        info.isMounted -> SiColors.EmeraldDark
                        else -> SiColors.Surface
                    }
                )
            }

            if (info.isMounted && info.totalMb != null && info.freeMb != null) {
                Text(
                    text = "Свободно ${info.freeMb} MB из ${info.totalMb} MB (${info.mountMethod ?: info.type.fsLabel})",
                    style = MaterialTheme.typography.bodySmall,
                    color = SiColors.Emerald
                )
            }

            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                if (!info.isMounted) {
                    OutlinedButton(
                        onClick = { onMount(info.type, true) },
                        enabled = enabled && found,
                        shape = RoundedCornerShape(10.dp),
                        border = BorderStroke(1.dp, SiColors.Border),
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp)
                    ) {
                        Text("Монт. RO", fontSize = 12.sp, color = SiColors.TextPrimary)
                    }
                    OutlinedButton(
                        onClick = { onMount(info.type, false) },
                        enabled = enabled && found,
                        shape = RoundedCornerShape(10.dp),
                        border = BorderStroke(1.dp, SiColors.Cyan.copy(alpha = 0.6f)),
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp)
                    ) {
                        Text("Монт. RW", fontSize = 12.sp, color = SiColors.Cyan)
                    }
                } else {
                    OutlinedButton(
                        onClick = { onBrowse(info.type) },
                        enabled = enabled,
                        shape = RoundedCornerShape(10.dp),
                        border = BorderStroke(1.dp, SiColors.Cyan.copy(alpha = 0.6f)),
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp)
                    ) {
                        Icon(Icons.Rounded.FolderOpen, contentDescription = null, modifier = Modifier.size(14.dp), tint = SiColors.Cyan)
                        Spacer(Modifier.width(4.dp))
                        Text("Открыть в Файлах", fontSize = 12.sp, color = SiColors.Cyan)
                    }
                    OutlinedButton(
                        onClick = { onUnmount(info.type) },
                        enabled = enabled,
                        shape = RoundedCornerShape(10.dp),
                        border = BorderStroke(1.dp, SiColors.Amber.copy(alpha = 0.6f)),
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp)
                    ) {
                        Text("Отмонтировать", fontSize = 12.sp, color = SiColors.Amber)
                    }
                }
            }
        }
    }
}
