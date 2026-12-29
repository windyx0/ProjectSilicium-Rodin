$ErrorActionPreference = "Stop"

$Root = "(Split-Path -Parent $PSScriptRoot)"
$PkgRoot = Join-Path $Root "Package"
$CommonInc = Join-Path $Root "common"
$SrcDir = Join-Path $Root "mt6899wifi"
$PkgDir = Join-Path $PkgRoot "mt6899wifi"

$ClangCl = "C:\Program Files\LLVM\bin\clang-cl.exe"
$MsvcLink = "D:\Visual Studio\VC\Tools\MSVC\14.52.36615\bin\Hostx64\x64\link.exe"
$Inf2Cat = "D:\WDK_26100\Windows Kits\10\bin\10.0.26100.0\x86\Inf2Cat.exe"
$SignTool = "D:\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe"
$ReadObj = "C:\Program Files\LLVM\bin\llvm-readobj.exe"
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
$IncNetCx = "$IncKm\netcx\kmdf\adapter\2.1"
$IncNetCxShared = "$Sdk\Include\10.0.26100.0\shared\netcx\shared\1.0"
$IncWifiCx = "$IncKm\wificx\1.1"
$IncWlan = "$IncKm\wlan\2.0"
$CompatDir = Join-Path $SrcDir "wdf_compat"

$LibKm = "$Wdk\Lib\10.0.26100.0\km\arm64"
$LibWdf = "$Wdk\Lib\wdf\kmdf\arm64\1.33"
$LibNetCx = "$LibKm\netcx\kmdf\adapter\2.1\netadaptercxstub.lib"
$LibWifiCx = "$LibKm\wificx\1.1\wificxstub.lib"
$LibWlanTlv = "$LibKm\wlan\2.0\WificxTLVGenParse.lib"

if (Test-Path -LiteralPath $PkgDir) {
    Remove-Item -LiteralPath $PkgDir -Recurse -Force
}
New-Item -ItemType Directory -Path $PkgDir -Force | Out-Null

# clang-cl /TP strictness shim: WDK 26100 wdfdevice.h:553 forward-declares
# `enum _WDF_REQUEST_TYPE : int;` while wdfrequest.h:56 omits `: int`.
# Generate an ABI-identical local copy without modifying D:\WDK_26100.
New-Item -ItemType Directory -Path $CompatDir -Force | Out-Null
$wdfReqSrc = Get-Content -LiteralPath "$IncWdf\wdfrequest.h" -Raw
$wdfReqPatched = $wdfReqSrc -replace 'typedef enum _WDF_REQUEST_TYPE \{', 'typedef enum _WDF_REQUEST_TYPE : int {'
Set-Content -LiteralPath (Join-Path $CompatDir "wdfrequest.h") -Value $wdfReqPatched -NoNewline
$wdfSrc = Get-Content -LiteralPath "$IncWdf\wdf.h" -Raw
$wdfPatched = $wdfSrc -replace '#include\s+"([^"]+)"', '#include <$1>'
Set-Content -LiteralPath (Join-Path $CompatDir "wdf.h") -Value $wdfPatched -NoNewline

$cflags = @(
    "--target=aarch64-pc-windows-msvc",
    "/kernel", "/c", "/O2", "/Zi", "/guard:cf",
    "/TP", "/GR-", "/EHs-c-", "/Zc:sizedDealloc-",
    "-Wno-invalid-token-paste",
    "-Wno-nonportable-include-path",
    "-Wno-pragma-pack",
    "-Wno-ignored-attributes",
    "-Wno-ignored-pragma-intrinsic",
    "-Wno-microsoft-enum-forward-reference",
    "-Wno-switch",
    "-Wno-visibility",
    "-Wno-deprecated-declarations",
    "-Wno-writable-strings",
    "-Wno-unused-function",
    "-Wno-unused-variable",
    "-D_ARM64_", "-D_WIN64", "-D_KERNEL_MODE",
    "-DNTDDI_VERSION=0x0A000010", "-DWINVER=0x0A00", "-D_WIN32_WINNT=0x0A00",
    "-DKMDF_VERSION_MAJOR=1", "-DKMDF_VERSION_MINOR=33",
    "-DWIFI_VERSION_MAJOR=1", "-DWIFI_VERSION_MINOR=1",
    "-DNET_ADAPTER_CX_VERSION_MAJOR=2", "-DNET_ADAPTER_CX_VERSION_MINOR=1",
    "-DNDIS_SUPPORT_NDIS6=1", "-DNDIS_SUPPORT_NDIS680=1", "-DNDIS680=1",
    "-DNDIS_WDM=1",
    '-DWDF_TYPE_DEFAULT_SECTION_NAME=\".rdata\"',
    "-I", $CompatDir,
    "-I", $SrcDir,
    "-I", $CommonInc,
    "-I", (Join-Path $Root "mt6899bt"),
    "-I", $IncKm,
    "-I", $IncCrt,
    "-I", $IncShWdk,
    "-I", $IncShSdk,
    "-I", $IncWdf,
    "-I", $IncNetCx,
    "-I", $IncNetCxShared,
    "-I", $IncWifiCx,
    "-I", $IncWlan
)

$cppFile = Join-Path $SrcDir "mt6899wifi.cpp"
$objFile = Join-Path $SrcDir "mt6899wifi.obj"
$infFile = Join-Path $SrcDir "mt6899wifi.inf"
$sysFile = Join-Path $PkgDir "mt6899wifi.sys"
$pkgInf = Join-Path $PkgDir "mt6899wifi.inf"

Write-Host "=== Compiling mt6899wifi.cpp ===" -ForegroundColor Cyan
& $ClangCl @cflags "/Fo$objFile" $cppFile
if ($LASTEXITCODE -ne 0) {
    throw "Compile failed for mt6899wifi (exit $LASTEXITCODE)"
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
    "/ENTRY:FxDriverEntry",
    "/OUT:$sysFile",
    $objFile,
    "$LibWdf\WdfDriverEntry.lib",
    "$LibWdf\WdfLdr.lib",
    $LibWifiCx,
    $LibNetCx,
    $LibWlanTlv,
    "$LibKm\ndis.lib",
    "$LibKm\ntoskrnl.lib",
    "$LibKm\hal.lib",
    "$LibKm\libcntpr.lib",
    "$LibKm\BufferOverflowFastFailK.lib"
)

Write-Host "=== Linking mt6899wifi.sys ===" -ForegroundColor Cyan
& $MsvcLink @linkArgs
if ($LASTEXITCODE -ne 0) {
    throw "Link failed for mt6899wifi (exit $LASTEXITCODE)"
}

Copy-Item -LiteralPath $infFile -Destination $pkgInf -Force

Write-Host "=== Signing mt6899wifi.sys ===" -ForegroundColor Cyan
& $SignTool sign /fd SHA256 /ph /f $Pfx /p $PfxPass $sysFile
if ($LASTEXITCODE -ne 0) {
    throw "SignTool failed for $sysFile (exit $LASTEXITCODE)"
}

Write-Host "=== Generating catalog for mt6899wifi ===" -ForegroundColor Cyan
& $Inf2Cat "/driver:$PkgDir" "/os:10_GE_ARM64"
if ($LASTEXITCODE -ne 0) {
    throw "Inf2Cat failed for mt6899wifi (exit $LASTEXITCODE)"
}

$catFile = Join-Path $PkgDir "mt6899wifi.cat"
if (-not (Test-Path -LiteralPath $catFile)) {
    throw "Catalog missing: $catFile"
}

Write-Host "=== Signing mt6899wifi.cat ===" -ForegroundColor Cyan
& $SignTool sign /fd SHA256 /f $Pfx /p $PfxPass $catFile
if ($LASTEXITCODE -ne 0) {
    throw "SignTool failed for $catFile (exit $LASTEXITCODE)"
}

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
Write-Host "[OK] mt6899wifi : sys=$($fiSys.Length)B cat=$($fiCat.Length)B Machine=0xAA64 Thumb=$ExpectedThumb" -ForegroundColor Green

Write-Host "=== COFF Imports ===" -ForegroundColor Cyan
& $ReadObj --coff-imports $sysFile | Select-String "Name:|Symbol:"
