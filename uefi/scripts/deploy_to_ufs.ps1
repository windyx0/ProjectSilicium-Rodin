$ErrorActionPreference = 'Stop'

$logPath = Join-Path $PSScriptRoot "deploy_to_ufs.log"
try {
    Start-Transcript -Path $logPath -Force | Out-Null
} catch {
}

$CertHelperSource = @"
using System;
using System.Runtime.InteropServices;
using System.ComponentModel;

public static class SiliciumCertHelper
{
    private const uint CERT_STORE_PROV_REG = 4;
    private const uint X509_ASN_ENCODING = 0x00000001;
    private const uint PKCS_7_ASN_ENCODING = 0x00010000;
    private const uint CERT_STORE_ADD_REPLACE_EXISTING = 3;

    [DllImport("crypt32.dll", SetLastError = true)]
    private static extern IntPtr CertOpenStore(
        IntPtr lpszStoreProvider,
        uint dwEncodingType,
        IntPtr hCryptProv,
        uint dwFlags,
        IntPtr pvPara
    );

    [DllImport("crypt32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool CertAddEncodedCertificateToStore(
        IntPtr hCertStore,
        uint dwCertEncodingType,
        byte[] pbCertEncoded,
        uint cbCertEncoded,
        uint dwAddDisposition,
        IntPtr ppCertContext
    );

    [DllImport("crypt32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool CertCloseStore(
        IntPtr hCertStore,
        uint dwFlags
    );

    public static void AddCertToRegistryHandle(IntPtr hRegKey, byte[] rawCert)
    {
        IntPtr hStore = CertOpenStore(new IntPtr(CERT_STORE_PROV_REG), 0, IntPtr.Zero, 0, hRegKey);
        if (hStore == IntPtr.Zero)
        {
            throw new Win32Exception(Marshal.GetLastWin32Error(), "CertOpenStore(CERT_STORE_PROV_REG) failed");
        }
        try
        {
            if (!CertAddEncodedCertificateToStore(
                    hStore,
                    X509_ASN_ENCODING | PKCS_7_ASN_ENCODING,
                    rawCert,
                    (uint)rawCert.Length,
                    CERT_STORE_ADD_REPLACE_EXISTING,
                    IntPtr.Zero))
            {
                throw new Win32Exception(Marshal.GetLastWin32Error(), "CertAddEncodedCertificateToStore failed");
            }
        }
        finally
        {
            CertCloseStore(hStore, 0);
        }
    }
}
"@

function Set-AdminAccess {
    param([string]$Path)
    & takeown.exe /F $Path | Out-Host
    if ($LASTEXITCODE -ne 0) {
        throw "takeown failed for $Path (exit $LASTEXITCODE)"
    }
    & icacls.exe $Path /grant "*S-1-5-32-544:F" | Out-Host
    if ($LASTEXITCODE -ne 0) {
        throw "icacls failed for $Path (exit $LASTEXITCODE)"
    }
}

function Invoke-DiskPart {
    param(
        [string[]]$Lines,
        [switch]$AllowError
    )
    $dpFile = Join-Path $env:TEMP "ufs_dp.txt"
    Set-Content -LiteralPath $dpFile -Value $Lines -Encoding Ascii
    try {
        & diskpart.exe /s "$dpFile"
        if ($LASTEXITCODE -ne 0 -and -not $AllowError) {
            throw "diskpart failed with exit code $LASTEXITCODE"
        }
    } finally {
        Remove-Item -LiteralPath $dpFile -Force -ErrorAction SilentlyContinue
    }
}

try {
    $id = [Security.Principal.WindowsIdentity]::GetCurrent()
    $pr = New-Object Security.Principal.WindowsPrincipal($id)
    if (-not $pr.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        Write-Host "[ERROR] Run deploy_to_ufs.bat as Administrator!" -ForegroundColor Red
        exit 1
    }

    Write-Host "=== 1. Verifying staging assets in $PSScriptRoot ===" -ForegroundColor Cyan
    $expectedStorufsHash = "DE3DBC9830D8907C192443E4BC0999D1090AAD52717EF1B43AE70632B2E6A438"
    $expectedThumbprint  = "F420ADB9FCA8007937D040E1AE627662C58F8D3F"

    $srcStorufs    = Join-Path $PSScriptRoot "storufs_acpi_patched.sys"
    $srcCert       = Join-Path $PSScriptRoot "silicium_test.cer"
    $srcBootmgfw   = Join-Path $PSScriptRoot "bootmgfw.efi"
    foreach ($req in @($srcStorufs, $srcCert, $srcBootmgfw)) {
        if (-not (Test-Path -LiteralPath $req)) {
            throw "Required staging file missing: $req"
        }
    }
    $actualSrcHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $srcStorufs).Hash
    if ($actualSrcHash -ne $expectedStorufsHash) {
        throw "Source storufs_acpi_patched.sys SHA256 mismatch: $actualSrcHash"
    }
    $certObj = New-Object System.Security.Cryptography.X509Certificates.X509Certificate2($srcCert)
    if ($certObj.Thumbprint -ne $expectedThumbprint) {
        throw "Source silicium_test.cer thumbprint mismatch: $($certObj.Thumbprint)"
    }
    $rawCert = $certObj.RawData
    Write-Host "[OK] Verified storufs_acpi_patched.sys (V4), silicium_test.cer, bootmgfw.efi" -ForegroundColor Green

    Write-Host "`n=== 2. Locating Windows installation image (install.wim / install.esd) ===" -ForegroundColor Cyan
    $imgPath = $null
    $candidates = @(
        "C:\Users\Public\install.wim",
        "C:\Users\Public\install.esd"
    )
    foreach ($c in $candidates) {
        if ((Test-Path -LiteralPath $c) -and ((Get-Item -LiteralPath $c).Length -ge 1GB)) {
            $imgPath = $c
            break
        }
    }
    if (-not $imgPath) {
        foreach ($drv in (Get-PSDrive -PSProvider FileSystem)) {
            foreach ($sub in @("Users\Public\install.wim", "Users\Public\install.esd", "install.wim", "install.esd")) {
                $cand = Join-Path $drv.Root $sub
                if ((Test-Path -LiteralPath $cand) -and ((Get-Item -LiteralPath $cand).Length -ge 1GB)) {
                    $imgPath = $cand
                    break
                }
            }
            if ($imgPath) { break }
        }
    }
    if (-not $imgPath) {
        throw "Could not find install.wim or install.esd (>= 1 GB) under Users\Public or any drive root!"
    }
    $imgSize = (Get-Item -LiteralPath $imgPath).Length
    Write-Host ("[OK] Found image: {0} ({1:F2} GiB)" -f $imgPath, ($imgSize / 1GB)) -ForegroundColor Green

    $images = Get-WindowsImage -ImagePath $imgPath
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
    Write-Host ("[OK] Selected Index {0}: {1}" -f $imgIndex, $selected.ImageName) -ForegroundColor Green

    Write-Host "`n=== 3. Locating and verifying internal UFS GPT disk ===" -ForegroundColor Cyan
    $ufs = Get-Disk | Where-Object { $_.BusType -eq 'UFS' -and $_.PartitionStyle -eq 'GPT' -and $_.Size -gt 100GB } | Select-Object -First 1
    if ($null -eq $ufs) {
        throw "Internal UFS GPT disk (> 100 GB) not found!"
    }
    Write-Host ("[OK] UFS Disk {0}: {1} ({2:F2} GiB)" -f $ufs.Number, $ufs.FriendlyName, ($ufs.Size / 1GB)) -ForegroundColor Green

    $parts = Get-Partition -DiskNumber $ufs.Number
    $p92 = $parts | Where-Object { $_.PartitionNumber -eq 92 }
    $p93 = $parts | Where-Object { $_.PartitionNumber -eq 93 }
    $p94 = $parts | Where-Object { $_.PartitionNumber -eq 94 }
    $p95 = $parts | Where-Object { $_.PartitionNumber -eq 95 }

    if ($null -eq $p92 -or $null -eq $p93) {
        throw "Expected Partition 92 (userdata) and Partition 93 (flashinfo) not found on Disk $($ufs.Number)!"
    }
    Write-Host ("[UNTOUCHED] Partition 92 (userdata) : {0:F2} GiB" -f ($p92.Size / 1GB)) -ForegroundColor Yellow
    Write-Host ("[UNTOUCHED] Partition 93 (flashinfo): {0:F2} MiB" -f ($p93.Size / 1MB)) -ForegroundColor Yellow

    if ($null -eq $p94 -or $p94.Size -le 900MB -or $p94.Size -ge 1200MB) {
        throw "Partition 94 (esp) missing or unexpected size! Expected 900MB..1200MB, got $($p94.Size)"
    }
    if ($null -eq $p95 -or $p95.Size -le 120GB -or $p95.Size -ge 135GB) {
        throw "Partition 95 (win) missing or unexpected size! Expected 120GB..135GB, got $($p95.Size)"
    }
    Write-Host ("[TARGET]    Partition 94 (esp)      : {0:F2} MiB" -f ($p94.Size / 1MB)) -ForegroundColor Green
    Write-Host ("[TARGET]    Partition 95 (win)      : {0:F2} GiB" -f ($p95.Size / 1GB)) -ForegroundColor Green

    Write-Host "`n=== 4. Assigning free letters & formatting Partitions 94 (FAT32) and 95 (NTFS) ===" -ForegroundColor Cyan
    $usedLetters = @((Get-PSDrive -PSProvider FileSystem).Name | ForEach-Object { $_.ToUpperInvariant() })
    $freeLetters = @()
    foreach ($candL in @('Y','X','V','U','T','R','Q','P')) {
        if ($usedLetters -notcontains $candL) {
            $freeLetters += $candL
        }
    }
    if ($freeLetters.Count -lt 2) {
        throw "Need 2 free drive letters from Y,X,V,U,T,R,Q,P! Used: $($usedLetters -join ',')"
    }
    $espL = $freeLetters[0]
    $winL = $freeLetters[1]
    Write-Host "[*] Using letters: ESP=${espL}:  Windows=${winL}:" -ForegroundColor Cyan

    # Temporarily mark Partition 94 as Basic Data so Windows unlocks/writes boot sectors cleanly on 4Kn UFS
    Invoke-DiskPart -Lines @(
        "select disk $($ufs.Number)"
        "select partition 94"
        "set id=ebd0a0a2-b9e5-4433-87c0-68b6b72699c7 override"
        "exit"
    )
    Invoke-DiskPart -AllowError -Lines @("select disk $($ufs.Number)", "select partition 94", "online volume", "exit")
    Invoke-DiskPart -AllowError -Lines @("select disk $($ufs.Number)", "select partition 94", "attributes volume clear readonly", "exit")
    Invoke-DiskPart -Lines @(
        "select disk $($ufs.Number)"
        "select partition 94"
        "remove noerr"
        "assign letter=$espL"
        "exit"
    )

    Invoke-DiskPart -AllowError -Lines @("select disk $($ufs.Number)", "select partition 95", "online volume", "exit")
    Invoke-DiskPart -AllowError -Lines @("select disk $($ufs.Number)", "select partition 95", "attributes volume clear readonly", "exit")
    Invoke-DiskPart -Lines @(
        "select disk $($ufs.Number)"
        "select partition 95"
        "remove noerr"
        "assign letter=$winL"
        "exit"
    )

    Start-Sleep -Seconds 1

    & format.com "${espL}:" /FS:FAT32 /A:4096 /Q /V:ESP /Y
    if ($LASTEXITCODE -ne 0) {
        throw "format.com FAT32 failed on ${espL}: (exit $LASTEXITCODE)"
    }
    & format.com "${winL}:" /FS:NTFS /Q /V:Windows /Y
    if ($LASTEXITCODE -ne 0) {
        throw "format.com NTFS failed on ${winL}: (exit $LASTEXITCODE)"
    }

    if (-not (Test-Path -LiteralPath "${espL}:\") -or -not (Test-Path -LiteralPath "${winL}:\")) {
        throw "Formatted volumes ${espL}:\ and/or ${winL}:\ are not accessible!"
    }
    Write-Host "[OK] Formatted Partition 94 -> ${espL}:\ (FAT32) and Partition 95 -> ${winL}:\ (NTFS)" -ForegroundColor Green

    Write-Host "`n=== 5. Applying Windows 11 ARM64 image via DISM (Index $imgIndex) ===" -ForegroundColor Cyan
    & dism.exe /Apply-Image /ImageFile:"$imgPath" /Index:$imgIndex /ApplyDir:"${winL}:\"
    if ($LASTEXITCODE -ne 0) {
        throw "DISM /Apply-Image failed with exit code $LASTEXITCODE"
    }

    Write-Host "`n=== 6. Installing V4 storufs_acpi_patched.sys into drivers & DriverStore ===" -ForegroundColor Cyan
    $dstSys = "${winL}:\Windows\System32\drivers\storufs.sys"
    $dstBak = "$dstSys.orig"
    if (-not (Test-Path -LiteralPath $dstSys)) {
        throw "Missing $dstSys after DISM Apply-Image!"
    }
    Set-AdminAccess -Path $dstSys
    if (-not (Test-Path -LiteralPath $dstBak)) {
        Copy-Item -LiteralPath $dstSys -Destination $dstBak -Force
        Write-Host "[OK] Backed up stock storufs.sys -> $dstBak" -ForegroundColor Yellow
    }
    Copy-Item -LiteralPath $srcStorufs -Destination $dstSys -Force
    $hSys = (Get-FileHash -Algorithm SHA256 -LiteralPath $dstSys).Hash
    if ($hSys -ne $expectedStorufsHash) {
        throw "UFS drivers\storufs.sys hash mismatch: $hSys"
    }
    Write-Host "[OK] Installed V4 $dstSys ($hSys)" -ForegroundColor Green

    $repoRoot = "${winL}:\Windows\System32\DriverStore\FileRepository"
    $dsMatches = Get-ChildItem -LiteralPath $repoRoot -Filter "storufs.sys" -Recurse -ErrorAction SilentlyContinue |
                 Where-Object { $_.DirectoryName -match "storufs\.inf_" }
    if (-not $dsMatches -or $dsMatches.Count -eq 0) {
        throw "Could not find DriverStore\FileRepository\storufs.inf_*\storufs.sys!"
    }
    foreach ($dsItem in $dsMatches) {
        Set-AdminAccess -Path $dsItem.FullName
        Copy-Item -LiteralPath $srcStorufs -Destination $dsItem.FullName -Force
        $hDs = (Get-FileHash -Algorithm SHA256 -LiteralPath $dsItem.FullName).Hash
        if ($hDs -ne $expectedStorufsHash) {
            throw "DriverStore storufs.sys hash mismatch at $($dsItem.FullName): $hDs"
        }
        Write-Host "[OK] Installed V4 $($dsItem.FullName) ($hDs)" -ForegroundColor Green
    }

    Write-Host "`n=== 7. Installing test cert & BypassNRO into offline SOFTWARE hive ===" -ForegroundColor Cyan
    $swHive = "${winL}:\Windows\System32\config\SOFTWARE"
    if (-not (Test-Path -LiteralPath $swHive)) {
        throw "Missing SOFTWARE hive at $swHive!"
    }
    if (-not ("SiliciumCertHelper" -as [type])) {
        Add-Type -TypeDefinition $CertHelperSource
    }
    & reg.exe load HKLM\UFS_SW $swHive
    if ($LASTEXITCODE -ne 0) {
        throw "reg load HKLM\UFS_SW failed with exit code $LASTEXITCODE"
    }
    try {
        foreach ($storeName in @("ROOT", "TrustedPublisher")) {
            $subPath = "UFS_SW\Microsoft\SystemCertificates\$storeName"
            $storeKey = [Microsoft.Win32.Registry]::LocalMachine.CreateSubKey($subPath, $true)
            if ($null -eq $storeKey) {
                throw "Failed to open $subPath"
            }
            try {
                $hKey = $storeKey.Handle.DangerousGetHandle()
                [SiliciumCertHelper]::AddCertToRegistryHandle($hKey, $rawCert)
                $checkKey = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey("$subPath\Certificates\$expectedThumbprint", $false)
                if ($null -eq $checkKey) {
                    throw "Certificate did not appear under $subPath\Certificates\$expectedThumbprint"
                }
                $checkKey.Close()
                Write-Host "[OK] Installed cert $expectedThumbprint into $storeName" -ForegroundColor Green
            } finally {
                $storeKey.Close()
            }
        }

        & reg.exe add "HKLM\UFS_SW\Microsoft\Windows\CurrentVersion\OOBE" /v BypassNRO /t REG_DWORD /d 1 /f | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw "reg add BypassNRO failed with exit code $LASTEXITCODE"
        }
        Write-Host "[OK] Enabled OOBE\BypassNRO = 1 for offline local account setup" -ForegroundColor Green
    } finally {
        [GC]::Collect()
        [GC]::WaitForPendingFinalizers()
        & reg.exe unload HKLM\UFS_SW | Out-Host
        if ($LASTEXITCODE -ne 0) {
            Write-Warning "reg unload HKLM\UFS_SW returned $LASTEXITCODE"
        }
    }

    Write-Host "`n=== 8. Installing UEFI bootloader & patched bootmgfw.efi onto ${espL}:\ ===" -ForegroundColor Cyan
    & bcdboot.exe "${winL}:\Windows" /s "${espL}:" /f UEFI
    if ($LASTEXITCODE -ne 0) {
        throw "bcdboot failed with exit code $LASTEXITCODE"
    }

    New-Item -ItemType Directory -Path "${espL}:\EFI\Boot" -Force | Out-Null
    Copy-Item -LiteralPath $srcBootmgfw -Destination "${espL}:\EFI\Microsoft\Boot\bootmgfw.efi" -Force
    Copy-Item -LiteralPath $srcBootmgfw -Destination "${espL}:\EFI\Boot\bootaa64.efi" -Force
    Copy-Item -LiteralPath $srcBootmgfw -Destination "${espL}:\bootmgfw.efi" -Force
    Write-Host "[OK] Installed patched bootmgfw.efi -> EFI\Microsoft\Boot\bootmgfw.efi, EFI\Boot\bootaa64.efi, bootmgfw.efi" -ForegroundColor Green

    foreach ($bootAsset in @("startup.nsh", "BootManager.efi", "stock_boot.img")) {
        $srcAsset = Join-Path $PSScriptRoot $bootAsset
        if (Test-Path -LiteralPath $srcAsset) {
            Copy-Item -LiteralPath $srcAsset -Destination "${espL}:\$bootAsset" -Force
            Write-Host "[OK] Copied $bootAsset -> ${espL}:\$bootAsset" -ForegroundColor Green
        } else {
            Write-Host "[INFO] Optional asset not found in $PSScriptRoot : $bootAsset" -ForegroundColor Yellow
        }
    }

    $bcdStore = "${espL}:\EFI\Microsoft\Boot\BCD"
    foreach ($bcdArgs in @(
        @("/store", $bcdStore, "/set", "{default}", "testsigning", "on"),
        @("/store", $bcdStore, "/set", "{default}", "nointegritychecks", "on"),
        @("/store", $bcdStore, "/set", "{default}", "recoveryenabled", "no"),
        @("/store", $bcdStore, "/set", "{default}", "bootstatuspolicy", "ignoreallfailures"),
        @("/store", $bcdStore, "/set", "{default}", "bootlog", "yes"),
        @("/store", $bcdStore, "/set", "{default}", "sos", "on"),
        @("/store", $bcdStore, "/set", "{bootmgr}", "displaybootmenu", "no")
    )) {
        & bcdedit.exe @bcdArgs
        if ($LASTEXITCODE -ne 0) {
            throw "bcdedit failed: $($bcdArgs -join ' ') (exit $LASTEXITCODE)"
        }
    }
    & bcdedit.exe /store $bcdStore /enum all
    if ($LASTEXITCODE -ne 0) {
        throw "bcdedit /enum all failed with exit code $LASTEXITCODE"
    }

    Write-Host "`n=== 9. Configuring offline UFS SYSTEM hive on ${winL}:\ ===" -ForegroundColor Cyan
    $sysHive = "${winL}:\Windows\System32\config\SYSTEM"
    if (-not (Test-Path -LiteralPath $sysHive)) {
        throw "Missing SYSTEM hive at $sysHive!"
    }

    & reg.exe load HKLM\UFS_SYS $sysHive
    if ($LASTEXITCODE -ne 0) {
        throw "reg load HKLM\UFS_SYS failed with exit code $LASTEXITCODE"
    }

    try {
        $regOps = @(
            @("HKLM\UFS_SYS\ControlSet001\Services\storufs", "Start", "REG_DWORD", "0"),
            @("HKLM\UFS_SYS\ControlSet001\Services\storufs", "ErrorControl", "REG_DWORD", "1"),
            @("HKLM\UFS_SYS\ControlSet001\Services\storufs\Parameters\Device", "FeatureFlags", "REG_DWORD", "30"),
            @("HKLM\UFS_SYS\ControlSet001\Services\storufs\Parameters\Device", "CommandTimeoutInMS", "REG_DWORD", "500"),
            @("HKLM\UFS_SYS\ControlSet001\Services\storufs\Parameters\Device", "HighSpeedGearMode", "REG_DWORD", "3"),
            @("HKLM\UFS_SYS\ControlSet001\Services\storufs\Parameters\Device", "HSSeries", "REG_DWORD", "2"),
            @("HKLM\UFS_SYS\ControlSet001\Services\storufs\Parameters\Device", "NumLanes", "REG_DWORD", "2"),
            @("HKLM\UFS_SYS\ControlSet001\Services\MountMgr", "NoAutoMount", "REG_DWORD", "1"),
            @("HKLM\UFS_SYS\ControlSet001\Control\Power", "HibernateEnabled", "REG_DWORD", "0"),
            @("HKLM\UFS_SYS\ControlSet001\Control", "BootDriverFlags", "REG_DWORD", "20"),
            @("HKLM\UFS_SYS\ControlSet001\Control\PnP", "BootDriverFlags", "REG_DWORD", "20"),
            @("HKLM\UFS_SYS\HardwareConfig", "BootDriverFlags", "REG_DWORD", "20")
        )
        foreach ($op in $regOps) {
            & reg.exe add $op[0] /v $op[1] /t $op[2] /d $op[3] /f | Out-Null
            if ($LASTEXITCODE -ne 0) {
                throw "reg add failed: $($op -join ' ')"
            }
        }

        $hwKey = "Registry::HKEY_LOCAL_MACHINE\UFS_SYS\HardwareConfig"
        if (Test-Path -LiteralPath $hwKey) {
            foreach ($sub in (Get-ChildItem -LiteralPath $hwKey -ErrorAction SilentlyContinue)) {
                $subPath = "HKLM\UFS_SYS\HardwareConfig\$($sub.PSChildName)"
                & reg.exe add $subPath /v BootDriverFlags /t REG_DWORD /d 20 /f | Out-Null
                if ($LASTEXITCODE -ne 0) {
                    throw "reg add failed on $subPath"
                }
            }
        }

        & reg.exe delete HKLM\UFS_SYS\MountedDevices /va /f
        if ($LASTEXITCODE -ne 0) {
            Write-Host "[WARN] reg delete MountedDevices /va /f returned $LASTEXITCODE (may already be empty)" -ForegroundColor Yellow
        } else {
            Write-Host "[OK] Cleared offline MountedDevices" -ForegroundColor Green
        }

        Write-Host "`n--- Verification: Services\storufs ---" -ForegroundColor Yellow
        & reg.exe query HKLM\UFS_SYS\ControlSet001\Services\storufs /s
        Write-Host "`n--- Verification: Services\MountMgr ---" -ForegroundColor Yellow
        & reg.exe query HKLM\UFS_SYS\ControlSet001\Services\MountMgr /v NoAutoMount
    } finally {
        [GC]::Collect()
        [GC]::WaitForPendingFinalizers()
        & reg.exe unload HKLM\UFS_SYS | Out-Host
        if ($LASTEXITCODE -ne 0) {
            Write-Host "[WARN] reg unload HKLM\UFS_SYS returned $LASTEXITCODE" -ForegroundColor Yellow
        }
    }

    Write-Host "`n=== 10. Restoring EFI System Partition type (EF00) on Partition 94 ===" -ForegroundColor Cyan
    Invoke-DiskPart -Lines @(
        "select disk $($ufs.Number)"
        "select partition 94"
        "set id=c12a7328-f81f-11d2-ba4b-00a0c93ec93b override"
        "exit"
    )
    Write-Host "[OK] Partition 94 (esp) restored to EF00 (EFI System Partition)" -ForegroundColor Green

    Write-Host "`n================================================================" -ForegroundColor Green
    Write-Host "DONE! Windows 11 ARM64 is deployed onto internal UFS 4.0!" -ForegroundColor Green
    Write-Host "Now shut down / reboot, UNPLUG the USB flash drive," -ForegroundColor Green
    Write-Host "and Windows will boot directly from internal UFS (800 MB/s)!" -ForegroundColor Green
    Write-Host "================================================================" -ForegroundColor Green
} finally {
    try {
        Stop-Transcript | Out-Null
    } catch {
    }
}
