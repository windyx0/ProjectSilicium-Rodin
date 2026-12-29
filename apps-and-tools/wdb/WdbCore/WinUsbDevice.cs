using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace WdbCore;

public sealed class WdbDeviceInfo
{
    public required string DevicePath { get; init; }
    public string Product { get; init; } = "POCO X7 Pro (WDB)";
    public string Manufacturer { get; init; } = "Xiaomi / Project Silicium";
    public string SerialNumber { get; init; } = "<YOUR_DEVICE_SERIAL>";
    public ushort VendorId { get; init; }
    public ushort ProductId { get; init; }
    public byte Speed { get; init; } // 3 = High-Speed
    public string SpeedText => Speed switch
    {
        1 => "Low-Speed",
        2 => "Full-Speed",
        3 => "High-Speed",
        4 => "SuperSpeed",
        _ => $"Speed({Speed})"
    };
}

public sealed class WinUsbDevice : IDisposable
{
    public static readonly Guid InterfaceGuid = new("77646231-5369-6C69-6369-756D57444231");

    private const uint DIGCF_PRESENT = 0x02;
    private const uint DIGCF_DEVICEINTERFACE = 0x10;
    private const uint GENERIC_READ = 0x80000000;
    private const uint GENERIC_WRITE = 0x40000000;
    private const uint FILE_SHARE_READ = 0x01;
    private const uint FILE_SHARE_WRITE = 0x02;
    private const uint OPEN_EXISTING = 3;
    private const uint FILE_ATTRIBUTE_NORMAL = 0x80;
    private const uint FILE_FLAG_OVERLAPPED = 0x40000000;

    private const uint PIPE_TRANSFER_TIMEOUT = 0x03;
    private const uint AUTO_ZERO_PACKET = 0x07;
    private const uint DEVICE_SPEED = 0x01;

    private SafeFileHandle? _fileHandle;
    private IntPtr _winUsbHandle = IntPtr.Zero;
    private byte _bulkInPipe;
    private byte _bulkOutPipe;
    private ushort _maxPacketSize = 512;

    private readonly byte[] _rxBuf = new byte[131072];
    private int _rxPos;
    private int _rxLen;
    private readonly object _writeLock = new();
    private readonly object _readLock = new();
    private bool _disposed;

    public WdbDeviceInfo? DeviceInfo { get; private set; }
    public ushort MaxPacketSize => _maxPacketSize;
    public bool IsOpen => _winUsbHandle != IntPtr.Zero;

    public static List<WdbDeviceInfo> EnumerateDevices()
    {
        var list = new List<WdbDeviceInfo>();
        Guid guid = InterfaceGuid;
        IntPtr devInfo = SetupDiGetClassDevs(ref guid, null, IntPtr.Zero, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
        if (devInfo == new IntPtr(-1))
            return list;

        try
        {
            uint index = 0;
            while (true)
            {
                var iface = new SP_DEVICE_INTERFACE_DATA { cbSize = (uint)Marshal.SizeOf<SP_DEVICE_INTERFACE_DATA>() };
                if (!SetupDiEnumDeviceInterfaces(devInfo, IntPtr.Zero, ref guid, index++, ref iface))
                    break;

                uint required = 0;
                SetupDiGetDeviceInterfaceDetail(devInfo, ref iface, IntPtr.Zero, 0, out required, IntPtr.Zero);
                if (required == 0) continue;

                IntPtr detailBuf = Marshal.AllocHGlobal((int)required);
                try
                {
                    Marshal.WriteInt32(detailBuf, IntPtr.Size == 8 ? 8 : 6);
                    if (!SetupDiGetDeviceInterfaceDetail(devInfo, ref iface, detailBuf, required, out _, IntPtr.Zero))
                        continue;

                    string path = Marshal.PtrToStringUni(detailBuf + 4) ?? "";
                    if (string.IsNullOrEmpty(path)) continue;

                    list.Add(ProbeInfo(path));
                }
                finally
                {
                    Marshal.FreeHGlobal(detailBuf);
                }
            }
        }
        finally
        {
            SetupDiDestroyDeviceInfoList(devInfo);
        }

        return list;
    }

    private static WdbDeviceInfo ProbeInfo(string path)
    {
        ushort vid = 0x2717, pid = 0x5744;
        string serial = "<YOUR_DEVICE_SERIAL>";
        string product = "POCO X7 Pro (WDB)";
        string manuf = "Xiaomi / Project Silicium";
        byte speed = 3;

        // Parse VID/PID/serial from device path as fallback
        var parts = path.Split('#');
        if (parts.Length >= 3)
        {
            string vp = parts[1].ToUpperInvariant();
            int vi = vp.IndexOf("VID_", StringComparison.Ordinal);
            if (vi >= 0 && vi + 8 <= vp.Length) ushort.TryParse(vp.Substring(vi + 4, 4), System.Globalization.NumberStyles.HexNumber, null, out vid);
            int pi = vp.IndexOf("PID_", StringComparison.Ordinal);
            if (pi >= 0 && pi + 8 <= vp.Length) ushort.TryParse(vp.Substring(pi + 4, 4), System.Globalization.NumberStyles.HexNumber, null, out pid);
            serial = parts[2];
        }

        try
        {
            using var fh = CreateFile(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                IntPtr.Zero, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, IntPtr.Zero);
            if (!fh.IsInvalid && WinUsb_Initialize(fh, out IntPtr usb))
            {
                try
                {
                    uint len = 1;
                    byte spd = 0;
                    if (WinUsb_QueryDeviceInformation(usb, DEVICE_SPEED, ref len, ref spd))
                        speed = spd;

                    byte[] desc = new byte[18];
                    if (WinUsb_GetDescriptor(usb, 0x01, 0, 0, desc, (uint)desc.Length, out uint got) && got >= 18)
                    {
                        vid = BitConverter.ToUInt16(desc, 8);
                        pid = BitConverter.ToUInt16(desc, 10);
                        string? m = ReadStringDesc(usb, desc[14]);
                        string? p = ReadStringDesc(usb, desc[15]);
                        string? s = ReadStringDesc(usb, desc[16]);
                        if (!string.IsNullOrEmpty(m)) manuf = m;
                        if (!string.IsNullOrEmpty(p)) product = p;
                        if (!string.IsNullOrEmpty(s)) serial = s;
                    }
                }
                finally
                {
                    WinUsb_Free(usb);
                }
            }
        }
        catch
        {
            // Device may currently be busy in another wdb command; keep path info
        }

        return new WdbDeviceInfo
        {
            DevicePath = path,
            VendorId = vid,
            ProductId = pid,
            Manufacturer = manuf,
            Product = product,
            SerialNumber = serial,
            Speed = speed
        };
    }

    private static string? ReadStringDesc(IntPtr usb, byte idx)
    {
        if (idx == 0) return null;
        byte[] buf = new byte[256];
        if (!WinUsb_GetDescriptor(usb, 0x03, idx, 0x0409, buf, (uint)buf.Length, out uint got) || got < 2)
            return null;
        int len = Math.Min(buf[0], (int)got);
        if (len <= 2) return null;
        return Encoding.Unicode.GetString(buf, 2, len - 2);
    }

    public static WinUsbDevice OpenFirst(string? serialFilter = null)
    {
        var devs = EnumerateDevices();
        if (devs.Count == 0)
            throw new IOException("Устройство WDB не найдено. Проверьте USB-кабель и службу WdbDaemon на телефоне.");

        WdbDeviceInfo? chosen = string.IsNullOrWhiteSpace(serialFilter)
            ? devs[0]
            : devs.FirstOrDefault(d => string.Equals(d.SerialNumber, serialFilter, StringComparison.OrdinalIgnoreCase));

        if (chosen == null)
            throw new IOException($"Устройство WDB с серийным номером '{serialFilter}' не найдено.");

        var dev = new WinUsbDevice();
        dev.Open(chosen);
        return dev;
    }

    public void Open(WdbDeviceInfo info)
    {
        Close();
        _fileHandle = CreateFile(info.DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
            IntPtr.Zero, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, IntPtr.Zero);
        if (_fileHandle.IsInvalid)
        {
            int err = Marshal.GetLastWin32Error();
            _fileHandle.Dispose();
            _fileHandle = null;
            throw new Win32Exception(err, $"Не удалось открыть WinUSB устройство (err={err}).");
        }

        if (!WinUsb_Initialize(_fileHandle, out _winUsbHandle))
        {
            int err = Marshal.GetLastWin32Error();
            _fileHandle.Dispose();
            _fileHandle = null;
            throw new Win32Exception(err, $"WinUsb_Initialize failed (err={err}).");
        }

        if (!WinUsb_QueryInterfaceSettings(_winUsbHandle, 0, out USB_INTERFACE_DESCRIPTOR ifDesc))
        {
            int err = Marshal.GetLastWin32Error();
            Close();
            throw new Win32Exception(err, $"WinUsb_QueryInterfaceSettings failed (err={err}).");
        }

        for (byte i = 0; i < ifDesc.bNumEndpoints; i++)
        {
            if (WinUsb_QueryPipe(_winUsbHandle, 0, i, out WINUSB_PIPE_INFORMATION pipe))
            {
                if ((pipe.PipeId & 0x80) != 0)
                    _bulkInPipe = pipe.PipeId;
                else
                    _bulkOutPipe = pipe.PipeId;
                if (pipe.MaximumPacketSize > 0)
                    _maxPacketSize = pipe.MaximumPacketSize;
            }
        }

        if (_bulkInPipe == 0 || _bulkOutPipe == 0)
        {
            Close();
            throw new IOException("Bulk IN/OUT endpoints не найдены на устройстве WDB.");
        }

        uint timeoutMs = 15000;
        WinUsb_SetPipePolicy(_winUsbHandle, _bulkInPipe, PIPE_TRANSFER_TIMEOUT, 4, ref timeoutMs);
        WinUsb_SetPipePolicy(_winUsbHandle, _bulkOutPipe, PIPE_TRANSFER_TIMEOUT, 4, ref timeoutMs);
        byte autoZlp = 1;
        WinUsb_SetPipePolicyByte(_winUsbHandle, _bulkOutPipe, AUTO_ZERO_PACKET, 1, ref autoZlp);

        WinUsb_ResetPipe(_winUsbHandle, _bulkInPipe);
        WinUsb_ResetPipe(_winUsbHandle, _bulkOutPipe);

        _rxPos = 0;
        _rxLen = 0;
        DeviceInfo = info;
    }

    public void SetReadTimeout(uint timeoutMs)
    {
        if (_winUsbHandle != IntPtr.Zero)
            WinUsb_SetPipePolicy(_winUsbHandle, _bulkInPipe, PIPE_TRANSFER_TIMEOUT, 4, ref timeoutMs);
    }

    public void WriteAll(byte[] data, int offset, int count)
    {
        if (_winUsbHandle == IntPtr.Zero)
            throw new IOException("WDB устройство не открыто.");

        lock (_writeLock)
        {
            int pos = 0;
            while (pos < count)
            {
                int chunk = count - pos;
                bool ok;
                uint sent;
                unsafe
                {
                    fixed (byte* p = &data[offset + pos])
                    {
                        ok = WinUsb_WritePipe(_winUsbHandle, _bulkOutPipe, p, (uint)chunk, out sent, IntPtr.Zero);
                    }
                }
                if (!ok)
                {
                    int err = Marshal.GetLastWin32Error();
                    throw new Win32Exception(err, $"WinUsb_WritePipe failed (err={err})");
                }
                if (sent == 0)
                    throw new IOException("WinUsb_WritePipe передал 0 байт.");
                pos += (int)sent;
            }
        }
    }

    public void ReadExact(byte[] dst, int offset, int count)
    {
        if (_winUsbHandle == IntPtr.Zero)
            throw new IOException("WDB устройство не открыто.");

        lock (_readLock)
        {
            int done = 0;
            while (done < count)
            {
                int avail = _rxLen - _rxPos;
                if (avail > 0)
                {
                    int take = Math.Min(avail, count - done);
                    Buffer.BlockCopy(_rxBuf, _rxPos, dst, offset + done, take);
                    _rxPos += take;
                    done += take;
                    if (_rxPos == _rxLen) { _rxPos = 0; _rxLen = 0; }
                    continue;
                }

                uint got;
                bool ok;
                unsafe
                {
                    fixed (byte* p = _rxBuf)
                    {
                        ok = WinUsb_ReadPipe(_winUsbHandle, _bulkInPipe, p, (uint)_rxBuf.Length, out got, IntPtr.Zero);
                    }
                }
                if (!ok)
                {
                    int err = Marshal.GetLastWin32Error();
                    throw new Win32Exception(err, $"WinUsb_ReadPipe failed (err={err})");
                }
                _rxPos = 0;
                _rxLen = (int)got;
            }
        }
    }

    public void Close()
    {
        if (_winUsbHandle != IntPtr.Zero)
        {
            WinUsb_Free(_winUsbHandle);
            _winUsbHandle = IntPtr.Zero;
        }
        if (_fileHandle != null)
        {
            _fileHandle.Dispose();
            _fileHandle = null;
        }
    }

    public void Dispose()
    {
        if (_disposed) return;
        _disposed = true;
        Close();
    }

    #region P/Invoke

    [StructLayout(LayoutKind.Sequential)]
    private struct SP_DEVICE_INTERFACE_DATA
    {
        public uint cbSize;
        public Guid InterfaceClassGuid;
        public uint Flags;
        public IntPtr Reserved;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    private struct USB_INTERFACE_DESCRIPTOR
    {
        public byte bLength;
        public byte bDescriptorType;
        public byte bInterfaceNumber;
        public byte bAlternateSetting;
        public byte bNumEndpoints;
        public byte bInterfaceClass;
        public byte bInterfaceSubClass;
        public byte bInterfaceProtocol;
        public byte iInterface;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct WINUSB_PIPE_INFORMATION
    {
        public int PipeType;
        public byte PipeId;
        public ushort MaximumPacketSize;
        public byte Interval;
    }

    [DllImport("setupapi.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern IntPtr SetupDiGetClassDevs(ref Guid classGuid, string? enumerator, IntPtr hwndParent, uint flags);

    [DllImport("setupapi.dll", SetLastError = true)]
    private static extern bool SetupDiEnumDeviceInterfaces(IntPtr devInfoSet, IntPtr devInfoData, ref Guid interfaceClassGuid, uint memberIndex, ref SP_DEVICE_INTERFACE_DATA interfaceData);

    [DllImport("setupapi.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern bool SetupDiGetDeviceInterfaceDetail(IntPtr devInfoSet, ref SP_DEVICE_INTERFACE_DATA interfaceData, IntPtr detailData, uint detailDataSize, out uint requiredSize, IntPtr devInfoData);

    [DllImport("setupapi.dll", SetLastError = true)]
    private static extern bool SetupDiDestroyDeviceInfoList(IntPtr devInfoSet);

    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern SafeFileHandle CreateFile(string fileName, uint desiredAccess, uint shareMode, IntPtr secAttrs, uint creationDisposition, uint flagsAndAttributes, IntPtr templateFile);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern bool WinUsb_Initialize(SafeFileHandle deviceHandle, out IntPtr interfaceHandle);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern bool WinUsb_Free(IntPtr interfaceHandle);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern bool WinUsb_QueryInterfaceSettings(IntPtr interfaceHandle, byte alternateInterfaceNumber, out USB_INTERFACE_DESCRIPTOR usbAltInterfaceDescriptor);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern bool WinUsb_QueryPipe(IntPtr interfaceHandle, byte alternateInterfaceNumber, byte pipeIndex, out WINUSB_PIPE_INFORMATION pipeInformation);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern bool WinUsb_SetPipePolicy(IntPtr interfaceHandle, byte pipeID, uint policyType, uint valueLength, ref uint value);

    [DllImport("winusb.dll", SetLastError = true, EntryPoint = "WinUsb_SetPipePolicy")]
    private static extern bool WinUsb_SetPipePolicyByte(IntPtr interfaceHandle, byte pipeID, uint policyType, uint valueLength, ref byte value);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern bool WinUsb_ResetPipe(IntPtr interfaceHandle, byte pipeID);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern bool WinUsb_QueryDeviceInformation(IntPtr interfaceHandle, uint informationType, ref uint bufferLength, ref byte buffer);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern bool WinUsb_GetDescriptor(IntPtr interfaceHandle, byte descriptorType, byte index, ushort languageID, byte[] buffer, uint bufferLength, out uint lengthTransferred);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern unsafe bool WinUsb_ReadPipe(IntPtr interfaceHandle, byte pipeID, byte* buffer, uint bufferLength, out uint lengthTransferred, IntPtr overlapped);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern unsafe bool WinUsb_WritePipe(IntPtr interfaceHandle, byte pipeID, byte* buffer, uint bufferLength, out uint lengthTransferred, IntPtr overlapped);

    #endregion
}
