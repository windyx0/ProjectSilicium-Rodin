# Безопасность, сертификаты подписи и проприетарные блобы

## Что намеренно исключено из Git-репозитория

Для безопасной публичной публикации на GitHub из этой папки исключены:
1. **Приватные ключи и сертификаты**: `*.pfx`, `*.pvk`, `*.key`, `*.pem`, `*.cer`, `*.jks`, `*.keystore`.
2. **Уникальные для конкретного устройства данные / NVRAM / калибровки**: `mt6899wifi_nvram.bin`, серийный номер устройства, локальные LAN IP, значения `oled_wp`/`oled_lhbm` в `cmdline.txt`.
3. **Проприетарные firmware-блобы**: `mali_csffw.bin`, образы разделов (`*.img`, `*.wim`), `*.apk`, архивы с бинарниками (`*.zip`, `*.wcp`, `*.7z`).
4. **Скомпилированные артефакты и кеши**: `*.sys`, `*.cat`, `*.exe`, `*.dll`, `*.so`, `*.obj`, `*.o`, `*.pdb`, `wsl_bin/`, `build/`, `dist/`, `.gradle/`.
5. **Сырые приватные диагностические логи**: `rodin-boot-*.txt`, `console-ramoops*`, `recovery_dmesg*`.

## Как создать собственный тестовый сертификат (Windows PowerShell)

```powershell
$cert = New-SelfSignedCertificate -Type CodeSigningCert `
  -Subject "CN=RodinTestSigning" `
  -KeyUsage DigitalSignature `
  -KeyExportPolicy Exportable `
  -NotAfter (Get-Date).AddYears(5) `
  -CertStoreLocation "Cert:\CurrentUser\My"

$pwd = ConvertTo-SecureString -String "<YOUR_PASSWORD>" -Force -AsPlainText
Export-PfxCertificate -Cert $cert -FilePath ".\rodin_test.pfx" -Password $pwd
Export-Certificate -Cert $cert -FilePath ".\rodin_test.cer"

# Передайте скриптам drivers\scripts\build_*.ps1:
$env:RODIN_DRIVER_PFX = (Resolve-Path ".\rodin_test.pfx").Path
$env:RODIN_DRIVER_PFX_PASS = "<YOUR_PASSWORD>"
$env:RODIN_DRIVER_THUMBPRINT = $cert.Thumbprint
```

На целевом устройстве с включённым Test Signing установите `rodin_test.cer` в хранилища `Root` и `TrustedPublisher`.

## Извлечение firmware со своего устройства

Файлы `mali_csffw.bin` и Wi-Fi NVRAM являются проприетарными компонентами производителя и должны извлекаться владельцем устройства напрямую со своего Android-раздела (`/vendor/firmware/`, `/odm/firmware/`). Никогда не публикуйте личный `nvram`/`nvdata`/`persist` в открытый доступ.
