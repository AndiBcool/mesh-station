# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 AndiBcool (Mesh-Station)
<#
  Traegt WLAN-Zugangsdaten in die Mesh-Station (Meshtastic) ein.
  Voraussetzung: Station laeuft in Meshtastic, USB-Kabel steckt im UART-Port (CP2102).
  Start:  powershell -NoExit -ExecutionPolicy Bypass -File .\wlan-einrichten.ps1
  Fehler landen in wlan-einrichten.log (ohne Passwort).
#>
$log = Join-Path $PSScriptRoot 'wlan-einrichten.log'
function Write-Log($msg) { Add-Content -Path $log -Value ("{0}  {1}" -f (Get-Date -Format 'HH:mm:ss'), $msg) }
Set-Content -Path $log -Value "WLAN-Einrichtung $(Get-Date)"

try {
    $cli = Join-Path $PSScriptRoot 'tools\meshtastic-cli\Scripts\meshtastic.exe'
    if (-not (Test-Path $cli)) { throw "meshtastic.exe nicht gefunden: $cli" }
    Write-Log "CLI: $cli"

    Write-Host ''
    Write-Host '=== Mesh-Station: WLAN einrichten ===' -ForegroundColor Cyan
    Write-Host 'Die Station braucht ein 2,4-GHz-WLAN (5 GHz geht nicht).'
    Write-Host ''

    # UART-Port (CP2102, VID 10C4) suchen
    $port = $null
    foreach ($d in (Get-CimInstance Win32_PnPEntity)) {
        if ($d.DeviceID -match 'VID_10C4' -and $d.Name -match '\((COM\d+)\)') { $port = $matches[1]; break }
    }
    if (-not $port) { throw 'Kein UART-Port gefunden. Kabel in den UART-Port stecken (nicht USB).' }
    Write-Host "Station gefunden an $port" -ForegroundColor Green
    Write-Log "Port: $port"
    Write-Host ''

    $ssid = Read-Host 'WLAN-Name (SSID)'
    $sec = Read-Host 'WLAN-Passwort' -AsSecureString
    $bstr = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($sec)
    $psk = [Runtime.InteropServices.Marshal]::PtrToStringBSTR($bstr)
    [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($bstr)
    Write-Log ("SSID-Laenge {0}, Passwort-Laenge {1}" -f $ssid.Length, $psk.Length)
    if (-not $ssid) { throw 'Kein WLAN-Name eingegeben.' }
    if ($psk.Length -lt 8) { throw 'Das WLAN-Passwort muss mindestens 8 Zeichen haben.' }

    Write-Host ''
    Write-Host 'Uebertrage an die Station (dauert etwa 10-20 s) ...'
    $ErrorActionPreference = 'Continue'
    $out = & $cli --port $port --set network.wifi_enabled true --set network.wifi_ssid "$ssid" --set network.wifi_psk "$psk" 2>&1 | ForEach-Object { "$_" }
    $rc = $LASTEXITCODE
    # Ausgabe ohne Passwort zeigen und protokollieren
    foreach ($line in $out) {
        $safe = $line.Replace($psk, '********')
        Write-Host "  $safe"
        Write-Log "CLI: $safe"
    }
    $psk = $null
    Write-Log "Exitcode: $rc"

    Write-Host ''
    if ($rc -eq 0) {
        Write-Host 'Fertig. Die Station startet neu und verbindet sich mit dem WLAN.' -ForegroundColor Green
        Write-Host 'Bluetooth ist ab jetzt aus, die App verbindet sich per WLAN.'
    } else {
        Write-Host "Fehler (Code $rc), siehe Ausgabe oben." -ForegroundColor Red
    }
} catch {
    Write-Host ''
    Write-Host "FEHLER: $($_.Exception.Message)" -ForegroundColor Red
    Write-Log "FEHLER: $($_.Exception.Message)"
} finally {
    Write-Host ''
    Read-Host 'Enter zum Schliessen'
}
