using System.Collections;
using System.Diagnostics;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Text;
using WdbCore;

namespace WdbFm;

public sealed class MainForm : Form
{
    [DllImport("dwmapi.dll")]
    private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int val, int size);

    private static readonly Color BgDark = Color.FromArgb(20, 22, 27);
    private static readonly Color BgPanel = Color.FromArgb(28, 31, 38);
    private static readonly Color BgInput = Color.FromArgb(37, 41, 50);
    private static readonly Color FgText = Color.FromArgb(232, 236, 242);
    private static readonly Color FgMuted = Color.FromArgb(148, 157, 174);
    private static readonly Color Accent = Color.FromArgb(59, 130, 246);
    private static readonly Color GreenOk = Color.FromArgb(34, 197, 94);
    private static readonly Color RedErr = Color.FromArgb(239, 68, 68);

    private WdbClient? _client;
    private string _currentPath = @"C:\";
    private readonly Stack<string> _history = new();
    private readonly List<string> _cmdHistory = new();
    private int _cmdHistIdx = -1;
    private int _sortCol = 0;
    private bool _sortAsc = true;

    private Label _statusPill = null!;
    private ComboBox _driveCombo = null!;
    private TextBox _pathBox = null!;
    private ListView _listView = null!;
    private ProgressBar _progressBar = null!;
    private Label _statusText = null!;
    private TextBox _termOutput = null!;
    private TextBox _termInput = null!;
    private ComboBox _shellModeCombo = null!;

    public MainForm()
    {
        Text = "WDB File Manager — POCO X7 Pro (USB)";
        Width = 1120;
        Height = 720;
        MinimumSize = new Size(860, 540);
        StartPosition = FormStartPosition.CenterScreen;
        BackColor = BgDark;
        ForeColor = FgText;
        Font = new Font("Segoe UI", 9.5f);

        BuildUi();
        Shown += async (_, _) =>
        {
            ApplyDarkTitleBar();
            await ConnectAndLoadAsync();
        };
        FormClosing += (_, _) => _client?.Dispose();
    }

    private void ApplyDarkTitleBar()
    {
        int useDark = 1;
        DwmSetWindowAttribute(Handle, 20, ref useDark, sizeof(int));
    }

    private Button MakeBtn(string text, int width = 96, Color? bg = null)
    {
        var b = new Button
        {
            Text = text,
            Width = width,
            Height = 30,
            FlatStyle = FlatStyle.Flat,
            BackColor = bg ?? BgInput,
            ForeColor = FgText,
            Cursor = Cursors.Hand,
            Margin = new Padding(3, 0, 3, 0)
        };
        b.FlatAppearance.BorderColor = Color.FromArgb(60, 67, 82);
        b.FlatAppearance.BorderSize = 1;
        return b;
    }

    private void BuildUi()
    {
        // Top header bar
        var topBar = new Panel { Dock = DockStyle.Top, Height = 48, BackColor = BgPanel, Padding = new Padding(12, 8, 12, 8) };
        _statusPill = new Label
        {
            Text = "● Подключение...",
            AutoSize = false,
            Width = 390,
            Height = 30,
            TextAlign = ContentAlignment.MiddleLeft,
            ForeColor = FgMuted,
            Font = new Font("Segoe UI Semibold", 9.5f),
            Dock = DockStyle.Left
        };
        var topBtns = new FlowLayoutPanel { Dock = DockStyle.Right, AutoSize = true, WrapContents = false, FlowDirection = FlowDirection.LeftToRight };
        var btnReconnect = MakeBtn("↻ Обновить", 104);
        var btnShot = MakeBtn("📷 Скриншот", 110);
        var btnHost = MakeBtn("USB → OTG Host", 125, Color.FromArgb(120, 53, 15));
        btnReconnect.Click += async (_, _) => await ConnectAndLoadAsync();
        btnShot.Click += async (_, _) => await TakeScreenshotAsync();
        btnHost.Click += async (_, _) => await SwitchToHostAsync();
        topBtns.Controls.AddRange(new Control[] { btnReconnect, btnShot, btnHost });
        topBar.Controls.Add(_statusPill);
        topBar.Controls.Add(topBtns);

        // Bottom status strip
        var bottomBar = new Panel { Dock = DockStyle.Bottom, Height = 34, BackColor = BgPanel, Padding = new Padding(12, 6, 12, 6) };
        _statusText = new Label
        {
            Text = "Готово",
            Dock = DockStyle.Fill,
            TextAlign = ContentAlignment.MiddleLeft,
            ForeColor = FgMuted
        };
        _progressBar = new ProgressBar
        {
            Dock = DockStyle.Right,
            Width = 240,
            Style = ProgressBarStyle.Continuous,
            Minimum = 0,
            Maximum = 100
        };
        bottomBar.Controls.Add(_statusText);
        bottomBar.Controls.Add(_progressBar);

        // Tabs
        var tabs = new TabControl
        {
            Dock = DockStyle.Fill,
            Padding = new Point(14, 6)
        };
        var tabFm = new TabPage("  Файловый менеджер  ") { BackColor = BgDark, ForeColor = FgText };
        var tabTerm = new TabPage("  Терминал (WDB Shell)  ") { BackColor = BgDark, ForeColor = FgText };

        BuildFileManagerTab(tabFm);
        BuildTerminalTab(tabTerm);

        tabs.TabPages.Add(tabFm);
        tabs.TabPages.Add(tabTerm);

        Controls.Add(tabs);
        Controls.Add(bottomBar);
        Controls.Add(topBar);
    }

    private void BuildFileManagerTab(TabPage page)
    {
        // Navigation bar
        var navBar = new Panel { Dock = DockStyle.Top, Height = 44, BackColor = BgDark, Padding = new Padding(8, 7, 8, 7) };
        var navLeft = new FlowLayoutPanel { Dock = DockStyle.Left, AutoSize = true, WrapContents = false };
        _driveCombo = new ComboBox
        {
            Width = 155,
            DropDownStyle = ComboBoxStyle.DropDownList,
            BackColor = BgInput,
            ForeColor = FgText,
            FlatStyle = FlatStyle.Flat,
            Margin = new Padding(0, 2, 6, 0)
        };
        _driveCombo.SelectedIndexChanged += async (_, _) =>
        {
            if (_driveCombo.SelectedItem is DriveItem di)
                await NavigateAsync(di.Name, pushHistory: true);
        };
        var btnBack = MakeBtn("←", 38);
        var btnUp = MakeBtn("↑", 38);
        var btnRefresh = MakeBtn("↻", 38);
        btnBack.Click += async (_, _) =>
        {
            if (_history.Count > 0) await NavigateAsync(_history.Pop(), pushHistory: false);
        };
        btnUp.Click += async (_, _) => await GoUpAsync();
        btnRefresh.Click += async (_, _) => await LoadDirAsync(_currentPath);
        navLeft.Controls.AddRange(new Control[] { _driveCombo, btnBack, btnUp, btnRefresh });

        var btnGo = MakeBtn("Перейти", 80, Accent);
        btnGo.Dock = DockStyle.Right;
        btnGo.Click += async (_, _) => await NavigateAsync(_pathBox.Text.Trim(), pushHistory: true);

        _pathBox = new TextBox
        {
            Dock = DockStyle.Fill,
            BackColor = BgInput,
            ForeColor = FgText,
            BorderStyle = BorderStyle.FixedSingle,
            Font = new Font("Consolas", 10.5f),
            Text = @"C:\"
        };
        _pathBox.KeyDown += async (_, e) =>
        {
            if (e.KeyCode == Keys.Enter)
            {
                e.SuppressKeyPress = true;
                await NavigateAsync(_pathBox.Text.Trim(), pushHistory: true);
            }
        };

        var pathWrap = new Panel { Dock = DockStyle.Fill, Padding = new Padding(6, 2, 6, 0) };
        pathWrap.Controls.Add(_pathBox);

        navBar.Controls.Add(pathWrap);
        navBar.Controls.Add(btnGo);
        navBar.Controls.Add(navLeft);

        // Action toolbar
        var actBar = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 38, BackColor = BgPanel, Padding = new Padding(8, 4, 8, 4), WrapContents = false };
        var btnDown = MakeBtn("⬇ Скачать", 100, Accent);
        var btnUpFile = MakeBtn("⬆ Загрузить", 106);
        var btnMkdir = MakeBtn("📁 Новая папка", 120);
        var btnRename = MakeBtn("✎ Переим.", 96);
        var btnDel = MakeBtn("🗑 Удалить", 96, Color.FromArgb(127, 29, 29));
        btnDown.Click += async (_, _) => await DownloadSelectedAsync();
        btnUpFile.Click += async (_, _) => await UploadDialogAsync();
        btnMkdir.Click += async (_, _) => await NewFolderAsync();
        btnRename.Click += async (_, _) => await RenameSelectedAsync();
        btnDel.Click += async (_, _) => await DeleteSelectedAsync();
        var hintLbl = new Label
        {
            Text = "  (можно перетаскивать файлы мышкой сюда для загрузки)",
            AutoSize = true,
            ForeColor = FgMuted,
            Padding = new Padding(6, 7, 0, 0)
        };
        actBar.Controls.AddRange(new Control[] { btnDown, btnUpFile, btnMkdir, btnRename, btnDel, hintLbl });

        // ListView
        _listView = new ListView
        {
            Dock = DockStyle.Fill,
            View = View.Details,
            FullRowSelect = true,
            MultiSelect = false,
            HideSelection = false,
            BackColor = BgDark,
            ForeColor = FgText,
            BorderStyle = BorderStyle.None,
            AllowDrop = true,
            Font = new Font("Segoe UI", 9.5f)
        };
        typeof(Control).GetProperty("DoubleBuffered", System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance)
            ?.SetValue(_listView, true);

        _listView.Columns.Add("Имя", 460);
        _listView.Columns.Add("Тип", 95);
        _listView.Columns.Add("Размер", 130, HorizontalAlignment.Right);
        _listView.Columns.Add("Изменён", 190);

        _listView.ColumnClick += (_, e) =>
        {
            if (_sortCol == e.Column) _sortAsc = !_sortAsc;
            else { _sortCol = e.Column; _sortAsc = true; }
            _listView.ListViewItemSorter = new EntryComparer(_sortCol, _sortAsc);
            _listView.Sort();
        };
        _listView.DoubleClick += async (_, _) => await OpenSelectedAsync();
        _listView.KeyDown += async (_, e) =>
        {
            if (e.KeyCode == Keys.Enter) await OpenSelectedAsync();
            else if (e.KeyCode == Keys.Back) await GoUpAsync();
            else if (e.KeyCode == Keys.Delete) await DeleteSelectedAsync();
            else if (e.KeyCode == Keys.F5) await LoadDirAsync(_currentPath);
        };
        _listView.DragEnter += (_, e) =>
        {
            if (e.Data?.GetDataPresent(DataFormats.FileDrop) == true)
                e.Effect = DragDropEffects.Copy;
        };
        _listView.DragDrop += async (_, e) =>
        {
            if (e.Data?.GetData(DataFormats.FileDrop) is string[] files)
                await UploadFilesAsync(files);
        };

        var ctx = new ContextMenuStrip { BackColor = BgPanel, ForeColor = FgText };
        ctx.Items.Add("Скачать", null, async (_, _) => await DownloadSelectedAsync());
        ctx.Items.Add("Загрузить файл...", null, async (_, _) => await UploadDialogAsync());
        ctx.Items.Add(new ToolStripSeparator());
        ctx.Items.Add("Новая папка", null, async (_, _) => await NewFolderAsync());
        ctx.Items.Add("Переименовать", null, async (_, _) => await RenameSelectedAsync());
        ctx.Items.Add("Удалить", null, async (_, _) => await DeleteSelectedAsync());
        ctx.Items.Add(new ToolStripSeparator());
        ctx.Items.Add("Копировать путь", null, (_, _) =>
        {
            if (_listView.SelectedItems.Count > 0 && _listView.SelectedItems[0].Tag is WdbFileEntry fe)
                Clipboard.SetText(CombineRemote(_currentPath, fe.Name));
        });
        _listView.ContextMenuStrip = ctx;

        page.Controls.Add(_listView);
        page.Controls.Add(actBar);
        page.Controls.Add(navBar);
    }

    private void BuildTerminalTab(TabPage page)
    {
        var quickBar = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 38, BackColor = BgPanel, Padding = new Padding(8, 4, 8, 4), WrapContents = false };
        _shellModeCombo = new ComboBox
        {
            Width = 115,
            DropDownStyle = ComboBoxStyle.DropDownList,
            BackColor = BgInput,
            ForeColor = FgText,
            FlatStyle = FlatStyle.Flat,
            Margin = new Padding(0, 2, 6, 0)
        };
        _shellModeCombo.Items.AddRange(new object[] { "cmd.exe", "PowerShell" });
        _shellModeCombo.SelectedIndex = 0;
        quickBar.Controls.Add(_shellModeCombo);

        foreach (var (lbl, cmd) in new[]
        {
            ("hostname", "hostname"),
            ("ipconfig", "ipconfig"),
            ("tasklist", "tasklist"),
            ("Get-PnpDevice", "Get-PnpDevice | Where-Object Status -ne OK")
        })
        {
            var b = MakeBtn(lbl, 108);
            string c = cmd;
            bool isPs = lbl.StartsWith("Get-");
            b.Click += async (_, _) =>
            {
                _shellModeCombo.SelectedIndex = isPs ? 1 : 0;
                await RunTerminalCommandAsync(c);
            };
            quickBar.Controls.Add(b);
        }
        var btnClear = MakeBtn("Очистить", 90);
        btnClear.Click += (_, _) => _termOutput.Clear();
        quickBar.Controls.Add(btnClear);

        var inputBar = new Panel { Dock = DockStyle.Bottom, Height = 40, BackColor = BgPanel, Padding = new Padding(8, 5, 8, 5) };
        var btnRun = MakeBtn("Выполнить", 100, Accent);
        btnRun.Dock = DockStyle.Right;
        btnRun.Click += async (_, _) =>
        {
            string c = _termInput.Text;
            _termInput.Clear();
            await RunTerminalCommandAsync(c);
        };
        _termInput = new TextBox
        {
            Dock = DockStyle.Fill,
            BackColor = BgInput,
            ForeColor = FgText,
            BorderStyle = BorderStyle.FixedSingle,
            Font = new Font("Consolas", 10.5f)
        };
        _termInput.KeyDown += async (_, e) =>
        {
            if (e.KeyCode == Keys.Enter)
            {
                e.SuppressKeyPress = true;
                string c = _termInput.Text;
                _termInput.Clear();
                await RunTerminalCommandAsync(c);
            }
            else if (e.KeyCode == Keys.Up && _cmdHistory.Count > 0)
            {
                _cmdHistIdx = Math.Clamp(_cmdHistIdx - 1, 0, _cmdHistory.Count - 1);
                _termInput.Text = _cmdHistory[_cmdHistIdx];
                _termInput.SelectionStart = _termInput.Text.Length;
            }
            else if (e.KeyCode == Keys.Down && _cmdHistory.Count > 0)
            {
                _cmdHistIdx = Math.Clamp(_cmdHistIdx + 1, 0, _cmdHistory.Count);
                _termInput.Text = _cmdHistIdx < _cmdHistory.Count ? _cmdHistory[_cmdHistIdx] : "";
                _termInput.SelectionStart = _termInput.Text.Length;
            }
        };
        var inWrap = new Panel { Dock = DockStyle.Fill, Padding = new Padding(0, 0, 8, 0) };
        inWrap.Controls.Add(_termInput);
        inputBar.Controls.Add(inWrap);
        inputBar.Controls.Add(btnRun);

        _termOutput = new TextBox
        {
            Dock = DockStyle.Fill,
            Multiline = true,
            ReadOnly = true,
            ScrollBars = ScrollBars.Both,
            WordWrap = false,
            BackColor = Color.FromArgb(14, 16, 20),
            ForeColor = Color.FromArgb(220, 230, 240),
            Font = new Font("Consolas", 10f),
            BorderStyle = BorderStyle.None
        };

        page.Controls.Add(_termOutput);
        page.Controls.Add(inputBar);
        page.Controls.Add(quickBar);
    }

    private async Task ConnectAndLoadAsync()
    {
        try
        {
            _client?.Dispose();
            _client = null;
            SetStatus("Поиск WDB-устройства по USB...");
            _client = await Task.Run(() => WdbClient.Connect());
            await _client.PingAsync();

            var info = _client.DeviceInfo;
            _statusPill.Text = $"● {info?.Product} • {info?.SerialNumber} ({info?.SpeedText})";
            _statusPill.ForeColor = GreenOk;

            var drives = await _client.GetDrivesAsync();
            _driveCombo.Items.Clear();
            foreach (var d in drives)
                _driveCombo.Items.Add(new DriveItem(d));
            if (_driveCombo.Items.Count > 0)
                _driveCombo.SelectedIndex = 0;
            else
                await LoadDirAsync(_currentPath);
        }
        catch (Exception ex)
        {
            _statusPill.Text = "● Не подключено";
            _statusPill.ForeColor = RedErr;
            SetStatus("Ошибка подключения: " + ex.Message);
        }
    }

    private async Task NavigateAsync(string path, bool pushHistory)
    {
        if (string.IsNullOrWhiteSpace(path)) return;
        if (pushHistory && !string.Equals(path, _currentPath, StringComparison.OrdinalIgnoreCase))
            _history.Push(_currentPath);
        await LoadDirAsync(path);
    }

    private async Task GoUpAsync()
    {
        string p = _currentPath.TrimEnd('\\', '/');
        if (p.Length <= 2 && p.EndsWith(':')) return;
        int idx = p.LastIndexOf('\\');
        if (idx < 0) return;
        string parent = idx <= 2 ? p[..(idx + 1)] : p[..idx];
        await NavigateAsync(parent, pushHistory: true);
    }

    private async Task LoadDirAsync(string path)
    {
        if (_client == null) { SetStatus("Сначала подключите телефон."); return; }
        try
        {
            SetStatus($"Загрузка {path}...");
            var items = await _client.ListDirAsync(path);
            _currentPath = path.Length == 2 && path[1] == ':' ? path + "\\" : path;
            _pathBox.Text = _currentPath;

            _listView.BeginUpdate();
            _listView.Items.Clear();
            foreach (var it in items.OrderByDescending(x => x.IsDir).ThenBy(x => x.Name, StringComparer.OrdinalIgnoreCase))
            {
                var lvi = new ListViewItem(it.Name) { Tag = it };
                lvi.SubItems.Add(it.IsDir ? "Папка" : "Файл");
                lvi.SubItems.Add(it.IsDir ? "" : FormatSize(it.Size));
                lvi.SubItems.Add(it.LastWriteLocal == DateTime.MinValue ? "" : it.LastWriteLocal.ToString("yyyy-MM-dd HH:mm:ss"));
                lvi.ForeColor = it.IsDir ? Color.FromArgb(147, 197, 253) : FgText;
                _listView.Items.Add(lvi);
            }
            _listView.EndUpdate();
            SetStatus($"{_currentPath} — элементов: {items.Count}");
        }
        catch (Exception ex)
        {
            SetStatus("Ошибка чтения папки: " + ex.Message);
            MessageBox.Show(this, ex.Message, "Ошибка WDB", MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

    private async Task OpenSelectedAsync()
    {
        if (_listView.SelectedItems.Count == 0 || _listView.SelectedItems[0].Tag is not WdbFileEntry fe) return;
        if (fe.IsDir) await NavigateAsync(CombineRemote(_currentPath, fe.Name), pushHistory: true);
        else await DownloadSelectedAsync();
    }

    private async Task DownloadSelectedAsync()
    {
        if (_client == null || _listView.SelectedItems.Count == 0 || _listView.SelectedItems[0].Tag is not WdbFileEntry fe) return;
        if (fe.IsDir) { MessageBox.Show(this, "Выберите файл для скачивания.", "WDB", MessageBoxButtons.OK, MessageBoxIcon.Information); return; }

        using var sfd = new SaveFileDialog { FileName = fe.Name, Filter = "Все файлы (*.*)|*.*" };
        if (sfd.ShowDialog(this) != DialogResult.OK) return;

        string remote = CombineRemote(_currentPath, fe.Name);
        var sw = Stopwatch.StartNew();
        try
        {
            _progressBar.Value = 0;
            var res = await _client.PullFileAsync(remote, sfd.FileName, done =>
            {
                if (sw.ElapsedMilliseconds > 120)
                {
                    int pct = fe.Size > 0 ? (int)Math.Clamp(done * 100 / fe.Size, 0, 100) : 50;
                    BeginInvoke(() =>
                    {
                        _progressBar.Value = pct;
                        SetStatus($"Скачивание {fe.Name}: {FormatSize(done)} / {FormatSize(fe.Size)}");
                    });
                    sw.Restart();
                }
            });
            _progressBar.Value = 100;
            SetStatus($"Скачано: {fe.Name} ({FormatSize(res.Bytes)}, {res.MegaBytesPerSec:F2} MB/s, SHA-256 OK)");
        }
        catch (Exception ex)
        {
            _progressBar.Value = 0;
            SetStatus("Ошибка скачивания: " + ex.Message);
            MessageBox.Show(this, ex.Message, "Ошибка", MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

    private async Task UploadDialogAsync()
    {
        using var ofd = new OpenFileDialog { Multiselect = true, Filter = "Все файлы (*.*)|*.*" };
        if (ofd.ShowDialog(this) == DialogResult.OK)
            await UploadFilesAsync(ofd.FileNames);
    }

    private async Task UploadFilesAsync(string[] localFiles)
    {
        if (_client == null) return;
        foreach (string local in localFiles)
        {
            if (!File.Exists(local)) continue;
            string name = Path.GetFileName(local);
            string remote = CombineRemote(_currentPath, name);
            var sw = Stopwatch.StartNew();
            try
            {
                _progressBar.Value = 0;
                var res = await _client.PushFileAsync(local, remote, (done, total) =>
                {
                    if (sw.ElapsedMilliseconds > 120 || done == total)
                    {
                        int pct = total > 0 ? (int)Math.Clamp(done * 100 / total, 0, 100) : 100;
                        BeginInvoke(() =>
                        {
                            _progressBar.Value = pct;
                            SetStatus($"Загрузка {name}: {pct}% ({FormatSize(done)} / {FormatSize(total)})");
                        });
                        sw.Restart();
                    }
                });
                _progressBar.Value = 100;
                SetStatus($"Загружено: {name} ({FormatSize(res.Bytes)}, {res.MegaBytesPerSec:F2} MB/s, SHA-256 OK)");
            }
            catch (Exception ex)
            {
                _progressBar.Value = 0;
                SetStatus("Ошибка загрузки: " + ex.Message);
                MessageBox.Show(this, ex.Message, "Ошибка", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }
        await LoadDirAsync(_currentPath);
    }

    private async Task NewFolderAsync()
    {
        if (_client == null) return;
        string? name = PromptText("Новая папка", "Введите имя папки:");
        if (string.IsNullOrWhiteSpace(name)) return;
        try
        {
            await _client.MkdirAsync(CombineRemote(_currentPath, name.Trim()));
            await LoadDirAsync(_currentPath);
        }
        catch (Exception ex) { MessageBox.Show(this, ex.Message, "Ошибка", MessageBoxButtons.OK, MessageBoxIcon.Error); }
    }

    private async Task RenameSelectedAsync()
    {
        if (_client == null || _listView.SelectedItems.Count == 0 || _listView.SelectedItems[0].Tag is not WdbFileEntry fe) return;
        string? newName = PromptText("Переименовать", "Новое имя:", fe.Name);
        if (string.IsNullOrWhiteSpace(newName) || newName == fe.Name) return;
        try
        {
            await _client.RenameAsync(CombineRemote(_currentPath, fe.Name), CombineRemote(_currentPath, newName.Trim()));
            await LoadDirAsync(_currentPath);
        }
        catch (Exception ex) { MessageBox.Show(this, ex.Message, "Ошибка", MessageBoxButtons.OK, MessageBoxIcon.Error); }
    }

    private async Task DeleteSelectedAsync()
    {
        if (_client == null || _listView.SelectedItems.Count == 0 || _listView.SelectedItems[0].Tag is not WdbFileEntry fe) return;
        if (MessageBox.Show(this, $"Удалить '{fe.Name}'?", "Подтверждение", MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes)
            return;
        try
        {
            await _client.RemoveAsync(CombineRemote(_currentPath, fe.Name), fe.IsDir);
            await LoadDirAsync(_currentPath);
        }
        catch (Exception ex) { MessageBox.Show(this, ex.Message, "Ошибка", MessageBoxButtons.OK, MessageBoxIcon.Error); }
    }

    private async Task TakeScreenshotAsync()
    {
        if (_client == null) return;
        using var sfd = new SaveFileDialog { FileName = $"poco_wdb_{DateTime.Now:yyyyMMdd_HHmmss}.png", Filter = "PNG (*.png)|*.png" };
        if (sfd.ShowDialog(this) != DialogResult.OK) return;
        try
        {
            SetStatus("Съёмка экрана телефона...");
            var res = await _client.ScreenshotAsync(sfd.FileName);
            SetStatus($"Скриншот сохранён: {sfd.FileName} ({FormatSize(res.Bytes)})");
        }
        catch (Exception ex)
        {
            SetStatus("Ошибка скриншота: " + ex.Message);
            MessageBox.Show(this, ex.Message, "Скриншот", MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

    private async Task SwitchToHostAsync()
    {
        if (_client == null) return;
        if (MessageBox.Show(this, "Переключить USB-порт телефона обратно в режим OTG Host?\nСоединение WDB разорвётся.", "USB OTG Host", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes)
            return;
        try
        {
            await _client.SetUsbModeAsync(true);
            _client.Dispose();
            _client = null;
            _statusPill.Text = "● USB переключен в OTG Host";
            _statusPill.ForeColor = FgMuted;
            SetStatus("Телефон переключен в режим OTG Host.");
        }
        catch (Exception ex) { MessageBox.Show(this, ex.Message, "Ошибка", MessageBoxButtons.OK, MessageBoxIcon.Error); }
    }

    private async Task RunTerminalCommandAsync(string command)
    {
        if (_client == null || string.IsNullOrWhiteSpace(command)) return;
        bool ps = _shellModeCombo.SelectedIndex == 1;
        _cmdHistory.Add(command);
        _cmdHistIdx = _cmdHistory.Count;
        _termOutput.AppendText($"\r\n{(ps ? "PS" : "CMD")}> {command}\r\n");
        try
        {
            int code = await _client.ExecAsync(command, ps, bytes =>
            {
                string txt = Encoding.UTF8.GetString(bytes).Replace("\r\n", "\n").Replace("\n", "\r\n");
                BeginInvoke(() => _termOutput.AppendText(txt));
            });
            _termOutput.AppendText($"[exit {code}]\r\n");
        }
        catch (Exception ex)
        {
            _termOutput.AppendText($"[ERROR] {ex.Message}\r\n");
        }
    }

    private string? PromptText(string title, string label, string defaultVal = "")
    {
        using var f = new Form
        {
            Text = title,
            Width = 420,
            Height = 160,
            FormBorderStyle = FormBorderStyle.FixedDialog,
            StartPosition = FormStartPosition.CenterParent,
            MaximizeBox = false,
            MinimizeBox = false,
            BackColor = BgPanel,
            ForeColor = FgText
        };
        var lbl = new Label { Text = label, Left = 14, Top = 14, Width = 380 };
        var tb = new TextBox { Text = defaultVal, Left = 14, Top = 40, Width = 376, BackColor = BgInput, ForeColor = FgText, BorderStyle = BorderStyle.FixedSingle };
        var ok = new Button { Text = "OK", DialogResult = DialogResult.OK, Left = 224, Top = 78, Width = 80, FlatStyle = FlatStyle.Flat, BackColor = Accent, ForeColor = FgText };
        var cancel = new Button { Text = "Отмена", DialogResult = DialogResult.Cancel, Left = 310, Top = 78, Width = 80, FlatStyle = FlatStyle.Flat, BackColor = BgInput, ForeColor = FgText };
        f.AcceptButton = ok;
        f.CancelButton = cancel;
        f.Controls.AddRange(new Control[] { lbl, tb, ok, cancel });
        return f.ShowDialog(this) == DialogResult.OK ? tb.Text : null;
    }

    private void SetStatus(string text) => _statusText.Text = text;

    private static string CombineRemote(string dir, string name)
    {
        if (string.IsNullOrEmpty(dir)) return name;
        return dir.EndsWith('\\') || dir.EndsWith('/') ? dir + name : dir + "\\" + name;
    }

    private static string FormatSize(ulong bytes)
    {
        if (bytes < 1024) return $"{bytes} B";
        if (bytes < 1024 * 1024) return $"{bytes / 1024.0:F1} KB";
        if (bytes < 1024UL * 1024 * 1024) return $"{bytes / (1024.0 * 1024.0):F2} MB";
        return $"{bytes / (1024.0 * 1024.0 * 1024.0):F2} GB";
    }

    private sealed class DriveItem(WdbDriveEntry d)
    {
        public string Name => d.Name;
        public override string ToString() => $"{d.Name}  ({FormatSize(d.FreeBytes)} free)";
    }

    private sealed class EntryComparer(int col, bool asc) : IComparer
    {
        public int Compare(object? x, object? y)
        {
            if (x is not ListViewItem a || y is not ListViewItem b) return 0;
            if (a.Tag is not WdbFileEntry fa || b.Tag is not WdbFileEntry fb) return 0;
            if (fa.IsDir != fb.IsDir) return fa.IsDir ? -1 : 1;
            int cmp = col switch
            {
                0 => string.Compare(fa.Name, fb.Name, StringComparison.OrdinalIgnoreCase),
                1 => fa.IsDir.CompareTo(fb.IsDir),
                2 => fa.Size.CompareTo(fb.Size),
                3 => fa.MtimeUnixMs.CompareTo(fb.MtimeUnixMs),
                _ => 0
            };
            return asc ? cmp : -cmp;
        }
    }
}
