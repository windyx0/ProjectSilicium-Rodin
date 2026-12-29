$ErrorActionPreference = "Stop"

$Root = "D:\Downloads\ProjectSilicium\wdb"
$BinDir = Join-Path $Root "bin"

if (Test-Path -LiteralPath $BinDir) {
    Remove-Item -LiteralPath $BinDir -Recurse -Force
}
New-Item -ItemType Directory -Path $BinDir -Force | Out-Null

Write-Host "=== Publishing wdb.exe (CLI) ===" -ForegroundColor Cyan
dotnet publish (Join-Path $Root "wdb\wdb.csproj") -c Release -r win-x64 --self-contained false -o $BinDir
if ($LASTEXITCODE -ne 0) { throw "wdb publish failed ($LASTEXITCODE)" }

Write-Host "=== Publishing wdb-fm.exe (GUI) ===" -ForegroundColor Cyan
dotnet publish (Join-Path $Root "wdb-fm\wdb-fm.csproj") -c Release -r win-x64 --self-contained false -o $BinDir
if ($LASTEXITCODE -ne 0) { throw "wdb-fm publish failed ($LASTEXITCODE)" }

# Add bin dir to User PATH if not present
$userPath = [Environment]::GetEnvironmentVariable("Path", "User")
if (-not $userPath) { $userPath = "" }
$parts = $userPath -split ';' | Where-Object { $_ -ne '' }
if ($parts -notcontains $BinDir) {
    $newPath = ($parts + $BinDir) -join ';'
    [Environment]::SetEnvironmentVariable("Path", $newPath, "User")
    Write-Host "[+] Added $BinDir to User PATH" -ForegroundColor Green
} else {
    Write-Host "[=] $BinDir already in User PATH" -ForegroundColor DarkGray
}

Get-ChildItem -LiteralPath $BinDir -Filter "wdb*.exe" | Format-Table Name,Length,LastWriteTime -AutoSize
