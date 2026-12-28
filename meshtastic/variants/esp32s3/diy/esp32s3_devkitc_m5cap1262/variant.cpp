// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 AndiBcool (Mesh-Station)
// Based on the Meshtastic firmware, Copyright (c) Meshtastic contributors (GPL-3.0)
// ESP32-S3-DevKitC-1 + M5Stack Cap LoRa-1262
// Die Cap schaltet ihren HF-Antennenschalter (FM8625H) ueber Ausgang P0 eines
// PI4IOE5V6408 I/O-Expanders (I2C 0x43). Ohne P0=HIGH kein Senden/Empfangen.
// Logik uebernommen aus variants/esp32s3/m5stack_cardputer_adv/variant.cpp.
#include "configuration.h"

#ifdef ESP32S3_DEVKITC_M5CAP1262

#include <Preferences.h>
#include <Wire.h>

#include "DualBoot.h"
#include "MeshStationUpdate.h"
#include "concurrency/OSThread.h"
#include "main.h"
#include "mesh/NodeDB.h"

// Mesh-Station: Beim allerersten Start (bzw. nach "-Erase") wird die Station einmalig als
// Weiterleiter (ROUTER_LATE) mit Store-&-Forward-Server und Region EU_868 eingerichtet.
// Danach gelten die Einstellungen aus der App; dieser Block greift nicht wieder ein.
// Hinweis: Der Meshtastic-Hook variantDefaultModuleConfig() hilft hier nicht, weil
// installDefaultModuleConfig() danach die Modul-Config per memset wieder loescht.
#define MESHSTATION_NVS_NS "meshstation"
#define MESHSTATION_PROFILE_VER 1

static void meshStationProvisionOnce()
{
    Preferences prefs;
    if (!prefs.begin(MESHSTATION_NVS_NS, false))
        return;
    uint8_t done = prefs.getUChar("profile", 0);
    if (done >= MESHSTATION_PROFILE_VER) {
        prefs.end();
        return;
    }

    LOG_INFO("Mesh-Station: Erstes Einrichten (ROUTER_LATE + Store&Forward + EU_868)");

    if (config.lora.region == meshtastic_Config_LoRaConfig_RegionCode_UNSET)
        config.lora.region = meshtastic_Config_LoRaConfig_RegionCode_EU_868;

    // Weiterleiter: sendet jedes Paket mindestens einmal weiter, aber erst nach den anderen
    // Knoten, damit gut platzierte Router Vorrang haben ("gegebenenfalls weiterleiten").
    config.device.role = meshtastic_Config_DeviceConfig_Role_ROUTER_LATE;
    nodeDB->installRoleDefaults(config.device.role);
    config.device.rebroadcast_mode = meshtastic_Config_DeviceConfig_RebroadcastMode_ALL;

    // Nachrichtenspeicher: Store & Forward Server im 8-MB-PSRAM
    moduleConfig.has_store_forward = true;
    moduleConfig.store_forward.enabled = true;
    moduleConfig.store_forward.is_server = true;
    moduleConfig.store_forward.heartbeat = true;    // Clients finden den Server automatisch
    moduleConfig.store_forward.records = 0;         // 0 = 3/4 des freien PSRAM
    moduleConfig.store_forward.history_return_max = 100;
    moduleConfig.store_forward.history_return_window = 24 * 60; // Minuten: letzte 24 h

    bool saved = nodeDB->saveToDisk(SEGMENT_CONFIG | SEGMENT_MODULECONFIG | SEGMENT_DEVICESTATE);
    if (saved) {
        prefs.putUChar("profile", MESHSTATION_PROFILE_VER);
        LOG_INFO("Mesh-Station: eingerichtet, Neustart");
        rebootAtMsec = millis() + 2000; // Rolle und S&F-Modul greifen erst nach Neustart
    } else {
        LOG_ERROR("Mesh-Station: Einstellungen konnten nicht gespeichert werden");
    }
    prefs.end();
}

// Nach einem Wechsel laeuft diese Firmware erst auf Probe (siehe DualBoot.h)
DUALBOOT_DEFER_CONFIRM

// Meldet dem Waechter aus der Hauptschleife, dass sie noch laeuft
class DualbootAliveThread : public concurrency::OSThread
{
  public:
    DualbootAliveThread() : concurrency::OSThread("DualbootAlive", 500) {}

  protected:
    int32_t runOnce() override
    {
        dualbootLoopAlive();
        return dualbootGuard().pending ? 1000 : disable();
    }
};

// Laeuft ganz am Anfang von setup(), noch vor der Konsole: hier KEIN LOG_* verwenden.
// 2 s Fenster: BOOT 1 s halten -> in MeshCore (app1) neu starten.
void earlyInitVariant()
{
    dualbootStartupCheck();
}

#define PI4IO_ADDR 0x43
#define PI4IO_REG_IO_DIR 0x03
#define PI4IO_REG_OUT_SET 0x05
#define PI4IO_REG_OUT_H_IM 0x07

static bool pi4ioWrite(uint8_t reg, uint8_t val)
{
    Wire.beginTransmission(PI4IO_ADDR);
    Wire.write(reg);
    Wire.write(val);
    return Wire.endTransmission() == 0;
}

// WLAN-Zugangsdaten fuer die MeshCore-Firmware im zweiten Slot hinterlegen (NVS "meshstation": wssid/wpsk).
// MeshCore hat keine eigene WLAN-Einrichtung; so nutzt es automatisch dasselbe WLAN wie Meshtastic.
static void meshStationShareWifi()
{
    if (!config.network.wifi_enabled || config.network.wifi_ssid[0] == 0)
        return;
    Preferences prefs;
    if (!prefs.begin(MESHSTATION_NVS_NS, false))
        return;
    if (prefs.getString("wssid", "") != config.network.wifi_ssid || prefs.getString("wpsk", "") != config.network.wifi_psk) {
        prefs.putString("wssid", config.network.wifi_ssid);
        prefs.putString("wpsk", config.network.wifi_psk);
        LOG_INFO("Mesh-Station: WLAN-Daten fuer MeshCore hinterlegt");
    }
    prefs.end();
}

void lateInitVariant()
{
    if (dualbootGuard().pending)
        new DualbootAliveThread();
    meshStationProvisionOnce();
    meshStationShareWifi();
    msuBegin(true, optstr(APP_VERSION)); // Hinweis auf neue offizielle Versionen (GitHub, beim Start + taeglich)

    Wire.beginTransmission(PI4IO_ADDR);
    if (Wire.endTransmission() != 0) {
        LOG_ERROR("Cap LoRa-1262: PI4IOE5V6408 (0x43) nicht gefunden - SDA/SCL pruefen");
        return;
    }
    bool ok = pi4ioWrite(PI4IO_REG_IO_DIR, 0b00000001);  // P0 = Ausgang
    ok = ok && pi4ioWrite(PI4IO_REG_OUT_H_IM, 0b00000000); // Push-Pull
    ok = ok && pi4ioWrite(PI4IO_REG_OUT_SET, 0b00000001);  // P0 = HIGH -> Antennenschalter an
    if (ok)
        LOG_INFO("Cap LoRa-1262: Antennenschalter aktiviert");
    else
        LOG_ERROR("Cap LoRa-1262: Antennenschalter-Init fehlgeschlagen");
}

#endif
