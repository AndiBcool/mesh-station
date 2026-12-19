// SPDX-License-Identifier: MIT
// Copyright (c) 2026 AndiBcool (Mesh-Station)
// Based on MeshCore, Copyright (c) 2025 Scott Powell / rippleradios.com (MIT)
#include "DevKitOledDisplay.h"

bool DevKitOledDisplay::i2c_probe(TwoWire& wire, uint8_t addr) {
  wire.beginTransmission(addr);
  uint8_t error = wire.endTransmission();
  return (error == 0);
}

// Statusregister lesen (wie Meshtastic ScanI2CTwoWire::probeOLED):
// untere 4 Bit 0x0 oder 0x8 -> SH1106, sonst SSD1306
bool DevKitOledDisplay::detectSH1106() {
#if defined(OLED_FORCE_SH1106)
  return true;
#elif defined(OLED_FORCE_SSD1306)
  return false;
#else
  uint8_t r = 0, r_prev = 0, c = 0;
  bool sh = false;
  do {
    r_prev = r;
    Wire1.beginTransmission(DISPLAY_ADDRESS);
    Wire1.write((uint8_t)0x00);
    Wire1.endTransmission();
    Wire1.requestFrom((int)DISPLAY_ADDRESS, 1);
    if (Wire1.available()) r = Wire1.read();
    r &= 0x0f;
    sh = (r == 0x08 || r == 0x00);
    c++;
  } while (r != r_prev && c < 4);
  return sh;
#endif
}

void DevKitOledDisplay::command(uint8_t c) {
  if (_isSH1106) sh_display.oled_command(c);
  else display.ssd1306_command(c);
}

void DevKitOledDisplay::flush() {
  if (_isSH1106) sh_display.display();
  else display.display();
}

// Color scheme
ColorVal UIColor::window_bkg = SSD1306_BLACK;
ColorVal UIColor::title_bkg = SSD1306_BLACK;
ColorVal UIColor::title_txt = SSD1306_WHITE;
ColorVal UIColor::primary_txt = SSD1306_WHITE;
ColorVal UIColor::secondary_txt = SSD1306_WHITE;
ColorVal UIColor::warning_txt = SSD1306_WHITE;
ColorVal UIColor::popup_bkg = SSD1306_BLACK;
ColorVal UIColor::popup_txt = SSD1306_WHITE;
ColorVal UIColor::corp_blue = SSD1306_WHITE;

bool DevKitOledDisplay::begin() {
  static bool wire1_started = false;
  if (!wire1_started) {
    Wire1.begin(PIN_OLED_SDA, PIN_OLED_SCL);
    wire1_started = true;
  }
  if (!_isOn) {
    if (_peripher_power) _peripher_power->claim();
    _isOn = true;
  }
  bool success;
  #ifdef DISPLAY_ROTATION
  display.setRotation(DISPLAY_ROTATION);
  sh_display.setRotation(DISPLAY_ROTATION);
  #endif
  _isSH1106 = detectSH1106();
  if (_isSH1106) {
    success = sh_display.begin(DISPLAY_ADDRESS, true);
  } else {
    success = display.begin(SSD1306_SWITCHCAPVCC, DISPLAY_ADDRESS, true, false);
  }
  Serial.printf("OLED: %s an 0x%02X (Wire1 SDA %d / SCL %d): %s\n", _isSH1106 ? "SH1106" : "SSD1306",
                DISPLAY_ADDRESS, PIN_OLED_SDA, PIN_OLED_SCL, success ? "OK" : "FEHLER");
  #if defined(PIN_OLED_CS) && defined(PIN_OLED_DC)
  return success;
  #else
  return success && i2c_probe(Wire1, DISPLAY_ADDRESS);
  #endif
}

void DevKitOledDisplay::turnOn() {
  if (!_isOn) {
    if (_peripher_power) _peripher_power->claim();
    _isOn = true;  // set before begin() to prevent double claim
    if (_peripher_power) begin();  // re-init display after power was cut
  }
  command(SSD1306_DISPLAYON);
}

void DevKitOledDisplay::turnOff() {
  command(SSD1306_DISPLAYOFF);
  if (_isOn) {
    if (_peripher_power) {
#if PIN_OLED_RESET >= 0
      digitalWrite(PIN_OLED_RESET, LOW);
#endif
      _peripher_power->release();
    }
    _isOn = false;
  }
}

void DevKitOledDisplay::clear() {
  if (_isSH1106) sh_display.clearDisplay();
  else display.clearDisplay();
  flush();
}

void DevKitOledDisplay::startFrame(ColorVal bkg) {
  if (_isSH1106) sh_display.clearDisplay();  // TODO: apply 'bkg'
  else display.clearDisplay();
  _color = SSD1306_WHITE;
  gfx().setTextColor(_color);
  gfx().setTextSize(1);
  gfx().cp437(true);         // Use full 256 char 'Code Page 437' font
}

void DevKitOledDisplay::setTextSize(int sz) {
  gfx().setTextSize(sz);
}

void DevKitOledDisplay::setColor(ColorVal c) {
  _color = c;
  gfx().setTextColor(_color);
}

void DevKitOledDisplay::setCursor(int x, int y) {
  gfx().setCursor(x, y);
}

void DevKitOledDisplay::print(const char* str) {
  gfx().print(str);
}

void DevKitOledDisplay::fillRect(int x, int y, int w, int h) {
  gfx().fillRect(x, y, w, h, _color);
}

void DevKitOledDisplay::drawRect(int x, int y, int w, int h) {
  gfx().drawRect(x, y, w, h, _color);
}

void DevKitOledDisplay::drawXbm(int x, int y, const uint8_t* bits, int w, int h) {
  gfx().drawBitmap(x, y, bits, w, h, _color);
}

uint16_t DevKitOledDisplay::getTextWidth(const char* str) {
  int16_t x1, y1;
  uint16_t w, h;
  gfx().getTextBounds(str, 0, 0, &x1, &y1, &w, &h);
  return w;
}

void DevKitOledDisplay::endFrame() {
  flush();
}
