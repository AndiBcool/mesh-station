# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 AndiBcool (Mesh-Station)
<#
  Flasht Meshtastic (Slot app0) und MeshCore (Slot app1) auf das ESP32-S3-DevKitC-1 N16R8.

  WICHTIG: Nur mit angeschraubter LoRa-Antenne an der Cap flashen und einschalten!
  USB-Kabel an den Port "UART"/"COM" (CP2102) stecken.

  Beispiele:
    .\flash-dualboot.ps1 -Erase                      # Erstinstallation, Port wird automatisch gesucht: alles loeschen, beide Firmwares
    .\flash-dualboot.ps1 -Port COM5                   # beide Firmwares neu, Einstellungen bleiben
    .\flash-dualboot.ps1 -Port COM5 -Only MeshCore -MeshCoreEnv DevKitC_Cap1262_repeater
    .\flash-dualboot.ps1 -Port COM5 -Only Meshtastic

  Hinweis: -Only Meshtastic und der volle Flash setzen den Boot-Slot auf Meshtastic zurueck.
#>
param(
    [string]$Port,   # leer = automatisch suchen (CP2102 oder nativer ESP32-S3-USB)
    [ValidateSet('Both', 'Meshtastic', 'MeshCore')][string]$Only = 'Both',
    [ValidateSet('DevKitC_Cap1262_companion_radio_ble', 'DevKitC_Cap1262_companion_radio_usb',
                 'DevKitC_Cap1262_repeater', 'DevKitC_Cap1262_room_server')]
    [string]$MeshCoreEnv = 'DevKitC_Cap1262_room_server',   # Mesh-Station: Nachrichtenspeicher + Weiterleiter
    [switch]$Erase,
    [switch]$WithMeshtasticFs   # Meshtastic-Dateisystem neu schreiben (loescht Meshtastic-Einstellungen), bei -Erase automatisch
)
$ErrorActionPreference = 'Stop'

if (-not $Port) {
    # VID 10C4 = CP210x (UART-Port), VID 303A = Espressif (nativer USB-Port)
    $found = Get-CimInstance Win32_PnPEntity | Where-Object {
        $_.Name -match '\((COM\d+)\)' -and $_.DeviceID -match 'VID_(10C4|303A)'
    } | ForEach-Object { if ($_.Name -match '\((COM\d+)\)') { $matches[1] } }
    $found = @($found)
    if ($found.Count -eq 0) { throw 'Kein Board gefunden. USB-Kabel eingesteckt?' }
    if ($found.Count -gt 1) { throw "Mehrere Ports gefunden ($($found -join ', ')), bitte -Port angeben." }
    $Port = $found[0]
    Write-Host "Board gefunden an $Port"
}

$root = $PSScriptRoot
# esptool aus der PlatformIO-Installation (PLATFORMIO_CORE_DIR, sonst Standardordner im Benutzerprofil)
$pioDir = if ($env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR } elseif (Test-Path 'D:\pio') { 'D:\pio' } else { Join-Path $HOME '.platformio' }
$esptool = Join-Path $pioDir 'penv\Scripts\esptool.exe'
if (-not (Test-Path $esptool)) { throw "esptool nicht gefunden: $esptool (PlatformIO installiert? PLATFORMIO_CORE_DIR setzen)" }
$mtBuild = Join-Path $root 'firmware\.pio\build\esp32s3-devkitc-m5cap1262'
$mcBin = Join-Path $root "MeshCore-firmware\.pio\build\$MeshCoreEnv\firmware.bin"

$mtFactory = Get-ChildItem $mtBuild -Filter 'firmware-*.factory.bin' | Sort-Object LastWriteTime | Select-Object -Last 1
$mtFs = Get-ChildItem $mtBuild -Filter 'littlefs-*.bin' | Sort-Object LastWriteTime | Select-Object -Last 1

$common = @('--chip', 'esp32s3', '--port', $Port, '--baud', '921600')


$parts = @()
if ($Only -in 'Both', 'Meshtastic') {
    if (-not $mtFactory) { throw "Meshtastic-Build fehlt in $mtBuild" }
    # factory.bin = Bootloader 0x0 + Partitionstabelle 0x8000 + otadata 0xe000 + App 0x10000
    $parts += @('0x0', $mtFactory.FullName)
    if ($mtFs -and ($Erase -or $WithMeshtasticFs)) { $parts += @('0xd10000', $mtFs.FullName) }
}
if ($Only -in 'Both', 'MeshCore') {
    if (-not (Test-Path $mcBin)) { throw "MeshCore-Build fehlt: $mcBin" }
    $parts += @('0x610000', $mcBin)
}

Write-Host "Schreibe: $($parts -join ' ')"
# Loeschen und Schreiben in EINEM esptool-Aufruf: am nativen USB-Port meldet sich das Board
# nach jedem Reset neu an (evtl. andere COM-Nummer), ein zweiter Aufruf faende den Port nicht.
$eraseArg = @()
if ($Erase) { Write-Host 'Loesche den kompletten Flash und schreibe ...'; $eraseArg = @('--erase-all') }
& $esptool @common write_flash $eraseArg --flash_mode keep --flash_size keep @parts
if ($LASTEXITCODE -ne 0) { throw 'write_flash fehlgeschlagen' }
Write-Host 'Fertig. Nach dem Start 2 s blaue LED: BOOT 1 s halten = andere Firmware.'
