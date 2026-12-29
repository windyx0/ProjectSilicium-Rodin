#Requires -Version 5.1
<#
  Project Silicium - POCO X7 Pro (rodin) Offline Windows 11 ARM64 USB Fix
  1. Patches W:\Windows\System32\config\SYSTEM for USB boot (eliminates 0x7B USB-driver flags).
  2. Patches W:\Windows\System32\drivers\USBXHCI.SYS (from USBXHCI.SYS.stock backup) to write
     MediaTek SSUSB xHCI periodic scheduler fields RsvdZ5 (DW5) so USB hubs & keyboards work
     inside Windows 11 ARM64, updates PE CheckSum via CheckSumMappedFile, self-signs it, and
     installs the test-signing certificate into offline W:\Windows\System32\config\SOFTWARE.
  3. Verifies/sets testsigning, nointegritychecks, bootlog, and sos on S:\EFI\Microsoft\Boot\BCD.
  Supports -Restore to restore USBXHCI.SYS.stock -> USBXHCI.SYS.
#>
param(
    [switch]$Restore
)

$ErrorActionPreference = "Stop"

# 1. Self-elevate to Administrator (UAC)
$identity  = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = New-Object Security.Principal.WindowsPrincipal($identity)
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host "[*] Requesting Administrator privileges (UAC)..." -ForegroundColor Yellow
    $argStr = "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`""
    if ($Restore) { $argStr += " -Restore" }
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName  = "powershell.exe"
    $psi.Arguments = $argStr
    $psi.Verb      = "RunAs"
    try {
        [Diagnostics.Process]::Start($psi) | Out-Null
    } catch {
        Write-Host "[!] UAC elevation was cancelled or failed: $($_.Exception.Message)" -ForegroundColor Red
        Pause
        exit 1
    }
    exit 0
}

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;

public static class PeCheckSumHelper {
    [DllImport("imagehlp.dll", SetLastError = true)]
    public static extern uint CheckSumMappedFile(
        byte[] BaseAddress,
        uint FileLength,
        out uint HeaderSum,
        out uint CheckSum
    );
}
"@

function Update-PeCheckSum {
    param([string]$FilePath)
    $bytes = [System.IO.File]::ReadAllBytes($FilePath)
    $peOff = [BitConverter]::ToInt32($bytes, 0x3C)
    $chkOff = $peOff + 24 + 64
    [uint32]$hdrSum = 0
    [uint32]$calcSum = 0
    $ret = [PeCheckSumHelper]::CheckSumMappedFile($bytes, [uint32]$bytes.Length, [ref]$hdrSum, [ref]$calcSum)
    if ($ret -eq 0) {
        throw "CheckSumMappedFile failed on $FilePath"
    }
    [Array]::Copy([BitConverter]::GetBytes($calcSum), 0, $bytes, $chkOff, 4)
    [System.IO.File]::WriteAllBytes($FilePath, $bytes)
    $verify = [System.IO.File]::ReadAllBytes($FilePath)
    [void][PeCheckSumHelper]::CheckSumMappedFile($verify, [uint32]$verify.Length, [ref]$hdrSum, [ref]$calcSum)
    if ($hdrSum -ne $calcSum) {
        throw ("PE CheckSum verification failed: Header=0x{0:X8} Calc=0x{1:X8}" -f $hdrSum, $calcSum)
    }
    return ("0x{0:X8}" -f $calcSum)
}

$SysHive   = "W:\Windows\System32\config\SYSTEM"
$SwHive    = "W:\Windows\System32\config\SOFTWARE"
$BcdStore  = "S:\EFI\Microsoft\Boot\BCD"
$XhciPath  = "W:\Windows\System32\drivers\USBXHCI.SYS"
$XhciStock = "W:\Windows\System32\drivers\USBXHCI.SYS.stock"

$SysLoaded = $false
$SwLoaded  = $false
$TempCertThumb = $null
$TempFiles = @()

try {
    if ($Restore) {
        Write-Host "============================================================" -ForegroundColor Cyan
        Write-Host "  Project Silicium (rodin) - Restore Stock USBXHCI.SYS"       -ForegroundColor Cyan
        Write-Host "============================================================" -ForegroundColor Cyan
        if (-not (Test-Path -LiteralPath $XhciStock)) {
            throw "Backup not found: '$XhciStock'"
        }
        & takeown.exe /F "$XhciPath" /A | Out-Null
        & icacls.exe "$XhciPath" /grant "*S-1-5-32-544:F" | Out-Null
        Copy-Item -LiteralPath $XhciStock -Destination $XhciPath -Force
        $bytes = [System.IO.File]::ReadAllBytes($XhciPath)
        [uint32]$h = 0; [uint32]$c = 0
        [void][PeCheckSumHelper]::CheckSumMappedFile($bytes, [uint32]$bytes.Length, [ref]$h, [ref]$c)
        Write-Host ("[+] Restored stock USBXHCI.SYS (CheckSum=0x{0:X8}, Calc=0x{1:X8})" -f $h, $c) -ForegroundColor Green
        exit 0
    }

    Write-Host "============================================================" -ForegroundColor Cyan
    Write-Host "  Project Silicium (rodin) - Win11 ARM64 USB Fix (0x7B+Hub)"  -ForegroundColor Cyan
    Write-Host "============================================================" -ForegroundColor Cyan

    foreach ($req in @($SysHive, $SwHive, $XhciPath)) {
        if (-not (Test-Path -LiteralPath $req)) {
            throw "Required path not found: '$req'. Mount USB Windows partition as W:."
        }
    }

    # ------------------------------------------------------------------
    # Step A: Offline SYSTEM hive USB boot registry patch
    # ------------------------------------------------------------------
    Write-Host "[*] Step 1/4: Patching offline SYSTEM hive ($SysHive)..." -ForegroundColor Cyan
    & reg.exe load HKLM\RODIN_SYS "$SysHive"
    if ($LASTEXITCODE -ne 0) { throw "reg load RODIN_SYS failed ($LASTEXITCODE)" }
    $SysLoaded = $true

    $regOps = @(
        @("HKLM\RODIN_SYS\ControlSet001\Control",           "PortableOperatingSystem", "REG_DWORD", "1"),
        @("HKLM\RODIN_SYS\ControlSet001\Control",           "BootDriverFlags",         "REG_DWORD", "20"),
        @("HKLM\RODIN_SYS\ControlSet001\Control\PnP",       "BootDriverFlags",         "REG_DWORD", "20"),
        @("HKLM\RODIN_SYS\ControlSet001\Control\Power",     "HibernateEnabled",        "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\Ucx01000", "Start",                   "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\USBXHCI",  "Start",                   "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\USBHUB3",  "Start",                   "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\USBSTOR",  "Start",                   "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\UASPSTOR", "Start",                   "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\usbccgp",  "Start",                   "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\USB",      "DisableSelectiveSuspend", "REG_DWORD", "1")
    )

    foreach ($op in $regOps) {
        & reg.exe add $op[0] /v $op[1] /t $op[2] /d $op[3] /f | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "reg add failed on $($op[0])\$($op[1])" }
    }

    & reg.exe add "HKLM\RODIN_SYS\HardwareConfig" /v "BootDriverFlags" /t REG_DWORD /d 20 /f | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "reg add failed on HardwareConfig\BootDriverFlags" }

    $prevEap = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    $hwSubs = & reg.exe query "HKLM\RODIN_SYS\HardwareConfig" 2>$null | Where-Object { $_ -match "^HKEY_LOCAL_MACHINE\\RODIN_SYS\\HardwareConfig\\" }
    $ErrorActionPreference = $prevEap
    if ($hwSubs) {
        foreach ($sub in $hwSubs) {
            $shortKey = $sub -replace "^HKEY_LOCAL_MACHINE\\", "HKLM\"
            & reg.exe add "$shortKey" /v "BootDriverFlags" /t REG_DWORD /d 20 /f | Out-Null
        }
    }

    [GC]::Collect()
    [GC]::WaitForPendingFinalizers()
    & reg.exe unload HKLM\RODIN_SYS
    if ($LASTEXITCODE -ne 0) { throw "reg unload RODIN_SYS failed ($LASTEXITCODE)" }
    $SysLoaded = $false
    Write-Host "[+] Offline SYSTEM hive patched cleanly." -ForegroundColor Green

    # ------------------------------------------------------------------
    # Step B: Backup stock USBXHCI.SYS and grant Administrators full ACL
    # ------------------------------------------------------------------
    Write-Host "[*] Step 2/4: Taking ownership & backing up USBXHCI.SYS..." -ForegroundColor Cyan
    & takeown.exe /F "$XhciPath" /A | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "takeown failed ($LASTEXITCODE)" }
    & icacls.exe "$XhciPath" /grant "*S-1-5-32-544:F" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "icacls failed ($LASTEXITCODE)" }

    if (-not (Test-Path -LiteralPath $XhciStock)) {
        Copy-Item -LiteralPath $XhciPath -Destination $XhciStock -Force
        Write-Host "[+] Created backup: $XhciStock" -ForegroundColor Green
    } else {
        Write-Host "[*] Using existing stock backup: $XhciStock" -ForegroundColor Yellow
    }

    # ------------------------------------------------------------------
    # Step C: Binary patch USBXHCI.SYS (MediaTek SSUSB RsvdZ5 periodic EP fix)
    # ------------------------------------------------------------------
    Write-Host "[*] Step 3/4: Applying MediaTek RsvdZ5 patch to USBXHCI.SYS..." -ForegroundColor Cyan
    $src = [System.IO.File]::ReadAllBytes($XhciStock)
    $peOff = [BitConverter]::ToInt32($src, 0x3C)
    if ($peOff -ne 0xF0) { throw ("Unexpected PE offset: 0x{0:X}" -f $peOff) }
    $secVSz = [BitConverter]::ToUInt32($src, 0x200)
    $secVA  = [BitConverter]::ToUInt32($src, 0x204)
    $secRSz = [BitConverter]::ToUInt32($src, 0x208)
    $secRaw = [BitConverter]::ToUInt32($src, 0x20C)
    if (($secVSz -ne 0x5C6B3) -or ($secVA -ne 0x1000) -or ($secRSz -ne 0x5C800) -or ($secRaw -ne 0x400)) {
        throw ("Unexpected .text section layout in USBXHCI.SYS.stock (VSz=0x{0:X} VA=0x{1:X} RSz=0x{2:X} Raw=0x{3:X})" -f $secVSz, $secVA, $secRSz, $secRaw)
    }

    $hookWord = [BitConverter]::ToUInt32($src, 0x2C4DC)
    if ($hookWord -ne [Convert]::ToUInt32('B9000268', 16)) {
        throw ("Unexpected opcode at 0x2C4DC: 0x{0:X8} (expected 0xB9000268)" -f $hookWord)
    }
    for ($i = 0; $i -lt 132; $i++) {
        if ($src[0x5CAC0 + $i] -ne 0) {
            throw ("Code cave at 0x5CAC0+0x{0:X} is not zero" -f $i)
        }
    }

    # Write branch at 0x2C4DC (VA 0x14002D0DC -> VA 0x14005D6C0)
    [Array]::Copy([BitConverter]::GetBytes([Convert]::ToUInt32('1400C179', 16)), 0, $src, 0x2C4DC, 4)

    # Write MediaTek EP_CTX RsvdZ5/RsvdZ6 + TT frame stagger trampoline stub at 0x5CAC0 (VA 0x14005D6C0)
    $caveHex = @(
        'B9000268', 'B9400668', '361803C8', '5280000B',
        '39401669', '11000529', '12001929', 'B94016EA',
        '71000D5F', '54000061', '32150129', '14000013',
        '7100055F', '54000228', '52800029', 'F9400EEA',
        'B40001CA', '32180529', '39400A6A', '7100195F',
        '54000062', '528000CA', '39000A6A', '39423EEA',
        '0B0A054A', '3941AA8C', '12000D8C', '0B0C014B',
        '1200096B', '531D716B', 'B9001669', 'B9001A6B',
        '17FF3E68'
    )
    for ($i = 0; $i -lt $caveHex.Length; $i++) {
        [uint32]$word = [Convert]::ToUInt32($caveHex[$i], 16)
        [Array]::Copy([BitConverter]::GetBytes($word), 0, $src, 0x5CAC0 + ($i * 4), 4)
    }

    # Update .text VirtualSize -> 0x5C800
    [Array]::Copy([BitConverter]::GetBytes([uint32]0x5C800), 0, $src, 0x200, 4)

    # Strip old Authenticode SecurityDirectory & trailing signature bytes before test-signing
    $secDirOff = $peOff + 24 + 112 + (4 * 8)
    $oldSecRaw = [BitConverter]::ToInt32($src, $secDirOff)
    $oldSecSz  = [BitConverter]::ToInt32($src, $secDirOff + 4)
    $outLen = $src.Length
    if (($oldSecRaw -gt 0) -and (($oldSecRaw + $oldSecSz) -le $src.Length)) {
        [Array]::Copy([BitConverter]::GetBytes([uint32]0), 0, $src, $secDirOff, 4)
        [Array]::Copy([BitConverter]::GetBytes([uint32]0), 0, $src, $secDirOff + 4, 4)
        $outLen = $oldSecRaw
    }

    $tmpSys = Join-Path $env:TEMP ("USBXHCI_mt6899_" + $PID + ".sys")
    $tmpCer = Join-Path $env:TEMP ("USBXHCI_mt6899_" + $PID + ".cer")
    $TempFiles += $tmpSys, $tmpCer

    $trimmed = New-Object byte[] $outLen
    [Array]::Copy($src, 0, $trimmed, 0, $outLen)
    [System.IO.File]::WriteAllBytes($tmpSys, $trimmed)

    # ------------------------------------------------------------------
    # Step D: Test-sign & inject certificate into offline SOFTWARE hive
    # ------------------------------------------------------------------
    Write-Host "[*] Step 4/4: Test-signing patched USBXHCI.SYS & trusting cert offline..." -ForegroundColor Cyan
    $cert = New-SelfSignedCertificate -Type CodeSigningCert `
        -Subject "CN=ProjectSilicium MT6899 USBXHCI Test" `
        -CertStoreLocation "Cert:\CurrentUser\My" `
        -HashAlgorithm SHA256
    $TempCertThumb = $cert.Thumbprint

    $sigRes = Set-AuthenticodeSignature -FilePath $tmpSys -Certificate $cert -HashAlgorithm SHA256
    if ($sigRes.Status -eq "HashMismatch") {
        throw "Set-AuthenticodeSignature returned HashMismatch"
    }

    $newChk = Update-PeCheckSum -FilePath $tmpSys
    $verifySig = Get-AuthenticodeSignature -FilePath $tmpSys
    if (($verifySig.Status -eq "HashMismatch") -or ($verifySig.SignerCertificate.Thumbprint -ne $TempCertThumb)) {
        throw "Post-checksum Authenticode verification failed ($($verifySig.Status))"
    }

    # Export certificate & obtain exact Windows registry certificate Blob
    Export-Certificate -Cert $cert -FilePath $tmpCer -Force | Out-Null
    $tpStore = Import-Certificate -FilePath $tmpCer -CertStoreLocation "Cert:\CurrentUser\TrustedPublisher"
    $regBlobKey = "HKCU:\SOFTWARE\Microsoft\SystemCertificates\TrustedPublisher\Certificates\$TempCertThumb"
    $blobBytes = (Get-ItemProperty -LiteralPath $regBlobKey -Name "Blob").Blob
    if (-not $blobBytes -or $blobBytes.Length -lt 32) {
        throw "Failed to extract Windows certificate Blob from HKCU store"
    }
    $blobHex = ($blobBytes | ForEach-Object { "{0:X2}" -f $_ }) -join ""

    # Clean host cert stores immediately before touching offline hive
    Remove-Item -LiteralPath "Cert:\CurrentUser\TrustedPublisher\$TempCertThumb" -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath "Cert:\CurrentUser\My\$TempCertThumb" -Force -ErrorAction SilentlyContinue
    $TempCertThumb = $null

    & reg.exe load HKLM\RODIN_SW "$SwHive"
    if ($LASTEXITCODE -ne 0) { throw "reg load RODIN_SW failed ($LASTEXITCODE)" }
    $SwLoaded = $true

    $thumbUpper = $verifySig.SignerCertificate.Thumbprint.ToUpperInvariant()
    foreach ($store in @("ROOT", "TrustedPublisher")) {
        $keyPath = "HKLM\RODIN_SW\Microsoft\SystemCertificates\$store\Certificates\$thumbUpper"
        & reg.exe add "$keyPath" /v "Blob" /t REG_BINARY /d $blobHex /f | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "reg add failed on $keyPath" }
    }

    [GC]::Collect()
    [GC]::WaitForPendingFinalizers()
    & reg.exe unload HKLM\RODIN_SW
    if ($LASTEXITCODE -ne 0) { throw "reg unload RODIN_SW failed ($LASTEXITCODE)" }
    $SwLoaded = $false

    Copy-Item -LiteralPath $tmpSys -Destination $XhciPath -Force
    $finalBytes = [System.IO.File]::ReadAllBytes($XhciPath)
    [uint32]$fh = 0; [uint32]$fc = 0
    [void][PeCheckSumHelper]::CheckSumMappedFile($finalBytes, [uint32]$finalBytes.Length, [ref]$fh, [ref]$fc)
    $finalSig = Get-AuthenticodeSignature -FilePath $XhciPath
    Write-Host ("[+] Patched & signed USBXHCI.SYS installed! CheckSum={0} (match={1}), Thumb={2}" -f $newChk, ($fh -eq $fc), $finalSig.SignerCertificate.Thumbprint) -ForegroundColor Green

    # ------------------------------------------------------------------
    # Step E: Ensure S:\ BCD debug/testsigning flags
    # ------------------------------------------------------------------
    if (Test-Path -LiteralPath $BcdStore) {
        Write-Host "`n[*] Ensuring BCD {default} testsigning / nointegritychecks / bootlog / sos..." -ForegroundColor Cyan
        & bcdedit.exe /store "$BcdStore" /set "{default}" testsigning on | Out-Null
        & bcdedit.exe /store "$BcdStore" /set "{default}" nointegritychecks on | Out-Null
        & bcdedit.exe /store "$BcdStore" /set "{default}" bootlog yes | Out-Null
        & bcdedit.exe /store "$BcdStore" /set "{default}" sos on | Out-Null
        & bcdedit.exe /store "$BcdStore" /enum "{default}"
    } else {
        Write-Host "`n[!] Warning: BCD not found at '$BcdStore' (S: not mounted)." -ForegroundColor Yellow
    }

    Write-Host "`n[+] ALL DONE! Safely eject USB drive and boot the phone." -ForegroundColor Green
}
catch {
    Write-Host "`n[ERROR] $($_.Exception.Message)" -ForegroundColor Red
}
finally {
    if ($TempCertThumb) {
        Remove-Item -LiteralPath "Cert:\CurrentUser\TrustedPublisher\$TempCertThumb" -Force -ErrorAction SilentlyContinue
        Remove-Item -LiteralPath "Cert:\CurrentUser\My\$TempCertThumb" -Force -ErrorAction SilentlyContinue
    }
    foreach ($tf in $TempFiles) {
        if ($tf -and (Test-Path -LiteralPath $tf)) {
            Remove-Item -LiteralPath $tf -Force -ErrorAction SilentlyContinue
        }
    }
    if ($SysLoaded) {
        [GC]::Collect(); [GC]::WaitForPendingFinalizers()
        & reg.exe unload HKLM\RODIN_SYS 2>$null | Out-Null
    }
    if ($SwLoaded) {
        [GC]::Collect(); [GC]::WaitForPendingFinalizers()
        & reg.exe unload HKLM\RODIN_SW 2>$null | Out-Null
    }
    Write-Host ""
    Pause
}
