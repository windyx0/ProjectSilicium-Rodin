#Requires -Version 5.1
<#
  Project Silicium - POCO X7 Pro (rodin) USB Boot Drive Preparation
  Prepares Disk 2 (32 GB USB) with GPT ESP (S:) + CompactOS Windows 11 ARM64 (W:),
  patches offline SYSTEM registry for USB boot, and installs Silicium EFI bootloaders.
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

$IsoPath     = "D:\Windows ISO\Windows11_Client_arm64_ru-ru_26300_9457.iso"
$BootmgfwSrc = "D:\Downloads\ProjectSilicium\bootmgfw.efi"
$BootMgrSrc  = "D:\Downloads\ProjectSilicium\BootManager.efi"
$TargetDisk  = 2

function Check-DriveFree {
    param([string]$Letter)
    return (-not (Test-Path "${Letter}:\"))
}

$mountedIso = $null
$hiveLoaded = $false

try {
    Write-Host "============================================================" -ForegroundColor Cyan
    Write-Host "  Project Silicium (rodin) - USB 32GB Windows ARM64 Setup"    -ForegroundColor Cyan
    Write-Host "============================================================" -ForegroundColor Cyan

    # 2. Verify required source files exist
    foreach ($req in @($IsoPath, $BootmgfwSrc, $BootMgrSrc)) {
        if (-not (Test-Path -LiteralPath $req)) {
            throw "Required source file missing: $req"
        }
    }

    # Check target drive letters S: and W: are not already used by other disks
    foreach ($ltr in @("S", "W")) {
        $vol = Get-Volume -DriveLetter $ltr -ErrorAction SilentlyContinue
        if ($vol) {
            $part = Get-Partition -DriveLetter $ltr -ErrorAction SilentlyContinue
            if ($part -and $part.DiskNumber -ne $TargetDisk) {
                throw "Drive letter ${ltr}: is currently assigned to Disk $($part.DiskNumber). Free ${ltr}: first."
            }
        }
    }

    # 3. Inspect and hard-verify Disk 2 safety constraints
    $disk = Get-Disk -Number $TargetDisk -ErrorAction Stop
    $sizeGb = [math]::Round($disk.Size / 1GB, 2)
    Write-Host ""
    Write-Host "[*] Target Disk Details:" -ForegroundColor White
    Write-Host ("    Disk Number   : {0}" -f $disk.Number)
    Write-Host ("    Friendly Name : {0}" -f $disk.FriendlyName)
    Write-Host ("    BusType       : {0}" -f $disk.BusType)
    Write-Host ("    PartitionStyle: {0}" -f $disk.PartitionStyle)
    Write-Host ("    Size          : {0} GB" -f $sizeGb)
    Write-Host ""

    if ($disk.BusType -ne "USB") {
        throw "SAFETY ABORT: Disk $TargetDisk BusType is '$($disk.BusType)', expected 'USB'!"
    }
    if ($disk.Size -lt 20GB -or $disk.Size -gt 40GB) {
        throw "SAFETY ABORT: Disk $TargetDisk size ($sizeGb GB) is outside safe 20..40 GB bounds!"
    }

    $confirm = Read-Host "ALL DATA ON DISK $TargetDisk ($($disk.FriendlyName), $sizeGb GB) WILL BE WIPED. Type YES to continue"
    if ($confirm.Trim().ToUpperInvariant() -notin @("YES", "Y")) {
        Write-Host "[*] Cancelled by user." -ForegroundColor Yellow
        exit 0
    }

    # 4. Partition & format Disk 2 using native Storage cmdlets (handles RAW, MBR, or existing GPT)
    Write-Host "`n[*] Partitioning and formatting Disk $TargetDisk (ESP=S: 512MB FAT32, Windows=W: NTFS)..." -ForegroundColor Cyan
    if ($disk.PartitionStyle -eq "MBR") {
        Clear-Disk -Number $TargetDisk -RemoveData -RemoveOEM -Confirm:$false
    } elseif ($disk.PartitionStyle -eq "GPT") {
        Get-Partition -DiskNumber $TargetDisk -ErrorAction SilentlyContinue | Remove-Partition -Confirm:$false
    }
    Update-HostStorageCache
    $disk = Get-Disk -Number $TargetDisk
    if ($disk.PartitionStyle -eq "RAW") {
        Initialize-Disk -Number $TargetDisk -PartitionStyle GPT
    }

    $espPart = New-Partition -DiskNumber $TargetDisk -Size 512MB -DriveLetter S
    Format-Volume -Partition $espPart -FileSystem FAT32 -NewFileSystemLabel "ESP" -Confirm:$false | Out-Null

    $winPart = New-Partition -DiskNumber $TargetDisk -UseMaximumSize -DriveLetter W
    Format-Volume -Partition $winPart -FileSystem NTFS -NewFileSystemLabel "Windows" -Confirm:$false | Out-Null

    # Wait briefly for Windows to finish mounting S:\ and W:\
    Update-HostStorageCache
    for ($i = 0; $i -lt 15; $i++) {
        if ((Test-Path "S:\") -and (Test-Path "W:\")) { break }
        Start-Sleep -Seconds 1
    }
    if (-not (Test-Path "S:\") -or -not (Test-Path "W:\")) {
        throw "Expected drive letters S:\ or W:\ did not appear after diskpart."
    }

    # 5. Mount Windows 11 ARM64 ISO
    Write-Host "`n[*] Mounting ISO: $IsoPath" -ForegroundColor Cyan
    $mountedIso = Mount-DiskImage -ImagePath $IsoPath -PassThru
    $isoVol = $null
    for ($i = 0; $i -lt 10; $i++) {
        $isoVol = $mountedIso | Get-Volume -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($isoVol -and $isoVol.DriveLetter) { break }
        Start-Sleep -Milliseconds 500
    }
    if (-not $isoVol -or -not $isoVol.DriveLetter) {
        throw "Failed to obtain drive letter for mounted ISO."
    }
    $isoRoot = "$($isoVol.DriveLetter):"
    $wimPath = Join-Path $isoRoot "sources\install.wim"
    if (-not (Test-Path -LiteralPath $wimPath)) {
        $wimPath = Join-Path $isoRoot "sources\install.esd"
    }
    if (-not (Test-Path -LiteralPath $wimPath)) {
        throw "Neither install.wim nor install.esd found under $isoRoot\sources\"
    }
    Write-Host "[+] Found image: $wimPath" -ForegroundColor Green

    # Inspect editions and choose Pro (or fallback to index 1)
    $images = Get-WindowsImage -ImagePath $wimPath
    Write-Host "[*] Available editions:" -ForegroundColor White
    $images | Format-Table ImageIndex, ImageName, @{N="SizeGB";E={[math]::Round($_.ImageSize/1GB,2)}} -AutoSize | Out-String | Write-Host
    $selected = $images | Where-Object { $_.ImageName -match "Pro" -and $_.ImageName -notmatch "N$" } | Select-Object -First 1
    if (-not $selected) {
        $selected = $images | Where-Object { $_.ImageName -match "Pro" } | Select-Object -First 1
    }
    if (-not $selected) {
        $selected = $images | Select-Object -First 1
    }
    $imgIndex = $selected.ImageIndex
    Write-Host "[+] Selected Index ${imgIndex}: $($selected.ImageName)" -ForegroundColor Green

    # 6. Apply Windows image with CompactOS
    Write-Host "`n[*] Applying Windows 11 ARM64 to W:\ with /Compact (this takes several minutes on USB)..." -ForegroundColor Cyan
    & dism.exe /Apply-Image /ImageFile:"$wimPath" /Index:$imgIndex /ApplyDir:W:\ /Compact
    if ($LASTEXITCODE -ne 0) {
        throw "dism /Apply-Image failed with exit code $LASTEXITCODE"
    }

    # 7. Install UEFI boot files and configure BCD
    Write-Host "`n[*] Running bcdboot W:\Windows /s S: /f UEFI..." -ForegroundColor Cyan
    & bcdboot.exe W:\Windows /s S: /f UEFI
    if ($LASTEXITCODE -ne 0) {
        throw "bcdboot failed with exit code $LASTEXITCODE"
    }

    $bcdStore = "S:\EFI\Microsoft\Boot\BCD"
    Write-Host "[*] Configuring BCD flags (testsigning, nointegritychecks, bootlog, sos)..." -ForegroundColor Cyan
    $bcdCommands = @(
        @("/store", $bcdStore, "/set", "{default}", "testsigning", "on"),
        @("/store", $bcdStore, "/set", "{default}", "nointegritychecks", "on"),
        @("/store", $bcdStore, "/set", "{default}", "recoveryenabled", "no"),
        @("/store", $bcdStore, "/set", "{default}", "bootstatuspolicy", "ignoreallfailures"),
        @("/store", $bcdStore, "/set", "{default}", "bootlog", "yes"),
        @("/store", $bcdStore, "/set", "{default}", "sos", "on"),
        @("/store", $bcdStore, "/set", "{bootmgr}", "displaybootmenu", "no")
    )
    foreach ($argsList in $bcdCommands) {
        & bcdedit.exe @argsList | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw "bcdedit failed for: $($argsList -join ' ')"
        }
    }

    # 8. Patch offline SYSTEM registry hive for USB Boot ("Windows To Go")
    $sysHive = "W:\Windows\System32\config\SYSTEM"
    Write-Host "`n[*] Patching offline SYSTEM hive for native USB boot ($sysHive)..." -ForegroundColor Cyan
    & reg.exe load HKLM\RODIN_SYS "$sysHive"
    if ($LASTEXITCODE -ne 0) {
        throw "reg load failed with exit code $LASTEXITCODE"
    }
    $hiveLoaded = $true

    $regOps = @(
        @("HKLM\RODIN_SYS\ControlSet001\Control", "PortableOperatingSystem", "REG_DWORD", "1"),
        @("HKLM\RODIN_SYS\ControlSet001\Control\Power", "HibernateEnabled", "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Control\PnP", "BootDriverFlags", "REG_DWORD", "20"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\USBXHCI", "Start", "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\USBHUB3", "Start", "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\USBSTOR", "Start", "REG_DWORD", "0"),
        @("HKLM\RODIN_SYS\ControlSet001\Services\UASPSTOR", "Start", "REG_DWORD", "0")
    )
    foreach ($op in $regOps) {
        & reg.exe add $op[0] /v $op[1] /t $op[2] /d $op[3] /f | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw "reg add failed on $($op[0])\$($op[1])"
        }
    }

    # Also apply BootDriverFlags = 0x14 (20) to all HardwareConfig subkeys
    $prevEap = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    $hwSubs = & reg.exe query "HKLM\RODIN_SYS\HardwareConfig" 2>$null | Where-Object { $_ -match "^HKEY_LOCAL_MACHINE\\RODIN_SYS\\HardwareConfig\\" }
    $ErrorActionPreference = $prevEap
    if ($hwSubs) {
        foreach ($sub in $hwSubs) {
            $shortKey = $sub -replace "^HKEY_LOCAL_MACHINE\\", "HKLM\"
            & reg.exe add "$shortKey" /v "BootDriverFlags" /t REG_DWORD /d 20 /f | Out-Null
        }
    } else {
        & reg.exe add "HKLM\RODIN_SYS\HardwareConfig" /v "BootDriverFlags" /t REG_DWORD /d 20 /f | Out-Null
    }

    [GC]::Collect()
    [GC]::WaitForPendingFinalizers()
    & reg.exe unload HKLM\RODIN_SYS
    if ($LASTEXITCODE -ne 0) {
        throw "reg unload HKLM\RODIN_SYS failed with exit code $LASTEXITCODE"
    }
    $hiveLoaded = $false
    Write-Host "[+] Offline SYSTEM hive patched and unloaded." -ForegroundColor Green

    # 9. Deploy Silicium EFI bootloaders and startup.nsh to S:\
    Write-Host "`n[*] Copying Silicium bootloaders to S:\..." -ForegroundColor Cyan
    New-Item -ItemType Directory -Path "S:\EFI\Boot" -Force | Out-Null
    Copy-Item -LiteralPath $BootmgfwSrc -Destination "S:\EFI\Microsoft\Boot\bootmgfw.efi" -Force
    Copy-Item -LiteralPath $BootmgfwSrc -Destination "S:\EFI\Boot\bootaa64.efi" -Force
    Copy-Item -LiteralPath $BootMgrSrc  -Destination "S:\BootManager.efi" -Force

    $startupNsh = @(
        "@echo -off"
        "cls"
        "for %d in fs0 fs1 fs2 fs3 fs4"
        "  if exist %d:\BootManager.efi then"
        "    %d:\BootManager.efi"
        "  endif"
        "endfor"
        "for %d in fs0 fs1 fs2 fs3 fs4"
        "  if exist %d:\EFI\Microsoft\Boot\bootmgfw.efi then"
        "    %d:\EFI\Microsoft\Boot\bootmgfw.efi"
        "  endif"
        "endfor"
    ) -join "`r`n"
    [System.IO.File]::WriteAllText("S:\startup.nsh", $startupNsh + "`r`n", (New-Object System.Text.UTF8Encoding($false)))

    # 10. Summary output
    Write-Host "`n============================================================" -ForegroundColor Green
    Write-Host "  USB DRIVE READY FOR RODIN!" -ForegroundColor Green
    Write-Host "============================================================" -ForegroundColor Green
    & bcdedit.exe /store $bcdStore /enum all
    $wVol = Get-Volume -DriveLetter W
    Write-Host ("`n[+] Windows partition (W:) free space: {0:N2} GB / {1:N2} GB" -f ($wVol.SizeRemaining / 1GB), ($wVol.Size / 1GB)) -ForegroundColor Green
}
catch {
    Write-Host "`n[ERROR] $($_.Exception.Message)" -ForegroundColor Red
}
finally {
    if ($hiveLoaded) {
        Write-Host "[*] Cleaning up loaded registry hive HKLM\RODIN_SYS..." -ForegroundColor Yellow
        [GC]::Collect()
        [GC]::WaitForPendingFinalizers()
        & reg.exe unload HKLM\RODIN_SYS 2>$null | Out-Null
    }
    if ($mountedIso) {
        Write-Host "[*] Dismounting ISO..." -ForegroundColor Yellow
        Dismount-DiskImage -ImagePath $IsoPath -ErrorAction SilentlyContinue
    }
    Write-Host ""
    Pause
}
