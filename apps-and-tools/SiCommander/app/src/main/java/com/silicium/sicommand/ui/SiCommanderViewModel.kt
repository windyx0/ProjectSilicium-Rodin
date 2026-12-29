package com.silicium.sicommand.ui

import android.app.Application
import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.silicium.sicommand.core.BackupEntry
import com.silicium.sicommand.core.BootImageInfo
import com.silicium.sicommand.core.BootImageInspector
import com.silicium.sicommand.core.ClipboardMode
import com.silicium.sicommand.core.ConsoleEntry
import com.silicium.sicommand.core.DeviceStatus
import com.silicium.sicommand.core.FileClipboard
import com.silicium.sicommand.core.FileEntry
import com.silicium.sicommand.core.FileManagerEngine
import com.silicium.sicommand.core.FileProperties
import com.silicium.sicommand.core.FileSortMode
import com.silicium.sicommand.core.GitHubReleaseInfo
import com.silicium.sicommand.core.GitHubUpdater
import com.silicium.sicommand.core.PartitionInfo
import com.silicium.sicommand.core.PartitionManager
import com.silicium.sicommand.core.PartitionType
import com.silicium.sicommand.core.RootShell
import com.silicium.sicommand.core.SlotController
import com.silicium.sicommand.core.TextFileContent
import com.silicium.sicommand.core.UefiAndBackupManager
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import java.io.File
import java.io.FileOutputStream

enum class AppTab(val label: String) {
    DASHBOARD("Главная"),
    FILES("Файлы"),
    PARTITIONS("Разделы"),
    UEFI("UEFI"),
    CONSOLE("Консоль")
}

sealed class ConfirmDialogState {
    data object BootWindows : ConfirmDialogState()
    data object SwitchSlotBOnly : ConfirmDialogState()
    data object RebootRecovery : ConfirmDialogState()
    data object RebootFastboot : ConfirmDialogState()
    data class FlashUefi(val file: File, val info: BootImageInfo, val sourceLabel: String) : ConfirmDialogState()
    data class UpdateBootEfi(val uri: Uri, val displayName: String) : ConfirmDialogState()
    data class DeleteFiles(val items: List<FileEntry>) : ConfirmDialogState()
}

data class AppSettings(
    val githubRepo: String = "",
    val uefiAssetName: String = "Mu-rodin.img",
    val mountReadOnlyDefault: Boolean = true,
    val autoUnmountBeforeReboot: Boolean = true,
    val strictUefiValidation: Boolean = true
)

data class FileManagerState(
    val currentPath: String = "/sdcard",
    val entries: List<FileEntry> = emptyList(),
    val isLoadingDir: Boolean = false,
    val dirError: String? = null,
    val selectedPaths: Set<String> = emptySet(),
    val clipboard: FileClipboard? = null,
    val showHidden: Boolean = false,
    val sortMode: FileSortMode = FileSortMode.NAME_ASC,
    val searchQuery: String = "",
    val isSearchVisible: Boolean = false,
    val activeEditor: TextFileContent? = null,
    val activeProperties: FileProperties? = null
)

data class SiUiState(
    val selectedTab: AppTab = AppTab.DASHBOARD,
    val isBusy: Boolean = false,
    val busyMessage: String = "",
    val deviceStatus: DeviceStatus = DeviceStatus(),
    val partitions: List<PartitionInfo> = emptyList(),
    val backups: List<BackupEntry> = emptyList(),
    val fileManager: FileManagerState = FileManagerState(),
    val latestRelease: GitHubReleaseInfo? = null,
    val downloadProgress: Float? = null,
    val settings: AppSettings = AppSettings(),
    val statusBanner: String? = null,
    val statusIsError: Boolean = false,
    val confirmDialog: ConfirmDialogState? = null
)

class SiCommanderViewModel(application: Application) : AndroidViewModel(application) {

    private val prefs = application.getSharedPreferences("sicommand_prefs", Context.MODE_PRIVATE)
    val partitionManager = PartitionManager(application)
    private val uefiManager = UefiAndBackupManager(partitionManager)

    private var cachedRawEntries: List<FileEntry> = emptyList()

    private val _uiState = MutableStateFlow(SiUiState(settings = loadSettings()))
    val uiState: StateFlow<SiUiState> = _uiState.asStateFlow()

    val consoleEntries: StateFlow<List<ConsoleEntry>> = RootShell.consoleEntries

    init {
        refreshAll()
    }

    private fun loadSettings(): AppSettings = AppSettings(
        githubRepo = prefs.getString("github_repo", "") ?: "",
        uefiAssetName = prefs.getString("uefi_asset_name", "Mu-rodin.img") ?: "Mu-rodin.img",
        mountReadOnlyDefault = prefs.getBoolean("mount_ro_default", true),
        autoUnmountBeforeReboot = prefs.getBoolean("auto_unmount_reboot", true),
        strictUefiValidation = prefs.getBoolean("strict_uefi", true)
    )

    fun updateSettings(transform: (AppSettings) -> AppSettings) {
        val next = transform(_uiState.value.settings)
        prefs.edit()
            .putString("github_repo", next.githubRepo.trim())
            .putString("uefi_asset_name", next.uefiAssetName.trim().ifBlank { "Mu-rodin.img" })
            .putBoolean("mount_ro_default", next.mountReadOnlyDefault)
            .putBoolean("auto_unmount_reboot", next.autoUnmountBeforeReboot)
            .putBoolean("strict_uefi", next.strictUefiValidation)
            .apply()
        _uiState.update { it.copy(settings = next) }
    }

    fun selectTab(tab: AppTab) {
        _uiState.update { it.copy(selectedTab = tab) }
        if (tab == AppTab.FILES && _uiState.value.deviceStatus.hasRoot && _uiState.value.fileManager.entries.isEmpty() && !_uiState.value.fileManager.isLoadingDir) {
            openPath(_uiState.value.fileManager.currentPath)
        }
    }

    fun showDialog(dialog: ConfirmDialogState) {
        _uiState.update { it.copy(confirmDialog = dialog) }
    }

    fun dismissDialog() {
        _uiState.update { it.copy(confirmDialog = null) }
    }

    fun clearBanner() {
        _uiState.update { it.copy(statusBanner = null, statusIsError = false) }
    }

    fun refreshAll() {
        runBusy("Проверка устройства и разделов…") {
            val status = RootShell.probeEnvironment()
            val parts = if (status.hasRoot) partitionManager.discoverPartitions() else emptyList()
            val backups = if (status.hasRoot) uefiManager.listBackups() else emptyList()
            _uiState.update {
                it.copy(
                    deviceStatus = status,
                    partitions = parts,
                    backups = backups
                )
            }
            if (status.hasRoot) {
                loadDirectoryInternal(_uiState.value.fileManager.currentPath)
            }
        }
    }

    fun refreshPartitions() {
        runBusy("Обновление списка разделов…") {
            val parts = partitionManager.discoverPartitions()
            _uiState.update { it.copy(partitions = parts) }
        }
    }

    fun mountPartition(type: PartitionType, readOnly: Boolean) {
        runBusy("Монтирование ${type.displayName} (${if (readOnly) "RO" else "RW"})…") {
            val res = partitionManager.mountPartition(type, readOnly)
            val parts = partitionManager.discoverPartitions()
            _uiState.update { it.copy(partitions = parts) }
            showResult(res)
        }
    }

    fun unmountPartition(type: PartitionType) {
        runBusy("Размонтирование ${type.displayName}…") {
            val res = partitionManager.unmountPartition(type)
            val parts = partitionManager.discoverPartitions()
            _uiState.update { it.copy(partitions = parts) }
            showResult(res)
        }
    }

    fun unmountAll() {
        runBusy("Размонтирование всех разделов…") {
            val res = partitionManager.unmountAll()
            val parts = partitionManager.discoverPartitions()
            _uiState.update { it.copy(partitions = parts) }
            showResult(res)
        }
    }

    fun browsePartition(type: PartitionType) {
        _uiState.update { it.copy(selectedTab = AppTab.FILES) }
        openPath(type.mountPoint)
    }

    // -------------------------------------------------------------------------
    // File Manager Actions
    // -------------------------------------------------------------------------

    fun openPath(path: String) {
        val norm = FileManagerEngine.normalizePath(path)
        viewModelScope.launch {
            loadDirectoryInternal(norm)
        }
    }

    fun refreshCurrentDir() {
        openPath(_uiState.value.fileManager.currentPath)
    }

    private suspend fun loadDirectoryInternal(path: String) {
        val fm = _uiState.value.fileManager
        _uiState.update {
            it.copy(
                fileManager = it.fileManager.copy(
                    currentPath = path,
                    isLoadingDir = true,
                    dirError = null,
                    selectedPaths = emptySet()
                )
            )
        }
        val res = FileManagerEngine.listDirectory(
            path = path,
            showHidden = true, // fetch all once for instant client-side filtering/sorting
            sortMode = fm.sortMode,
            searchQuery = ""
        )
        res.onSuccess { allEntries ->
            cachedRawEntries = allEntries
            applyLocalFilterAndSort(pathOverride = path, isLoading = false, error = null)
        }.onFailure { err ->
            cachedRawEntries = emptyList()
            _uiState.update {
                it.copy(
                    fileManager = it.fileManager.copy(
                        currentPath = path,
                        entries = emptyList(),
                        isLoadingDir = false,
                        dirError = err.message ?: "Ошибка чтения каталога"
                    )
                )
            }
        }
    }

    private fun applyLocalFilterAndSort(
        pathOverride: String? = null,
        showHiddenOverride: Boolean? = null,
        sortModeOverride: FileSortMode? = null,
        searchOverride: String? = null,
        isLoading: Boolean = false,
        error: String? = null
    ) {
        _uiState.update { st ->
            val cur = st.fileManager
            val showHidden = showHiddenOverride ?: cur.showHidden
            val sortMode = sortModeOverride ?: cur.sortMode
            val search = searchOverride ?: cur.searchQuery
            val filtered = FileManagerEngine.sortAndFilter(cachedRawEntries, showHidden, sortMode, search)
            st.copy(
                fileManager = cur.copy(
                    currentPath = pathOverride ?: cur.currentPath,
                    entries = filtered,
                    showHidden = showHidden,
                    sortMode = sortMode,
                    searchQuery = search,
                    isLoadingDir = isLoading,
                    dirError = error
                )
            )
        }
    }

    fun openStorageRoot(rootKey: String) {
        when (rootKey) {
            "android" -> openPath("/sdcard")
            "root" -> openPath("/")
            "windows" -> mountAndOpenPartition(PartitionType.WINDOWS)
            "esp" -> mountAndOpenPartition(PartitionType.ESP)
            "ubuntu" -> mountAndOpenPartition(PartitionType.UBUNTU)
        }
    }

    private fun mountAndOpenPartition(type: PartitionType) {
        val current = _uiState.value.partitions.firstOrNull { it.type == type }
        if (current != null && current.isMounted) {
            openPath(type.mountPoint)
            return
        }
        val ro = _uiState.value.settings.mountReadOnlyDefault
        runBusy("Монтирование ${type.displayName} (${if (ro) "RO" else "RW"})…") {
            val freshBefore = if (_uiState.value.partitions.isEmpty()) partitionManager.discoverPartitions() else _uiState.value.partitions
            val already = freshBefore.firstOrNull { it.type == type }?.isMounted == true
            val res = if (already) {
                Result.success("${type.displayName} уже смонтирован")
            } else {
                partitionManager.mountPartition(type, readOnly = ro)
            }
            val parts = partitionManager.discoverPartitions()
            _uiState.update { it.copy(partitions = parts) }
            res.onSuccess {
                showBanner(it, isError = false)
                loadDirectoryInternal(type.mountPoint)
            }.onFailure { err ->
                showBanner(err.message ?: "Ошибка монтирования", isError = true)
            }
        }
    }

    fun currentMountedPartition(): PartitionInfo? {
        val path = _uiState.value.fileManager.currentPath
        return _uiState.value.partitions.firstOrNull { p ->
            p.isMounted && (path == p.type.mountPoint || path.startsWith("${p.type.mountPoint}/"))
        }
    }

    fun remountCurrentPartitionRw() {
        val part = currentMountedPartition() ?: return
        val curPath = _uiState.value.fileManager.currentPath
        runBusy("Перемонтирование ${part.type.displayName} в RW…") {
            val umnt = partitionManager.unmountPartition(part.type)
            if (umnt.isFailure) {
                showResult(umnt)
                return@runBusy
            }
            val mnt = partitionManager.mountPartition(part.type, readOnly = false)
            val parts = partitionManager.discoverPartitions()
            _uiState.update { it.copy(partitions = parts) }
            showResult(mnt)
            if (mnt.isSuccess) {
                loadDirectoryInternal(curPath)
            }
        }
    }

    fun canNavigateUp(): Boolean {
        val path = _uiState.value.fileManager.currentPath
        return path != "/" && path != "/sdcard" &&
            path != PartitionType.WINDOWS.mountPoint &&
            path != PartitionType.ESP.mountPoint &&
            path != PartitionType.UBUNTU.mountPoint
    }

    fun navigateUp(): Boolean {
        val cur = _uiState.value.fileManager.currentPath
        if (cur == "/") return false
        val parent = FileManagerEngine.parentPathOf(cur)
        if (parent == cur) return false
        openPath(parent)
        return true
    }

    fun onFileEntryTap(entry: FileEntry) {
        val fm = _uiState.value.fileManager
        if (fm.selectedPaths.isNotEmpty()) {
            toggleSelectEntry(entry)
            return
        }
        viewModelScope.launch {
            val openAsDir = entry.isDirectory || (entry.isSymlink && FileManagerEngine.isSymlinkDirectory(entry.path))
            if (openAsDir) {
                loadDirectoryInternal(entry.path)
            } else if (FileManagerEngine.isLikelyTextFile(entry.name)) {
                openTextEditorInternal(entry)
            } else {
                openPropertiesInternal(entry)
            }
        }
    }

    fun toggleSelectEntry(entry: FileEntry) {
        _uiState.update { st ->
            val set = st.fileManager.selectedPaths.toMutableSet()
            if (!set.add(entry.path)) set.remove(entry.path)
            st.copy(fileManager = st.fileManager.copy(selectedPaths = set))
        }
    }

    fun selectAllEntries() {
        _uiState.update { st ->
            val all = st.fileManager.entries.map { it.path }.toSet()
            st.copy(fileManager = st.fileManager.copy(selectedPaths = all))
        }
    }

    fun clearSelection() {
        _uiState.update { st ->
            st.copy(fileManager = st.fileManager.copy(selectedPaths = emptySet()))
        }
    }

    fun copySelected() {
        val items = _uiState.value.fileManager.entries.filter { it.path in _uiState.value.fileManager.selectedPaths }
        if (items.isEmpty()) return
        _uiState.update { st ->
            st.copy(
                fileManager = st.fileManager.copy(
                    clipboard = FileClipboard(ClipboardMode.COPY, items),
                    selectedPaths = emptySet()
                )
            )
        }
        showBanner("В буфере (копирование): ${items.size} эл.", isError = false)
    }

    fun cutSelected() {
        val items = _uiState.value.fileManager.entries.filter { it.path in _uiState.value.fileManager.selectedPaths }
        if (items.isEmpty()) return
        _uiState.update { st ->
            st.copy(
                fileManager = st.fileManager.copy(
                    clipboard = FileClipboard(ClipboardMode.MOVE, items),
                    selectedPaths = emptySet()
                )
            )
        }
        showBanner("В буфере (перемещение): ${items.size} эл.", isError = false)
    }

    fun copySingle(entry: FileEntry) {
        _uiState.update { st ->
            st.copy(fileManager = st.fileManager.copy(clipboard = FileClipboard(ClipboardMode.COPY, listOf(entry))))
        }
        showBanner("В буфере (копирование): ${entry.name}", isError = false)
    }

    fun cutSingle(entry: FileEntry) {
        _uiState.update { st ->
            st.copy(fileManager = st.fileManager.copy(clipboard = FileClipboard(ClipboardMode.MOVE, listOf(entry))))
        }
        showBanner("В буфере (перемещение): ${entry.name}", isError = false)
    }

    fun clearClipboard() {
        _uiState.update { st ->
            st.copy(fileManager = st.fileManager.copy(clipboard = null))
        }
    }

    fun pasteClipboardHere() {
        val cb = _uiState.value.fileManager.clipboard ?: return
        val destDir = _uiState.value.fileManager.currentPath
        runBusy("Вставка в $destDir…") {
            val res = FileManagerEngine.pasteItems(cb, destDir) { msg ->
                _uiState.update { it.copy(busyMessage = msg) }
            }
            if (res.isSuccess && cb.mode == ClipboardMode.MOVE) {
                _uiState.update { st -> st.copy(fileManager = st.fileManager.copy(clipboard = null)) }
            }
            showResult(res)
            loadDirectoryInternal(destDir)
        }
    }

    fun createFolder(name: String) {
        val dir = _uiState.value.fileManager.currentPath
        runBusy("Создание папки…") {
            val res = FileManagerEngine.createFolder(dir, name)
            showResult(res)
            if (res.isSuccess) loadDirectoryInternal(dir)
        }
    }

    fun createEmptyFile(name: String) {
        val dir = _uiState.value.fileManager.currentPath
        runBusy("Создание файла…") {
            val res = FileManagerEngine.createEmptyFile(dir, name)
            showResult(res)
            if (res.isSuccess) loadDirectoryInternal(dir)
        }
    }

    fun renameEntry(entry: FileEntry, newName: String) {
        val dir = _uiState.value.fileManager.currentPath
        runBusy("Переименование…") {
            val res = FileManagerEngine.rename(entry, newName)
            showResult(res)
            if (res.isSuccess) loadDirectoryInternal(dir)
        }
    }

    fun requestDeleteSelected() {
        val items = _uiState.value.fileManager.entries.filter { it.path in _uiState.value.fileManager.selectedPaths }
        if (items.isNotEmpty()) {
            showDialog(ConfirmDialogState.DeleteFiles(items))
        }
    }

    fun requestDeleteSingle(entry: FileEntry) {
        showDialog(ConfirmDialogState.DeleteFiles(listOf(entry)))
    }

    fun confirmDeleteFiles(items: List<FileEntry>) {
        dismissDialog()
        val dir = _uiState.value.fileManager.currentPath
        runBusy("Удаление (${items.size})…") {
            val res = FileManagerEngine.deleteItems(items)
            showResult(res)
            loadDirectoryInternal(dir)
        }
    }

    fun openTextEditor(entry: FileEntry) {
        viewModelScope.launch {
            openTextEditorInternal(entry)
        }
    }

    private suspend fun openTextEditorInternal(entry: FileEntry) {
        val mountedRo = currentMountedPartition()?.isReadOnly == true
        runBusy("Открытие ${entry.name}…") {
            val res = FileManagerEngine.readTextFile(entry, isReadOnlyMount = mountedRo)
            res.onSuccess { content ->
                _uiState.update { st -> st.copy(fileManager = st.fileManager.copy(activeEditor = content)) }
            }.onFailure { err ->
                showBanner(err.message ?: "Ошибка чтения файла", isError = true)
            }
        }
    }

    fun saveTextEditor(newContent: String) {
        val editor = _uiState.value.fileManager.activeEditor ?: return
        if (editor.isReadOnlyFs || editor.truncated) return
        val dir = _uiState.value.fileManager.currentPath
        runBusy("Сохранение ${editor.fileName}…") {
            val res = FileManagerEngine.writeTextFile(getApplication(), editor.path, newContent)
            showResult(res)
            if (res.isSuccess) {
                _uiState.update { st ->
                    st.copy(fileManager = st.fileManager.copy(activeEditor = editor.copy(content = newContent)))
                }
                loadDirectoryInternal(dir)
            }
        }
    }

    fun closeTextEditor() {
        _uiState.update { st -> st.copy(fileManager = st.fileManager.copy(activeEditor = null)) }
    }

    fun openProperties(entry: FileEntry) {
        viewModelScope.launch {
            openPropertiesInternal(entry)
        }
    }

    private suspend fun openPropertiesInternal(entry: FileEntry) {
        runBusy("Расчёт свойств и SHA-256…") {
            val res = FileManagerEngine.inspectProperties(entry)
            res.onSuccess { props ->
                _uiState.update { st -> st.copy(fileManager = st.fileManager.copy(activeProperties = props)) }
            }.onFailure { err ->
                showBanner(err.message ?: "Ошибка получения свойств", isError = true)
            }
        }
    }

    fun closeProperties() {
        _uiState.update { st -> st.copy(fileManager = st.fileManager.copy(activeProperties = null)) }
    }

    fun exportEntryToDownloads(entry: FileEntry) {
        runBusy("Экспорт в /sdcard/Download…") {
            showResult(FileManagerEngine.exportToDownloads(entry))
        }
    }

    fun importUriToCurrentDir(uri: Uri) {
        val ctx = getApplication<Application>()
        val name = resolveDisplayName(ctx, uri)
        val dir = _uiState.value.fileManager.currentPath
        runBusy("Импорт $name…") {
            val res = FileManagerEngine.importUriToDir(ctx, uri, name, dir)
            showResult(res)
            if (res.isSuccess) loadDirectoryInternal(dir)
        }
    }

    fun stageUefiFromPath(entry: FileEntry) {
        runBusy("Проверка ${entry.name}…") {
            val copyRes = FileManagerEngine.copyToCache(getApplication(), entry.path, "staged_fm_uefi.img")
            copyRes.onSuccess { staged ->
                val info = BootImageInspector.inspect(staged)
                _uiState.update {
                    it.copy(confirmDialog = ConfirmDialogState.FlashUefi(staged, info, "Файл: ${entry.path}"))
                }
            }.onFailure { err ->
                showBanner(err.message ?: "Ошибка подготовки образа", isError = true)
            }
        }
    }

    fun stageBootEfiFromPath(entry: FileEntry) {
        runBusy("Подготовка ${entry.name}…") {
            val copyRes = FileManagerEngine.copyToCache(getApplication(), entry.path, "staged_fm_boot.efi")
            copyRes.onSuccess { staged ->
                _uiState.update {
                    it.copy(confirmDialog = ConfirmDialogState.UpdateBootEfi(Uri.fromFile(staged), entry.name))
                }
            }.onFailure { err ->
                showBanner(err.message ?: "Ошибка подготовки .efi", isError = true)
            }
        }
    }

    fun toggleShowHidden() {
        val next = !_uiState.value.fileManager.showHidden
        applyLocalFilterAndSort(showHiddenOverride = next)
    }

    fun setSortMode(mode: FileSortMode) {
        applyLocalFilterAndSort(sortModeOverride = mode)
    }

    fun toggleSearch() {
        val cur = _uiState.value.fileManager.isSearchVisible
        if (cur) {
            _uiState.update { st -> st.copy(fileManager = st.fileManager.copy(isSearchVisible = false, searchQuery = "")) }
            applyLocalFilterAndSort(searchOverride = "")
        } else {
            _uiState.update { st -> st.copy(fileManager = st.fileManager.copy(isSearchVisible = true)) }
        }
    }

    fun setSearchQuery(query: String) {
        applyLocalFilterAndSort(searchOverride = query)
    }

    // -------------------------------------------------------------------------
    // Dual-boot, Backups, GitHub & Console
    // -------------------------------------------------------------------------

    fun confirmBootWindows() {
        dismissDialog()
        val autoUnmount = _uiState.value.settings.autoUnmountBeforeReboot
        runBusy("Переключение на Slot B и перезагрузка…") {
            showResult(SlotController.switchToSlotB(reboot = true, autoUnmountFirst = autoUnmount, partitionManager = partitionManager))
        }
    }

    fun confirmSwitchSlotBOnly() {
        dismissDialog()
        val autoUnmount = _uiState.value.settings.autoUnmountBeforeReboot
        runBusy("Переключение активного слота на B…") {
            val res = SlotController.switchToSlotB(reboot = false, autoUnmountFirst = autoUnmount, partitionManager = partitionManager)
            val status = RootShell.probeEnvironment()
            _uiState.update { it.copy(deviceStatus = status) }
            showResult(res)
        }
    }

    fun confirmRebootRecovery() {
        dismissDialog()
        runBusy("Перезагрузка в Recovery…") {
            showResult(SlotController.rebootToRecovery())
        }
    }

    fun confirmRebootFastboot() {
        dismissDialog()
        runBusy("Перезагрузка в Fastboot…") {
            showResult(SlotController.rebootToFastboot())
        }
    }

    fun backupSlot(slot: String) {
        runBusy("Создание бэкапа $slot…") {
            val res = uefiManager.backupBootPartition(slot)
            val backups = uefiManager.listBackups()
            _uiState.update { it.copy(backups = backups) }
            res.onSuccess { b ->
                showBanner("Бэкап сохранён: ${b.name} (${b.sizeBytes / 1024} KB)", isError = false)
            }.onFailure { err ->
                showBanner(err.message ?: "Ошибка бэкапа", isError = true)
            }
        }
    }

    fun stageLocalUefiImage(uri: Uri) {
        runBusy("Проверка выбранного образа…") {
            val ctx = getApplication<Application>()
            val displayName = resolveDisplayName(ctx, uri)
            val staged = File(ctx.cacheDir, "staged_uefi.img")
            try {
                ctx.contentResolver.openInputStream(uri)?.use { input ->
                    FileOutputStream(staged).use { output -> input.copyTo(output) }
                } ?: run {
                    showBanner("Не удалось прочитать выбранный файл.", isError = true)
                    return@runBusy
                }

                val info = BootImageInspector.inspect(staged)
                _uiState.update {
                    it.copy(confirmDialog = ConfirmDialogState.FlashUefi(staged, info, "Локальный файл: $displayName"))
                }
            } catch (e: Exception) {
                staged.delete()
                showBanner("Ошибка чтения образа: ${e.message}", isError = true)
            }
        }
    }

    fun stageLocalBootEfi(uri: Uri) {
        val displayName = resolveDisplayName(getApplication(), uri)
        _uiState.update {
            it.copy(confirmDialog = ConfirmDialogState.UpdateBootEfi(uri, displayName))
        }
    }

    fun confirmUpdateBootEfi(uri: Uri) {
        dismissDialog()
        runBusy("Обновление BOOTAA64.EFI на ESP…") {
            val res = partitionManager.updateBootManagerEfi(getApplication(), uri)
            val parts = partitionManager.discoverPartitions()
            _uiState.update { it.copy(partitions = parts) }
            showResult(res)
        }
    }

    fun copyFileToWindowsInbox(uri: Uri) {
        val name = resolveDisplayName(getApplication(), uri)
        runBusy("Копирование $name в Windows…") {
            val res = partitionManager.copyToWindowsInbox(getApplication(), uri, name)
            val parts = partitionManager.discoverPartitions()
            _uiState.update { it.copy(partitions = parts) }
            showResult(res)
        }
    }

    fun confirmFlashUefi(file: File) {
        dismissDialog()
        val slot = _uiState.value.deviceStatus.activeSlotSuffix
        val strict = _uiState.value.settings.strictUefiValidation
        runBusy("Подготовка прошивки boot_b…") {
            val res = uefiManager.flashUefiToBootB(
                imageFile = file,
                currentSlotSuffix = slot,
                strictValidation = strict,
                onProgress = { msg -> _uiState.update { it.copy(busyMessage = msg) } }
            )
            val status = RootShell.probeEnvironment()
            val backups = uefiManager.listBackups()
            _uiState.update { it.copy(deviceStatus = status, backups = backups) }
            showResult(res)
        }
    }

    fun checkGitHubRelease() {
        val s = _uiState.value.settings
        runBusy("Запрос последнего релиза с GitHub…") {
            val res = GitHubUpdater.fetchLatestRelease(s.githubRepo, s.uefiAssetName)
            res.onSuccess { rel ->
                _uiState.update { it.copy(latestRelease = rel) }
                showBanner("Найден релиз ${rel.tagName}: ${rel.assetName}", isError = false)
            }.onFailure { err ->
                showBanner(err.message ?: "Ошибка GitHub API", isError = true)
            }
        }
    }

    fun downloadAndStageGitHubRelease(release: GitHubReleaseInfo) {
        runBusy("Скачивание ${release.assetName}…") {
            _uiState.update { it.copy(downloadProgress = 0f) }
            val dlRes = GitHubUpdater.downloadAsset(
                context = getApplication(),
                release = release,
                onProgress = { done, total ->
                    val frac = if (total > 0) done.toFloat() / total.toFloat() else 0f
                    _uiState.update {
                        it.copy(
                            downloadProgress = frac.coerceIn(0f, 1f),
                            busyMessage = "Скачивание ${release.assetName}: ${done / 1024} / ${if (total > 0) total / 1024 else "?"} KB"
                        )
                    }
                }
            )
            _uiState.update { it.copy(downloadProgress = null) }

            dlRes.onSuccess { dl ->
                val info = BootImageInspector.inspect(dl.file)
                _uiState.update {
                    it.copy(
                        confirmDialog = ConfirmDialogState.FlashUefi(
                            file = dl.file,
                            info = info,
                            sourceLabel = "GitHub ${release.tagName} (${release.assetName})"
                        )
                    )
                }
            }.onFailure { err ->
                showBanner("Ошибка скачивания: ${err.message}", isError = true)
            }
        }
    }

    fun exportNvramSnapshot() {
        runBusy("Снятие read-only снимка NVRAM…") {
            val res = uefiManager.exportModemNvramSnapshot(
                copyToWindowsIfMounted = true,
                onProgress = { msg -> _uiState.update { it.copy(busyMessage = msg) } }
            )
            showResult(res)
        }
    }

    fun runQuickCommand(cmd: String) {
        if (cmd.isBlank()) return
        runBusy("Выполнение команды…") {
            val res = RootShell.exec(cmd, logToConsole = true)
            if (res.isSuccess) {
                showBanner("Команда завершена (код 0, ${res.durationMs} мс)", isError = false)
            } else {
                showBanner("Команда завершилась с кодом ${res.exitCode}", isError = true)
            }
        }
    }

    fun clearConsole() {
        RootShell.clearConsole()
    }

    private fun runBusy(message: String, block: suspend () -> Unit) {
        if (_uiState.value.isBusy) return
        viewModelScope.launch {
            _uiState.update { it.copy(isBusy = true, busyMessage = message) }
            try {
                block()
            } catch (e: Exception) {
                showBanner(e.message ?: e.javaClass.simpleName, isError = true)
            } finally {
                _uiState.update { it.copy(isBusy = false, busyMessage = "", downloadProgress = null) }
            }
        }
    }

    private fun showResult(res: Result<String>) {
        res.onSuccess { showBanner(it, isError = false) }
            .onFailure { showBanner(it.message ?: "Неизвестная ошибка", isError = true) }
    }

    private fun showBanner(message: String, isError: Boolean) {
        _uiState.update { it.copy(statusBanner = message, statusIsError = isError) }
    }

    private fun resolveDisplayName(context: Context, uri: Uri): String {
        context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
            if (c.moveToFirst()) {
                val idx = c.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                if (idx >= 0) {
                    val name = c.getString(idx)
                    if (!name.isNullOrBlank()) return name
                }
            }
        }
        return uri.lastPathSegment?.substringAfterLast('/') ?: "file.bin"
    }
}
