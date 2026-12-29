param(
    [switch]$NoElevate
)

$ErrorActionPreference = "SilentlyContinue"
$LogPath = "C:\Windows\mt6899batt.log"

$isAdmin = $false
try {
    $id = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($id)
    $isAdmin = $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
} catch {}

if (-not $isAdmin -and -not $NoElevate) {
    try {
        Start-Process -FilePath "powershell.exe" -Verb RunAs -ArgumentList @(
            "-NoLogo", "-ExecutionPolicy", "Bypass",
            "-File", "`"$PSCommandPath`"", "-NoElevate"
        ) | Out-Null
        exit 0
    } catch {
        # UAC declined or unavailable: continue in non-elevated mode
    }
}

try {
    $Host.UI.RawUI.WindowTitle = "MT6899 UltraCharge Monitor (rodin 6000mAh)"
} catch {}

function Get-BatterySnapshot {
    $snap = [ordered]@{
        Source      = "none"
        Online      = $false
        Charging    = $false
        Discharging = $false
        ChargeW     = 0.0
        DischargeW  = 0.0
        VoltageMv   = 0
        RemMwh      = 0
        FullMwh     = 0
        Pct         = -1
    }

    $bs = Get-CimInstance -Namespace "root\wmi" -ClassName "BatteryStatus" | Select-Object -First 1
    $bf = Get-CimInstance -Namespace "root\wmi" -ClassName "BatteryFullChargedCapacity" | Select-Object -First 1

    if ($bs) {
        $snap.Source      = "WMI/BatteryStatus"
        $snap.Online      = [bool]$bs.PowerOnline
        $snap.Charging    = [bool]$bs.Charging
        $snap.Discharging = [bool]$bs.Discharging
        $snap.ChargeW     = [math]::Round(($bs.ChargeRate / 1000.0), 1)
        $snap.DischargeW  = [math]::Round(($bs.DischargeRate / 1000.0), 1)
        $snap.VoltageMv   = [int]$bs.Voltage
        $snap.RemMwh      = [int]$bs.RemainingCapacity
        if ($bf -and $bf.FullChargedCapacity -gt 0) {
            $snap.FullMwh = [int]$bf.FullChargedCapacity
            $snap.Pct     = [math]::Min(100, [math]::Max(0, [math]::Round(($snap.RemMwh * 100.0) / $snap.FullMwh, 1)))
        }
        return $snap
    }

    $w32 = Get-CimInstance -ClassName "Win32_Battery" | Select-Object -First 1
    if ($w32) {
        $snap.Source      = "Win32_Battery"
        $snap.Pct         = [int]$w32.EstimatedChargeRemaining
        $snap.VoltageMv   = [int]$w32.DesignVoltage
        $snap.Charging    = ($w32.BatteryStatus -eq 2 -or $w32.BatteryStatus -eq 6 -or $w32.BatteryStatus -eq 7 -or $w32.BatteryStatus -eq 8 -or $w32.BatteryStatus -eq 9)
        $snap.Discharging = ($w32.BatteryStatus -eq 1)
        $snap.Online      = $snap.Charging
    }
    return $snap
}

function Parse-AdapterTelemetry([string[]]$Lines) {
    $info = [ordered]@{
        Mode     = "N/A"
        VbusMv   = 0
        IbusMa   = 0
        InW      = 0.0
        VbatMv   = 0
        IbatMa   = 0
        BatLogW  = 0.0
        HasBatLog = $false
        Tbat     = "N/A"
        Tdie     = "N/A"
    }
    if (-not $Lines) { return $info }

    $lastUc = $Lines | Where-Object { $_ -match "\[UC\]" } | Select-Object -Last 1
    if (-not $lastUc) {
        $lastUc = $Lines | Where-Object { $_ -match "\[POLL\]" } | Select-Object -Last 1
    }
    if (-not $lastUc) { return $info }

    if ($lastUc -match "mode=([^\s]+)") {
        $info.Mode = $matches[1]
    } elseif ($lastUc -match "state=([^\s]+)") {
        $info.Mode = $matches[1]
    }

    if ($lastUc -match "(?:tcpc_vbus|vbus|chg_vin)=(\d+)") {
        $info.VbusMv = [int]$matches[1]
    }
    if ($info.VbusMv -eq 0 -and $lastUc -match "chg_vin=(\d+)") {
        $info.VbusMv = [int]$matches[1]
    }
    if ($lastUc -match "ibus=(\d+)") {
        $info.IbusMa = [int]$matches[1]
    }
    if ($info.VbusMv -gt 0 -and $info.IbusMa -gt 0) {
        $info.InW = [math]::Round((($info.VbusMv * $info.IbusMa) / 1000000.0), 1)
    }
    if ($lastUc -match "vbat=(\d+)") {
        $info.VbatMv = [int]$matches[1]
    }
    if ($lastUc -match "ibat=([+-]?\d+)") {
        $info.IbatMa = [int]$matches[1]
    }
    if ($info.VbatMv -gt 0 -and $lastUc -match "ibat=") {
        $info.BatLogW = [math]::Round((($info.VbatMv * $info.IbatMa) / 1000000.0), 1)
        $info.HasBatLog = $true
    }
    if ($lastUc -match "tbat=([0-9\.\-]+)") {
        $info.Tbat = "$($matches[1]) C"
    }
    if ($lastUc -match "tdie=([0-9\-]+)") {
        $info.Tdie = "$($matches[1]) C"
    }
    return $info
}

function Get-DriverStatusLine {
    $svc = Get-Service -Name "mt6899batt"
    $svcText = if ($svc) { [string]$svc.Status } else { "missing" }
    $pnp = Get-PnpDevice -InstanceId "ACPI\MEDT0020\0"
    $pnpText = if ($pnp) { [string]$pnp.Status } else { "unknown" }
    return "Driver mt6899batt: service=$svcText | ACPI\MEDT0020\0=$pnpText | Admin=$isAdmin"
}

while ($true) {
    $now = Get-Date -Format "yyyy-MM-dd HH:mm:ss"
    $drv = Get-DriverStatusLine
    $b = Get-BatterySnapshot

    $logLines = $null
    if (Test-Path -LiteralPath $LogPath) {
        $logLines = Get-Content -LiteralPath $LogPath -Tail 80
    }
    $ad = Parse-AdapterTelemetry -Lines $logLines

    $pctStr = if ($b.Pct -ge 0) { "$($b.Pct)%" } else { "N/A" }
    $capStr = if ($b.FullMwh -gt 0) { "$($b.RemMwh) / $($b.FullMwh) mWh" } else { "$($b.RemMwh) mWh" }
    $useLogPwr = ($b.Source -ne "WMI/BatteryStatus") -and $ad.HasBatLog
    if ($useLogPwr) {
        $netW = if ($ad.BatLogW -gt 0) { "+{0:0.0} W" -f $ad.BatLogW } else { "{0:0.0} W" -f $ad.BatLogW }
        $stateStr = if ($ad.BatLogW -gt 0) {
            "CHARGING ($netW from BQ28Z610 log)"
        } elseif ($ad.BatLogW -lt 0) {
            "DISCHARGING ($netW from BQ28Z610 log)"
        } else {
            "IDLE (0.0 W from BQ28Z610 log)"
        }
    } else {
        $netW = if ($b.Charging) {
            "+{0:0.0} W" -f $b.ChargeW
        } elseif ($b.Discharging) {
            "-{0:0.0} W" -f $b.DischargeW
        } else {
            "0.0 W"
        }
        $stateStr = if ($b.Charging) {
            "CHARGING ($netW)"
        } elseif ($b.Discharging) {
            "DISCHARGING ($netW)"
        } elseif ($b.Online) {
            "ONLINE / IDLE"
        } else {
            "IDLE"
        }
        if ($ad.HasBatLog) {
            $logSign = if ($ad.BatLogW -gt 0) { "+" } else { "" }
            $stateStr = "$stateStr | BQ28Z610: ${logSign}{0:0.0} W ({1} mV x {2} mA)" -f $ad.BatLogW, $ad.VbatMv, $ad.IbatMa
        }
    }

    Clear-Host
    Write-Host "=== MT6899 UltraCharge Live Monitor (rodin 6000 mAh / 23.3 Wh) ===" -ForegroundColor Cyan
    Write-Host "$now | $drv" -ForegroundColor Gray
    Write-Host ""
    Write-Host ("Source       : {0}" -f $b.Source)
    Write-Host ("Design Cap   : 6000 mAh / 23.3 Wh (3.89 V nominal)" )
    Write-Host ("Level        : {0} ({1})" -f $pctStr, $capStr) -ForegroundColor Green
    Write-Host ("Battery Net  : {0}" -f $stateStr) -ForegroundColor $(if ($b.Charging -or ($useLogPwr -and $ad.BatLogW -gt 0)) { "Yellow" } elseif ($b.Discharging -or ($useLogPwr -and $ad.BatLogW -lt 0)) { "Magenta" } else { "White" })
    Write-Host ("Adapter In   : {0:0.0} W ({1} mV x {2} mA) | Mode: {3}" -f $ad.InW, $ad.VbusMv, $ad.IbusMa, $ad.Mode) -ForegroundColor Cyan
    Write-Host ("Temps        : TBAT={0} | SC8581 TDIE={1}" -f $ad.Tbat, $ad.Tdie)
    Write-Host ("Voltage      : {0} mV | Online: {1} | Chg: {2} | Dsg: {3}" -f $b.VoltageMv, $b.Online, $b.Charging, $b.Discharging)
    Write-Host ""
    Write-Host "=== Hardware Log: $LogPath ===" -ForegroundColor Cyan

    if ($logLines) {
        $interesting = $logLines | Where-Object { $_ -match "PD CAP|PD RX|MT6375 REGS|\[UC\]|\[POLL\]|BQ28Z610|SC8581|MT6375|TCPC|I2C\[" }
        $show = if ($interesting) { $interesting | Select-Object -Last 10 } else { $logLines | Select-Object -Last 10 }
        foreach ($ln in $show) {
            Write-Host $ln -ForegroundColor Gray
        }
    } else {
        Write-Host "(log file not created yet)" -ForegroundColor DarkYellow
    }

    Write-Host ""
    Write-Host "Refresh: 1s | Press Ctrl+C to exit" -ForegroundColor DarkGray
    Start-Sleep -Seconds 1
}
