package com.silicium.sicommand.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Dashboard
import androidx.compose.material.icons.rounded.Folder
import androidx.compose.material.icons.rounded.Storage
import androidx.compose.material.icons.rounded.SystemUpdateAlt
import androidx.compose.material.icons.rounded.Terminal
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.NavigationBarItemDefaults
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.silicium.sicommand.core.BootImageKind
import com.silicium.sicommand.core.FileEntry
import com.silicium.sicommand.core.SafetyGuard
import com.silicium.sicommand.ui.screens.DashboardScreen
import com.silicium.sicommand.ui.screens.FileManagerScreen
import com.silicium.sicommand.ui.screens.PartitionsScreen
import com.silicium.sicommand.ui.screens.SettingsConsoleScreen
import com.silicium.sicommand.ui.screens.TextEditorOverlay
import com.silicium.sicommand.ui.screens.UefiScreen
import com.silicium.sicommand.ui.theme.SiColors

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun SiCommanderApp(
    viewModel: SiCommanderViewModel,
    onPickLocalUefi: () -> Unit,
    onPickWindowsFile: () -> Unit,
    onPickBootEfi: () -> Unit,
    onImportFileToCurrentDir: () -> Unit
) {
    val state by viewModel.uiState.collectAsState()
    val consoleEntries by viewModel.consoleEntries.collectAsState()
    val fm = state.fileManager

    // Natural back gesture handling inside File Manager
    BackHandler(
        enabled = state.selectedTab == AppTab.FILES && (
            fm.activeEditor != null ||
                fm.activeProperties != null ||
                fm.selectedPaths.isNotEmpty() ||
                fm.isSearchVisible ||
                viewModel.canNavigateUp()
            )
    ) {
        when {
            fm.activeEditor != null -> viewModel.closeTextEditor()
            fm.activeProperties != null -> viewModel.closeProperties()
            fm.selectedPaths.isNotEmpty() -> viewModel.clearSelection()
            fm.isSearchVisible -> viewModel.toggleSearch()
            else -> viewModel.navigateUp()
        }
    }

    Box(modifier = Modifier.fillMaxSize().background(SiColors.Obsidian)) {
        Scaffold(
            containerColor = SiColors.Obsidian,
            topBar = {
                TopAppBar(
                    colors = TopAppBarDefaults.topAppBarColors(
                        containerColor = SiColors.Surface,
                        titleContentColor = SiColors.TextPrimary
                    ),
                    title = {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text("SiCommander", fontWeight = FontWeight.Bold, fontSize = 19.sp)
                            Spacer(Modifier.width(8.dp))
                            Text("rodin", color = SiColors.Cyan, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
                        }
                    }
                )
            },
            bottomBar = {
                NavigationBar(
                    containerColor = SiColors.Surface,
                    tonalElevation = 0.dp
                ) {
                    AppTab.values().forEach { tab ->
                        val icon = when (tab) {
                            AppTab.DASHBOARD -> Icons.Rounded.Dashboard
                            AppTab.FILES -> Icons.Rounded.Folder
                            AppTab.PARTITIONS -> Icons.Rounded.Storage
                            AppTab.UEFI -> Icons.Rounded.SystemUpdateAlt
                            AppTab.CONSOLE -> Icons.Rounded.Terminal
                        }
                        NavigationBarItem(
                            selected = state.selectedTab == tab,
                            onClick = { viewModel.selectTab(tab) },
                            icon = { Icon(icon, contentDescription = tab.label) },
                            label = { Text(tab.label, fontSize = 10.sp) },
                            colors = NavigationBarItemDefaults.colors(
                                selectedIconColor = SiColors.Cyan,
                                selectedTextColor = SiColors.Cyan,
                                indicatorColor = SiColors.CyanDark,
                                unselectedIconColor = SiColors.TextMuted,
                                unselectedTextColor = SiColors.TextMuted
                            )
                        )
                    }
                }
            }
        ) { innerPadding ->
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(innerPadding)
            ) {
                if (state.statusBanner != null) {
                    Card(
                        colors = CardDefaults.cardColors(
                            containerColor = if (state.statusIsError) SiColors.CoralDark else SiColors.EmeraldDark
                        ),
                        border = BorderStroke(
                            1.dp,
                            if (state.statusIsError) SiColors.Coral.copy(alpha = 0.6f) else SiColors.Emerald.copy(alpha = 0.6f)
                        ),
                        shape = RoundedCornerShape(12.dp),
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 12.dp, vertical = 6.dp)
                    ) {
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(horizontal = 12.dp, vertical = 8.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.SpaceBetween
                        ) {
                            Text(
                                text = state.statusBanner ?: "",
                                style = MaterialTheme.typography.bodySmall,
                                color = if (state.statusIsError) SiColors.Coral else SiColors.Emerald,
                                modifier = Modifier.weight(1f)
                            )
                            IconButton(
                                onClick = { viewModel.clearBanner() },
                                modifier = Modifier.size(24.dp)
                            ) {
                                Icon(
                                    Icons.Rounded.Close,
                                    contentDescription = "Скрыть",
                                    tint = SiColors.TextSecondary,
                                    modifier = Modifier.size(16.dp)
                                )
                            }
                        }
                    }
                }

                when (state.selectedTab) {
                    AppTab.DASHBOARD -> DashboardScreen(
                        state = state,
                        onRefresh = { viewModel.refreshAll() },
                        onShowDialog = { viewModel.showDialog(it) },
                        onExportNvram = { viewModel.exportNvramSnapshot() }
                    )

                    AppTab.FILES -> FileManagerScreen(
                        state = state,
                        currentMountedPartition = viewModel.currentMountedPartition(),
                        onOpenPath = { viewModel.openPath(it) },
                        onOpenStorageRoot = { viewModel.openStorageRoot(it) },
                        onNavigateUp = { viewModel.navigateUp() },
                        onRefresh = { viewModel.refreshCurrentDir() },
                        onRemountRw = { viewModel.remountCurrentPartitionRw() },
                        onEntryTap = { viewModel.onFileEntryTap(it) },
                        onEntryLongPress = { viewModel.toggleSelectEntry(it) },
                        onSelectAll = { viewModel.selectAllEntries() },
                        onClearSelection = { viewModel.clearSelection() },
                        onCopySelected = { viewModel.copySelected() },
                        onCutSelected = { viewModel.cutSelected() },
                        onDeleteSelected = { viewModel.requestDeleteSelected() },
                        onCopySingle = { viewModel.copySingle(it) },
                        onCutSingle = { viewModel.cutSingle(it) },
                        onDeleteSingle = { viewModel.requestDeleteSingle(it) },
                        onPasteHere = { viewModel.pasteClipboardHere() },
                        onClearClipboard = { viewModel.clearClipboard() },
                        onCreateFolder = { viewModel.createFolder(it) },
                        onCreateFile = { viewModel.createEmptyFile(it) },
                        onRenameEntry = { entry, name -> viewModel.renameEntry(entry, name) },
                        onOpenTextEditor = { viewModel.openTextEditor(it) },
                        onOpenProperties = { viewModel.openProperties(it) },
                        onCloseProperties = { viewModel.closeProperties() },
                        onExportToDownloads = { viewModel.exportEntryToDownloads(it) },
                        onImportFile = onImportFileToCurrentDir,
                        onStageUefi = { viewModel.stageUefiFromPath(it) },
                        onStageBootEfi = { viewModel.stageBootEfiFromPath(it) },
                        onToggleShowHidden = { viewModel.toggleShowHidden() },
                        onSetSortMode = { viewModel.setSortMode(it) },
                        onToggleSearch = { viewModel.toggleSearch() },
                        onSearchQueryChange = { viewModel.setSearchQuery(it) }
                    )

                    AppTab.PARTITIONS -> PartitionsScreen(
                        state = state,
                        onRefresh = { viewModel.refreshPartitions() },
                        onMount = { type, ro -> viewModel.mountPartition(type, ro) },
                        onUnmount = { type -> viewModel.unmountPartition(type) },
                        onUnmountAll = { viewModel.unmountAll() },
                        onBrowse = { type -> viewModel.browsePartition(type) },
                        onPickWindowsFile = onPickWindowsFile,
                        onPickBootEfi = onPickBootEfi
                    )

                    AppTab.UEFI -> UefiScreen(
                        state = state,
                        onPickLocalUefi = onPickLocalUefi,
                        onBackupSlot = { viewModel.backupSlot(it) },
                        onUpdateSettings = { viewModel.updateSettings(it) },
                        onCheckGitHub = { viewModel.checkGitHubRelease() },
                        onDownloadRelease = { viewModel.downloadAndStageGitHubRelease(it) }
                    )

                    AppTab.CONSOLE -> SettingsConsoleScreen(
                        state = state,
                        consoleEntries = consoleEntries,
                        onUpdateSettings = { viewModel.updateSettings(it) },
                        onRunCommand = { viewModel.runQuickCommand(it) },
                        onClearConsole = { viewModel.clearConsole() }
                    )
                }
            }
        }

        // Full-screen text viewer/editor overlay
        fm.activeEditor?.let { editor ->
            TextEditorOverlay(
                editor = editor,
                onSave = { viewModel.saveTextEditor(it) },
                onClose = { viewModel.closeTextEditor() }
            )
        }

        // Busy overlay
        if (state.isBusy) {
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .background(Color.Black.copy(alpha = 0.55f))
                    .clickable(enabled = false) {},
                contentAlignment = Alignment.Center
            ) {
                Card(
                    colors = CardDefaults.cardColors(containerColor = SiColors.CardElevated),
                    border = BorderStroke(1.dp, SiColors.Border),
                    shape = RoundedCornerShape(16.dp)
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 22.dp, vertical = 18.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        CircularProgressIndicator(
                            color = SiColors.Cyan,
                            strokeWidth = 3.dp,
                            modifier = Modifier.size(24.dp)
                        )
                        Spacer(Modifier.width(14.dp))
                        Text(state.busyMessage.ifBlank { "Выполнение…" }, style = MaterialTheme.typography.bodyMedium)
                    }
                }
            }
        }

        // Safety confirmation dialogs
        state.confirmDialog?.let { dialog ->
            ConfirmDialogsHost(
                dialog = dialog,
                strictValidation = state.settings.strictUefiValidation,
                onDismiss = { viewModel.dismissDialog() },
                onConfirmBootWindows = { viewModel.confirmBootWindows() },
                onConfirmSwitchSlotBOnly = { viewModel.confirmSwitchSlotBOnly() },
                onConfirmRecovery = { viewModel.confirmRebootRecovery() },
                onConfirmFastboot = { viewModel.confirmRebootFastboot() },
                onConfirmFlashUefi = { viewModel.confirmFlashUefi(it) },
                onConfirmUpdateBootEfi = { viewModel.confirmUpdateBootEfi(it) },
                onConfirmDeleteFiles = { viewModel.confirmDeleteFiles(it) }
            )
        }
    }
}

@Composable
private fun ConfirmDialogsHost(
    dialog: ConfirmDialogState,
    strictValidation: Boolean,
    onDismiss: () -> Unit,
    onConfirmBootWindows: () -> Unit,
    onConfirmSwitchSlotBOnly: () -> Unit,
    onConfirmRecovery: () -> Unit,
    onConfirmFastboot: () -> Unit,
    onConfirmFlashUefi: (java.io.File) -> Unit,
    onConfirmUpdateBootEfi: (android.net.Uri) -> Unit,
    onConfirmDeleteFiles: (List<FileEntry>) -> Unit
) {
    when (dialog) {
        ConfirmDialogState.BootWindows -> AlertDialog(
            containerColor = SiColors.CardElevated,
            onDismissRequest = onDismiss,
            title = { Text("Перезагрузить в Windows 11?") },
            text = {
                Text(
                    "Активный слот будет переключён на Slot B (UEFI Silicium) через IBootControl, после чего телефон перезагрузится.\n\n" +
                        "boot_a (Android) останется нетронутым.",
                    style = MaterialTheme.typography.bodySmall
                )
            },
            dismissButton = { TextButton(onClick = onDismiss) { Text("Отмена") } },
            confirmButton = {
                Button(
                    onClick = onConfirmBootWindows,
                    colors = ButtonDefaults.buttonColors(containerColor = SiColors.Cyan, contentColor = Color(0xFF04131E))
                ) { Text("Перезагрузить") }
            }
        )

        ConfirmDialogState.SwitchSlotBOnly -> AlertDialog(
            containerColor = SiColors.CardElevated,
            onDismissRequest = onDismiss,
            title = { Text("Переключить слот на B?") },
            text = {
                Text(
                    "Активный слот изменится на Slot B без немедленной перезагрузки. При следующем ребуте запустится Windows/UEFI.",
                    style = MaterialTheme.typography.bodySmall
                )
            },
            dismissButton = { TextButton(onClick = onDismiss) { Text("Отмена") } },
            confirmButton = {
                Button(onClick = onConfirmSwitchSlotBOnly) { Text("Переключить") }
            }
        )

        ConfirmDialogState.RebootRecovery -> AlertDialog(
            containerColor = SiColors.CardElevated,
            onDismissRequest = onDismiss,
            title = { Text("Перезагрузить в Recovery?") },
            text = { Text("Выполнить sync и перезагрузиться в режим восстановления.", style = MaterialTheme.typography.bodySmall) },
            dismissButton = { TextButton(onClick = onDismiss) { Text("Отмена") } },
            confirmButton = { Button(onClick = onConfirmRecovery) { Text("Перезагрузить") } }
        )

        ConfirmDialogState.RebootFastboot -> AlertDialog(
            containerColor = SiColors.CardElevated,
            onDismissRequest = onDismiss,
            title = { Text("Перезагрузить в Fastboot?") },
            text = { Text("Выполнить sync и перезагрузиться в загрузчик Fastboot.", style = MaterialTheme.typography.bodySmall) },
            dismissButton = { TextButton(onClick = onDismiss) { Text("Отмена") } },
            confirmButton = { Button(onClick = onConfirmFastboot) { Text("Перезагрузить") } }
        )

        is ConfirmDialogState.FlashUefi -> {
            val isValidUefi = dialog.info.kind == BootImageKind.SILICIUM_UEFI
            val allowConfirm = !strictValidation || isValidUefi
            AlertDialog(
                containerColor = SiColors.CardElevated,
                onDismissRequest = onDismiss,
                title = { Text("Прошить boot_b (Slot B)?") },
                text = {
                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        Text("Источник: ${dialog.sourceLabel}", style = MaterialTheme.typography.bodySmall)
                        Text("Цель: ${SafetyGuard.ALLOWED_UEFI_TARGET}", style = MaterialTheme.typography.bodySmall, color = SiColors.Cyan)
                        Text(
                            "Тип: ${dialog.info.kind.label} (hdr v${dialog.info.headerVersion})",
                            style = MaterialTheme.typography.bodySmall,
                            color = if (isValidUefi) SiColors.Emerald else SiColors.Coral
                        )
                        Text(
                            "Размер ядра: ${dialog.info.kernelSize} B | SHA: ${dialog.info.sha256Short}",
                            style = MaterialTheme.typography.bodySmall
                        )
                        if (!allowConfirm) {
                            Text(
                                "Заблокировано строгой проверкой: это не валидный образ Project Silicium UEFI!",
                                style = MaterialTheme.typography.bodySmall,
                                color = SiColors.Coral
                            )
                        } else {
                            Text(
                                "Перед записью автоматически выполнится бэкап текущего boot_b и SHA-256 верификация.",
                                style = MaterialTheme.typography.bodySmall,
                                color = SiColors.TextSecondary
                            )
                        }
                    }
                },
                dismissButton = { TextButton(onClick = onDismiss) { Text("Отмена") } },
                confirmButton = {
                    Button(
                        onClick = { onConfirmFlashUefi(dialog.file) },
                        enabled = allowConfirm,
                        colors = ButtonDefaults.buttonColors(containerColor = SiColors.Emerald, contentColor = Color(0xFF04180C))
                    ) { Text("Прошить boot_b") }
                }
            )
        }

        is ConfirmDialogState.UpdateBootEfi -> AlertDialog(
            containerColor = SiColors.CardElevated,
            onDismissRequest = onDismiss,
            title = { Text("Обновить BOOTAA64.EFI?") },
            text = {
                Text(
                    "Файл: ${dialog.displayName}\nБудет записан в EFI/Boot/BOOTAA64.EFI на разделе ESP (старый файл сохранится в .bak).",
                    style = MaterialTheme.typography.bodySmall
                )
            },
            dismissButton = { TextButton(onClick = onDismiss) { Text("Отмена") } },
            confirmButton = {
                Button(onClick = { onConfirmUpdateBootEfi(dialog.uri) }) { Text("Обновить") }
            }
        )

        is ConfirmDialogState.DeleteFiles -> {
            val preview = dialog.items.take(6).joinToString("\n") { "• ${it.name}" }
            val more = if (dialog.items.size > 6) "\n… и ещё ${dialog.items.size - 6}" else ""
            AlertDialog(
                containerColor = SiColors.CardElevated,
                onDismissRequest = onDismiss,
                title = { Text("Удалить ${dialog.items.size} эл.?") },
                text = {
                    Text(
                        "Действие необратимо (rm -rf):\n$preview$more",
                        style = MaterialTheme.typography.bodySmall,
                        color = SiColors.TextSecondary
                    )
                },
                dismissButton = { TextButton(onClick = onDismiss) { Text("Отмена") } },
                confirmButton = {
                    Button(
                        onClick = { onConfirmDeleteFiles(dialog.items) },
                        colors = ButtonDefaults.buttonColors(containerColor = SiColors.Coral, contentColor = Color.White)
                    ) { Text("Удалить") }
                }
            )
        }
    }
}
