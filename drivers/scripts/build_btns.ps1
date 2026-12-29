$ErrorActionPreference = "Stop"

$Root = "(Split-Path -Parent $PSScriptRoot)"
$PkgRoot = Join-Path $Root "Package"
$CommonInc = Join-Path $Root "common"
$SrcDir = Join-Path $Root "mt6899btns"
$PkgDir = Join-Path $PkgRoot "mt6899btns"

$ClangCl = "C:\Program Files\LLVM\bin\clang-cl.exe"
$MsvcLink = "D:\Visual Studio\VC\Tools\MSVC\14.52.36615\bin\Hostx64\x64\link.exe"
$Inf2Cat = "D:\WDK_26100\Windows Kits\10\bin\10.0.26100.0\x86\Inf2Cat.exe"
$SignTool = "D:\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe"
$ReadObj = "C:\Program Files\LLVM\bin\llvm-readobj.exe"

# Phone-trusted test signing chain (NEVER touch RODIN_DRIVER_PFX!)
$Pfx = $env:RODIN_DRIVER_PFX
$PfxPass = $env:RODIN_DRIVER_PFX_PASS
$RootCer = $env:RODIN_DRIVER_ROOT_CER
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

$CFile = Join-Path $SrcDir "mt6899btns.c"
$ObjFile = Join-Path $SrcDir "mt6899btns.obj"
$InfFile = Join-Path $SrcDir "mt6899btns.inf"
$SysFile = Join-Path $PkgDir "mt6899btns.sys"
$PkgInf = Join-Path $PkgDir "mt6899btns.inf"
$CatFile = Join-Path $PkgDir "mt6899btns.cat"

$CFlags = @(
    "--target=aarch64-pc-windows-msvc",
    "/kernel", "/c", "/O2", "/Zi", "/guard:cf",
    "/TC",
    "-Wno-invalid-token-paste",
    "-Wno-nonportable-include-path",
    "-Wno-pragma-pack",
    "-Wno-ignored-attributes",
    "-Wno-ignored-pragma-intrinsic",
    "-Wno-microsoft-enum-forward-reference",
    "-Wno-switch",
    "-Wno-visibility",
    "-Wno-deprecated-declarations",
    "-Wno-unused-function",
    "-Wno-unused-variable",
    "-D_ARM64_", "-D_WIN64", "-D_KERNEL_MODE",
    "-DNTDDI_VERSION=0x0A000010", "-DWINVER=0x0A00", "-D_WIN32_WINNT=0x0A00",
    "-DKMDF_VERSION_MAJOR=1", "-DKMDF_VERSION_MINOR=33",
    '-DWDF_TYPE_DEFAULT_SECTION_NAME=\".rdata\"',
    "-I", $SrcDir,
    "-I", $CommonInc,
    "-I", $IncKm,
    "-I", $IncCrt,
    "-I", $IncShWdk,
    "-I", $IncShSdk,
    "-I", $IncWdf
)

Write-Host "=== Compiling mt6899btns.c ===" -ForegroundColor Cyan
& $ClangCl @CFlags "/Fo$ObjFile" $CFile
if ($LASTEXITCODE -ne 0) {
    throw "Compile failed for mt6899btns (exit $LASTEXITCODE)"
}

$LinkArgs = @(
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
    "/OUT:$SysFile",
    $ObjFile,
    "$LibWdf\WdfDriverEntry.lib",
    "$LibWdf\WdfLdr.lib",
    "$LibKm\vhfkm.lib",
    "$LibKm\ntoskrnl.lib",
    "$LibKm\hal.lib",
    "$LibKm\libcntpr.lib",
    "$LibKm\BufferOverflowFastFailK.lib"
)

Write-Host "=== Linking mt6899btns.sys ===" -ForegroundColor Cyan
& $MsvcLink @LinkArgs
if ($LASTEXITCODE -ne 0) {
    throw "Link failed for mt6899btns (exit $LASTEXITCODE)"
}

Copy-Item -LiteralPath $InfFile -Destination $PkgInf -Force

Write-Host "=== Signing mt6899btns.sys ===" -ForegroundColor Cyan
& $SignTool sign /fd SHA256 /ph /f $Pfx /p $PfxPass /sha1 $ExpectedThumb /ac $RootCer $SysFile
if ($LASTEXITCODE -ne 0) {
    throw "SignTool failed for $SysFile (exit $LASTEXITCODE)"
}

Write-Host "=== Generating catalog for mt6899btns ===" -ForegroundColor Cyan
& $Inf2Cat "/driver:$PkgDir" "/os:10_GE_ARM64"
if ($LASTEXITCODE -ne 0) {
    throw "Inf2Cat failed for mt6899btns (exit $LASTEXITCODE)"
}
if (-not (Test-Path -LiteralPath $CatFile)) {
    throw "Catalog missing: $CatFile"
}

Write-Host "=== Signing mt6899btns.cat ===" -ForegroundColor Cyan
& $SignTool sign /fd SHA256 /f $Pfx /p $PfxPass /sha1 $ExpectedThumb /ac $RootCer $CatFile
if ($LASTEXITCODE -ne 0) {
    throw "SignTool failed for $CatFile (exit $LASTEXITCODE)"
}

$peBytes = [System.IO.File]::ReadAllBytes($SysFile)
$peOff = [BitConverter]::ToInt32($peBytes, 0x3C)
$mach = [BitConverter]::ToUInt16($peBytes, $peOff + 4)
if ($mach -ne 0xAA64) {
    throw "$SysFile unexpected PE Machine=0x$($mach.ToString('X4'))"
}
$sigSys = Get-AuthenticodeSignature -LiteralPath $SysFile
$sigCat = Get-AuthenticodeSignature -LiteralPath $CatFile
if ($sigSys.Status -eq "HashMismatch" -or $sigSys.SignerCertificate.Thumbprint -ne $ExpectedThumb) {
    throw "$SysFile signature verify failed ($($sigSys.Status), thumb=$($sigSys.SignerCertificate.Thumbprint))"
}
if ($sigCat.Status -eq "HashMismatch" -or $sigCat.SignerCertificate.Thumbprint -ne $ExpectedThumb) {
    throw "$CatFile signature verify failed ($($sigCat.Status), thumb=$($sigCat.SignerCertificate.Thumbprint))"
}

$fiSys = Get-Item -LiteralPath $SysFile
$fiCat = Get-Item -LiteralPath $CatFile
$shaSys = (Get-FileHash -LiteralPath $SysFile -Algorithm SHA256).Hash.ToLower()
Write-Host "[OK] mt6899btns : sys=$($fiSys.Length)B cat=$($fiCat.Length)B Machine=0xAA64 Thumb=$ExpectedThumb SHA256=$shaSys" -ForegroundColor Green

Write-Host "=== COFF Imports (mt6899btns) ===" -ForegroundColor Cyan
& $ReadObj --coff-imports $SysFile | Select-String "Name:|Symbol:"
