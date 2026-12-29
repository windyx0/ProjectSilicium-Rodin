param(
    [switch]$Restore
)

$ErrorActionPreference = "Stop"

$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host "ERROR: Запустите PowerShell от имени администратора и повторите команду." -ForegroundColor Red
    exit 1
}

$PatchedFile = "<USER_HOME>\Downloads\ProjectSilicium\storufs_acpi_patched.sys"
$ExpectedPatchedHash = "DE3DBC9830D8907C192443E4BC0999D1090AAD52717EF1B43AE70632B2E6A438"
$OrigBackupFile = "<USER_HOME>\Downloads\ProjectSilicium\storufs_orig.sys"
$ExpectedOrigHash = "0B4B46D22D8374D908E3B2CBF2FFAEF1C3C118AF018D2679A877CEF4EB36EA5B"
$CertFile = "<USER_HOME>\Downloads\ProjectSilicium\silicium_test.cer"
$ExpectedThumbprint = "F420ADB9FCA8007937D040E1AE627662C58F8D3F"

$DriversTarget = "W:\Windows\System32\drivers\storufs.sys"
$DriverStoreTarget = "W:\Windows\System32\DriverStore\FileRepository\storufs.inf_arm64_716a7b5d640d6f22\storufs.sys"
$OfflineSwHive = "W:\Windows\System32\config\SOFTWARE"
$OfflineSysHive = "W:\Windows\System32\config\SYSTEM"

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

function Assert-FileHash {
    param([string]$Path, [string]$ExpectedHash, [string]$Label)
    $actual = (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash
    if ($actual -ne $ExpectedHash) {
        throw "Неожиданный SHA256 ($Label) у $Path : $actual (ожидался $ExpectedHash)"
    }
    return $actual
}

function Set-OfflineStorUfsStart {
    param([int]$StartValue)

    if (-not (Test-Path -LiteralPath $OfflineSysHive)) {
        throw "Не найден куст SYSTEM: $OfflineSysHive"
    }

    & reg.exe load HKLM\OFFLINE_SYS $OfflineSysHive | Out-Host
    if ($LASTEXITCODE -ne 0) {
        throw "reg load HKLM\OFFLINE_SYS failed (exit $LASTEXITCODE)"
    }

    try {
        $svcKey = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey("OFFLINE_SYS\ControlSet001\Services\storufs", $true)
        if ($null -eq $svcKey) {
            throw "Ключ Services\storufs не найден в OFFLINE_SYS\ControlSet001"
        }
        try {
            $svcKey.SetValue("Start", $StartValue, [Microsoft.Win32.RegistryValueKind]::DWord)
            $rb = $svcKey.GetValue("Start")
            Write-Host "Установлен storufs Start=$rb в ControlSet001" -ForegroundColor Green

            if ($StartValue -eq 3) {
                $devParamKey = $svcKey.CreateSubKey("Parameters\Device")
                if ($null -eq $devParamKey) {
                    throw "Не удалось открыть или создать Parameters\Device у storufs"
                }
                try {
                    $devParamKey.SetValue("FeatureFlags", 0x1E, [Microsoft.Win32.RegistryValueKind]::DWord)
                    $devParamKey.SetValue("CommandTimeoutInMS", 500, [Microsoft.Win32.RegistryValueKind]::DWord)
                    $devParamKey.SetValue("HighSpeedGearMode", 3, [Microsoft.Win32.RegistryValueKind]::DWord)
                    $devParamKey.SetValue("HSSeries", 2, [Microsoft.Win32.RegistryValueKind]::DWord)
                    $devParamKey.SetValue("NumLanes", 2, [Microsoft.Win32.RegistryValueKind]::DWord)
                    $ff = $devParamKey.GetValue("FeatureFlags")
                    $ct = $devParamKey.GetValue("CommandTimeoutInMS")
                    $hsg = $devParamKey.GetValue("HighSpeedGearMode")
                    $hss = $devParamKey.GetValue("HSSeries")
                    $lanes = $devParamKey.GetValue("NumLanes")
                    Write-Host "Установлены Parameters\Device: FeatureFlags=0x$($ff.ToString('X')), CommandTimeoutInMS=$ct, HighSpeedGearMode=$hsg, HSSeries=$hss, NumLanes=$lanes" -ForegroundColor Green
                } finally {
                    $devParamKey.Close()
                }
            } else {
                $devParamKey = $svcKey.OpenSubKey("Parameters\Device", $true)
                if ($null -ne $devParamKey) {
                    try {
                        foreach ($valName in @("FeatureFlags", "CommandTimeoutInMS", "HighSpeedGearMode", "HSSeries", "NumLanes")) {
                            if ($null -ne $devParamKey.GetValue($valName)) {
                                $devParamKey.DeleteValue($valName, $false)
                            }
                        }
                        Write-Host "Удалены параметры FeatureFlags, CommandTimeoutInMS, HighSpeedGearMode, HSSeries и NumLanes из Parameters\Device" -ForegroundColor Yellow
                    } finally {
                        $devParamKey.Close()
                    }
                }
            }
        } finally {
            $svcKey.Close()
        }
    } finally {
        [GC]::Collect()
        [GC]::WaitForPendingFinalizers()
        & reg.exe unload HKLM\OFFLINE_SYS | Out-Host
        if ($LASTEXITCODE -ne 0) {
            Write-Warning "reg unload HKLM\OFFLINE_SYS returned $LASTEXITCODE"
        }
    }
}

function Install-OfflineTestCert {
    if (-not (Test-Path -LiteralPath $CertFile)) {
        throw "Файл сертификата не найден: $CertFile"
    }
    if (-not (Test-Path -LiteralPath $OfflineSwHive)) {
        throw "Не найден куст SOFTWARE: $OfflineSwHive"
    }

    $certObj = New-Object System.Security.Cryptography.X509Certificates.X509Certificate2($CertFile)
    if ($certObj.Thumbprint -ne $ExpectedThumbprint) {
        throw "Неожиданный Thumbprint сертификата: $($certObj.Thumbprint) (ожидался $ExpectedThumbprint)"
    }
    $rawCert = $certObj.RawData

    if (-not ("SiliciumCertHelper" -as [type])) {
        Add-Type -TypeDefinition $CertHelperSource
    }

    & reg.exe load HKLM\OFFLINE_SW $OfflineSwHive | Out-Host
    if ($LASTEXITCODE -ne 0) {
        throw "reg load HKLM\OFFLINE_SW failed (exit $LASTEXITCODE)"
    }

    try {
        foreach ($storeName in @("ROOT", "TrustedPublisher")) {
            $subPath = "OFFLINE_SW\Microsoft\SystemCertificates\$storeName"
            $storeKey = [Microsoft.Win32.Registry]::LocalMachine.CreateSubKey($subPath, $true)
            if ($null -eq $storeKey) {
                throw "Не удалось открыть $subPath"
            }
            try {
                $hKey = $storeKey.Handle.DangerousGetHandle()
                [SiliciumCertHelper]::AddCertToRegistryHandle($hKey, $rawCert)

                $checkKey = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey("$subPath\Certificates\$ExpectedThumbprint", $false)
                if ($null -eq $checkKey) {
                    throw "Сертификат не появился в $subPath\Certificates\$ExpectedThumbprint"
                }
                $checkKey.Close()
                Write-Host "Установлен тестовый сертификат $ExpectedThumbprint в $storeName" -ForegroundColor Green
            } finally {
                $storeKey.Close()
            }
        }
    } finally {
        [GC]::Collect()
        [GC]::WaitForPendingFinalizers()
        & reg.exe unload HKLM\OFFLINE_SW | Out-Host
        if ($LASTEXITCODE -ne 0) {
            Write-Warning "reg unload HKLM\OFFLINE_SW returned $LASTEXITCODE"
        }
    }
}

if ($Restore) {
    $driversBak = "$DriversTarget.orig"
    $driversSrc = if (Test-Path -LiteralPath $driversBak) { $driversBak } else { $OrigBackupFile }
    if (-not (Test-Path -LiteralPath $driversSrc)) {
        throw "Бэкап не найден ни в $driversBak, ни в $OrigBackupFile"
    }
    if (-not (Test-Path -LiteralPath $OrigBackupFile)) {
        throw "Бэкап не найден: $OrigBackupFile"
    }

    foreach ($pair in @(
        @{ Target = $DriversTarget; Source = $driversSrc },
        @{ Target = $DriverStoreTarget; Source = $OrigBackupFile }
    )) {
        $t = $pair.Target
        $s = $pair.Source
        if (Test-Path -LiteralPath $t) {
            Set-AdminAccess -Path $t
        }
        Copy-Item -LiteralPath $s -Destination $t -Force
        $h = Assert-FileHash -Path $t -ExpectedHash $ExpectedOrigHash -Label "restore"
        Write-Host "Восстановлен: $t (SHA256=$h)" -ForegroundColor Green
    }

    Set-OfflineStorUfsStart -StartValue 0
    Write-Host "Откат завершён успешно." -ForegroundColor Cyan
    exit 0
}

if (-not (Test-Path -LiteralPath $PatchedFile)) {
    throw "Патченный файл не найден: $PatchedFile"
}
$null = Assert-FileHash -Path $PatchedFile -ExpectedHash $ExpectedPatchedHash -Label "patched"

if (-not (Test-Path -LiteralPath $OrigBackupFile)) {
    throw "Оригинальный бэкап не найден: $OrigBackupFile"
}
$null = Assert-FileHash -Path $OrigBackupFile -ExpectedHash $ExpectedOrigHash -Label "orig backup"

foreach ($t in @($DriversTarget, $DriverStoreTarget)) {
    if (-not (Test-Path -LiteralPath $t)) {
        throw "Целевой файл не найден на флешке W:: $t"
    }
    Set-AdminAccess -Path $t

    if ($t -eq $DriversTarget) {
        $bak = "$t.orig"
        if (-not (Test-Path -LiteralPath $bak)) {
            Copy-Item -LiteralPath $t -Destination $bak -Force
            Write-Host "Создан бэкап: $bak" -ForegroundColor Yellow
        } else {
            Write-Host "Сохранён существующий бэкап: $bak" -ForegroundColor DarkYellow
        }
    } else {
        Write-Host "Для DriverStore используется бэкап: $OrigBackupFile" -ForegroundColor DarkYellow
    }

    Copy-Item -LiteralPath $PatchedFile -Destination $t -Force
    $h = Assert-FileHash -Path $t -ExpectedHash $ExpectedPatchedHash -Label "installed"
    Write-Host "Установлен: $t (SHA256=$h)" -ForegroundColor Green
}

Install-OfflineTestCert
Set-OfflineStorUfsStart -StartValue 3

Write-Host "Готово! Подписанный storufs.sys, сертификат и Start=3 установлены на W:." -ForegroundColor Cyan
