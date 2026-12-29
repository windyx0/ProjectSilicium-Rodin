$ErrorActionPreference = "Stop"

$Name = "mt6899wdb"
$SrcDir = "(Split-Path -Parent $PSScriptRoot)\$Name"
$PkgDir = "(Split-Path -Parent $PSScriptRoot)\Package\$Name"
$CommonInc = "(Split-Path -Parent $PSScriptRoot)\common"
$ClangCl = "C:\Program Files\LLVM\bin\clang-cl.exe"
$MsvcLink = "D:\Visual Studio\VC\Tools\MSVC\14.52.36615\bin\Hostx64\x64\link.exe"
$Inf2Cat = "D:\WDK_26100\Windows Kits\10\bin\10.0.26100.0\x86\Inf2Cat.exe"
$SignTool = "D:\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe"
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

if (-not (Test-Path -LiteralPath "Cert:\CurrentUser\My\$ExpectedThumb")) {
    throw "Test-signing cert not found in CurrentUser\My: $ExpectedThumb"
}

if (Test-Path -LiteralPath $PkgDir) {
    Remove-Item -LiteralPath $PkgDir -Recurse -Force
}
New-Item -ItemType Directory -Path $PkgDir -Force | Out-Null

$cFile   = Join-Path $SrcDir "$Name.c"
$infFile = Join-Path $SrcDir "$Name.inf"
$objFile = Join-Path $SrcDir "$Name.obj"
$sysFile = Join-Path $PkgDir "$Name.sys"
$pkgInf  = Join-Path $PkgDir "$Name.inf"

$cflags = @(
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
    "-I", $SrcDir, "-I", $CommonInc, "-I", $IncKm, "-I", $IncCrt, "-I", $IncShWdk, "-I", $IncShSdk, "-I", $IncWdf
)

Write-Host "=== Compiling $Name.c ===" -ForegroundColor Cyan
& $ClangCl @cflags "/Fo$objFile" $cFile
if ($LASTEXITCODE -ne 0) { throw "Compile failed for $Name (exit $LASTEXITCODE)" }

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
    "$LibKm\ntoskrnl.lib",
    "$LibKm\hal.lib",
    "$LibKm\libcntpr.lib",
    "$LibKm\BufferOverflowFastFailK.lib"
)

Write-Host "=== Linking $Name.sys ===" -ForegroundColor Cyan
& $MsvcLink @linkArgs
if ($LASTEXITCODE -ne 0) { throw "Link failed for $Name (exit $LASTEXITCODE)" }

Copy-Item -LiteralPath $infFile -Destination $pkgInf -Force

Write-Host "=== Signing $Name.sys ===" -ForegroundColor Cyan
& $SignTool sign /fd SHA256 /ph /sha1 $ExpectedThumb $sysFile
if ($LASTEXITCODE -ne 0) { throw "SignTool failed for $sysFile (exit $LASTEXITCODE)" }

Write-Host "=== Generating catalog for $Name ===" -ForegroundColor Cyan
& $Inf2Cat "/driver:$PkgDir" "/os:10_GE_ARM64"
if ($LASTEXITCODE -ne 0) { throw "Inf2Cat failed for $Name (exit $LASTEXITCODE)" }

$catFile = Join-Path $PkgDir "$Name.cat"
if (-not (Test-Path -LiteralPath $catFile)) { throw "Catalog missing: $catFile" }

Write-Host "=== Signing $Name.cat ===" -ForegroundColor Cyan
& $SignTool sign /fd SHA256 /sha1 $ExpectedThumb $catFile
if ($LASTEXITCODE -ne 0) { throw "SignTool failed for $catFile (exit $LASTEXITCODE)" }

$peBytes = [System.IO.File]::ReadAllBytes($sysFile)
$peOff = [BitConverter]::ToInt32($peBytes, 0x3C)
$mach = [BitConverter]::ToUInt16($peBytes, $peOff + 4)
if ($mach -ne 0xAA64) { throw "$sysFile unexpected PE Machine=0x$($mach.ToString('X4'))" }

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
Write-Host "[OK] $Name : sys=$($fiSys.Length)B cat=$($fiCat.Length)B Machine=0xAA64 Thumb=$ExpectedThumb" -ForegroundColor Green
