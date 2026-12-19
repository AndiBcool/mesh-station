// SPDX-License-Identifier: MIT
// Copyright (c) 2026 AndiBcool (Mesh-Station)
// Based on MeshCore, Copyright (c) 2025 Scott Powell / rippleradios.com (MIT)
#pragma once
// ESP32-S3-DevKitC-1 N16R8 + M5Stack Cap LoRa-1262
#include <Arduino.h>
#include <Wire.h>
#include <helpers/ESP32Board.h>

#ifdef P_LORA_TX_NEOPIXEL_LED
  #define DUALBOOT_LED_PIN P_LORA_TX_NEOPIXEL_LED
#endif
#include "DualBoot.h"

// PI4IOE5V6408 auf der Cap: P0 schaltet den HF-Antennenschalter (FM8625H)
#define CAP_PI4IO_ADDR 0x43

class DevKitCapBoard : public ESP32Board {
  static bool pi4ioWrite(uint8_t reg, uint8_t val) {
    Wire.beginTransmission(CAP_PI4IO_ADDR);
    Wire.write(reg);
    Wire.write(val);
    return Wire.endTransmission() == 0;
  }

public:
  bool antenna_switch_ok = false;

  void begin() {
    // 2 s Fenster: BOOT 1 s halten -> in Meshtastic (app0) neu starten
    dualbootStartupCheck();

    ESP32Board::begin();   // startet Wire auf PIN_BOARD_SDA/SCL (8/9)

#ifdef P_LORA_TX_NEOPIXEL_LED
    neopixelWrite(P_LORA_TX_NEOPIXEL_LED, 0, 0, 0);
#endif

    antenna_switch_ok = pi4ioWrite(0x03, 0x01)     // P0 = Ausgang
                     && pi4ioWrite(0x07, 0x00)     // Push-Pull
                     && pi4ioWrite(0x05, 0x01);    // P0 = HIGH
    MESH_DEBUG_PRINTLN("Cap LoRa-1262 antenna switch: %s", antenna_switch_ok ? "OK" : "NOT FOUND");
  }

  // Mesh-Station: immer an. Langes Druecken von BOOT wuerde sonst Deep Sleep ohne Aufwachen
  // ausloesen (ESP32Board::powerOff), dann waere die Station bis zum Reset tot.
  void powerOff() override {
    static bool told = false;
    if (!told) {
      Serial.println("Mesh-Station: Ausschalten deaktiviert, Station bleibt an");
      told = true;
    }
  }

  const char* getManufacturerName() const override {
    return "ESP32-S3 DevKit + M5 Cap LoRa-1262";
  }
};
