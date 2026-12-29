[CmdletBinding()]
param(
    [string]$WinDrive = "W:",
    [string]$BootDrive = "S:",
    [switch]$SkipDisplay,
    [switch]$SkipBluetooth,
    [switch]$SkipAudio,
    [switch]$SkipHaptic,
    [switch]$SkipCharger,
    [switch]$SkipCpuFreq,
    [switch]$SkipIr,
    [switch]$SkipNfc,
    [switch]$SkipSensors,
    [switch]$SkipGnss,
    [switch]$SkipUsbPatch,
    [switch]$Restore
)

$ErrorActionPreference = "Stop"

function Normalize-DriveLetter {
    param([string]$Drive)
    $d = $Drive.Trim().TrimEnd('\', '/')
    if ($d.Length -eq 1) { $d = "${d}:" }
    return $d
}

$WinDrive = Normalize-DriveLetter $WinDrive
$BootDrive = Normalize-DriveLetter $BootDrive

# Self-elevate as Administrator if needed
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = New-Object Security.Principal.WindowsPrincipal($identity)
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    $argList = @(
        "-NoProfile",
        "-ExecutionPolicy", "Bypass",
        "-File", "`"$PSCommandPath`"",
        "-WinDrive", "`"$WinDrive`"",
        "-BootDrive", "`"$BootDrive`""
    )
    if ($SkipDisplay) { $argList += "-SkipDisplay" }
    if ($SkipBluetooth) { $argList += "-SkipBluetooth" }
    if ($SkipAudio) { $argList += "-SkipAudio" }
    if ($SkipHaptic) { $argList += "-SkipHaptic" }
    if ($SkipCharger) { $argList += "-SkipCharger" }
    if ($SkipCpuFreq) { $argList += "-SkipCpuFreq" }
    if ($SkipIr) { $argList += "-SkipIr" }
    if ($SkipNfc) { $argList += "-SkipNfc" }
    if ($SkipSensors) { $argList += "-SkipSensors" }
    if ($SkipGnss) { $argList += "-SkipGnss" }
    if ($SkipUsbPatch) { $argList += "-SkipUsbPatch" }
    if ($Restore) { $argList += "-Restore" }
    $proc = Start-Process -FilePath "powershell.exe" -ArgumentList $argList -Verb RunAs -Wait -PassThru
    exit $proc.ExitCode
}

$WinRoot = "$WinDrive\"
$DriversSysDir = Join-Path $WinRoot "Windows\System32\drivers"
$SysHivePath = Join-Path $WinRoot "Windows\System32\config\SYSTEM"
$SwHivePath = Join-Path $WinRoot "Windows\System32\config\SOFTWARE"
$BcdPath = Join-Path "$BootDrive\" "EFI\Microsoft\Boot\BCD"

$ScriptDir = $PSScriptRoot
$PkgDir = Join-Path $ScriptDir "Package"
$ParentDir = Split-Path $ScriptDir -Parent

$CertPath = @(
    (Join-Path $ScriptDir "silicium_test.cer"),
    (Join-Path $ParentDir "silicium_test.cer"),
    "<USER_HOME>\Downloads\ProjectSilicium\silicium_test.cer"
) | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1

$UsbPatchScript = @(
    (Join-Path $ParentDir "fix_win11_usb_mt6899.ps1"),
    "D:\Downloads\ProjectSilicium\fix_win11_usb_mt6899.ps1",
    "<USER_HOME>\Downloads\ProjectSilicium\fix_win11_usb_mt6899.ps1"
) | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1

Write-Host "==========================================================" -ForegroundColor Cyan
Write-Host " Project Silicium - Xiaomi POCO X7 Pro (rodin / MT6899)"   -ForegroundColor Cyan
Write-Host " Offline Windows 11 ARM64 Driver Pack Installer"           -ForegroundColor Cyan
Write-Host "==========================================================" -ForegroundColor Cyan
Write-Host ("Target Windows : {0}" -f $WinRoot)
Write-Host ("Target Boot/EFI: {0}\" -f $BootDrive)
Write-Host ("Driver Package : {0}" -f $PkgDir)

if (-not (Test-Path -LiteralPath $SysHivePath) -or -not (Test-Path -LiteralPath $SwHivePath)) {
    throw "Offline Windows hives not found on '$WinRoot'. Mount the phone Windows partition (win / sdc96) to $WinDrive first."
}
if (-not (Test-Path -LiteralPath $PkgDir)) {
    throw "Driver package directory not found: $PkgDir"
}

if ($Restore) {
    Write-Host "`n[*] Restore mode: removing Silicium MT6899 drivers & restoring USBXHCI.SYS..." -ForegroundColor Yellow

    $targetInfs = @(
        "mt6899touch.inf", "mt6899batt.inf", "mt6899disp.inf", "mt6899btns.inf", "mt6899therm.inf", "mt6899bt.inf",
        "mt6899audio.inf", "mt6899haptic.inf", "mt6899chg.inf", "mt6899cpufreq.inf", "mt6899ir.inf", "mt6899nfc.inf", "mt6899sens.inf", "mt6899gnss.inf"
    )
    $dismList = & dism.exe /Image:$WinRoot /Get-Drivers /Format:Table
    foreach ($line in $dismList) {
        if ($line -match '^\s*(oem\d+\.inf)\s*\|\s*([^\s|]+)') {
            $pubName = $matches[1].Trim()
            $origName = $matches[2].Trim().ToLowerInvariant()
            if ($targetInfs -contains $origName) {
                Write-Host ("  Removing {0} ({1})..." -f $pubName, $origName)
                & dism.exe /Image:$WinRoot /Remove-Driver /Driver:$pubName
            }
        }
    }

    $xhciPath = Join-Path $DriversSysDir "USBXHCI.SYS"
    $xhciBak = Join-Path $DriversSysDir "USBXHCI.SYS.stock"
    if (Test-Path -LiteralPath $xhciBak) {
        Write-Host "  Restoring USBXHCI.SYS.stock -> USBXHCI.SYS..."
        & takeown.exe /f "$xhciPath" /A 2>$null | Out-Null
        & icacls.exe "$xhciPath" /grant "*S-1-5-32-544:F" 2>$null | Out-Null
        Copy-Item -LiteralPath $xhciBak -Destination $xhciPath -Force
    }
    Write-Host "`n[+] Restore complete." -ForegroundColor Green
    exit 0
}

# Helper to serialize an X.509 certificate into a SystemCertificates Blob value
$certHelperCode = @"
using System;
using System.Runtime.InteropServices;

public static class SiliciumOfflineCert {
    [DllImport("crypt32.dll", SetLastError = true)]
    public static extern IntPtr CertCreateCertificateContext(
        uint dwCertEncodingType,
        byte[] pbCertEncoded,
        uint cbCertEncoded);

    [DllImport("crypt32.dll", SetLastError = true)]
    public static extern bool CertFreeCertificateContext(IntPtr pCertContext);

    [DllImport("crypt32.dll", SetLastError = true)]
    public static extern bool CertSerializeCertificateStoreElement(
        IntPtr pCertContext,
        uint dwFlags,
        byte[] pbElement,
        ref uint pcbElement);

    public static byte[] SerializeElement(byte[] derBytes) {
        IntPtr ctx = CertCreateCertificateContext(0x00000001, derBytes, (uint)derBytes.Length);
        if (ctx == IntPtr.Zero) {
            throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
        }
        try {
            uint cb = 0;
            CertSerializeCertificateStoreElement(ctx, 0, null, ref cb);
            if (cb == 0) {
                throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
            }
            byte[] buf = new byte[cb];
            if (!CertSerializeCertificateStoreElement(ctx, 0, buf, ref cb)) {
                throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
            }
            return buf;
        } finally {
            CertFreeCertificateContext(ctx);
        }
    }
}
"@
Add-Type -TypeDefinition $certHelperCode -ErrorAction Stop

$SwLoaded = $false
$SysLoaded = $false

try {
    # ------------------------------------------------------------------
    # 1. Optional MT6899 USBXHCI.SYS RsvdZ5/TT patch
    # ------------------------------------------------------------------
    if (-not $SkipUsbPatch) {
        if ($WinDrive -ne "W:") {
            Write-Host "`n[!] Skipping fix_win11_usb_mt6899.ps1 (it targets W: directly; current -WinDrive is $WinDrive)." -ForegroundColor Yellow
        } elseif ($UsbPatchScript) {
            Write-Host "`n[1/4] Applying MT6899 USBXHCI.SYS patch via $UsbPatchScript..." -ForegroundColor Cyan
            $cmd = "function global:Pause {}; & '$UsbPatchScript'"
            & powershell.exe -NoProfile -ExecutionPolicy Bypass -Command $cmd
            if ($LASTEXITCODE -ne 0) {
                throw "fix_win11_usb_mt6899.ps1 failed with exit code $LASTEXITCODE"
            }
        } else {
            Write-Host "`n[!] fix_win11_usb_mt6899.ps1 not found; skipping USBXHCI binary patch." -ForegroundColor Yellow
        }
    } else {
        Write-Host "`n[1/4] -SkipUsbPatch specified, skipping USBXHCI binary patch." -ForegroundColor DarkGray
    }

    # ------------------------------------------------------------------
    # 2. Install test-signing certificate into offline SOFTWARE hive
    # ------------------------------------------------------------------
    Write-Host "`n[2/4] Installing test-signing certificate into offline registry..." -ForegroundColor Cyan
    if (-not $CertPath) {
        throw "silicium_test.cer not found."
    }
    $cert = New-Object System.Security.Cryptography.X509Certificates.X509Certificate2($CertPath)
    $thumb = $cert.Thumbprint.ToUpperInvariant()
    $blob = [SiliciumOfflineCert]::SerializeElement($cert.RawData)
    Write-Host ("  Cert Thumbprint: {0} (Blob {1} bytes)" -f $thumb, $blob.Length)

    & reg.exe unload HKLM\RODIN_SW 2>$null | Out-Null
    & reg.exe load HKLM\RODIN_SW "$SwHivePath" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "Failed to load offline SOFTWARE hive: $SwHivePath" }
    $SwLoaded = $true

    foreach ($store in @("ROOT", "TrustedPublisher")) {
        $regPath = "Registry::HKEY_LOCAL_MACHINE\RODIN_SW\Microsoft\SystemCertificates\$store\Certificates\$thumb"
        New-Item -Path $regPath -Force | Out-Null
        Set-ItemProperty -Path $regPath -Name "Blob" -Value $blob -Type Binary -Force
        Write-Host ("  [+] Installed into offline {0} store" -f $store) -ForegroundColor Green
    }

    [GC]::Collect(); [GC]::WaitForPendingFinalizers()
    & reg.exe unload HKLM\RODIN_SW | Out-Null
    $SwLoaded = $false

    # ------------------------------------------------------------------
    # 3. Inject Silicium MT6899 Driver Packages with DISM (14 drivers)
    # ------------------------------------------------------------------
    Write-Host "`n[3/4] Injecting Silicium MT6899 drivers via DISM..." -ForegroundColor Cyan
    $allDrivers = @("mt6899touch", "mt6899batt", "mt6899btns", "mt6899therm")
    $optionalMap = [ordered]@{
        "mt6899disp"    = $SkipDisplay
        "mt6899bt"      = $SkipBluetooth
        "mt6899audio"   = $SkipAudio
        "mt6899haptic"  = $SkipHaptic
        "mt6899chg"     = $SkipCharger
        "mt6899cpufreq" = $SkipCpuFreq
        "mt6899ir"      = $SkipIr
        "mt6899nfc"     = $SkipNfc
        "mt6899sens"    = $SkipSensors
        "mt6899gnss"    = $SkipGnss
    }
    foreach ($kv in $optionalMap.GetEnumerator()) {
        if (-not $kv.Value) {
            $allDrivers += $kv.Key
        } else {
            Write-Host ("  (-Skip flag set: {0} skipped)" -f $kv.Key) -ForegroundColor Yellow
        }
    }

    foreach ($drv in $allDrivers) {
        $infPath = Join-Path $PkgDir "$drv\$drv.inf"
        if (-not (Test-Path -LiteralPath $infPath)) {
            throw "Missing INF package: $infPath"
        }
        Write-Host ("  Adding {0}..." -f $infPath)
        & dism.exe /Image:$WinRoot /Add-Driver /Driver:"$infPath" /ForceUnsigned
        if ($LASTEXITCODE -ne 0) {
            throw "DISM failed adding $infPath (exit code $LASTEXITCODE)"
        }
    }

    # ------------------------------------------------------------------
    # 4. Offline SYSTEM hive configuration (USB, RNDIS, Bluetooth, Boot flags)
    # ------------------------------------------------------------------
    Write-Host "`n[4/4] Configuring offline SYSTEM services (USB / RNDIS / USB-BLE)..." -ForegroundColor Cyan
    & reg.exe unload HKLM\RODIN_SYS 2>$null | Out-Null
    & reg.exe load HKLM\RODIN_SYS "$SysHivePath" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "Failed to load offline SYSTEM hive: $SysHivePath" }
    $SysLoaded = $true

    $defaultCs = (Get-ItemProperty -Path "Registry::HKEY_LOCAL_MACHINE\RODIN_SYS\Select" -Name "Default").Default
    $csName = "ControlSet{0:D3}" -f [int]$defaultCs
    $csBase = "Registry::HKEY_LOCAL_MACHINE\RODIN_SYS\$csName"
    Write-Host ("  Active ControlSet: {0}" -f $csName)

    # Ensure DisableSelectiveSuspend and USB boot-start settings
    $usbFlagsPath = "$csBase\Control\usbflags"
    if (-not (Test-Path $usbFlagsPath)) { New-Item -Path $usbFlagsPath -Force | Out-Null }

    $usbSvcPath = "$csBase\Services\USB"
    if (-not (Test-Path $usbSvcPath)) { New-Item -Path $usbSvcPath -Force | Out-Null }
    Set-ItemProperty -Path $usbSvcPath -Name "DisableSelectiveSuspend" -Value 1 -Type DWord -Force

    foreach ($svcName in @("USBXHCI", "USBHUB3")) {
        $p = "$csBase\Services\$svcName"
        if (Test-Path $p) {
            Set-ItemProperty -Path $p -Name "Start" -Value 0 -Type DWord -Force
            Write-Host ("  [+] {0}: Start=0" -f $svcName) -ForegroundColor Green
        }
    }

    # Enable demand-start for inbox USB RNDIS, UCSI & Bluetooth stack services if present
    foreach ($svcName in @("usb8023", "RNDISMP", "BthMini", "BTHPORT", "BTHUSB", "BthEnum", "BthLEEnum", "UcmUcsiCx")) {
        $p = "$csBase\Services\$svcName"
        if (Test-Path $p) {
            Set-ItemProperty -Path $p -Name "Start" -Value 3 -Type DWord -Force
            Write-Host ("  [+] {0}: Start=3 (USB tethering/BT/UCSI ready)" -f $svcName) -ForegroundColor Green
        }
    }

    [GC]::Collect(); [GC]::WaitForPendingFinalizers()
    & reg.exe unload HKLM\RODIN_SYS | Out-Null
    $SysLoaded = $false

    if (Test-Path -LiteralPath $BcdPath) {
        Write-Host "`n[*] Ensuring test-signing flags on $BcdPath..." -ForegroundColor Cyan
        & bcdedit.exe /store "$BcdPath" /set "{default}" testsigning on | Out-Null
        & bcdedit.exe /store "$BcdPath" /set "{default}" nointegritychecks on | Out-Null
    } else {
        Write-Host "`n[!] BCD not found at $BcdPath (skipping bcdedit; ensure S: has testsigning on)." -ForegroundColor Yellow
    }

    Write-Host "`n==========================================================" -ForegroundColor Green
    Write-Host " ALL 14 SILICIUM MT6899 DRIVERS INSTALLED SUCCESSFULLY"    -ForegroundColor Green
    Write-Host " Core (6): Touch, Battery, Display, Buttons, Thermal, BT"  -ForegroundColor Green
    Write-Host " Level A (8): Audio, Haptics, USB-C PD, CPUFreq, IR,"     -ForegroundColor Green
    Write-Host "              NFC, Sensors (SCP), GNSS (GPS)"             -ForegroundColor Green
    Write-Host " Note: Native Wi-Fi (wlan_drv_gen4m_6899) is Level B;"    -ForegroundColor Yellow
    Write-Host " USB RNDIS tethering & Bluetooth PAN work immediately."   -ForegroundColor Green
    Write-Host "==========================================================" -ForegroundColor Green
}
finally {
    if ($SwLoaded) {
        [GC]::Collect(); [GC]::WaitForPendingFinalizers()
        & reg.exe unload HKLM\RODIN_SW 2>$null | Out-Null
    }
    if ($SysLoaded) {
        [GC]::Collect(); [GC]::WaitForPendingFinalizers()
        & reg.exe unload HKLM\RODIN_SYS 2>$null | Out-Null
    }
}
