using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace WdbCore;

public sealed class WdbDriveEntry
{
    [JsonPropertyName("name")] public string Name { get; set; } = "";
    [JsonPropertyName("label")] public string Label { get; set; } = "";
    [JsonPropertyName("type")] public string Type { get; set; } = "";
    [JsonPropertyName("free")] public ulong FreeBytes { get; set; }
    [JsonPropertyName("total")] public ulong TotalBytes { get; set; }
}

public sealed class WdbFileEntry
{
    [JsonPropertyName("name")] public string Name { get; set; } = "";
    [JsonPropertyName("isDir")] public bool IsDir { get; set; }
    [JsonPropertyName("size")] public ulong Size { get; set; }
    [JsonPropertyName("mtime")] public ulong MtimeUnixMs { get; set; }
    [JsonPropertyName("attrs")] public uint Attributes { get; set; }
    public DateTime LastWriteLocal => MtimeUnixMs == 0 ? DateTime.MinValue : DateTimeOffset.FromUnixTimeMilliseconds((long)MtimeUnixMs).LocalDateTime;
}

public sealed class WdbStatInfo
{
    [JsonPropertyName("exists")] public bool Exists { get; set; }
    [JsonPropertyName("isDir")] public bool IsDir { get; set; }
    [JsonPropertyName("size")] public ulong Size { get; set; }
    [JsonPropertyName("mtime")] public ulong MtimeUnixMs { get; set; }
    [JsonPropertyName("attrs")] public uint Attributes { get; set; }
}

public sealed class WdbTransferResult
{
    public ulong Bytes { get; init; }
    public string Sha256Hex { get; init; } = "";
    public double Seconds { get; init; }
    public double MegaBytesPerSec => Seconds > 0.0001 ? (Bytes / (1024.0 * 1024.0)) / Seconds : 0;
}

public sealed class WdbClient : IDisposable
{
    private readonly WinUsbDevice _usb;
    private readonly SemaphoreSlim _opLock = new(1, 1);
    private uint _seq = 1;
    private readonly byte[] _hdrBuf = new byte[WdbProtocol.HeaderSize];
    private readonly byte[] _magicBuf = new byte[4];

    public WdbDeviceInfo? DeviceInfo => _usb.DeviceInfo;

    public WdbClient(WinUsbDevice usb)
    {
        _usb = usb;
    }

    public static WdbClient Connect(string? serial = null)
    {
        return new WdbClient(WinUsbDevice.OpenFirst(serial));
    }

    private uint NextSeq() => Interlocked.Increment(ref _seq);

    private void SendFrame(ushort cmd, ushort flags, uint seq, uint arg0, ReadOnlySpan<byte> payload)
    {
        uint crc = payload.Length > 0 ? WdbProtocol.Crc32(payload) : 0;
        var hdr = new WdbProtocol.Header(cmd, flags, seq, (uint)payload.Length, arg0, crc);
        byte[] frame = new byte[WdbProtocol.HeaderSize + payload.Length];
        hdr.WriteTo(frame.AsSpan(0, WdbProtocol.HeaderSize));
        if (payload.Length > 0) payload.CopyTo(frame.AsSpan(WdbProtocol.HeaderSize));
        _usb.WriteAll(frame, 0, frame.Length);
    }

    private (WdbProtocol.Header Header, byte[] Payload) ReadFrame()
    {
        // Resynchronize on WDB_MAGIC
        _usb.ReadExact(_magicBuf, 0, 4);
        while (BitConverter.ToUInt32(_magicBuf, 0) != WdbProtocol.Magic)
        {
            _magicBuf[0] = _magicBuf[1];
            _magicBuf[1] = _magicBuf[2];
            _magicBuf[2] = _magicBuf[3];
            _usb.ReadExact(_magicBuf, 3, 1);
        }

        Buffer.BlockCopy(_magicBuf, 0, _hdrBuf, 0, 4);
        _usb.ReadExact(_hdrBuf, 4, WdbProtocol.HeaderSize - 4);
        var hdr = WdbProtocol.Header.Parse(_hdrBuf);
        if (hdr.Len > WdbProtocol.MaxPayload)
            throw new IOException($"Некорректная длина WDB пакета: {hdr.Len}");

        byte[] payload = hdr.Len > 0 ? new byte[hdr.Len] : Array.Empty<byte>();
        if (hdr.Len > 0)
        {
            _usb.ReadExact(payload, 0, (int)hdr.Len);
            uint crc = WdbProtocol.Crc32(payload);
            if (crc != hdr.Crc32)
                throw new IOException($"Ошибка CRC32 (cmd=0x{hdr.Cmd:X4}, seq={hdr.Seq}, got=0x{crc:X8}, exp=0x{hdr.Crc32:X8})");
        }
        return (hdr, payload);
    }

    private (uint Arg0, byte[] Data) RequestSimple(ushort cmd, uint arg0 = 0, ReadOnlySpan<byte> payload = default)
    {
        uint seq = NextSeq();
        SendFrame(cmd, WdbProtocol.FlagEnd, seq, arg0, payload);
        using var ms = new MemoryStream();
        while (true)
        {
            var (hdr, data) = ReadFrame();
            if (hdr.Cmd == WdbProtocol.CmdShellStdout) continue; // ignore stray async stdout
            if (hdr.Cmd == WdbProtocol.RspErr)
                throw new IOException($"WDB ошибка ({hdr.Arg0}): {Encoding.UTF8.GetString(data)}");
            if (hdr.Cmd == WdbProtocol.RspData)
            {
                if (data.Length > 0) ms.Write(data, 0, data.Length);
                continue;
            }
            if (hdr.Cmd == WdbProtocol.RspOk)
            {
                if (data.Length > 0) ms.Write(data, 0, data.Length);
                return (hdr.Arg0, ms.ToArray());
            }
        }
    }

    public async Task<string> PingAsync()
    {
        await _opLock.WaitAsync();
        try
        {
            return await Task.Run(() =>
            {
                var (_, data) = RequestSimple(WdbProtocol.CmdPing);
                return Encoding.UTF8.GetString(data);
            });
        }
        finally { _opLock.Release(); }
    }

    public async Task<string> GetInfoJsonAsync()
    {
        await _opLock.WaitAsync();
        try
        {
            return await Task.Run(() =>
            {
                var (_, data) = RequestSimple(WdbProtocol.CmdInfo);
                return Encoding.UTF8.GetString(data);
            });
        }
        finally { _opLock.Release(); }
    }

    public async Task<int> ExecAsync(string command, bool powerShell, Action<byte[]> onOutput)
    {
        await _opLock.WaitAsync();
        try
        {
            return await Task.Run(() =>
            {
                _usb.SetReadTimeout(60000);
                try
                {
                    uint seq = NextSeq();
                    byte[] cmdBytes = Encoding.UTF8.GetBytes(command);
                    SendFrame(WdbProtocol.CmdExec, WdbProtocol.FlagEnd, seq, powerShell ? 1u : 0u, cmdBytes);
                    while (true)
                    {
                        var (hdr, data) = ReadFrame();
                        if (hdr.Cmd == WdbProtocol.RspData)
                        {
                            if (data.Length > 0) onOutput(data);
                            continue;
                        }
                        if (hdr.Cmd == WdbProtocol.RspErr)
                            throw new IOException($"EXEC error ({hdr.Arg0}): {Encoding.UTF8.GetString(data)}");
                        if (hdr.Cmd == WdbProtocol.RspOk)
                            return (int)hdr.Arg0;
                    }
                }
                finally
                {
                    _usb.SetReadTimeout(15000);
                }
            });
        }
        finally { _opLock.Release(); }
    }

    public async Task RunInteractiveShellAsync(bool powerShell, Func<Task<byte[]?>> readStdin, Action<byte[]> onStdout, CancellationToken ct)
    {
        await _opLock.WaitAsync(ct);
        try
        {
            uint seq = NextSeq();
            SendFrame(WdbProtocol.CmdShellStart, WdbProtocol.FlagEnd, seq, powerShell ? 1u : 0u, ReadOnlySpan<byte>.Empty);
            var (startHdr, startData) = ReadFrame();
            if (startHdr.Cmd == WdbProtocol.RspErr)
                throw new IOException($"SHELL_START error: {Encoding.UTF8.GetString(startData)}");

            using var linked = CancellationTokenSource.CreateLinkedTokenSource(ct);
            var rxTask = Task.Run(() =>
            {
                _usb.SetReadTimeout(250);
                try
                {
                    while (!linked.Token.IsCancellationRequested)
                    {
                        try
                        {
                            var (hdr, data) = ReadFrame();
                            if (hdr.Cmd == WdbProtocol.CmdShellStdout)
                            {
                                if (data.Length > 0) onStdout(data);
                                if ((hdr.Flags & WdbProtocol.FlagEnd) != 0) break;
                            }
                            else if (hdr.Cmd == WdbProtocol.RspOk && (hdr.Flags & WdbProtocol.FlagEnd) != 0)
                            {
                                break;
                            }
                        }
                        catch (System.ComponentModel.Win32Exception ex) when (ex.NativeErrorCode == 121)
                        {
                            // ERROR_SEM_TIMEOUT - poll again
                        }
                    }
                }
                finally
                {
                    _usb.SetReadTimeout(15000);
                    linked.Cancel();
                }
            }, linked.Token);

            var txTask = Task.Run(async () =>
            {
                try
                {
                    while (!linked.Token.IsCancellationRequested)
                    {
                        var bytes = await readStdin();
                        if (bytes == null) break;
                        if (bytes.Length == 0) continue;
                        SendFrame(WdbProtocol.CmdShellStdin, WdbProtocol.FlagEnd, seq, 0, bytes);
                    }
                }
                catch { }
                finally
                {
                    try { SendFrame(WdbProtocol.CmdShellClose, WdbProtocol.FlagEnd, seq, 0, ReadOnlySpan<byte>.Empty); } catch { }
                    linked.Cancel();
                }
            }, linked.Token);

            await Task.WhenAll(rxTask, txTask);
        }
        finally { _opLock.Release(); }
    }

    public async Task<List<WdbDriveEntry>> GetDrivesAsync()
    {
        await _opLock.WaitAsync();
        try
        {
            return await Task.Run(() =>
            {
                var (_, data) = RequestSimple(WdbProtocol.CmdDrives);
                return JsonSerializer.Deserialize<List<WdbDriveEntry>>(data) ?? new();
            });
        }
        finally { _opLock.Release(); }
    }

    public async Task<List<WdbFileEntry>> ListDirAsync(string path)
    {
        await _opLock.WaitAsync();
        try
        {
            return await Task.Run(() =>
            {
                var (_, data) = RequestSimple(WdbProtocol.CmdLs, 0, Encoding.UTF8.GetBytes(path));
                return JsonSerializer.Deserialize<List<WdbFileEntry>>(data) ?? new();
            });
        }
        finally { _opLock.Release(); }
    }

    public async Task<WdbStatInfo> StatAsync(string path)
    {
        await _opLock.WaitAsync();
        try
        {
            return await Task.Run(() =>
            {
                var (_, data) = RequestSimple(WdbProtocol.CmdStat, 0, Encoding.UTF8.GetBytes(path));
                return JsonSerializer.Deserialize<WdbStatInfo>(data) ?? new();
            });
        }
        finally { _opLock.Release(); }
    }

    public async Task MkdirAsync(string path)
    {
        await _opLock.WaitAsync();
        try
        {
            await Task.Run(() => RequestSimple(WdbProtocol.CmdMkdir, 0, Encoding.UTF8.GetBytes(path)));
        }
        finally { _opLock.Release(); }
    }

    public async Task RemoveAsync(string path, bool recursive = false)
    {
        await _opLock.WaitAsync();
        try
        {
            await Task.Run(() => RequestSimple(WdbProtocol.CmdRm, recursive ? 1u : 0u, Encoding.UTF8.GetBytes(path)));
        }
        finally { _opLock.Release(); }
    }

    public async Task RenameAsync(string oldPath, string newPath)
    {
        await _opLock.WaitAsync();
        try
        {
            await Task.Run(() =>
            {
                byte[] b1 = Encoding.UTF8.GetBytes(oldPath);
                byte[] b2 = Encoding.UTF8.GetBytes(newPath);
                byte[] payload = new byte[b1.Length + 1 + b2.Length];
                Buffer.BlockCopy(b1, 0, payload, 0, b1.Length);
                Buffer.BlockCopy(b2, 0, payload, b1.Length + 1, b2.Length);
                RequestSimple(WdbProtocol.CmdRename, 0, payload);
            });
        }
        finally { _opLock.Release(); }
    }

    public async Task<WdbTransferResult> PullFileAsync(string remotePath, string localPath, Action<ulong>? onProgress = null)
    {
        await _opLock.WaitAsync();
        try
        {
            return await Task.Run(() =>
            {
                var sw = System.Diagnostics.Stopwatch.StartNew();
                uint seq = NextSeq();
                SendFrame(WdbProtocol.CmdPull, WdbProtocol.FlagEnd, seq, 0, Encoding.UTF8.GetBytes(remotePath));

                string? dir = Path.GetDirectoryName(Path.GetFullPath(localPath));
                if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);

                using var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
                ulong total = 0;
                byte[]? trailer = null;

                using (var fs = new FileStream(localPath, FileMode.Create, FileAccess.Write, FileShare.None, 65536))
                {
                    while (true)
                    {
                        var (hdr, data) = ReadFrame();
                        if (hdr.Cmd == WdbProtocol.RspData)
                        {
                            if (data.Length > 0)
                            {
                                fs.Write(data, 0, data.Length);
                                sha.AppendData(data);
                                total += (ulong)data.Length;
                                onProgress?.Invoke(total);
                            }
                            continue;
                        }
                        if (hdr.Cmd == WdbProtocol.RspErr)
                            throw new IOException($"PULL ошибка ({hdr.Arg0}): {Encoding.UTF8.GetString(data)}");
                        if (hdr.Cmd == WdbProtocol.RspOk)
                        {
                            trailer = data;
                            break;
                        }
                    }
                }

                sw.Stop();
                byte[] localHash = sha.GetHashAndReset();
                if (trailer != null && trailer.Length >= 40)
                {
                    byte[] remoteHash = trailer[..32];
                    if (!localHash.AsSpan().SequenceEqual(remoteHash))
                    {
                        File.Delete(localPath);
                        throw new IOException("SHA-256 не совпал при скачивании файла!");
                    }
                }

                return new WdbTransferResult
                {
                    Bytes = total,
                    Sha256Hex = Convert.ToHexString(localHash).ToLowerInvariant(),
                    Seconds = sw.Elapsed.TotalSeconds
                };
            });
        }
        finally { _opLock.Release(); }
    }

    public async Task<WdbTransferResult> PushFileAsync(string localPath, string remotePath, Action<ulong, ulong>? onProgress = null)
    {
        await _opLock.WaitAsync();
        try
        {
            return await Task.Run(() =>
            {
                var fi = new FileInfo(localPath);
                if (!fi.Exists) throw new FileNotFoundException("Локальный файл не найден", localPath);
                ulong expectedTotal = (ulong)fi.Length;

                var sw = System.Diagnostics.Stopwatch.StartNew();
                RequestSimple(WdbProtocol.CmdPushBegin, 0, Encoding.UTF8.GetBytes(remotePath));

                using var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
                byte[] buf = new byte[WdbProtocol.MaxPayload];
                ulong sent = 0;
                uint seq = NextSeq();

                using (var fs = new FileStream(localPath, FileMode.Open, FileAccess.Read, FileShare.Read, 65536))
                {
                    int got;
                    while ((got = fs.Read(buf, 0, buf.Length)) > 0)
                    {
                        sha.AppendData(buf, 0, got);
                        SendFrame(WdbProtocol.CmdPushData, WdbProtocol.FlagMore, seq, 0, buf.AsSpan(0, got));
                        sent += (ulong)got;
                        onProgress?.Invoke(sent, expectedTotal);
                    }
                }

                byte[] localHash = sha.GetHashAndReset();
                var (_, trailer) = RequestSimple(WdbProtocol.CmdPushEnd, 0, localHash);
                sw.Stop();

                if (trailer.Length >= 40)
                {
                    byte[] remoteHash = trailer[..32];
                    if (!localHash.AsSpan().SequenceEqual(remoteHash))
                        throw new IOException("SHA-256 не совпал при загрузке файла!");
                }

                return new WdbTransferResult
                {
                    Bytes = sent,
                    Sha256Hex = Convert.ToHexString(localHash).ToLowerInvariant(),
                    Seconds = sw.Elapsed.TotalSeconds
                };
            });
        }
        finally { _opLock.Release(); }
    }

    public async Task<WdbTransferResult> ScreenshotAsync(string localPngPath)
    {
        await _opLock.WaitAsync();
        try
        {
            return await Task.Run(() =>
            {
                var sw = System.Diagnostics.Stopwatch.StartNew();
                uint seq = NextSeq();
                _usb.SetReadTimeout(30000);
                try
                {
                    SendFrame(WdbProtocol.CmdScreenshot, WdbProtocol.FlagEnd, seq, 0, ReadOnlySpan<byte>.Empty);
                    string? dir = Path.GetDirectoryName(Path.GetFullPath(localPngPath));
                    if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
                    ulong total = 0;
                    using (var fs = new FileStream(localPngPath, FileMode.Create, FileAccess.Write, FileShare.None, 65536))
                    {
                        while (true)
                        {
                            var (hdr, data) = ReadFrame();
                            if (hdr.Cmd == WdbProtocol.RspData)
                            {
                                if (data.Length > 0) { fs.Write(data, 0, data.Length); total += (ulong)data.Length; }
                                continue;
                            }
                            if (hdr.Cmd == WdbProtocol.RspErr)
                            {
                                fs.Dispose();
                                try { File.Delete(localPngPath); } catch { }
                                throw new IOException($"SCREENSHOT ошибка ({hdr.Arg0}): {Encoding.UTF8.GetString(data)}");
                            }
                            if (hdr.Cmd == WdbProtocol.RspOk)
                                break;
                        }
                    }
                    sw.Stop();
                    return new WdbTransferResult { Bytes = total, Seconds = sw.Elapsed.TotalSeconds };
                }
                finally
                {
                    _usb.SetReadTimeout(15000);
                }
            });
        }
        finally { _opLock.Release(); }
    }

    public async Task SetUsbModeAsync(bool hostMode)
    {
        await _opLock.WaitAsync();
        try
        {
            await Task.Run(() => RequestSimple(WdbProtocol.CmdUsbMode, hostMode ? 1u : 0u));
        }
        finally { _opLock.Release(); }
    }

    public async Task RebootAsync(bool shutdown = false)
    {
        await _opLock.WaitAsync();
        try
        {
            await Task.Run(() => RequestSimple(WdbProtocol.CmdReboot, shutdown ? 1u : 0u));
        }
        finally { _opLock.Release(); }
    }

    public void Dispose()
    {
        _usb.Dispose();
        _opLock.Dispose();
    }
}
