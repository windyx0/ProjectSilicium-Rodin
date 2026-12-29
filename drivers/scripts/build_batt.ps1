$ErrorActionPreference = "Stop"

$Root = "(Split-Path -Parent $PSScriptRoot)"
$PkgRoot = Join-Path $Root "Package"
$CommonInc = Join-Path $Root "common"
$SrcDir = Join-Path $Root "mt6899batt"
$PkgDir = Join-Path $PkgRoot "mt6899batt"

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

$LibKm = "$Wdk\Lib\10.0.26100.0\km\arm64"
$LibWdf = "$Wdk\Lib\wdf\kmdf\arm64\1.33"

if (Test-Path -LiteralPath $PkgDir) {
    Remove-Item -LiteralPath $PkgDir -Recurse -Force
}
New-Item -ItemType Directory -Path $PkgDir -Force | Out-Null

$cflags = @(
    "--target=aarch64-pc-windows-msvc",
    "/kernel", "/c", "/O2", "/Zi", "/guard:cf",
    "/TC",
    "-Wno-invalid-token-paste",
    "-Wno-nonportable-include-path",
    "-Wno-pragma-pack",
    "-Wno-ignored-attributes",
    "-Wno-ignored-pragma-intrinsic",
    "-Wno-switch",
    "-Wno-visibility",
    "-Wno-deprecated-declarations",
    "-Wno-unused-function",
    "-Wno-unused-variable",
    "-D_ARM64_", "-D_WIN64", "-D_KERNEL_MODE",
    "-DNTDDI_VERSION=0x0A000010", "-DWINVER=0x0A00", "-D_WIN32_WINNT=0x0A00",
    "-DKMDF_VERSION_MAJOR=1", "-DKMDF_VERSION_MINOR=33",
    "-I", $SrcDir,
    "-I", $CommonInc,
    "-I", $IncKm,
    "-I", $IncCrt,
    "-I", $IncShWdk,
    "-I", $IncShSdk,
    "-I", $IncWdf
)

$cFile = Join-Path $SrcDir "mt6899batt.c"
$objFile = Join-Path $SrcDir "mt6899batt.obj"
$infFile = Join-Path $SrcDir "mt6899batt.inf"
$sysFile = Join-Path $PkgDir "mt6899batt.sys"
$pkgInf = Join-Path $PkgDir "mt6899batt.inf"

Write-Host "=== Compiling mt6899batt.c ===" -ForegroundColor Cyan
& $ClangCl @cflags "/Fo$objFile" $cFile
if ($LASTEXITCODE -ne 0) {
    throw "Compile failed for mt6899batt (exit $LASTEXITCODE)"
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
    "$LibKm\battc.lib",
    "$LibKm\wmilib.lib",
    "$LibKm\ntoskrnl.lib",
    "$LibKm\hal.lib",
    "$LibKm\libcntpr.lib",
    "$LibKm\BufferOverflowFastFailK.lib"
)

Write-Host "=== Linking mt6899batt.sys ===" -ForegroundColor Cyan
& $MsvcLink @linkArgs
if ($LASTEXITCODE -ne 0) {
    throw "Link failed for mt6899batt (exit $LASTEXITCODE)"
}

Copy-Item -LiteralPath $infFile -Destination $pkgInf -Force

Write-Host "=== Signing mt6899batt.sys ===" -ForegroundColor Cyan
& $SignTool sign /fd SHA256 /ph /f $Pfx /p $PfxPass $sysFile
if ($LASTEXITCODE -ne 0) {
    throw "SignTool failed for $sysFile (exit $LASTEXITCODE)"
}

Write-Host "=== Generating catalog for mt6899batt ===" -ForegroundColor Cyan
& $Inf2Cat "/driver:$PkgDir" "/os:10_GE_ARM64"
if ($LASTEXITCODE -ne 0) {
    throw "Inf2Cat failed for mt6899batt (exit $LASTEXITCODE)"
}

$catFile = Join-Path $PkgDir "mt6899batt.cat"
if (-not (Test-Path -LiteralPath $catFile)) {
    throw "Catalog missing: $catFile"
}

Write-Host "=== Signing mt6899batt.cat ===" -ForegroundColor Cyan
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
$shaSys = (Get-FileHash -LiteralPath $sysFile -Algorithm SHA256).Hash.ToLower()
Write-Host "[OK] mt6899batt : sys=$($fiSys.Length)B cat=$($fiCat.Length)B Machine=0xAA64 Thumb=$ExpectedThumb SHA256=$shaSys" -ForegroundColor Green

Write-Host "=== COFF Imports ===" -ForegroundColor Cyan
& $ReadObj --coff-imports $sysFile | Select-String "Name:|Symbol:"
