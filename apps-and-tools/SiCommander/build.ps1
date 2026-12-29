$ErrorActionPreference = 'Stop'

$env:JAVA_HOME = 'C:\Program Files\Microsoft\jdk-17.0.20.8-hotspot'
$env:ANDROID_HOME = 'D:\Android\SDK'
$env:PATH = "$env:JAVA_HOME\bin;$env:PATH"

$gradle = '<USER_HOME>\.gradle\wrapper\dists\gradle-8.9-bin\90cnw93cvbtalezasaz0blq0a\gradle-8.9\bin\gradle.bat'
if (-not (Test-Path $gradle)) {
    throw "Cached Gradle 8.9 not found at $gradle"
}

Push-Location $PSScriptRoot
try {
    & $gradle testDebugUnitTest assembleDebug --no-daemon
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }

    $apkSrc = Join-Path $PSScriptRoot 'app\build\outputs\apk\debug\app-debug.apk'
    $apkDst = 'D:\Downloads\ProjectSilicium\SiCommander-debug.apk'
    Copy-Item -Path $apkSrc -Destination $apkDst -Force
    Write-Host "Copied APK to $apkDst"
} finally {
    Pop-Location
}
