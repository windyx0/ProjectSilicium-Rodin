$ErrorActionPreference = 'Stop'

$clang = 'D:\Android\SDK\ndk\26.3.11579264\toolchains\llvm\prebuilt\windows-x86_64\bin\aarch64-linux-android29-clang++.cmd'
if (-not (Test-Path $clang)) {
    throw "NDK clang++ not found at $clang"
}

$root = $PSScriptRoot
$buildDir = Join-Path $root 'build'
New-Item -ItemType Directory -Force -Path $buildDir | Out-Null

$outBin = Join-Path $buildDir 'sipart'
$srcs = @(
    (Join-Path $root 'src\gpt.cpp'),
    (Join-Path $root 'src\planner.cpp'),
    (Join-Path $root 'src\relocator.cpp'),
    (Join-Path $root 'src\main.cpp')
)

Write-Host "[1/3] Compiling static ARM64 binary: $outBin"
& $clang -std=c++17 -O2 -fno-exceptions -fno-rtti -static -s -Wall -Wextra @srcs -o $outBin
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

Write-Host "[2/3] Verifying ELF64 AArch64 static binary"
python -c "
import struct
p = r'$outBin'
d = open(p, 'rb').read()
assert d[:4] == b'\x7fELF', 'Not ELF'
assert d[4] == 2, 'Not ELF64'
e_machine = struct.unpack_from('<H', d, 18)[0]
assert e_machine == 183, f'Not AArch64 ({e_machine})'
# Verify no PT_INTERP (type 3) program header
e_phoff = struct.unpack_from('<Q', d, 32)[0]
e_phentsize, e_phnum = struct.unpack_from('<HH', d, 54)
pt_types = [struct.unpack_from('<I', d, e_phoff + i * e_phentsize)[0] for i in range(e_phnum)]
assert 3 not in pt_types, 'Binary has PT_INTERP (not fully static!)'
print(f'STATIC_ELF64_AARCH64_OK size={len(d)} bytes phdrs={e_phnum}')
"
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

$rootBinCopy = 'D:\Downloads\ProjectSilicium\sipart_arm64'
Copy-Item -Path $outBin -Destination $rootBinCopy -Force

Write-Host "[3/3] Packaging OrangeFox flashable ZIP: D:\Downloads\ProjectSilicium\SiPart_OFOX.zip"
$zipOut = 'D:\Downloads\ProjectSilicium\SiPart_OFOX.zip'
$ubFile = Join-Path $root 'ofox\update-binary'
$packPy = Join-Path $root 'ofox\pack_zip.py'
python $packPy $outBin $ubFile $zipOut
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

Write-Host "Copied binary to $rootBinCopy"
Write-Host "Created OFOX ZIP at $zipOut"
