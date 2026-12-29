param(
    [Parameter(Mandatory=$true)][string]$GameDir,
    [ValidateSet("arm64ec", "x86")][string]$Arch = "arm64ec",
    [switch]$Remove
)

$ErrorActionPreference = "Stop"
$Base = "C:\ProgramData\MT6899GPU\dxvk\$Arch"
if (-not (Test-Path -LiteralPath $GameDir)) {
    throw "Game directory not found: $GameDir"
}

$Files = @("d3d11.dll", "dxgi.dll", "d3d10core.dll", "d3d9.dll", "dxvk.conf")
if ($Arch -eq "arm64ec") {
    $Files += "vulkan-1.dll"
}

if ($Remove) {
    foreach ($f in $Files) {
        $dst = Join-Path $GameDir $f
        if (Test-Path -LiteralPath $dst) {
            Remove-Item -LiteralPath $dst -Force
            Write-Host "Removed $dst"
        }
    }
    Write-Host "DXVK ($Arch) removed from $GameDir"
} else {
    foreach ($f in $Files) {
        $src = Join-Path $Base $f
        if (-not (Test-Path -LiteralPath $src)) {
            throw "Missing source file: $src"
        }
        Copy-Item -LiteralPath $src -Destination (Join-Path $GameDir $f) -Force
        Write-Host "Installed $f -> $GameDir"
    }
    Write-Host "DXVK ($Arch) installed into $GameDir"
}
