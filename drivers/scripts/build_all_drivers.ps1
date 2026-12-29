$ErrorActionPreference = "Stop"

$Root = "(Split-Path -Parent $PSScriptRoot)"
$PkgRoot = Join-Path $Root "Package"
$CommonInc = Join-Path $Root "common"
$ClangCl = "C:\Program Files\LLVM\bin\clang-cl.exe"
$MsvcLink = "D:\Visual Studio\VC\Tools\MSVC\14.52.36615\bin\Hostx64\x64\link.exe"
$Inf2Cat = "D:\WDK_26100\Windows Kits\10\bin\10.0.26100.0\x86\Inf2Cat.exe"
$SignTool = "D:\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe"
$Pfx = "$env:RODIN_DRIVER_PFX"
$PfxPass = $env:RODIN_DRIVER_PFX_PASS
$ExpectedThumb = $env:RODIN_DRIVER_THUMBPRINT

$Wdk = "D:\WDK_26100\Windows Kits\10"
$Sdk = "D:\Windows Kits\10"
$IncKm = "$Wdk\Include\10.0.26100.0\km"
$IncCrt = "$Wdk\Include\10.0.26100.0\km\crt"
$IncShWdk = "$Wdk\Include\10.0.26100.0\shared"
$IncShSdk = "$Sdk\Include\10.0.26100.0\shared"
$IncWdf = "$Wdk\Include\wdf\kmdf\1.33"
$IncUcmUcsi = "$IncKm\UcmUcsi\1.0"
$LibKm = "$Wdk\Lib\10.0.26100.0\km\arm64"
$LibWdf = "$Wdk\Lib\wdf\kmdf\arm64\1.33"

if (-not (Test-Path -LiteralPath $PkgRoot)) {
    New-Item -ItemType Directory -Path $PkgRoot -Force | Out-Null
}

$CommonCFlags = @(
    "--target=aarch64-pc-windows-msvc",
    "/kernel", "/c", "/O2", "/Zi", "/guard:cf",
    "-Wno-invalid-token-paste",
    "-Wno-nonportable-include-path",
    "-Wno-pragma-pack",
    "-Wno-ignored-attributes",
    "-Wno-ignored-pragma-intrinsic",
    "-Wno-microsoft-enum-forward-reference",
    "-Wno-switch",
    "-Wno-visibility",
    "-Wno-deprecated-declarations",
    "-D_ARM64_", "-D_WIN64", "-D_KERNEL_MODE",
    "-DNTDDI_VERSION=0x0A000010", "-DWINVER=0x0A00", "-D_WIN32_WINNT=0x0A00",
    "-DKMDF_VERSION_MAJOR=1", "-DKMDF_VERSION_MINOR=33",
    '-DWDF_TYPE_DEFAULT_SECTION_NAME=\".rdata\"',
    "-I", $CommonInc, "-I", $IncKm, "-I", $IncCrt, "-I", $IncShWdk, "-I", $IncShSdk, "-I", $IncWdf
)

$Drivers = @(
    @{
        Name = "mt6899touch"
        Entry = "FxDriverEntry"
        ExtraLibs = @("$LibWdf\WdfDriverEntry.lib", "$LibWdf\WdfLdr.lib", "$LibKm\vhfkm.lib")
    },
    @{
        Name = "mt6899batt"
        Entry = "FxDriverEntry"
        ExtraLibs = @("$LibWdf\WdfDriverEntry.lib", "$LibWdf\WdfLdr.lib", "$LibKm\battc.lib", "$LibKm\wmilib.lib")
    },
    @{
        Name = "mt6899disp"
        Entry = "DriverEntry"
        ExtraLibs = @("$LibKm\displib.lib")
    },
    @{
        Name = "mt6899btns"
        Entry = "FxDriverEntry"
        ExtraLibs = @("$LibWdf\WdfDriverEntry.lib", "$LibWdf\WdfLdr.lib", "$LibKm\vhfkm.lib")
    },
    @{
        Name = "mt6899therm"
        Entry = "FxDriverEntry"
        ExtraLibs = @("$LibWdf\WdfDriverEntry.lib", "$LibWdf\WdfLdr.lib")
    },
    @{
        Name = "mt6899bt"
        Entry = "FxDriverEntry"
        ExtraLibs = @("$LibWdf\WdfDriverEntry.lib", "$LibWdf\WdfLdr.lib")
    },
    @{
        Name = "mt6899audio"
        Ext = ".cpp"
        Entry = "DriverEntry"
        ExtraCFlags = @("/TP", "/GR-", "/EHs-c-", "/Zc:sizedDealloc-")
        ExtraLibs = @("$LibKm\portcls.lib", "$LibKm\ks.lib", "$LibKm\ksguid.lib", "$LibKm\stdunk.lib", "$LibKm\drmk.lib")
    },
    @{
        Name = "mt6899haptic"
        Entry = "FxDriverEntry"
        ExtraLibs = @("$LibWdf\WdfDriverEntry.lib", "$LibWdf\WdfLdr.lib", "$LibKm\vhfkm.lib")
    },
    @{
        Name = "mt6899chg"
        Entry = "FxDriverEntry"
        ExtraCFlags = @("-I", $IncUcmUcsi)
        ExtraLibs = @("$LibWdf\WdfDriverEntry.lib", "$LibWdf\WdfLdr.lib", "$LibKm\UcmUcsi\1.0\UcmUcsiCxStub.lib")
    },
    @{
        Name = "mt6899cpufreq"
        Entry = "FxDriverEntry"
        ExtraLibs = @("$LibWdf\WdfDriverEntry.lib", "$LibWdf\WdfLdr.lib")
    },
    @{
        Name = "mt6899ir"
        Entry = "FxDriverEntry"
        ExtraLibs = @("$LibWdf\WdfDriverEntry.lib", "$LibWdf\WdfLdr.lib")
    },
    @{
        Name = "mt6899nfc"
        Entry = "FxDriverEntry"
        ExtraLibs = @("$LibWdf\WdfDriverEntry.lib", "$LibWdf\WdfLdr.lib")
    },
    @{
        Name = "mt6899sens"
        Entry = "FxDriverEntry"
        ExtraLibs = @("$LibWdf\WdfDriverEntry.lib", "$LibWdf\WdfLdr.lib", "$LibKm\vhfkm.lib")
    },
    @{
        Name = "mt6899gnss"
        Entry = "FxDriverEntry"
        ExtraLibs = @("$LibWdf\WdfDriverEntry.lib", "$LibWdf\WdfLdr.lib")
    },
    @{
        Name = "mt6899wifi"
        Ext = ".cpp"
        Entry = "FxDriverEntry"
        IsWifi = $true
        ExtraCFlags = @(
            "/TP", "/GR-", "/EHs-c-", "/Zc:sizedDealloc-",
            "-Wno-writable-strings", "-Wno-unused-function", "-Wno-unused-variable",
            "-DWIFI_VERSION_MAJOR=1", "-DWIFI_VERSION_MINOR=1",
            "-DNET_ADAPTER_CX_VERSION_MAJOR=2", "-DNET_ADAPTER_CX_VERSION_MINOR=1",
            "-DNDIS_SUPPORT_NDIS6=1", "-DNDIS_SUPPORT_NDIS680=1", "-DNDIS680=1", "-DNDIS_WDM=1",
            "-I", (Join-Path $Root "mt6899wifi\wdf_compat"),
            "-I", (Join-Path $Root "mt6899bt"),
            "-I", "$IncKm\netcx\kmdf\adapter\2.1",
            "-I", "$Sdk\Include\10.0.26100.0\shared\netcx\shared\1.0",
            "-I", "$IncKm\wificx\1.1",
            "-I", "$IncKm\wlan\2.0"
        )
        ExtraLibs = @(
            "$LibWdf\WdfDriverEntry.lib", "$LibWdf\WdfLdr.lib",
            "$LibKm\wificx\1.1\wificxstub.lib",
            "$LibKm\netcx\kmdf\adapter\2.1\netadaptercxstub.lib",
            "$LibKm\wlan\2.0\WificxTLVGenParse.lib",
            "$LibKm\ndis.lib"
        )
    }
)

foreach ($drv in $Drivers) {
    $name = $drv.Name
    $ext = if ($drv.Ext) { $drv.Ext } else { ".c" }
    $srcDir = Join-Path $Root $name
    $pkgDir = Join-Path $PkgRoot $name
    if (Test-Path -LiteralPath $pkgDir) {
        Remove-Item -LiteralPath $pkgDir -Recurse -Force
    }
    New-Item -ItemType Directory -Path $pkgDir -Force | Out-Null

    $cFile = Join-Path $srcDir "$name$ext"
    $infFile = Join-Path $srcDir "$name.inf"
    $objFile = Join-Path $srcDir "$name.obj"
    $sysFile = Join-Path $pkgDir "$name.sys"
    $pkgInf = Join-Path $pkgDir "$name.inf"

    if ($drv.IsWifi) {
        $compatDir = Join-Path $srcDir "wdf_compat"
        New-Item -ItemType Directory -Path $compatDir -Force | Out-Null
        $wdfReqSrc = Get-Content -LiteralPath "$IncWdf\wdfrequest.h" -Raw
        Set-Content -LiteralPath (Join-Path $compatDir "wdfrequest.h") -Value ($wdfReqSrc -replace 'typedef enum _WDF_REQUEST_TYPE \{', 'typedef enum _WDF_REQUEST_TYPE : int {') -NoNewline
        $wdfSrc = Get-Content -LiteralPath "$IncWdf\wdf.h" -Raw
        Set-Content -LiteralPath (Join-Path $compatDir "wdf.h") -Value ($wdfSrc -replace '#include\s+"([^"]+)"', '#include <$1>') -NoNewline
    }

    $cflags = $CommonCFlags
    if ($drv.ExtraCFlags) { $cflags = $cflags + $drv.ExtraCFlags }

    Write-Host "=== Compiling $name$ext ===" -ForegroundColor Cyan
    & $ClangCl @cflags "/Fo$objFile" $cFile
    if ($LASTEXITCODE -ne 0) {
        throw "Compile failed for $name (exit $LASTEXITCODE)"
    }

    $linkArgs = @(
        "/NOLOGO",
        "/MACHINE:ARM64",
        "/SUBSYSTEM:NATIVE,10.00",
        "/DRIVER",
        "/NODEFAULTLIB",
        "/DYNAMICBASE",
        "/HIGHENTROPYVA",
        "/NXCOMPAT",
        "/KERNEL",
        "/RELEASE",
        "/OPT:REF",
        "/OPT:ICF",
        "/GUARD:CF",
        "/MERGE:_TEXT=.text;_PAGE=PAGE",
        "/ENTRY:$($drv.Entry)",
        "/OUT:$sysFile",
        $objFile
    ) + $drv.ExtraLibs + @(
        "$LibKm\ntoskrnl.lib",
        "$LibKm\hal.lib",
        "$LibKm\libcntpr.lib",
        "$LibKm\BufferOverflowFastFailK.lib"
    )

    Write-Host "=== Linking $name.sys ===" -ForegroundColor Cyan
    & $MsvcLink @linkArgs
    if ($LASTEXITCODE -ne 0) {
        throw "Link failed for $name (exit $LASTEXITCODE)"
    }

    Copy-Item -LiteralPath $infFile -Destination $pkgInf -Force

    Write-Host "=== Signing $name.sys ===" -ForegroundColor Cyan
    & $SignTool sign /fd SHA256 /ph /f $Pfx /p $PfxPass $sysFile
    if ($LASTEXITCODE -ne 0) {
        throw "SignTool failed for $sysFile (exit $LASTEXITCODE)"
    }

    Write-Host "=== Generating catalog for $name ===" -ForegroundColor Cyan
    & $Inf2Cat "/driver:$pkgDir" "/os:10_GE_ARM64"
    if ($LASTEXITCODE -ne 0) {
        throw "Inf2Cat failed for $name (exit $LASTEXITCODE)"
    }

    $catFile = Join-Path $pkgDir "$name.cat"
    if (-not (Test-Path -LiteralPath $catFile)) {
        throw "Catalog missing: $catFile"
    }

    Write-Host "=== Signing $name.cat ===" -ForegroundColor Cyan
    & $SignTool sign /fd SHA256 /f $Pfx /p $PfxPass $catFile
    if ($LASTEXITCODE -ne 0) {
        throw "SignTool failed for $catFile (exit $LASTEXITCODE)"
    }

    # Verify PE header (Machine=0xAA64) & Authenticode thumbprint
    $peBytes = [System.IO.File]::ReadAllBytes($sysFile)
    $peOff = [BitConverter]::ToInt32($peBytes, 0x3C)
    $mach = [BitConverter]::ToUInt16($peBytes, $peOff + 4)
    if ($mach -ne 0xAA64) {
        throw "$sysFile unexpected PE Machine=0x$($mach.ToString('X4'))"
    }
    $sigSys = Get-AuthenticodeSignature -LiteralPath $sysFile
    $sigCat = Get-AuthenticodeSignature -LiteralPath $catFile
    if ($sigSys.Status -eq "HashMismatch" -or $sigSys.SignerCertificate.Thumbprint -ne $ExpectedThumb) {
        throw "$sysFile signature verify failed ($($sigSys.Status))"
    }
    if ($sigCat.Status -eq "HashMismatch" -or $sigCat.SignerCertificate.Thumbprint -ne $ExpectedThumb) {
        throw "$catFile signature verify failed ($($sigCat.Status))"
    }
    $fiSys = Get-Item -LiteralPath $sysFile
    $fiCat = Get-Item -LiteralPath $catFile
    Write-Host "[OK] $name : sys=$($fiSys.Length)B cat=$($fiCat.Length)B Machine=0xAA64 Thumb=$ExpectedThumb" -ForegroundColor Green
}
