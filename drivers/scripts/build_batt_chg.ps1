$ErrorActionPreference = "Stop"

$Root = "(Split-Path -Parent $PSScriptRoot)"
$PkgRoot = Join-Path $Root "Package"
$CommonInc = Join-Path $Root "common"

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
$IncUcmUcsi = "$IncKm\UcmUcsi\1.0"

$LibKm = "$Wdk\Lib\10.0.26100.0\km\arm64"
$LibWdf = "$Wdk\Lib\wdf\kmdf\arm64\1.33"

$CommonCFlags = @(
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
    "-I", $CommonInc,
    "-I", $IncKm,
    "-I", $IncCrt,
    "-I", $IncShWdk,
    "-I", $IncShSdk,
    "-I", $IncWdf
)

$Targets = @(
    @{
        Name = "mt6899batt"
        ExtraCFlags = @("-I", (Join-Path $Root "mt6899batt"))
        ExtraLibs = @(
            "$LibWdf\WdfDriverEntry.lib",
            "$LibWdf\WdfLdr.lib",
            "$LibKm\battc.lib",
            "$LibKm\wmilib.lib"
        )
    },
    @{
        Name = "mt6899chg"
        ExtraCFlags = @("-I", $IncUcmUcsi)
        ExtraLibs = @(
            "$LibWdf\WdfDriverEntry.lib",
            "$LibWdf\WdfLdr.lib",
            "$LibKm\UcmUcsi\1.0\UcmUcsiCxStub.lib"
        )
    }
)

foreach ($t in $Targets) {
    $name = $t.Name
    $srcDir = Join-Path $Root $name
    $pkgDir = Join-Path $PkgRoot $name
    if (Test-Path -LiteralPath $pkgDir) {
        Remove-Item -LiteralPath $pkgDir -Recurse -Force
    }
    New-Item -ItemType Directory -Path $pkgDir -Force | Out-Null

    $cFile = Join-Path $srcDir "$name.c"
    $objFile = Join-Path $srcDir "$name.obj"
    $infFile = Join-Path $srcDir "$name.inf"
    $sysFile = Join-Path $pkgDir "$name.sys"
    $pkgInf = Join-Path $pkgDir "$name.inf"
    $catFile = Join-Path $pkgDir "$name.cat"

    $cflags = $CommonCFlags + $t.ExtraCFlags

    Write-Host "=== Compiling $name.c ===" -ForegroundColor Cyan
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
        "/ENTRY:FxDriverEntry",
        "/OUT:$sysFile",
        $objFile
    ) + $t.ExtraLibs + @(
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
    & $SignTool sign /fd SHA256 /ph /f $Pfx /p $PfxPass /sha1 $ExpectedThumb /ac $RootCer $sysFile
    if ($LASTEXITCODE -ne 0) {
        throw "SignTool failed for $sysFile (exit $LASTEXITCODE)"
    }

    Write-Host "=== Generating catalog for $name ===" -ForegroundColor Cyan
    & $Inf2Cat "/driver:$pkgDir" "/os:10_GE_ARM64"
    if ($LASTEXITCODE -ne 0) {
        throw "Inf2Cat failed for $name (exit $LASTEXITCODE)"
    }
    if (-not (Test-Path -LiteralPath $catFile)) {
        throw "Catalog missing: $catFile"
    }

    Write-Host "=== Signing $name.cat ===" -ForegroundColor Cyan
    & $SignTool sign /fd SHA256 /f $Pfx /p $PfxPass /sha1 $ExpectedThumb /ac $RootCer $catFile
    if ($LASTEXITCODE -ne 0) {
        throw "SignTool failed for $catFile (exit $LASTEXITCODE)"
    }

    # Verify PE Machine=0xAA64 & Authenticode thumbprint
    $peBytes = [System.IO.File]::ReadAllBytes($sysFile)
    $peOff = [BitConverter]::ToInt32($peBytes, 0x3C)
    $mach = [BitConverter]::ToUInt16($peBytes, $peOff + 4)
    if ($mach -ne 0xAA64) {
        throw "$sysFile unexpected PE Machine=0x$($mach.ToString('X4'))"
    }
    $sigSys = Get-AuthenticodeSignature -LiteralPath $sysFile
    $sigCat = Get-AuthenticodeSignature -LiteralPath $catFile
    if ($sigSys.Status -eq "HashMismatch" -or $sigSys.SignerCertificate.Thumbprint -ne $ExpectedThumb) {
        throw "$sysFile signature verify failed ($($sigSys.Status), thumb=$($sigSys.SignerCertificate.Thumbprint))"
    }
    if ($sigCat.Status -eq "HashMismatch" -or $sigCat.SignerCertificate.Thumbprint -ne $ExpectedThumb) {
        throw "$catFile signature verify failed ($($sigCat.Status), thumb=$($sigCat.SignerCertificate.Thumbprint))"
    }

    $fiSys = Get-Item -LiteralPath $sysFile
    $fiCat = Get-Item -LiteralPath $catFile
    $shaSys = (Get-FileHash -LiteralPath $sysFile -Algorithm SHA256).Hash.ToLower()
    Write-Host "[OK] $name : sys=$($fiSys.Length)B cat=$($fiCat.Length)B Machine=0xAA64 Thumb=$ExpectedThumb SHA256=$shaSys" -ForegroundColor Green

    Write-Host "=== COFF Imports ($name) ===" -ForegroundColor Cyan
    & $ReadObj --coff-imports $sysFile | Select-String "Name:|Symbol:"
}
