param(
    [string]$Serial = "",
    [string]$OutDir = "D:\RodinWin11Kit",
    [ValidateSet("auto", "tcp", "adb")]
    [string]$Transport = "adb"
)

$ErrorActionPreference = 'Stop'

function Convert-ToWslPath([string]$WinPath) {
    $full = [System.IO.Path]::GetFullPath($WinPath)
    $drive = $full.Substring(0, 1).ToLowerInvariant()
    $rest = $full.Substring(2).Replace('\', '/')
    return "/mnt/$drive$rest"
}

$scriptWsl = Convert-ToWslPath (Join-Path $PSScriptRoot "capture_rodin_wim.sh")
$outWsl = Convert-ToWslPath $OutDir

$wslArgs = @("bash", $scriptWsl, "--out", $outWsl, "--transport", $Transport)
if (-not [string]::IsNullOrWhiteSpace($Serial)) {
    if ($Serial -match ':') {
        & adb.exe connect $Serial 2>&1 | Out-Host
    }
    $wslArgs += @("--serial", $Serial)
}

& wsl.exe -e @wslArgs
if ($LASTEXITCODE -ne 0) {
    throw "Скрипт capture_rodin_wim.sh завершился с кодом ошибки $LASTEXITCODE"
}
