// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 AndiBcool (Mesh-Station)
#pragma once
// Dual-Boot Meshtastic <-> MeshCore fuer ESP32-S3-DevKitC-1 N16R8 + Cap LoRa-1262
//
// Beide Firmwares liegen in eigenen OTA-Slots (app0 / app1, siehe partitions_dualboot.csv).
// Direkt nach dem Start leuchtet die RGB-LED 2 Sekunden blau. Wird in dieser Zeit der
// BOOT-Taster gedrueckt und 1 Sekunde gehalten, wird die LED violett, der andere Slot als
// Boot-Partition gesetzt und neu gestartet. Ist im anderen Slot keine gueltige Firmware,
// blinkt die LED 3x rot und die aktuelle Firmware startet normal weiter.
//
// Hinweis: BOOT nicht schon beim Einschalten/Reset halten, sonst startet der ESP32 im
// Download-Modus. Erst loslassen, dann druecken, wenn die LED blau ist.
//
// Diese Datei ist identisch in der Meshtastic- und der MeshCore-Variante.

#include <Arduino.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_app_format.h>
#include <string.h>

#ifndef DUALBOOT_BUTTON_PIN
#define DUALBOOT_BUTTON_PIN 0
#endif
#ifndef DUALBOOT_WINDOW_MS
#define DUALBOOT_WINDOW_MS 2000
#endif
#ifndef DUALBOOT_HOLD_MS
#define DUALBOOT_HOLD_MS 1000
#endif

static inline void dualbootLed(uint8_t r, uint8_t g, uint8_t b)
{
#ifdef DUALBOOT_LED_PIN
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    rgbLedWrite(DUALBOOT_LED_PIN, r, g, b);
#else
    neopixelWrite(DUALBOOT_LED_PIN, r, g, b);
#endif
#endif
}

static inline void dualbootLedRelease()
{
#if defined(DUALBOOT_LED_PIN) && ESP_ARDUINO_VERSION_MAJOR >= 3
    // RMT-Kanal wieder freigeben, damit die Firmware die LED spaeter selbst ansteuern kann
    rmtDeinit(DUALBOOT_LED_PIN);
#endif
}

// Liefert den jeweils anderen App-Slot, wenn dort ein gueltiges Image liegt.
static inline const esp_partition_t *dualbootOtherSlot()
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *other = esp_ota_get_next_update_partition(running);
    if (other == NULL || other == running)
        return NULL;
    esp_app_desc_t desc;
    if (esp_ota_get_partition_description(other, &desc) != ESP_OK)
        return NULL;
    return other;
}

// Setzt den anderen Slot als Boot-Partition und startet neu. Kehrt nur bei Fehler zurueck.
static inline bool dualbootSwitchNow()
{
    const esp_partition_t *other = dualbootOtherSlot();
    if (other == NULL || esp_ota_set_boot_partition(other) != ESP_OK)
        return false;
    dualbootLed(40, 0, 40);
    delay(300);
    esp_restart();
    return true; // nicht erreicht
}

// ------------------------------------------------------------------ Update per WLAN
// Schreibt eine firmware.bin in den jeweils ANDEREN Slot (die laufende Firmware bleibt unangetastet).
// Die Datei wird vor dem ersten Schreiben geprueft: ESP32-S3-App-Image, und es muss die passende
// Firmware sein (Meshtastic-Images heissen "firmware", MeshCore-Images "arduino-lib-builder").
// Eine factory.bin (Bootloader + Tabelle + App) wird abgelehnt.

#define DUALBOOT_OTA_HEAD (sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t))

struct DualbootOta {
    esp_ota_handle_t handle = 0;
    const esp_partition_t *part = nullptr;
    bool started = false;
    bool ok = false;
    size_t written = 0;
    size_t headLen = 0;
    uint8_t head[DUALBOOT_OTA_HEAD];
    char version[33] = "";
    char err[200] = "";
};

// Nach einem Fehler den Slotanfang loeschen, damit der halbe Inhalt nicht als Firmware gilt
static inline void dualbootOtaInvalidate(DualbootOta &o)
{
    if (o.started)
        esp_ota_abort(o.handle);
    if (o.part && o.written)
        esp_partition_erase_range(o.part, 0, 4096);
    o.started = false;
}

static inline bool dualbootImageIsMeshtastic(const esp_app_desc_t &d)
{
    return strncmp(d.project_name, "firmware", sizeof(d.project_name)) == 0;
}

static inline bool dualbootOtaStart(DualbootOta &o, bool wantMeshtastic)
{
    const esp_image_header_t *ih = (const esp_image_header_t *)o.head;
    esp_app_desc_t desc;
    memcpy(&desc, o.head + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t), sizeof(desc));
    if (ih->magic != ESP_IMAGE_HEADER_MAGIC) {
        snprintf(o.err, sizeof(o.err), "Keine ESP32-Firmware (.bin) | Not an ESP32 firmware (.bin)");
    } else if (ih->chip_id != ESP_CHIP_ID_ESP32S3) {
        snprintf(o.err, sizeof(o.err), "Firmware ist nicht für den ESP32-S3 | Firmware is not for the ESP32-S3");
    } else if (desc.magic_word != ESP_APP_DESC_MAGIC_WORD) {
        snprintf(o.err, sizeof(o.err), "Keine App-Datei: bitte die update.bin nehmen, nicht factory.bin | Not an app image: use the update.bin, not factory.bin");
    } else if (dualbootImageIsMeshtastic(desc) != wantMeshtastic) {
        snprintf(o.err, sizeof(o.err), "Falsche Firmware: hier gehört eine %s-Datei hinein | Wrong firmware: a %s file belongs here",
                 wantMeshtastic ? "Meshtastic" : "MeshCore", wantMeshtastic ? "Meshtastic" : "MeshCore");
    }
    if (o.err[0])
        return false;
    strncpy(o.version, desc.version, sizeof(o.version) - 1);

    const esp_partition_t *running = esp_ota_get_running_partition();
    o.part = esp_ota_get_next_update_partition(running);
    if (o.part == NULL || o.part == running) {
        snprintf(o.err, sizeof(o.err), "Kein zweiter Firmware-Slot | No second firmware slot");
        return false;
    }
    esp_err_t e = esp_ota_begin(o.part, OTA_WITH_SEQUENTIAL_WRITES, &o.handle);
    if (e != ESP_OK) {
        snprintf(o.err, sizeof(o.err), "esp_ota_begin: %s", esp_err_to_name(e));
        return false;
    }
    o.started = true;
    return true;
}

// Daten anhaengen. false = Fehler (o.err gesetzt); weitere Aufrufe werden dann ignoriert.
static inline bool dualbootOtaWrite(DualbootOta &o, const uint8_t *data, size_t len, bool wantMeshtastic)
{
    if (o.err[0])
        return false;
    if (!o.started) {
        size_t n = min(len, DUALBOOT_OTA_HEAD - o.headLen);
        memcpy(o.head + o.headLen, data, n);
        o.headLen += n;
        data += n;
        len -= n;
        if (o.headLen < DUALBOOT_OTA_HEAD)
            return true;
        if (!dualbootOtaStart(o, wantMeshtastic))
            return false;
        esp_err_t e = esp_ota_write(o.handle, o.head, o.headLen);
        if (e != ESP_OK) {
            snprintf(o.err, sizeof(o.err), "Schreibfehler: %s | Write error: %s", esp_err_to_name(e), esp_err_to_name(e));
            return false;
        }
        o.written = o.headLen;
    }
    if (len) {
        esp_err_t e = esp_ota_write(o.handle, data, len);
        if (e != ESP_OK) {
            snprintf(o.err, sizeof(o.err), "Schreibfehler: %s | Write error: %s", esp_err_to_name(e), esp_err_to_name(e));
            return false;
        }
        o.written += len;
    }
    return true;
}

// Abschliessen und Image pruefen (Pruefsumme). true = andere Firmware fertig geschrieben.
static inline bool dualbootOtaEnd(DualbootOta &o)
{
    if (!o.err[0] && !o.started)
        snprintf(o.err, sizeof(o.err), "Datei zu klein oder leer | File too small or empty");
    if (o.err[0]) {
        dualbootOtaInvalidate(o);
        return false;
    }
    esp_err_t e = esp_ota_end(o.handle);
    o.started = false;
    if (e != ESP_OK) {
        snprintf(o.err, sizeof(o.err), "Image ungültig (%s), bitte erneut hochladen | Invalid image (%s), please upload again", esp_err_to_name(e),
                 esp_err_to_name(e));
        if (o.part)
            esp_partition_erase_range(o.part, 0, 4096);
        return false;
    }
    o.ok = true;
    return true;
}

static inline void dualbootOtaAbort(DualbootOta &o)
{
    dualbootOtaInvalidate(o);
    if (!o.err[0])
        snprintf(o.err, sizeof(o.err), "Upload abgebrochen | Upload aborted");
}

// JSON mit beiden Slots, fuer die Webseiten: {"running":{...},"other":{...}}
static inline void dualbootInfoJson(char *out, size_t n)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *other = esp_ota_get_next_update_partition(running);
    esp_app_desc_t r, o;
    bool hasR = esp_ota_get_partition_description(running, &r) == ESP_OK;
    bool hasO = other && other != running && esp_ota_get_partition_description(other, &o) == ESP_OK;
    int len = snprintf(out, n, "{\"running\":{\"slot\":\"%s\",\"fw\":\"%s\",\"version\":\"%s\",\"built\":\"%s %s\"}",
                       running->label, hasR && dualbootImageIsMeshtastic(r) ? "Meshtastic" : "MeshCore",
                       hasR ? r.version : "", hasR ? r.date : "", hasR ? r.time : "");
    if (hasO)
        snprintf(out + len, n - len, ",\"other\":{\"slot\":\"%s\",\"fw\":\"%s\",\"version\":\"%s\",\"built\":\"%s %s\"}}",
                 other->label, dualbootImageIsMeshtastic(o) ? "Meshtastic" : "MeshCore", o.version, o.date, o.time);
    else
        snprintf(out + len, n - len, ",\"other\":null}");
}

static inline void dualbootStartupCheck()
{
    pinMode(DUALBOOT_BUTTON_PIN, INPUT_PULLUP);
    dualbootLed(0, 0, 40);

    uint32_t start = millis();
    uint32_t pressedSince = 0;
    bool doSwitch = false;
    while (millis() - start < DUALBOOT_WINDOW_MS || pressedSince != 0) {
        bool pressed = digitalRead(DUALBOOT_BUTTON_PIN) == LOW;
        if (pressed) {
            if (pressedSince == 0)
                pressedSince = millis();
            else if (millis() - pressedSince >= DUALBOOT_HOLD_MS) {
                doSwitch = true;
                break;
            }
        } else {
            pressedSince = 0;
        }
        delay(10);
    }

    if (doSwitch) {
        // warten bis losgelassen, damit die andere Firmware den Druck nicht sieht
        dualbootLed(40, 0, 40);
        while (digitalRead(DUALBOOT_BUTTON_PIN) == LOW)
            delay(10);
        if (!dualbootSwitchNow()) {
            for (int i = 0; i < 3; i++) {
                dualbootLed(40, 0, 0);
                delay(200);
                dualbootLed(0, 0, 0);
                delay(200);
            }
        }
    }
    dualbootLed(0, 0, 0);
    dualbootLedRelease();
}
