package com.silicium.sicommand.ui.screens

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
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
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.ArrowBack
import androidx.compose.material.icons.rounded.ArrowUpward
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.ChevronRight
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Code
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.ContentCut
import androidx.compose.material.icons.rounded.ContentPaste
import androidx.compose.material.icons.rounded.CreateNewFolder
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.Description
import androidx.compose.material.icons.rounded.Download
import androidx.compose.material.icons.rounded.DriveFileMove
import androidx.compose.material.icons.rounded.DriveFileRenameOutline
import androidx.compose.material.icons.rounded.EditNote
import androidx.compose.material.icons.rounded.Folder
import androidx.compose.material.icons.rounded.FolderZip
import androidx.compose.material.icons.rounded.Image
import androidx.compose.material.icons.rounded.Info
import androidx.compose.material.icons.rounded.InsertDriveFile
import androidx.compose.material.icons.rounded.Link
import androidx.compose.material.icons.rounded.LockOpen
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material.icons.rounded.NoteAdd
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Save
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.SelectAll
import androidx.compose.material.icons.rounded.Sort
import androidx.compose.material.icons.rounded.SystemUpdateAlt
import androidx.compose.material.icons.rounded.UploadFile
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material.icons.rounded.VisibilityOff
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.Checkbox
import androidx.compose.material3.CheckboxDefaults
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.silicium.sicommand.core.ClipboardMode
import com.silicium.sicommand.core.FileEntry
import com.silicium.sicommand.core.FileManagerEngine
import com.silicium.sicommand.core.FileProperties
import com.silicium.sicommand.core.FileSortMode
import com.silicium.sicommand.core.PartitionInfo
import com.silicium.sicommand.core.PartitionType
import com.silicium.sicommand.core.TextFileContent
import com.silicium.sicommand.ui.SiUiState
import com.silicium.sicommand.ui.theme.SiColors
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

private sealed class FmDialog {
    data object NewFolder : FmDialog()
    data object NewFile : FmDialog()
    data class Rename(val entry: FileEntry) : FmDialog()
}

@Composable
fun FileManagerScreen(
    state: SiUiState,
    currentMountedPartition: PartitionInfo?,
    onOpenPath: (String) -> Unit,
    onOpenStorageRoot: (String) -> Unit,
    onNavigateUp: () -> Unit,
    onRefresh: () -> Unit,
    onRemountRw: () -> Unit,
    onEntryTap: (FileEntry) -> Unit,
    onEntryLongPress: (FileEntry) -> Unit,
    onSelectAll: () -> Unit,
    onClearSelection: () -> Unit,
    onCopySelected: () -> Unit,
    onCutSelected: () -> Unit,
    onDeleteSelected: () -> Unit,
    onCopySingle: (FileEntry) -> Unit,
    onCutSingle: (FileEntry) -> Unit,
    onDeleteSingle: (FileEntry) -> Unit,
    onPasteHere: () -> Unit,
    onClearClipboard: () -> Unit,
    onCreateFolder: (String) -> Unit,
    onCreateFile: (String) -> Unit,
    onRenameEntry: (FileEntry, String) -> Unit,
    onOpenTextEditor: (FileEntry) -> Unit,
    onOpenProperties: (FileEntry) -> Unit,
    onCloseProperties: () -> Unit,
    onExportToDownloads: (FileEntry) -> Unit,
    onImportFile: () -> Unit,
    onStageUefi: (FileEntry) -> Unit,
    onStageBootEfi: (FileEntry) -> Unit,
    onToggleShowHidden: () -> Unit,
    onSetSortMode: (FileSortMode) -> Unit,
    onToggleSearch: () -> Unit,
    onSearchQueryChange: (String) -> Unit
) {
    val fm = state.fileManager
    val hasRoot = state.deviceStatus.hasRoot
    var fmDialog by remember { mutableStateOf<FmDialog?>(null) }
    var sortMenuExpanded by remember { mutableStateOf(false) }
    var createMenuExpanded by remember { mutableStateOf(false) }

    val winPart = state.partitions.firstOrNull { it.type == PartitionType.WINDOWS }
    val espPart = state.partitions.firstOrNull { it.type == PartitionType.ESP }
    val ubuntuPart = state.partitions.firstOrNull { it.type == PartitionType.UBUNTU && it.devicePath != null }

    Column(modifier = Modifier.fillMaxSize()) {
        // 1. Storage root chips
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState())
                .padding(horizontal = 12.dp, vertical = 8.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            StorageRootChip(
                label = "Android",
                subtitle = "/sdcard",
                selected = fm.currentPath == "/sdcard" || fm.currentPath.startsWith("/sdcard/"),
                dotColor = SiColors.Emerald,
                onClick = { onOpenStorageRoot("android") }
            )
            StorageRootChip(
                label = "Windows",
                subtitle = when {
                    winPart?.isMounted == true && winPart.isReadOnly -> "RO"
                    winPart?.isMounted == true -> "RW"
                    winPart?.devicePath != null -> "откл."
                    else -> "нет"
                },
                selected = fm.currentPath == PartitionType.WINDOWS.mountPoint ||
                    fm.currentPath.startsWith("${PartitionType.WINDOWS.mountPoint}/"),
                dotColor = when {
                    winPart?.isMounted == true && winPart.isReadOnly -> SiColors.Amber
                    winPart?.isMounted == true -> SiColors.Emerald
                    winPart?.devicePath != null -> SiColors.TextMuted
                    else -> SiColors.Coral
                },
                enabled = hasRoot && (state.partitions.isEmpty() || winPart?.devicePath != null),
                onClick = { onOpenStorageRoot("windows") }
            )
            StorageRootChip(
                label = "ESP",
                subtitle = when {
                    espPart?.isMounted == true && espPart.isReadOnly -> "RO"
                    espPart?.isMounted == true -> "RW"
                    espPart?.devicePath != null -> "откл."
                    else -> "нет"
                },
                selected = fm.currentPath == PartitionType.ESP.mountPoint ||
                    fm.currentPath.startsWith("${PartitionType.ESP.mountPoint}/"),
                dotColor = when {
                    espPart?.isMounted == true && espPart.isReadOnly -> SiColors.Amber
                    espPart?.isMounted == true -> SiColors.Emerald
                    espPart?.devicePath != null -> SiColors.TextMuted
                    else -> SiColors.Coral
                },
                enabled = hasRoot && (state.partitions.isEmpty() || espPart?.devicePath != null),
                onClick = { onOpenStorageRoot("esp") }
            )
            if (ubuntuPart != null) {
                StorageRootChip(
                    label = "Ubuntu",
                    subtitle = if (ubuntuPart.isMounted) (if (ubuntuPart.isReadOnly) "RO" else "RW") else "откл.",
                    selected = fm.currentPath == PartitionType.UBUNTU.mountPoint ||
                        fm.currentPath.startsWith("${PartitionType.UBUNTU.mountPoint}/"),
                    dotColor = if (ubuntuPart.isMounted) (if (ubuntuPart.isReadOnly) SiColors.Amber else SiColors.Emerald) else SiColors.TextMuted,
                    enabled = hasRoot,
                    onClick = { onOpenStorageRoot("ubuntu") }
                )
            }
            StorageRootChip(
                label = "Root",
                subtitle = "/",
                selected = !fm.currentPath.startsWith("/sdcard") &&
                    !fm.currentPath.startsWith("/mnt/sicommander/"),
                dotColor = SiColors.Cyan,
                enabled = hasRoot,
                onClick = { onOpenStorageRoot("root") }
            )
        }

        // 2. Breadcrumb path bar
        Surface(
            color = SiColors.Surface,
            modifier = Modifier.fillMaxWidth()
        ) {
            Column {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 6.dp, vertical = 4.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    IconButton(
                        onClick = onNavigateUp,
                        enabled = fm.currentPath != "/",
                        modifier = Modifier.size(34.dp)
                    ) {
                        Icon(
                            Icons.Rounded.ArrowUpward,
                            contentDescription = "Вверх",
                            tint = if (fm.currentPath != "/") SiColors.Cyan else SiColors.TextMuted,
                            modifier = Modifier.size(18.dp)
                        )
                    }
                    BreadcrumbBar(
                        path = fm.currentPath,
                        onOpenPath = onOpenPath,
                        modifier = Modifier.weight(1f)
                    )
                }

                // Compact action toolbar
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 8.dp, vertical = 2.dp),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        text = "${fm.entries.size} эл. • ${fm.sortMode.label}",
                        style = MaterialTheme.typography.bodySmall,
                        color = SiColors.TextMuted,
                        modifier = Modifier.padding(start = 6.dp)
                    )
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        IconButton(onClick = onToggleSearch, modifier = Modifier.size(36.dp)) {
                            Icon(
                                Icons.Rounded.Search,
                                contentDescription = "Поиск",
                                tint = if (fm.isSearchVisible) SiColors.Cyan else SiColors.TextSecondary,
                                modifier = Modifier.size(19.dp)
                            )
                        }
                        Box {
                            IconButton(onClick = { sortMenuExpanded = true }, modifier = Modifier.size(36.dp)) {
                                Icon(Icons.Rounded.Sort, contentDescription = "Сортировка", tint = SiColors.TextSecondary, modifier = Modifier.size(19.dp))
                            }
                            DropdownMenu(
                                expanded = sortMenuExpanded,
                                onDismissRequest = { sortMenuExpanded = false },
                                modifier = Modifier.background(SiColors.CardElevated)
                            ) {
                                FileSortMode.values().forEach { mode ->
                                    DropdownMenuItem(
                                        text = {
                                            Text(
                                                mode.label,
                                                color = if (fm.sortMode == mode) SiColors.Cyan else SiColors.TextPrimary,
                                                fontWeight = if (fm.sortMode == mode) FontWeight.Bold else FontWeight.Normal
                                            )
                                        },
                                        onClick = {
                                            sortMenuExpanded = false
                                            onSetSortMode(mode)
                                        }
                                    )
                                }
                            }
                        }
                        IconButton(onClick = onToggleShowHidden, modifier = Modifier.size(36.dp)) {
                            Icon(
                                if (fm.showHidden) Icons.Rounded.Visibility else Icons.Rounded.VisibilityOff,
                                contentDescription = "Скрытые файлы",
                                tint = if (fm.showHidden) SiColors.Cyan else SiColors.TextSecondary,
                                modifier = Modifier.size(19.dp)
                            )
                        }
                        IconButton(onClick = onRefresh, enabled = hasRoot, modifier = Modifier.size(36.dp)) {
                            Icon(Icons.Rounded.Refresh, contentDescription = "Обновить", tint = SiColors.TextSecondary, modifier = Modifier.size(19.dp))
                        }
                        Box {
                            IconButton(
                                onClick = { createMenuExpanded = true },
                                enabled = hasRoot,
                                modifier = Modifier.size(36.dp)
                            ) {
                                Icon(Icons.Rounded.Add, contentDescription = "Создать", tint = SiColors.Cyan, modifier = Modifier.size(22.dp))
                            }
                            DropdownMenu(
                                expanded = createMenuExpanded,
                                onDismissRequest = { createMenuExpanded = false },
                                modifier = Modifier.background(SiColors.CardElevated)
                            ) {
                                DropdownMenuItem(
                                    leadingIcon = { Icon(Icons.Rounded.CreateNewFolder, null, tint = SiColors.Cyan) },
                                    text = { Text("Новая папка") },
                                    onClick = {
                                        createMenuExpanded = false
                                        fmDialog = FmDialog.NewFolder
                                    }
                                )
                                DropdownMenuItem(
                                    leadingIcon = { Icon(Icons.Rounded.NoteAdd, null, tint = SiColors.Emerald) },
                                    text = { Text("Новый файл") },
                                    onClick = {
                                        createMenuExpanded = false
                                        fmDialog = FmDialog.NewFile
                                    }
                                )
                                DropdownMenuItem(
                                    leadingIcon = { Icon(Icons.Rounded.UploadFile, null, tint = SiColors.Amber) },
                                    text = { Text("Импорт файла с телефона") },
                                    onClick = {
                                        createMenuExpanded = false
                                        onImportFile()
                                    }
                                )
                            }
                        }
                    }
                }
                HorizontalDivider(color = SiColors.Border, thickness = 1.dp)
            }
        }

        // 3. Search field
        if (fm.isSearchVisible) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(SiColors.Surface)
                    .padding(horizontal = 12.dp, vertical = 6.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                OutlinedTextField(
                    value = fm.searchQuery,
                    onValueChange = onSearchQueryChange,
                    placeholder = { Text("Поиск в текущей папке…", fontSize = 13.sp) },
                    singleLine = true,
                    modifier = Modifier.weight(1f),
                    trailingIcon = {
                        if (fm.searchQuery.isNotEmpty()) {
                            IconButton(onClick = { onSearchQueryChange("") }) {
                                Icon(Icons.Rounded.Close, contentDescription = "Очистить", modifier = Modifier.size(18.dp))
                            }
                        }
                    }
                )
            }
        }

        // 4. Read-only mount helper banner
        if (currentMountedPartition != null && currentMountedPartition.isReadOnly) {
            Surface(color = SiColors.AmberDark, modifier = Modifier.fillMaxWidth()) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 12.dp, vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    Text(
                        "${currentMountedPartition.type.displayName} открыт только для чтения (RO)",
                        style = MaterialTheme.typography.bodySmall,
                        color = SiColors.Amber,
                        modifier = Modifier.weight(1f)
                    )
                    TextButton(
                        onClick = onRemountRw,
                        contentPadding = PaddingValues(horizontal = 8.dp, vertical = 2.dp)
                    ) {
                        Icon(Icons.Rounded.LockOpen, null, tint = SiColors.Amber, modifier = Modifier.size(14.dp))
                        Spacer(Modifier.width(4.dp))
                        Text("В RW", color = SiColors.Amber, fontWeight = FontWeight.Bold, fontSize = 12.sp)
                    }
                }
            }
        }

        // 5. Multi-select action bar
        if (fm.selectedPaths.isNotEmpty()) {
            Surface(color = SiColors.CyanDark, modifier = Modifier.fillMaxWidth()) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 10.dp, vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    Text(
                        "Выбрано: ${fm.selectedPaths.size}",
                        color = SiColors.Cyan,
                        fontWeight = FontWeight.Bold,
                        fontSize = 13.sp,
                        modifier = Modifier.padding(start = 4.dp)
                    )
                    Row {
                        IconButton(onClick = onSelectAll, modifier = Modifier.size(34.dp)) {
                            Icon(Icons.Rounded.SelectAll, contentDescription = "Выбрать всё", tint = SiColors.Cyan, modifier = Modifier.size(19.dp))
                        }
                        IconButton(onClick = onCopySelected, modifier = Modifier.size(34.dp)) {
                            Icon(Icons.Rounded.ContentCopy, contentDescription = "Копировать", tint = SiColors.TextPrimary, modifier = Modifier.size(18.dp))
                        }
                        IconButton(onClick = onCutSelected, modifier = Modifier.size(34.dp)) {
                            Icon(Icons.Rounded.ContentCut, contentDescription = "Вырезать", tint = SiColors.TextPrimary, modifier = Modifier.size(18.dp))
                        }
                        IconButton(onClick = onDeleteSelected, modifier = Modifier.size(34.dp)) {
                            Icon(Icons.Rounded.Delete, contentDescription = "Удалить", tint = SiColors.Coral, modifier = Modifier.size(19.dp))
                        }
                        IconButton(onClick = onClearSelection, modifier = Modifier.size(34.dp)) {
                            Icon(Icons.Rounded.Close, contentDescription = "Сбросить", tint = SiColors.TextSecondary, modifier = Modifier.size(18.dp))
                        }
                    }
                }
            }
        }

        // 6. Clipboard paste banner
        fm.clipboard?.let { cb ->
            Surface(color = SiColors.EmeraldDark, modifier = Modifier.fillMaxWidth()) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 12.dp, vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    Text(
                        "${cb.mode.label}: ${cb.items.size} эл.",
                        color = SiColors.Emerald,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold,
                        modifier = Modifier.weight(1f)
                    )
                    Button(
                        onClick = onPasteHere,
                        shape = RoundedCornerShape(8.dp),
                        colors = ButtonDefaults.buttonColors(containerColor = SiColors.Emerald, contentColor = Color(0xFF04180C)),
                        contentPadding = PaddingValues(horizontal = 10.dp, vertical = 4.dp),
                        modifier = Modifier.height(30.dp)
                    ) {
                        Icon(Icons.Rounded.ContentPaste, null, modifier = Modifier.size(14.dp))
                        Spacer(Modifier.width(4.dp))
                        Text("Вставить сюда", fontSize = 11.sp, fontWeight = FontWeight.Bold)
                    }
                    IconButton(onClick = onClearClipboard, modifier = Modifier.size(30.dp)) {
                        Icon(Icons.Rounded.Close, contentDescription = "Очистить буфер", tint = SiColors.TextSecondary, modifier = Modifier.size(16.dp))
                    }
                }
            }
        }

        if (fm.isLoadingDir) {
            LinearProgressIndicator(
                modifier = Modifier.fillMaxWidth().height(2.dp),
                color = SiColors.Cyan,
                trackColor = SiColors.Surface
            )
        }

        // 7. File list body
        Box(modifier = Modifier.fillMaxSize().weight(1f)) {
            when {
                !hasRoot -> {
                    EmptyStateBox(
                        title = "Нужен root-доступ",
                        subtitle = "Выдайте права SiCommander в KernelSU, чтобы просматривать Windows, ESP и системные разделы."
                    )
                }

                fm.dirError != null -> {
                    EmptyStateBox(
                        title = "Не удалось открыть каталог",
                        subtitle = fm.dirError
                    )
                }

                !fm.isLoadingDir && fm.entries.isEmpty() -> {
                    EmptyStateBox(
                        title = if (fm.searchQuery.isNotBlank()) "Ничего не найдено" else "Папка пуста",
                        subtitle = if (fm.searchQuery.isNotBlank()) "Попробуйте изменить строку поиска." else "Нажмите «+» сверху, чтобы создать папку, файл или импортировать файл."
                    )
                }

                else -> {
                    LazyColumn(
                        modifier = Modifier.fillMaxSize(),
                        contentPadding = PaddingValues(bottom = 16.dp)
                    ) {
                        items(fm.entries, key = { it.path }) { entry ->
                            FileEntryRow(
                                entry = entry,
                                isSelectionMode = fm.selectedPaths.isNotEmpty(),
                                isSelected = entry.path in fm.selectedPaths,
                                onClick = { onEntryTap(entry) },
                                onLongClick = { onEntryLongPress(entry) },
                                onOpenText = { onOpenTextEditor(entry) },
                                onCopy = { onCopySingle(entry) },
                                onCut = { onCutSingle(entry) },
                                onRename = { fmDialog = FmDialog.Rename(entry) },
                                onProperties = { onOpenProperties(entry) },
                                onExport = { onExportToDownloads(entry) },
                                onStageUefi = { onStageUefi(entry) },
                                onStageBootEfi = { onStageBootEfi(entry) },
                                onDelete = { onDeleteSingle(entry) }
                            )
                            HorizontalDivider(color = SiColors.Border.copy(alpha = 0.5f), thickness = 0.5.dp)
                        }
                    }
                }
            }
        }
    }

    // Create / Rename dialogs
    when (val dlg = fmDialog) {
        FmDialog.NewFolder -> NameInputDialog(
            title = "Новая папка",
            label = "Имя папки",
            initialValue = "",
            confirmText = "Создать",
            onDismiss = { fmDialog = null },
            onConfirm = { name ->
                fmDialog = null
                onCreateFolder(name)
            }
        )

        FmDialog.NewFile -> NameInputDialog(
            title = "Новый файл",
            label = "Имя файла (например: test.txt)",
            initialValue = "",
            confirmText = "Создать",
            onDismiss = { fmDialog = null },
            onConfirm = { name ->
                fmDialog = null
                onCreateFile(name)
            }
        )

        is FmDialog.Rename -> NameInputDialog(
            title = "Переименовать",
            label = "Новое имя",
            initialValue = dlg.entry.name,
            confirmText = "Сохранить",
            onDismiss = { fmDialog = null },
            onConfirm = { name ->
                fmDialog = null
                onRenameEntry(dlg.entry, name)
            }
        )

        null -> Unit
    }

    // Properties & SHA-256 dialog
    fm.activeProperties?.let { props ->
        PropertiesDialog(props = props, onDismiss = onCloseProperties)
    }
}

@Composable
private fun StorageRootChip(
    label: String,
    subtitle: String,
    selected: Boolean,
    dotColor: Color,
    enabled: Boolean = true,
    onClick: () -> Unit
) {
    Surface(
        color = if (selected) SiColors.CyanDark else SiColors.Card,
        shape = RoundedCornerShape(10.dp),
        border = BorderStroke(
            width = 1.dp,
            color = if (selected) SiColors.Cyan else SiColors.Border
        ),
        modifier = Modifier
            .clip(RoundedCornerShape(10.dp))
            .clickable(enabled = enabled, onClick = onClick)
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 10.dp, vertical = 7.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(7.dp)
                    .background(if (enabled) dotColor else SiColors.TextMuted.copy(alpha = 0.4f), CircleShape)
            )
            Text(
                text = label,
                fontSize = 12.sp,
                fontWeight = if (selected) FontWeight.Bold else FontWeight.Medium,
                color = if (enabled) (if (selected) SiColors.Cyan else SiColors.TextPrimary) else SiColors.TextMuted
            )
            Text(
                text = subtitle,
                fontSize = 10.sp,
                color = SiColors.TextMuted,
                fontFamily = FontFamily.Monospace
            )
        }
    }
}

@Composable
private fun BreadcrumbBar(
    path: String,
    onOpenPath: (String) -> Unit,
    modifier: Modifier = Modifier
) {
    val norm = FileManagerEngine.normalizePath(path)
    val segments = remember(norm) {
        buildList<Pair<String, String>> {
            when {
                norm == PartitionType.WINDOWS.mountPoint || norm.startsWith("${PartitionType.WINDOWS.mountPoint}/") -> {
                    add("C:" to PartitionType.WINDOWS.mountPoint)
                    val rest = norm.removePrefix(PartitionType.WINDOWS.mountPoint).trimStart('/')
                    var acc = PartitionType.WINDOWS.mountPoint
                    if (rest.isNotEmpty()) {
                        rest.split('/').forEach { part ->
                            acc = "$acc/$part"
                            add(part to acc)
                        }
                    }
                }

                norm == PartitionType.ESP.mountPoint || norm.startsWith("${PartitionType.ESP.mountPoint}/") -> {
                    add("ESP" to PartitionType.ESP.mountPoint)
                    val rest = norm.removePrefix(PartitionType.ESP.mountPoint).trimStart('/')
                    var acc = PartitionType.ESP.mountPoint
                    if (rest.isNotEmpty()) {
                        rest.split('/').forEach { part ->
                            acc = "$acc/$part"
                            add(part to acc)
                        }
                    }
                }

                else -> {
                    add("/" to "/")
                    val rest = norm.trimStart('/')
                    var acc = ""
                    if (rest.isNotEmpty()) {
                        rest.split('/').forEach { part ->
                            acc = "$acc/$part"
                            add(part to acc)
                        }
                    }
                }
            }
        }
    }

    Row(
        modifier = modifier.horizontalScroll(rememberScrollState()),
        verticalAlignment = Alignment.CenterVertically
    ) {
        segments.forEachIndexed { idx, (label, target) ->
            if (idx > 0) {
                Icon(
                    Icons.Rounded.ChevronRight,
                    contentDescription = null,
                    tint = SiColors.TextMuted,
                    modifier = Modifier.size(14.dp)
                )
            }
            Text(
                text = label,
                fontSize = 12.sp,
                fontFamily = FontFamily.Monospace,
                fontWeight = if (idx == segments.lastIndex) FontWeight.Bold else FontWeight.Normal,
                color = if (idx == segments.lastIndex) SiColors.Cyan else SiColors.TextSecondary,
                modifier = Modifier
                    .clip(RoundedCornerShape(6.dp))
                    .clickable { onOpenPath(target) }
                    .padding(horizontal = 5.dp, vertical = 4.dp)
            )
        }
    }
}

@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun FileEntryRow(
    entry: FileEntry,
    isSelectionMode: Boolean,
    isSelected: Boolean,
    onClick: () -> Unit,
    onLongClick: () -> Unit,
    onOpenText: () -> Unit,
    onCopy: () -> Unit,
    onCut: () -> Unit,
    onRename: () -> Unit,
    onProperties: () -> Unit,
    onExport: () -> Unit,
    onStageUefi: () -> Unit,
    onStageBootEfi: () -> Unit,
    onDelete: () -> Unit
) {
    var menuExpanded by remember { mutableStateOf(false) }
    val (icon, iconTint) = remember(entry) { iconForEntry(entry) }
    val dateStr = remember(entry.modifiedEpochSec) {
        if (entry.modifiedEpochSec > 0L) {
            SimpleDateFormat("dd.MM.yy HH:mm", Locale.US).format(Date(entry.modifiedEpochSec * 1000L))
        } else "—"
    }
    val lower = entry.name.lowercase(Locale.ROOT)
    val isImg = !entry.isDirectory && lower.endsWith(".img")
    val isEfi = !entry.isDirectory && lower.endsWith(".efi")

    Row(
        modifier = Modifier
            .fillMaxWidth()
            .background(if (isSelected) SiColors.CyanDark.copy(alpha = 0.55f) else Color.Transparent)
            .combinedClickable(onClick = onClick, onLongClick = onLongClick)
            .padding(start = 12.dp, end = 4.dp, top = 9.dp, bottom = 9.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        if (isSelectionMode) {
            Checkbox(
                checked = isSelected,
                onCheckedChange = { onClick() },
                colors = CheckboxDefaults.colors(
                    checkedColor = SiColors.Cyan,
                    uncheckedColor = SiColors.TextMuted,
                    checkmarkColor = Color(0xFF04131E)
                ),
                modifier = Modifier.size(32.dp)
            )
        } else {
            Box(
                modifier = Modifier
                    .size(36.dp)
                    .background(iconTint.copy(alpha = 0.14f), RoundedCornerShape(9.dp)),
                contentAlignment = Alignment.Center
            ) {
                Icon(icon, contentDescription = null, tint = iconTint, modifier = Modifier.size(20.dp))
            }
        }

        Spacer(Modifier.width(12.dp))

        Column(modifier = Modifier.weight(1f)) {
            Text(
                text = entry.name,
                style = MaterialTheme.typography.bodyMedium,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                color = if (entry.name.startsWith('.')) SiColors.TextSecondary else SiColors.TextPrimary
            )
            Spacer(Modifier.height(1.dp))
            val meta = buildString {
                if (entry.isDirectory) append("Папка")
                else if (entry.isSymlink) append("Ссылка")
                else append(FileManagerEngine.formatFileSize(entry.sizeBytes))
                append(" • ")
                append(dateStr)
                if (entry.permissions.isNotBlank()) {
                    append(" • ")
                    append(entry.permissions)
                }
            }
            Text(
                text = meta,
                style = MaterialTheme.typography.bodySmall.copy(
                    fontFamily = FontFamily.Monospace,
                    fontSize = 10.sp
                ),
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                color = SiColors.TextMuted
            )
        }

        Box {
            IconButton(onClick = { menuExpanded = true }, modifier = Modifier.size(36.dp)) {
                Icon(Icons.Rounded.MoreVert, contentDescription = "Действия", tint = SiColors.TextMuted, modifier = Modifier.size(18.dp))
            }
            DropdownMenu(
                expanded = menuExpanded,
                onDismissRequest = { menuExpanded = false },
                modifier = Modifier.background(SiColors.CardElevated)
            ) {
                if (!entry.isDirectory) {
                    DropdownMenuItem(
                        leadingIcon = { Icon(Icons.Rounded.EditNote, null, tint = SiColors.Cyan) },
                        text = { Text("Открыть как текст") },
                        onClick = {
                            menuExpanded = false
                            onOpenText()
                        }
                    )
                }
                if (isImg) {
                    DropdownMenuItem(
                        leadingIcon = { Icon(Icons.Rounded.SystemUpdateAlt, null, tint = SiColors.Emerald) },
                        text = { Text("Прошить в boot_b (UEFI)") },
                        onClick = {
                            menuExpanded = false
                            onStageUefi()
                        }
                    )
                }
                if (isEfi) {
                    DropdownMenuItem(
                        leadingIcon = { Icon(Icons.Rounded.Memory, null, tint = SiColors.Emerald) },
                        text = { Text("Установить как BOOTAA64.EFI") },
                        onClick = {
                            menuExpanded = false
                            onStageBootEfi()
                        }
                    )
                }
                DropdownMenuItem(
                    leadingIcon = { Icon(Icons.Rounded.ContentCopy, null, tint = SiColors.TextSecondary) },
                    text = { Text("Копировать") },
                    onClick = {
                        menuExpanded = false
                        onCopy()
                    }
                )
                DropdownMenuItem(
                    leadingIcon = { Icon(Icons.Rounded.DriveFileMove, null, tint = SiColors.TextSecondary) },
                    text = { Text("Вырезать") },
                    onClick = {
                        menuExpanded = false
                        onCut()
                    }
                )
                DropdownMenuItem(
                    leadingIcon = { Icon(Icons.Rounded.DriveFileRenameOutline, null, tint = SiColors.TextSecondary) },
                    text = { Text("Переименовать") },
                    onClick = {
                        menuExpanded = false
                        onRename()
                    }
                )
                DropdownMenuItem(
                    leadingIcon = { Icon(Icons.Rounded.Download, null, tint = SiColors.TextSecondary) },
                    text = { Text("В /sdcard/Download") },
                    onClick = {
                        menuExpanded = false
                        onExport()
                    }
                )
                DropdownMenuItem(
                    leadingIcon = { Icon(Icons.Rounded.Info, null, tint = SiColors.Cyan) },
                    text = { Text("Свойства и SHA-256") },
                    onClick = {
                        menuExpanded = false
                        onProperties()
                    }
                )
                HorizontalDivider(color = SiColors.Border)
                DropdownMenuItem(
                    leadingIcon = { Icon(Icons.Rounded.Delete, null, tint = SiColors.Coral) },
                    text = { Text("Удалить", color = SiColors.Coral) },
                    onClick = {
                        menuExpanded = false
                        onDelete()
                    }
                )
            }
        }
    }
}

private fun iconForEntry(entry: FileEntry): Pair<ImageVector, Color> {
    if (entry.isDirectory) return Icons.Rounded.Folder to SiColors.Cyan
    if (entry.isSymlink) return Icons.Rounded.Link to SiColors.Amber
    val ext = entry.name.substringAfterLast('.', "").lowercase(Locale.ROOT)
    return when (ext) {
        "img", "efi", "bin", "iso", "fd" -> Icons.Rounded.Memory to SiColors.Emerald
        "dll", "exe", "sys", "drv" -> Icons.Rounded.Code to SiColors.Cyan
        "zip", "7z", "tar", "gz", "xz", "lz4", "rar", "apk" -> Icons.Rounded.FolderZip to SiColors.Amber
        "png", "jpg", "jpeg", "webp", "bmp", "gif" -> Icons.Rounded.Image to Color(0xFFA78BFA)
        "txt", "log", "conf", "cfg", "ini", "json", "xml", "md", "nsh", "bat", "ps1", "sh", "inf", "reg", "csv" ->
            Icons.Rounded.Description to SiColors.TextPrimary
        else -> Icons.Rounded.InsertDriveFile to SiColors.TextSecondary
    }
}

@Composable
private fun EmptyStateBox(title: String, subtitle: String) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .padding(28.dp),
        verticalArrangement = Arrangement.Center,
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        Text(title, style = MaterialTheme.typography.titleMedium, color = SiColors.TextSecondary)
        Spacer(Modifier.height(6.dp))
        Text(subtitle, style = MaterialTheme.typography.bodySmall, color = SiColors.TextMuted)
    }
}

@Composable
private fun NameInputDialog(
    title: String,
    label: String,
    initialValue: String,
    confirmText: String,
    onDismiss: () -> Unit,
    onConfirm: (String) -> Unit
) {
    var value by remember(initialValue) { mutableStateOf(initialValue) }
    val valid = FileManagerEngine.isValidEntryName(value)

    AlertDialog(
        containerColor = SiColors.CardElevated,
        onDismissRequest = onDismiss,
        title = { Text(title) },
        text = {
            OutlinedTextField(
                value = value,
                onValueChange = { value = it },
                label = { Text(label) },
                singleLine = true,
                modifier = Modifier.fillMaxWidth()
            )
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Отмена") } },
        confirmButton = {
            Button(
                onClick = { onConfirm(value.trim()) },
                enabled = valid,
                colors = ButtonDefaults.buttonColors(containerColor = SiColors.Cyan, contentColor = Color(0xFF04131E))
            ) { Text(confirmText) }
        }
    )
}

@Composable
private fun PropertiesDialog(
    props: FileProperties,
    onDismiss: () -> Unit
) {
    val clipboard = LocalClipboardManager.current
    val e = props.entry
    val dateStr = if (e.modifiedEpochSec > 0L) {
        SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(Date(e.modifiedEpochSec * 1000L))
    } else "—"

    AlertDialog(
        containerColor = SiColors.CardElevated,
        onDismissRequest = onDismiss,
        title = { Text(e.name, maxLines = 2, overflow = TextOverflow.Ellipsis) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text("Путь: ${e.path}", style = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace))
                Text(
                    "Тип: ${when { e.isDirectory -> "Каталог"; e.isSymlink -> "Символическая ссылка"; else -> "Файл" }}",
                    style = MaterialTheme.typography.bodySmall
                )
                if (props.symlinkTarget != null) {
                    Text("Цель ссылки: ${props.symlinkTarget}", style = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace), color = SiColors.Amber)
                }
                if (e.isDirectory) {
                    Text("Элементов внутри: ${props.childCount ?: "—"}", style = MaterialTheme.typography.bodySmall)
                } else {
                    Text("Размер: ${FileManagerEngine.formatFileSize(e.sizeBytes)} (${e.sizeBytes} B)", style = MaterialTheme.typography.bodySmall)
                }
                Text("Изменён: $dateStr", style = MaterialTheme.typography.bodySmall)
                Text("Права: ${e.permissions}", style = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace))
                if (props.sha256 != null) {
                    Text(
                        "SHA-256:\n${props.sha256}",
                        style = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace, fontSize = 10.sp),
                        color = SiColors.Emerald
                    )
                }
                Spacer(Modifier.height(4.dp))
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedButton(
                        onClick = { clipboard.setText(AnnotatedString(e.path)) },
                        shape = RoundedCornerShape(8.dp),
                        contentPadding = PaddingValues(horizontal = 8.dp, vertical = 4.dp)
                    ) {
                        Text("Коп. путь", fontSize = 11.sp)
                    }
                    if (props.sha256 != null) {
                        OutlinedButton(
                            onClick = { clipboard.setText(AnnotatedString(props.sha256)) },
                            shape = RoundedCornerShape(8.dp),
                            contentPadding = PaddingValues(horizontal = 8.dp, vertical = 4.dp)
                        ) {
                            Text("Коп. SHA", fontSize = 11.sp)
                        }
                    }
                }
            }
        },
        confirmButton = {
            Button(onClick = onDismiss) { Text("Закрыть") }
        }
    )
}

@Composable
fun TextEditorOverlay(
    editor: TextFileContent,
    onSave: (String) -> Unit,
    onClose: () -> Unit
) {
    var draft by remember(editor.path, editor.content) { mutableStateOf(editor.content) }
    val canSave = !editor.isReadOnlyFs && !editor.truncated && draft != editor.content

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(SiColors.Obsidian)
    ) {
        Surface(color = SiColors.Surface, modifier = Modifier.fillMaxWidth()) {
            Column {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 8.dp, vertical = 8.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    IconButton(onClick = onClose) {
                        Icon(Icons.Rounded.ArrowBack, contentDescription = "Закрыть", tint = SiColors.TextPrimary)
                    }
                    Column(modifier = Modifier.weight(1f)) {
                        Text(
                            editor.fileName,
                            style = MaterialTheme.typography.titleSmall,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                        Text(
                            editor.path,
                            style = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace, fontSize = 10.sp),
                            color = SiColors.TextMuted,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                    Spacer(Modifier.width(6.dp))
                    Button(
                        onClick = { onSave(draft) },
                        enabled = canSave,
                        shape = RoundedCornerShape(10.dp),
                        colors = ButtonDefaults.buttonColors(containerColor = SiColors.Cyan, contentColor = Color(0xFF04131E)),
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp)
                    ) {
                        Icon(Icons.Rounded.Save, contentDescription = null, modifier = Modifier.size(16.dp))
                        Spacer(Modifier.width(4.dp))
                        Text("Сохранить", fontSize = 12.sp, fontWeight = FontWeight.Bold)
                    }
                }

                if (editor.isReadOnlyFs || editor.truncated) {
                    Surface(color = SiColors.AmberDark, modifier = Modifier.fillMaxWidth()) {
                        Text(
                            text = buildString {
                                if (editor.isReadOnlyFs) append("Только чтение (RO). ")
                                if (editor.truncated) append("Файл > 512 KB — показано начало (сохранение заблокировано).")
                            },
                            color = SiColors.Amber,
                            style = MaterialTheme.typography.bodySmall,
                            modifier = Modifier.padding(horizontal = 14.dp, vertical = 6.dp)
                        )
                    }
                }
                HorizontalDivider(color = SiColors.Border)
            }
        }

        val vScroll = rememberScrollState()
        val hScroll = rememberScrollState()
        Box(
            modifier = Modifier
                .fillMaxSize()
                .weight(1f)
                .verticalScroll(vScroll)
                .horizontalScroll(hScroll)
                .padding(14.dp)
        ) {
            BasicTextField(
                value = draft,
                onValueChange = { if (!editor.isReadOnlyFs && !editor.truncated) draft = it },
                readOnly = editor.isReadOnlyFs || editor.truncated,
                textStyle = TextStyle(
                    fontFamily = FontFamily.Monospace,
                    fontSize = 12.sp,
                    lineHeight = 18.sp,
                    color = SiColors.TextPrimary
                ),
                cursorBrush = SolidColor(SiColors.Cyan),
                modifier = Modifier.fillMaxWidth()
            )
        }
    }
}
