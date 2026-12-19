// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 AndiBcool (Mesh-Station)
// Based on the Meshtastic firmware, Copyright (c) Meshtastic contributors (GPL-3.0)
// ESP32-S3-DevKitC-1 N16R8 + M5Stack Cap LoRa-1262 (U214)
// Quelle Pinout Cap: https://docs.m5stack.com/en/cap/Cap_LoRa-1262
// Die GPIO-Nummern sind 1:1 die des Cardputer ADV, damit die M5Stack-Doku direkt passt.
// Auf dem N16R8 sind GPIO 35/36/37 (Octal-PSRAM) und 26-32 (Flash) tabu - werden hier nicht benutzt.

// --- Taster / LED ---------------------------------------------------------
#define BUTTON_PIN 0 // BOOT-Taster des DevKit

// Onboard WS2812: GPIO48 (Nachbau-Boards N16R8/CP2102 und Original v1.0), Original v1.1: GPIO38
#define HAS_NEOPIXEL
#define NEOPIXEL_COUNT 1
#define NEOPIXEL_DATA 48
#define NEOPIXEL_TYPE (NEO_GRB + NEO_KHZ800)

// --- I2C (Cap-Bus SDA/SCL, PI4IOE5V6408 fuer den Antennenschalter) ---------
// Cap LoRa-1262 (PI4IOE5V6408) auf Wire 8/9.
#define I2C_SDA 8
#define I2C_SCL 9

// Zweiter I2C-Bus (Wire1) nur fuer das 4-Pin-OLED (SSD1306 0x3C), wird automatisch erkannt
#define I2C_SDA1 1
#define I2C_SCL1 2

// --- LoRa SX1262 ----------------------------------------------------------
#define USE_SX1262

#undef LORA_SCK
#undef LORA_MISO
#undef LORA_MOSI
#undef LORA_CS

#define LORA_SCK 40
#define LORA_MISO 39
#define LORA_MOSI 14
#define LORA_CS 5 // NSS

#define LORA_DIO0 -1
#define LORA_RESET 3
#define LORA_DIO1 4 // Cap: LoRa_IRQ
#define LORA_DIO2 6 // Cap: LoRa_BUSY
#define LORA_DIO3 RADIOLIB_NC

#define SX126X_CS LORA_CS
#define SX126X_DIO1 LORA_DIO1
#define SX126X_BUSY LORA_DIO2
#define SX126X_RESET LORA_RESET
#define SX126X_DIO2_AS_RF_SWITCH
#define SX126X_DIO3_TCXO_VOLTAGE 1.8
#define TCXO_OPTIONAL

// --- GNSS ATGM336H (AT6668), NMEA @115200 ----------------------------------
#undef GPS_RX_PIN
#undef GPS_TX_PIN
#define HAS_GPS 1
#define GPS_RX_PIN 15 // ESP empfaengt  <- Cap Pin 14 (GPS_TX)
#define GPS_TX_PIN 13 // ESP sendet     -> Cap Pin 12 (GPS_RX)
#define GPS_BAUDRATE 115200
