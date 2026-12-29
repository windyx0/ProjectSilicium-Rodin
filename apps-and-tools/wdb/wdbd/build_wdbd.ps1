$ErrorActionPreference = "Stop"

$Gcc = "D:\llvm-mingw\bin\aarch64-w64-mingw32-gcc.exe"
$Src = "D:\Downloads\ProjectSilicium\wdb\wdbd\wdbd.c"
$Out = "D:\Downloads\ProjectSilicium\wdb\wdbd\wdbd.exe"
$Inc1 = "D:\Downloads\ProjectSilicium\wdb\common"
$Inc2 = "D:\Downloads\ProjectSilicium\Drivers\mt6899wdb"

Write-Host "=== Compiling wdbd.exe (ARM64) ===" -ForegroundColor Cyan
& $Gcc -O2 -Wall -municode -DUNICODE -D_UNICODE -I $Inc1 -I $Inc2 $Src -o $Out `
    -ladvapi32 -luser32 -lgdi32 -lbcrypt -lwtsapi32
if ($LASTEXITCODE -ne 0) { throw "wdbd compile failed ($LASTEXITCODE)" }

$bytes = [System.IO.File]::ReadAllBytes($Out)
$peOff = [BitConverter]::ToInt32($bytes, 0x3C)
$mach  = [BitConverter]::ToUInt16($bytes, $peOff + 4)
if ($mach -ne 0xAA64) { throw "Unexpected PE Machine=0x$($mach.ToString('X4'))" }

$fi = Get-Item -LiteralPath $Out
Write-Host "[OK] wdbd.exe : $($fi.Length)B Machine=0xAA64" -ForegroundColor Green
