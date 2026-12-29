$ErrorActionPreference = 'Stop'

$id = [Security.Principal.WindowsIdentity]::GetCurrent()
$pr = New-Object Security.Principal.WindowsPrincipal($id)
if (-not $pr.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host "[ERROR] Run ufs_bench.bat as Administrator!" -ForegroundColor Red
    exit 1
}

Write-Host "=== 1. storufs.sys version ===" -ForegroundColor Cyan
$drv = "C:\Windows\System32\drivers\storufs.sys"
$hash = (Get-FileHash -Algorithm SHA256 $drv).Hash
$ver = switch ($hash) {
    "DE3DBC9830D8907C192443E4BC0999D1090AAD52717EF1B43AE70632B2E6A438" { "V4 (HS-Gear 3 FASTAUTO)" }
    "9251B03A3A3B597B7585D41030F53F8229E45EE2CD06C10B10EBFF4A149ADB06" { "V3 (PWM-G1)" }
    "0B4B46D22D8374D908E3B2CBF2FFAEF1C3C118AF018D2679A877CEF4EB36EA5B" { "STOCK (unpatched)" }
    default { "UNKNOWN" }
}
Write-Host ("SHA256 : {0}" -f $hash)
Write-Host ("Version: {0}" -f $ver) -ForegroundColor Yellow

Write-Host "`n=== 2. Registry Parameters\Device ===" -ForegroundColor Cyan
$regPath = "HKLM:\SYSTEM\CurrentControlSet\Services\storufs\Parameters\Device"
if (Test-Path $regPath) {
    $p = Get-ItemProperty $regPath
    foreach ($name in @("FeatureFlags", "CommandTimeoutInMS", "HighSpeedGearMode", "HSSeries", "NumLanes")) {
        $val = $p.$name
        if ($null -ne $val) {
            if ($name -eq "FeatureFlags") {
                Write-Host ("{0} = 0x{1:X} ({1})" -f $name, $val)
            } else {
                Write-Host ("{0} = {1}" -f $name, $val)
            }
        } else {
            Write-Host ("{0} = <not set>" -f $name)
        }
    }
} else {
    Write-Host "<Parameters\Device key not found>" -ForegroundColor Yellow
}

Write-Host "`n=== 3. Disks ===" -ForegroundColor Cyan
Get-Disk | Format-Table Number, FriendlyName, BusType, PartitionStyle, Size -AutoSize

$ufs = Get-Disk | Where-Object { $_.BusType -eq 'UFS' -and $_.Size -gt 1GB } | Select-Object -First 1
if ($null -eq $ufs) {
    Write-Host "[ERROR] UFS disk (> 1 GB) not found!" -ForegroundColor Red
    exit 2
}

$dev = "\\.\PhysicalDrive$($ufs.Number)"
Write-Host ("`n=== 4. Read-only UFS benchmark ({0}) ===" -f $dev) -ForegroundColor Cyan

if (-not ("UfsBench" -as [type])) {
    Add-Type -TypeDefinition @"
using System;
using System.ComponentModel;
using System.Diagnostics;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
public static class UfsBench {
    [DllImport("kernel32.dll", SetLastError=true, CharSet=CharSet.Unicode)]
    static extern SafeFileHandle CreateFile(string name, uint access, uint share, IntPtr sec, uint disp, uint flags, IntPtr tmpl);
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool ReadFile(SafeFileHandle h, IntPtr buf, uint count, out uint read, IntPtr ovl);
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern IntPtr VirtualAlloc(IntPtr addr, UIntPtr size, uint type, uint prot);
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool VirtualFree(IntPtr addr, UIntPtr size, uint type);
    public static double ReadMB(string path, int mb, out double seconds, out double readMB) {
        uint chunk = 1048576u;
        IntPtr buf = VirtualAlloc(IntPtr.Zero, (UIntPtr)chunk, 0x3000u, 0x04u);
        if (buf == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());
        try {
            using (var h = CreateFile(path, 0x80000000u, 3u, IntPtr.Zero, 3u, 0x20000000u, IntPtr.Zero)) {
                if (h.IsInvalid) throw new Win32Exception(Marshal.GetLastWin32Error());
                var sw = Stopwatch.StartNew();
                long total = 0;
                for (int i = 0; i < mb; i++) {
                    uint got;
                    if (!ReadFile(h, buf, chunk, out got, IntPtr.Zero))
                        throw new Win32Exception(Marshal.GetLastWin32Error());
                    if (got == 0) break;
                    total += got;
                }
                sw.Stop();
                seconds = sw.Elapsed.TotalSeconds;
                readMB = total / 1048576.0;
                return seconds > 0 ? (readMB / seconds) : 0.0;
            }
        } finally {
            VirtualFree(buf, UIntPtr.Zero, 0x8000u);
        }
    }
}
"@
}

$sec = 0.0
$mbRead = 0.0
$speed = [UfsBench]::ReadMB($dev, 4, [ref]$sec, [ref]$mbRead)
Write-Host ("Probe 4 MB : Read {0:F1} MB in {1:F3} s = {2:F1} MB/s" -f $mbRead, $sec, $speed) -ForegroundColor Green

if ($speed -ge 10.0) {
    $sec2 = 0.0
    $mbRead2 = 0.0
    $speed2 = [UfsBench]::ReadMB($dev, 64, [ref]$sec2, [ref]$mbRead2)
    Write-Host ("Full 64 MB : Read {0:F1} MB in {1:F3} s = {2:F1} MB/s" -f $mbRead2, $sec2, $speed2) -ForegroundColor Green
} else {
    Write-Host "Speed < 10 MB/s (likely PWM-G1), skipping 64 MB run." -ForegroundColor Yellow
}
