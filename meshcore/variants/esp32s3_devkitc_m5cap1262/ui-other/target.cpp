// SPDX-License-Identifier: MIT
// Copyright (c) 2026 AndiBcool (Mesh-Station)
// Based on MeshCore, Copyright (c) 2025 Scott Powell / rippleradios.com (MIT)
#include <Arduino.h>
#include "target.h"

#ifdef DISPLAY_CLASS
  DISPLAY_CLASS display;
  MomentaryButton user_btn(PIN_USER_BTN, 1000, true);

  UITask ui_task(&board, &display);
#endif
