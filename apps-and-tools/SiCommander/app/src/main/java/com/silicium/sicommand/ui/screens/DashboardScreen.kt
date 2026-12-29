package com.silicium.sicommand.ui.screens

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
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
import androidx.compose.material.icons.rounded.Build
import androidx.compose.material.icons.rounded.Computer
import androidx.compose.material.icons.rounded.DeveloperBoard
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.RestartAlt
import androidx.compose.material.icons.rounded.Security
import androidx.compose.material.icons.rounded.SwapHoriz
import androidx.compose.material.icons.rounded.VerifiedUser
import androidx.compose.material.icons.rounded.Warning
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.silicium.sicommand.core.BootImageInfo
import com.silicium.sicommand.core.BootImageKind
import com.silicium.sicommand.ui.ConfirmDialogState
import com.silicium.sicommand.ui.SiUiState
import com.silicium.sicommand.ui.theme.SiColors

@Composable
fun DashboardScreen(
    state: SiUiState,
    onRefresh: () -> Unit,
    onShowDialog: (ConfirmDialogState) -> Unit,
    onExportNvram: () -> Unit
) {
    val st = state.deviceStatus
    val scroll = rememberScrollState()

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(scroll)
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp)
    ) {
        // Hero Device Card
        Card(
            colors = CardDefaults.cardColors(containerColor = SiColors.Card),
            border = BorderStroke(1.dp, SiColors.Border),
            shape = RoundedCornerShape(18.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(modifier = Modifier.padding(18.dp)) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Box(
                            modifier = Modifier
                                .size(42.dp)
                                .background(SiColors.CyanDark, RoundedCornerShape(12.dp)),
                            contentAlignment = Alignment.Center
                        ) {
                            Icon(
                                imageVector = Icons.Rounded.DeveloperBoard,
                                contentDescription = null,
                                tint = SiColors.Cyan,
                                modifier = Modifier.size(24.dp)
                            )
                        }
                        Spacer(Modifier.width(12.dp))
                        Column {
                            Text(
                                text = st.model.ifBlank { "POCO X7 Pro" },
                                style = MaterialTheme.typography.titleMedium
                            )
                            Text(
                                text = "${st.deviceCodename} • Android ${st.androidVersion} (API ${st.sdkInt})",
                                style = MaterialTheme.typography.bodySmall
                            )
                        }
                    }
                    OutlinedButton(
                        onClick = onRefresh,
                        shape = RoundedCornerShape(10.dp),
                        border = BorderStroke(1.dp, SiColors.Border),
                        contentPadding = androidx.compose.foundation.layout.PaddingValues(horizontal = 10.dp, vertical = 6.dp)
                    ) {
                        Icon(Icons.Rounded.Refresh, contentDescription = "Обновить", modifier = Modifier.size(16.dp), tint = SiColors.Cyan)
                    }
                }

                Spacer(Modifier.height(14.dp))

                // Status badges
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    StatusPill(
                        label = if (st.hasRoot) "ROOT OK" else "NO ROOT",
                        color = if (st.hasRoot) SiColors.Emerald else SiColors.Coral,
                        bg = if (st.hasRoot) SiColors.EmeraldDark else SiColors.CoralDark
                    )
                    StatusPill(
                        label = if (st.isRodin) "RODIN" else st.deviceCodename.uppercase(),
                        color = if (st.isRodin) SiColors.Cyan else SiColors.Amber,
                        bg = if (st.isRodin) SiColors.CyanDark else SiColors.AmberDark
                    )
                    StatusPill(
                        label = "SLOT ${st.activeSlotSuffix.trimStart('_').uppercase().ifBlank { "?" }}",
                        color = if (st.activeSlotSuffix == "_a") SiColors.Emerald else SiColors.Amber,
                        bg = if (st.activeSlotSuffix == "_a") SiColors.EmeraldDark else SiColors.AmberDark
                    )
                }

                Spacer(Modifier.height(12.dp))
                Text(
                    text = "Менеджер Root: ${st.rootManager}",
                    style = MaterialTheme.typography.bodySmall,
                    color = SiColors.TextSecondary
                )
                Text(
                    text = "Ядро: ${st.kernelVersion}",
                    style = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace),
                    color = SiColors.TextMuted
                )
            }
        }

        // Primary Boot to Windows 11 Card
        Card(
            colors = CardDefaults.cardColors(containerColor = SiColors.CyanDark.copy(alpha = 0.72f)),
            border = BorderStroke(1.dp, SiColors.Cyan.copy(alpha = 0.45f)),
            shape = RoundedCornerShape(18.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(modifier = Modifier.padding(18.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Icon(
                        imageVector = Icons.Rounded.Computer,
                        contentDescription = null,
                        tint = SiColors.Cyan,
                        modifier = Modifier.size(26.dp)
                    )
                    Spacer(Modifier.width(10.dp))
                    Column {
                        Text(
                            text = "Windows 11 ARM64",
                            style = MaterialTheme.typography.titleMedium,
                            color = SiColors.TextPrimary
                        )
                        Text(
                            text = "Честный A/B дуалбут через Slot B (без износа flash)",
                            style = MaterialTheme.typography.bodySmall,
                            color = SiColors.TextSecondary
                        )
                    }
                }
                Spacer(Modifier.height(14.dp))
                Button(
                    onClick = { onShowDialog(ConfirmDialogState.BootWindows) },
                    enabled = st.hasRoot,
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(50.dp),
                    shape = RoundedCornerShape(12.dp),
                    colors = ButtonDefaults.buttonColors(
                        containerColor = SiColors.Cyan,
                        contentColor = Color(0xFF04131E)
                    )
                ) {
                    Icon(Icons.Rounded.RestartAlt, contentDescription = null, modifier = Modifier.size(20.dp))
                    Spacer(Modifier.width(8.dp))
                    Text("Перезагрузить в Windows 11", fontWeight = FontWeight.Bold)
                }
                Spacer(Modifier.height(8.dp))
                OutlinedButton(
                    onClick = { onShowDialog(ConfirmDialogState.SwitchSlotBOnly) },
                    enabled = st.hasRoot,
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(12.dp),
                    border = BorderStroke(1.dp, SiColors.Cyan.copy(alpha = 0.5f))
                ) {
                    Icon(Icons.Rounded.SwapHoriz, contentDescription = null, modifier = Modifier.size(18.dp), tint = SiColors.Cyan)
                    Spacer(Modifier.width(8.dp))
                    Text("Только переключить слот на B (без ребута)", color = SiColors.Cyan, fontSize = 13.sp)
                }
            }
        }

        // Dual-Boot Slot Status Cards
        Text(
            text = "Состояние A/B слотов",
            style = MaterialTheme.typography.titleSmall,
            color = SiColors.TextSecondary
        )
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            SlotStatusCard(
                modifier = Modifier.weight(1f),
                title = "boot_a (Slot A)",
                subtitle = "Android / ColorOS",
                info = st.bootAInfo,
                isActive = st.activeSlotSuffix == "_a",
                isProtected = true
            )
            SlotStatusCard(
                modifier = Modifier.weight(1f),
                title = "boot_b (Slot B)",
                subtitle = "Silicium UEFI",
                info = st.bootBInfo,
                isActive = st.activeSlotSuffix == "_b",
                isProtected = false
            )
        }

        // Quick Actions Grid
        Text(
            text = "Быстрые действия",
            style = MaterialTheme.typography.titleSmall,
            color = SiColors.TextSecondary
        )
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            QuickActionButton(
                modifier = Modifier.weight(1f),
                icon = Icons.Rounded.Build,
                label = "Recovery",
                enabled = st.hasRoot,
                onClick = { onShowDialog(ConfirmDialogState.RebootRecovery) }
            )
            QuickActionButton(
                modifier = Modifier.weight(1f),
                icon = Icons.Rounded.Security,
                label = "Fastboot",
                enabled = st.hasRoot,
                onClick = { onShowDialog(ConfirmDialogState.RebootFastboot) }
            )
        }

        // Modem NVRAM snapshot helper (RO)
        Card(
            colors = CardDefaults.cardColors(containerColor = SiColors.Card),
            border = BorderStroke(1.dp, SiColors.Border),
            shape = RoundedCornerShape(16.dp),
            modifier = Modifier.fillMaxWidth()
        ) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(14.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    modifier = Modifier.weight(1f)
                ) {
                    Icon(Icons.Rounded.Memory, contentDescription = null, tint = SiColors.Emerald, modifier = Modifier.size(22.dp))
                    Spacer(Modifier.width(10.dp))
                    Column {
                        Text("Снимок NVRAM модема (RO)", style = MaterialTheme.typography.titleSmall)
                        Text(
                            "Безопасная копия калибровок для будущего mt6899modem",
                            style = MaterialTheme.typography.bodySmall
                        )
                    }
                }
                Spacer(Modifier.width(8.dp))
                OutlinedButton(
                    onClick = onExportNvram,
                    enabled = st.hasRoot,
                    shape = RoundedCornerShape(10.dp),
                    border = BorderStroke(1.dp, SiColors.Emerald.copy(alpha = 0.6f))
                ) {
                    Text("Снять", color = SiColors.Emerald, fontSize = 12.sp)
                }
            }
        }

        if (!st.hasRoot) {
            Card(
                colors = CardDefaults.cardColors(containerColor = SiColors.AmberDark),
                border = BorderStroke(1.dp, SiColors.Amber.copy(alpha = 0.6f)),
                shape = RoundedCornerShape(14.dp),
                modifier = Modifier.fillMaxWidth()
            ) {
                Row(modifier = Modifier.padding(14.dp), verticalAlignment = Alignment.CenterVertically) {
                    Icon(Icons.Rounded.Warning, contentDescription = null, tint = SiColors.Amber)
                    Spacer(Modifier.width(10.dp))
                    Text(
                        "Root-доступ не предоставлен. Выдайте права SiCommander в KernelSU / Magisk и нажмите кнопку обновления сверху.",
                        style = MaterialTheme.typography.bodySmall,
                        color = SiColors.Amber
                    )
                }
            }
        }
    }
}

@Composable
private fun SlotStatusCard(
    modifier: Modifier = Modifier,
    title: String,
    subtitle: String,
    info: BootImageInfo?,
    isActive: Boolean,
    isProtected: Boolean
) {
    val badgeColor = when (info?.kind) {
        BootImageKind.SILICIUM_UEFI -> SiColors.Cyan
        BootImageKind.ANDROID_KERNEL -> SiColors.Emerald
        else -> SiColors.Amber
    }
    val badgeText = when (info?.kind) {
        BootImageKind.SILICIUM_UEFI -> "UEFI v${info.headerVersion}"
        BootImageKind.ANDROID_KERNEL -> "KERNEL v${info.headerVersion}"
        else -> "НЕИЗВЕСТНО"
    }

    Card(
        modifier = modifier,
        colors = CardDefaults.cardColors(containerColor = SiColors.Card),
        border = BorderStroke(
            width = if (isActive) 1.5.dp else 1.dp,
            color = if (isActive) SiColors.Emerald.copy(alpha = 0.7f) else SiColors.Border
        ),
        shape = RoundedCornerShape(16.dp)
    ) {
        Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(title, style = MaterialTheme.typography.titleSmall, fontSize = 13.sp)
                if (isProtected) {
                    Icon(Icons.Rounded.VerifiedUser, contentDescription = "Защищён", tint = SiColors.Emerald, modifier = Modifier.size(16.dp))
                }
            }
            Text(subtitle, style = MaterialTheme.typography.bodySmall, fontSize = 11.sp)
            StatusPill(
                label = badgeText,
                color = badgeColor,
                bg = badgeColor.copy(alpha = 0.14f)
            )
            if (info != null && info.kernelSize > 0) {
                Text(
                    text = "${info.kernelSize / 1024} KB • ${info.sha256Short.take(8)}",
                    style = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace, fontSize = 10.sp),
                    color = SiColors.TextMuted
                )
            }
            if (isActive) {
                Text("Активный сейчас", fontSize = 10.sp, color = SiColors.Emerald, fontWeight = FontWeight.SemiBold)
            }
        }
    }
}

@Composable
private fun QuickActionButton(
    modifier: Modifier = Modifier,
    icon: ImageVector,
    label: String,
    enabled: Boolean,
    onClick: () -> Unit
) {
    OutlinedButton(
        onClick = onClick,
        enabled = enabled,
        modifier = modifier.height(48.dp),
        shape = RoundedCornerShape(12.dp),
        border = BorderStroke(1.dp, SiColors.Border)
    ) {
        Icon(icon, contentDescription = null, modifier = Modifier.size(18.dp), tint = SiColors.TextSecondary)
        Spacer(Modifier.width(6.dp))
        Text(label, color = SiColors.TextPrimary, fontSize = 13.sp)
    }
}

@Composable
fun StatusPill(
    label: String,
    color: Color,
    bg: Color
) {
    Surface(
        color = bg,
        shape = RoundedCornerShape(8.dp)
    ) {
        Text(
            text = label,
            color = color,
            style = MaterialTheme.typography.labelSmall,
            modifier = Modifier.padding(horizontal = 8.dp, vertical = 4.dp)
        )
    }
}
