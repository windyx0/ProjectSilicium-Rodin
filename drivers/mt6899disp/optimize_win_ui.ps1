$ErrorActionPreference = "Continue"

function Apply-UiTweaks {
    param([string]$HiveRoot)
    $pers = Join-Path $HiveRoot "Software\Microsoft\Windows\CurrentVersion\Themes\Personalize"
    $wm   = Join-Path $HiveRoot "Control Panel\Desktop\WindowMetrics"
    $vfx  = Join-Path $HiveRoot "Software\Microsoft\Windows\CurrentVersion\Explorer\VisualEffects"

    if (-not (Test-Path -LiteralPath $pers)) {
        New-Item -Path $pers -Force | Out-Null
    }
    Set-ItemProperty -Path $pers -Name "EnableTransparency" -Type DWord -Value 0

    if (-not (Test-Path -LiteralPath $wm)) {
        New-Item -Path $wm -Force | Out-Null
    }
    Set-ItemProperty -Path $wm -Name "MinAnimate" -Type String -Value "0"

    if (-not (Test-Path -LiteralPath $vfx)) {
        New-Item -Path $vfx -Force | Out-Null
    }
    Set-ItemProperty -Path $vfx -Name "VisualFXSetting" -Type DWord -Value 3

    Write-Host "[OK] Applied UI tweaks to $HiveRoot (EnableTransparency=0, MinAnimate=0, VisualFXSetting=3)"
}

# Current user hive
Apply-UiTweaks "HKCU:"

# Also apply to logged-in Windyx profile (whether already loaded in HKU or offline NTUSER.DAT)
$targetUser = "Windyx"
$sid = $null
try {
    $ntAcct = New-Object System.Security.Principal.NTAccount($targetUser)
    $sid = $ntAcct.Translate([System.Security.Principal.SecurityIdentifier]).Value
} catch {
    Write-Host "[INFO] Could not resolve SID for $targetUser via NTAccount; scanning ProfileList"
    $profiles = Get-ChildItem "HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\ProfileList" -ErrorAction SilentlyContinue
    foreach ($p in $profiles) {
        $ip = (Get-ItemProperty -Path $p.PSPath -Name "ProfileImagePath" -ErrorAction SilentlyContinue).ProfileImagePath
        if ($ip -and ($ip -match "\\$targetUser$")) {
            $sid = $p.PSChildName
            break
        }
    }
}

if ($sid) {
    $hkuPath = "Registry::HKEY_USERS\$sid"
    if (Test-Path -LiteralPath $hkuPath) {
        Apply-UiTweaks $hkuPath
    } else {
        $ntUser = "C:\Users\$targetUser\NTUSER.DAT"
        if (Test-Path -LiteralPath $ntUser) {
            reg load "HKU\TempWindyx" $ntUser | Out-Null
            if ($LASTEXITCODE -eq 0) {
                try {
                    Apply-UiTweaks "Registry::HKEY_USERS\TempWindyx"
                } finally {
                    [gc]::Collect()
                    Start-Sleep -Milliseconds 300
                    reg unload "HKU\TempWindyx" | Out-Null
                }
            } else {
                Write-Host "[WARN] reg load failed for $ntUser (rc=$LASTEXITCODE)"
            }
        } else {
            Write-Host "[WARN] Profile hive not found at $ntUser"
        }
    }
}

Write-Host "[DONE] Note: Defender settings were NOT modified. Sign out/in or restart Explorer/DWM to pick up all UI tweaks."
