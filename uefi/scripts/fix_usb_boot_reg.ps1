#Requires -Version 5.1
<#
  Project Silicium - POCO X7 Pro (rodin) Offline Windows USB-Boot Registry Patch
  Loads W:\Windows\System32\config\SYSTEM, ensures Ucx01000/USBXHCI/USBHUB3/USBSTOR/
  UASPSTOR/usbccgp Start=0 and BootDriverFlags=0x14 (20), then verifies S:\ BCD flags.
#>

$ErrorActionPreference = "Stop"

# 1. Self-elevate to Administrator (UAC)
$identity  = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = New-Object Security.Principal.WindowsPrincipal($identity)
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host "[*] Requesting Administrator privileges (UAC)..." -ForegroundColor Yellow
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName  = "powershell.exe"
    $psi.Arguments = "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`""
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

$SysHive    = "W:\Windows\System32\config\SYSTEM"
$BcdStore   = "S:\EFI\Microsoft\Boot\BCD"
$HiveLoaded = $false

try {
    Write-Host "============================================================" -ForegroundColor Cyan
    Write-Host "  Project Silicium (rodin) - Fix USB Boot Registry (0x7B)"    -ForegroundColor Cyan
    Write-Host "============================================================" -ForegroundColor Cyan

    if (-not (Test-Path -LiteralPath $SysHive)) {
        throw "SYSTEM hive not found at '$SysHive'. Make sure the USB flash drive Windows partition is mounted as W:."
    }

    Write-Host "[*] Loading offline SYSTEM hive: $SysHive" -ForegroundColor Cyan
    & reg.exe load HKLM\RODIN_SYS "$SysHive"
    if ($LASTEXITCODE -ne 0) {
        throw "reg load failed with exit code $LASTEXITCODE"
    }
    $HiveLoaded = $true

    $regOps = @(
        @("HKLM\RODIN_SYS\ControlSet001\Control",          "PortableOperatingSystem", "REG_DWORD", "1"),
        @("HKLM\RODIN_SYS\ControlSet001\Control",          "BootDriverFlags",         "REG_DWORD", "20"),
        @("HKLM\RODIN_SYS\ControlSet001\Control\PnP",      "BootDriverFlags",         "REG_DWORD", "20"),
        @("HKLM\RODIN_SYS\ControlSet001\Control\Power",    "HibernateEnabled",        "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\Ucx01000","Start",                   "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\USBXHCI", "Start",                   "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\USBHUB3", "Start",                   "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\USBSTOR", "Start",                   "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\UASPSTOR","Start",                   "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\usbccgp", "Start",                   "REG_DWORD", "0")
    )

    foreach ($op in $regOps) {
        & reg.exe add $op[0] /v $op[1] /t $op[2] /d $op[3] /f | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw "reg add failed on $($op[0])\$($op[1])"
        }
    }

    # Ensure BootDriverFlags = 0x14 (20) on HardwareConfig and any existing subkeys
    & reg.exe add "HKLM\RODIN_SYS\HardwareConfig" /v "BootDriverFlags" /t REG_DWORD /d 20 /f | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "reg add failed on HardwareConfig\BootDriverFlags"
    }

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

    Write-Host "`n[+] Verifying patched values:" -ForegroundColor Green
    $prevEap = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    foreach ($op in $regOps) {
        & reg.exe query $op[0] /v $op[1]
    }
    & reg.exe query "HKLM\RODIN_SYS\HardwareConfig" /v "BootDriverFlags"
    $ErrorActionPreference = $prevEap

    [GC]::Collect()
    [GC]::WaitForPendingFinalizers()
    & reg.exe unload HKLM\RODIN_SYS
    if ($LASTEXITCODE -ne 0) {
        throw "reg unload HKLM\RODIN_SYS failed with exit code $LASTEXITCODE"
    }
    $HiveLoaded = $false
    Write-Host "`n[+] Offline SYSTEM hive patched and unloaded cleanly!" -ForegroundColor Green

    if (Test-Path -LiteralPath $BcdStore) {
        Write-Host "`n[*] Checking BCD {default} flags ($BcdStore):" -ForegroundColor Cyan
        & bcdedit.exe /store "$BcdStore" /enum "{default}"
    } else {
        Write-Host "`n[!] Warning: BCD store not found at '$BcdStore' (S: may not be mounted)." -ForegroundColor Yellow
    }
}
catch {
    Write-Host "`n[ERROR] $($_.Exception.Message)" -ForegroundColor Red
}
finally {
    if ($HiveLoaded) {
        Write-Host "[*] Unloading HKLM\RODIN_SYS..." -ForegroundColor Yellow
        [GC]::Collect()
        [GC]::WaitForPendingFinalizers()
        & reg.exe unload HKLM\RODIN_SYS 2>$null | Out-Null
    }
    Write-Host ""
    Pause
}
