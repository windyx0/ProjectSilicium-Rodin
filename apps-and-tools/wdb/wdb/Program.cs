using System.Diagnostics;
using System.Text;
using System.Text.Json;
using WdbCore;

Console.OutputEncoding = Encoding.UTF8;
Console.InputEncoding = Encoding.UTF8;

if (args.Length == 0 || args[0] is "-h" or "--help" or "help")
{
    PrintHelp();
    return 0;
}

string cmd = args[0].ToLowerInvariant();
string[] rest = args.Skip(1).ToArray();

try
{
    switch (cmd)
    {
        case "devices":
        {
            var devs = WinUsbDevice.EnumerateDevices();
            Console.WriteLine("List of WDB devices attached:");
            if (devs.Count == 0)
            {
                Console.WriteLine("  (none)");
                return 0;
            }
            foreach (var d in devs)
            {
                Console.WriteLine($"  {d.SerialNumber}\tdevice\t{d.Product}\t[{d.SpeedText}, VID_{d.VendorId:X4}&PID_{d.ProductId:X4}]");
            }
            return 0;
        }
        case "gui":
        case "fm":
        {
            string exeDir = AppContext.BaseDirectory;
            string guiPath = Path.Combine(exeDir, "wdb-fm.exe");
            if (!File.Exists(guiPath))
            {
                Console.Error.WriteLine($"Не найден wdb-fm.exe: {guiPath}");
                return 1;
            }
            Process.Start(new ProcessStartInfo(guiPath) { UseShellExecute = true });
            return 0;
        }
    }

    using var wdb = WdbClient.Connect();
    switch (cmd)
    {
        case "ping":
            Console.WriteLine(await wdb.PingAsync());
            return 0;

        case "info":
        {
            string json = await wdb.GetInfoJsonAsync();
            using var doc = JsonDocument.Parse(json);
            Console.WriteLine(JsonSerializer.Serialize(doc, new JsonSerializerOptions { WriteIndented = true }));
            return 0;
        }

        case "shell":
        {
            if (rest.Length > 0)
            {
                string c = string.Join(' ', rest);
                return await wdb.ExecAsync(c, false, bytes =>
                {
                    Console.Write(Encoding.UTF8.GetString(bytes));
                });
            }
            Console.WriteLine($"Connected to {wdb.DeviceInfo?.Product} ({wdb.DeviceInfo?.SerialNumber}) — type 'exit' to quit.");
            using var cts = new CancellationTokenSource();
            await wdb.RunInteractiveShellAsync(false,
                async () =>
                {
                    string? line = await Task.Run(() => Console.ReadLine());
                    if (line == null) return null;
                    return Encoding.UTF8.GetBytes(line + "\r\n");
                },
                bytes => Console.Write(Encoding.UTF8.GetString(bytes)),
                cts.Token);
            return 0;
        }

        case "ps":
        {
            if (rest.Length == 0)
            {
                Console.Error.WriteLine("Использование: wdb ps <PowerShell команда>");
                return 1;
            }
            string c = string.Join(' ', rest);
            return await wdb.ExecAsync(c, true, bytes =>
            {
                Console.Write(Encoding.UTF8.GetString(bytes));
            });
        }

        case "ls":
        {
            if (rest.Length == 0)
            {
                var drives = await wdb.GetDrivesAsync();
                foreach (var d in drives)
                {
                    Console.WriteLine($"{d.Name,-6} {d.Type,-10} {FormatSize(d.FreeBytes),10} free / {FormatSize(d.TotalBytes),10}  {d.Label}");
                }
                return 0;
            }
            string path = rest[0];
            var items = await wdb.ListDirAsync(path);
            foreach (var it in items.OrderByDescending(x => x.IsDir).ThenBy(x => x.Name, StringComparer.OrdinalIgnoreCase))
            {
                string kind = it.IsDir ? "<DIR>" : FormatSize(it.Size);
                string dt = it.LastWriteLocal == DateTime.MinValue ? "                   " : it.LastWriteLocal.ToString("yyyy-MM-dd HH:mm:ss");
                Console.WriteLine($"{dt}  {kind,10}  {it.Name}");
            }
            return 0;
        }

        case "pull":
        {
            if (rest.Length < 1) { Console.Error.WriteLine("Использование: wdb pull <remote> [local]"); return 1; }
            string remote = rest[0];
            string local = rest.Length >= 2 ? rest[1] : Path.GetFileName(remote.TrimEnd('\\', '/'));
            if (Directory.Exists(local)) local = Path.Combine(local, Path.GetFileName(remote.TrimEnd('\\', '/')));
            var sw = Stopwatch.StartNew();
            var res = await wdb.PullFileAsync(remote, local, done =>
            {
                if (sw.ElapsedMilliseconds > 150)
                {
                    Console.Write($"\rPULL: {FormatSize(done)}");
                    sw.Restart();
                }
            });
            Console.WriteLine($"\rPULL OK: {FormatSize(res.Bytes)} in {res.Seconds:F2}s ({res.MegaBytesPerSec:F2} MB/s) sha256={res.Sha256Hex[..16]}...");
            return 0;
        }

        case "push":
        {
            if (rest.Length < 2) { Console.Error.WriteLine("Использование: wdb push <local> <remote>"); return 1; }
            string local = rest[0];
            string remote = rest[1];
            if (remote.EndsWith('\\') || remote.EndsWith('/')) remote += Path.GetFileName(local);
            var sw = Stopwatch.StartNew();
            var res = await wdb.PushFileAsync(local, remote, (done, total) =>
            {
                if (sw.ElapsedMilliseconds > 150 || done == total)
                {
                    double pct = total > 0 ? (done * 100.0 / total) : 100.0;
                    Console.Write($"\rPUSH: {pct,5:F1}% ({FormatSize(done)} / {FormatSize(total)})");
                    sw.Restart();
                }
            });
            Console.WriteLine($"\rPUSH OK: {FormatSize(res.Bytes)} in {res.Seconds:F2}s ({res.MegaBytesPerSec:F2} MB/s) sha256={res.Sha256Hex[..16]}...");
            return 0;
        }

        case "mkdir":
            if (rest.Length < 1) { Console.Error.WriteLine("Использование: wdb mkdir <remote>"); return 1; }
            await wdb.MkdirAsync(rest[0]);
            Console.WriteLine("MKDIR OK");
            return 0;

        case "rm":
        {
            bool recursive = rest.Any(a => a is "-r" or "-rf" or "/s");
            string? path = rest.FirstOrDefault(a => !a.StartsWith('-'));
            if (string.IsNullOrEmpty(path)) { Console.Error.WriteLine("Использование: wdb rm [-r] <remote>"); return 1; }
            await wdb.RemoveAsync(path, recursive);
            Console.WriteLine("RM OK");
            return 0;
        }

        case "mv":
            if (rest.Length < 2) { Console.Error.WriteLine("Использование: wdb mv <old> <new>"); return 1; }
            await wdb.RenameAsync(rest[0], rest[1]);
            Console.WriteLine("MV OK");
            return 0;

        case "screenshot":
        {
            string outFile = rest.Length >= 1 ? rest[0] : $"wdb_shot_{DateTime.Now:yyyyMMdd_HHmmss}.png";
            var res = await wdb.ScreenshotAsync(outFile);
            Console.WriteLine($"SCREENSHOT OK: {outFile} ({FormatSize(res.Bytes)} in {res.Seconds:F2}s)");
            return 0;
        }

        case "usb":
        {
            if (rest.Length < 1 || rest[0].ToLowerInvariant() is not ("host" or "device"))
            {
                Console.Error.WriteLine("Использование: wdb usb <host|device>");
                return 1;
            }
            bool toHost = rest[0].Equals("host", StringComparison.OrdinalIgnoreCase);
            await wdb.SetUsbModeAsync(toHost);
            Console.WriteLine(toHost ? "USB переключен в режим OTG Host." : "USB переключен в режим WDB Device.");
            return 0;
        }

        case "reboot":
        {
            bool powerOff = rest.Length > 0 && rest[0].Equals("off", StringComparison.OrdinalIgnoreCase);
            await wdb.RebootAsync(powerOff);
            Console.WriteLine(powerOff ? "Команда выключения отправлена." : "Команда перезагрузки отправлена.");
            return 0;
        }

        default:
            Console.Error.WriteLine($"Неизвестная команда: {cmd}");
            PrintHelp();
            return 1;
    }
}
catch (Exception ex)
{
    Console.Error.WriteLine($"ERROR: {ex.Message}");
    return 1;
}

static string FormatSize(ulong bytes)
{
    if (bytes < 1024) return $"{bytes} B";
    if (bytes < 1024 * 1024) return $"{bytes / 1024.0:F1} KB";
    if (bytes < 1024UL * 1024 * 1024) return $"{bytes / (1024.0 * 1024.0):F2} MB";
    return $"{bytes / (1024.0 * 1024.0 * 1024.0):F2} GB";
}

static void PrintHelp()
{
    Console.WriteLine("""
    WDB (Windows Debug Bridge) v1.0 — USB Debug & File Manager for POCO X7 Pro (Win11 ARM64)

    Команды:
      wdb devices                 Список подключённых WDB-устройств по USB
      wdb info                    Информация об устройстве и драйвере
      wdb shell [cmd...]          Интерактивный cmd.exe или выполнение команды
      wdb ps <cmd...>             Выполнить PowerShell-команду на телефоне
      wdb ls [path]               Список дисков или содержимого папки
      wdb pull <remote> [local]   Скачать файл с проверкой SHA-256
      wdb push <local> <remote>   Загрузить файл с проверкой SHA-256
      wdb mkdir <remote>          Создать папку
      wdb rm [-r] <remote>        Удалить файл или папку
      wdb mv <old> <new>          Переименовать/переместить
      wdb screenshot [out.png]    Скриншот экрана телефона
      wdb usb <host|device>       Переключить USB-порт (OTG Host / WDB Device)
      wdb reboot [off]            Перезагрузить/выключить телефон
      wdb gui                     Запустить графический файловый менеджер (wdb-fm.exe)
    """);
}
