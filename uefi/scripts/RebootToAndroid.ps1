param(
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'

# Self-elevate if not running as Administrator (UAC is the only confirmation prompt)
$id = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = New-Object Security.Principal.WindowsPrincipal($id)
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    $argList = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-WindowStyle', 'Hidden', '-File', "`"$PSCommandPath`"")
    if ($DryRun) { $argList += '-DryRun' }
    Start-Process -FilePath 'powershell.exe' -ArgumentList $argList -Verb RunAs
    exit 0
}

function Show-Err {
    param([string]$Text)
    if ($DryRun) {
        Write-Host "[Error] $Text"
        return
    }
    Add-Type -AssemblyName System.Windows.Forms
    [System.Windows.Forms.MessageBox]::Show(
        $Text,
        'Перезагрузка в Android',
        [System.Windows.Forms.MessageBoxButtons]::OK,
        [System.Windows.Forms.MessageBoxIcon]::Error
    ) | Out-Null
}

try {
    $disk = Get-Disk | Where-Object { $_.PartitionStyle -eq 'GPT' -and $_.Size -gt 100GB } | Select-Object -First 1
    if (-not $disk) { throw 'Не найден GPT UFS диск (>100 ГБ).' }

    $misc = Get-Partition -DiskNumber $disk.Number -PartitionNumber 1 -ErrorAction Stop
    if ($misc.Offset -ne 32768 -or $misc.Size -ne 4194304) {
        throw "Неожиданные параметры раздела misc (Part 1): Offset=$($misc.Offset), Size=$($misc.Size)."
    }
    if (-not $misc.AccessPaths -or $misc.AccessPaths.Count -lt 1) {
        throw 'У раздела misc (Part 1) отсутствует Volume path.'
    }
    $volPath = $misc.AccessPaths[0].TrimEnd('\')

    Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;

public static class MiscSlotSwitcher {
    const uint GENERIC_RW           = 0xC0000000u;
    const uint FILE_SHARE_RW        = 3u;
    const uint OPEN_EXISTING        = 3u;
    const uint FLAGS_NOBUF_WT       = 0xA0000000u; // FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH
    const uint IOCTL_VOLUME_ONLINE  = 0x0056C008u;
    const uint IOCTL_VOLUME_OFFLINE = 0x0056C00Cu;
    const uint FSCTL_LOCK_VOLUME    = 0x00090018u;
    const uint FSCTL_DISMOUNT_VOL   = 0x00090020u;
    const uint MEM_COMMIT_RESERVE   = 0x3000u;
    const uint MEM_RELEASE          = 0x8000u;
    const uint PAGE_READWRITE       = 0x04u;
    const int  SECTOR_SIZE          = 4096;
    const int  BC_OFFSET            = 0x0800;

    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern IntPtr CreateFileW(string name, uint access, uint share, IntPtr sa, uint disp, uint flags, IntPtr tmpl);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool CloseHandle(IntPtr h);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool DeviceIoControl(IntPtr h, uint code, IntPtr inBuf, uint inSz, IntPtr outBuf, uint outSz, out uint ret, IntPtr ov);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool SetFilePointerEx(IntPtr h, long dist, out long newPos, uint method);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool ReadFile(IntPtr h, IntPtr buf, uint count, out uint read, IntPtr ov);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool WriteFile(IntPtr h, IntPtr buf, uint count, out uint written, IntPtr ov);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool FlushFileBuffers(IntPtr h);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern IntPtr VirtualAlloc(IntPtr addr, UIntPtr size, uint type, uint prot);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool VirtualFree(IntPtr addr, UIntPtr size, uint type);

    static uint Crc32(byte[] data, int offset, int length) {
        uint crc = 0xFFFFFFFFu;
        for (int i = 0; i < length; i++) {
            crc ^= data[offset + i];
            for (int b = 0; b < 8; b++) {
                crc = ((crc & 1u) != 0) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
            }
        }
        return crc ^ 0xFFFFFFFFu;
    }

    static string HexSlice(byte[] data, int offset, int length) {
        return BitConverter.ToString(data, offset, length).Replace('-', ' ');
    }

    public static string SwitchToSlotA(string volPath, bool dryRun) {
        IntPtr h = CreateFileW(volPath, GENERIC_RW, FILE_SHARE_RW, IntPtr.Zero, OPEN_EXISTING, FLAGS_NOBUF_WT, IntPtr.Zero);
        if (h == new IntPtr(-1)) {
            throw new InvalidOperationException("CreateFileW failed, Win32=" + Marshal.GetLastWin32Error());
        }

        IntPtr bufPtr = IntPtr.Zero;
        bool broughtOnline = false;
        try {
            uint ret;
            if (!DeviceIoControl(h, IOCTL_VOLUME_ONLINE, IntPtr.Zero, 0, IntPtr.Zero, 0, out ret, IntPtr.Zero)) {
                throw new InvalidOperationException("IOCTL_VOLUME_ONLINE failed, Win32=" + Marshal.GetLastWin32Error());
            }
            broughtOnline = true;

            if (!DeviceIoControl(h, FSCTL_LOCK_VOLUME, IntPtr.Zero, 0, IntPtr.Zero, 0, out ret, IntPtr.Zero)) {
                throw new InvalidOperationException("FSCTL_LOCK_VOLUME failed, Win32=" + Marshal.GetLastWin32Error());
            }
            if (!DeviceIoControl(h, FSCTL_DISMOUNT_VOL, IntPtr.Zero, 0, IntPtr.Zero, 0, out ret, IntPtr.Zero)) {
                throw new InvalidOperationException("FSCTL_DISMOUNT_VOLUME failed, Win32=" + Marshal.GetLastWin32Error());
            }

            bufPtr = VirtualAlloc(IntPtr.Zero, new UIntPtr(SECTOR_SIZE), MEM_COMMIT_RESERVE, PAGE_READWRITE);
            if (bufPtr == IntPtr.Zero) {
                throw new InvalidOperationException("VirtualAlloc failed, Win32=" + Marshal.GetLastWin32Error());
            }

            long newPos;
            uint ioBytes = 0;
            if (!SetFilePointerEx(h, 0, out newPos, 0)) {
                throw new InvalidOperationException("SetFilePointerEx(read) failed, Win32=" + Marshal.GetLastWin32Error());
            }
            if (!ReadFile(h, bufPtr, SECTOR_SIZE, out ioBytes, IntPtr.Zero) || ioBytes != SECTOR_SIZE) {
                throw new InvalidOperationException("ReadFile failed (bytes=" + ioBytes + "), Win32=" + Marshal.GetLastWin32Error());
            }

            byte[] data = new byte[SECTOR_SIZE];
            Marshal.Copy(bufPtr, data, 0, SECTOR_SIZE);

            uint magic = BitConverter.ToUInt32(data, BC_OFFSET + 4);
            byte ver = data[BC_OFFSET + 8];
            byte nbSlot = data[BC_OFFSET + 9];
            if (magic != 0x42414342u || ver != 1 || nbSlot != 2) {
                throw new InvalidOperationException(string.Format(
                    "Invalid bootloader_control: magic=0x{0:X8} ver={1} nb_slot={2}", magic, ver, nbSlot));
            }

            uint storedCrc = BitConverter.ToUInt32(data, BC_OFFSET + 28);
            uint calcCrc = Crc32(data, BC_OFFSET, 28);
            if (storedCrc != calcCrc) {
                throw new InvalidOperationException(string.Format(
                    "CRC32 mismatch before write: stored=0x{0:X8} calc=0x{1:X8}", storedCrc, calcCrc));
            }

            string curHex = HexSlice(data, BC_OFFSET, 32);

            // Switch active slot to A (_a)
            data[BC_OFFSET + 0] = 0x5F; // '_'
            data[BC_OFFSET + 1] = 0x61; // 'a'
            data[BC_OFFSET + 2] = 0x00;
            data[BC_OFFSET + 3] = 0x00;
            // Slot A: keep successful_boot bit (0x80), set priority=15, tries_remaining=7
            data[BC_OFFSET + 12] = (byte)((data[BC_OFFSET + 12] & 0x80) | 0x7F);
            data[BC_OFFSET + 13] = 0x00;
            // Slot B: preserve tries_remaining & successful_boot, lower priority to 14 (< 15)
            data[BC_OFFSET + 14] = (byte)((data[BC_OFFSET + 14] & 0xF0) | 0x0E);

            uint newCrc = Crc32(data, BC_OFFSET, 28);
            Array.Copy(BitConverter.GetBytes(newCrc), 0, data, BC_OFFSET + 28, 4);
            string newHex = HexSlice(data, BC_OFFSET, 32);

            if (dryRun) {
                return string.Format(
                    "VOL={0}\nCUR: {1} (CRC32=0x{2:X8})\nNEW: {3} (CRC32=0x{4:X8})\nDRYRUN_OK online/lock/dismount/read verified",
                    volPath, curHex, storedCrc, newHex, newCrc);
            }

            Marshal.Copy(data, 0, bufPtr, SECTOR_SIZE);
            if (!SetFilePointerEx(h, 0, out newPos, 0)) {
                throw new InvalidOperationException("SetFilePointerEx(write) failed, Win32=" + Marshal.GetLastWin32Error());
            }
            if (!WriteFile(h, bufPtr, SECTOR_SIZE, out ioBytes, IntPtr.Zero) || ioBytes != SECTOR_SIZE) {
                throw new InvalidOperationException("WriteFile failed (bytes=" + ioBytes + "), Win32=" + Marshal.GetLastWin32Error());
            }
            if (!FlushFileBuffers(h)) {
                throw new InvalidOperationException("FlushFileBuffers failed, Win32=" + Marshal.GetLastWin32Error());
            }

            // Read back and verify byte-for-byte
            if (!SetFilePointerEx(h, 0, out newPos, 0)) {
                throw new InvalidOperationException("SetFilePointerEx(verify) failed, Win32=" + Marshal.GetLastWin32Error());
            }
            if (!ReadFile(h, bufPtr, SECTOR_SIZE, out ioBytes, IntPtr.Zero) || ioBytes != SECTOR_SIZE) {
                throw new InvalidOperationException("ReadFile(verify) failed (bytes=" + ioBytes + "), Win32=" + Marshal.GetLastWin32Error());
            }

            byte[] verify = new byte[SECTOR_SIZE];
            Marshal.Copy(bufPtr, verify, 0, SECTOR_SIZE);
            uint vMagic = BitConverter.ToUInt32(verify, BC_OFFSET + 4);
            uint vStored = BitConverter.ToUInt32(verify, BC_OFFSET + 28);
            uint vCalc = Crc32(verify, BC_OFFSET, 28);
            bool vSlotA = (verify[BC_OFFSET] == 0x5F && verify[BC_OFFSET + 1] == 0x61 &&
                           verify[BC_OFFSET + 2] == 0x00 && verify[BC_OFFSET + 3] == 0x00);
            if (vMagic != 0x42414342u || !vSlotA || vStored != newCrc || vCalc != newCrc) {
                throw new InvalidOperationException(string.Format(
                    "Post-write verify failed: magic=0x{0:X8} slotA={1} stored=0x{2:X8} calc=0x{3:X8}",
                    vMagic, vSlotA, vStored, vCalc));
            }

            return string.Format("WRITE_OK CRC32=0x{0:X8}", newCrc);
        } finally {
            if (broughtOnline) {
                uint ret2;
                DeviceIoControl(h, IOCTL_VOLUME_OFFLINE, IntPtr.Zero, 0, IntPtr.Zero, 0, out ret2, IntPtr.Zero);
            }
            if (bufPtr != IntPtr.Zero) {
                VirtualFree(bufPtr, UIntPtr.Zero, MEM_RELEASE);
            }
            CloseHandle(h);
        }
    }
}
"@

    $result = [MiscSlotSwitcher]::SwitchToSlotA($volPath, [bool]$DryRun)
    if ($DryRun) {
        Write-Host $result
        exit 0
    }

    & shutdown.exe /r /t 0 /f
    exit 0
} catch {
    Show-Err ("Не удалось переключиться в Android:`n" + $_.Exception.Message)
    exit 1
}