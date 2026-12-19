// SPDX-License-Identifier: MIT
// Copyright (c) 2026 AndiBcool (Mesh-Station)
// Based on MeshCore, Copyright (c) 2025 Scott Powell / rippleradios.com (MIT)
#pragma once

#define RADIOLIB_STATIC_ONLY 1
#include <RadioLib.h>
#include <helpers/radiolib/RadioLibWrappers.h>
#include <helpers/radiolib/CustomSX1262Wrapper.h>
#include <helpers/AutoDiscoverRTCClock.h>
#include <helpers/sensors/EnvironmentSensorManager.h>
#ifdef DISPLAY_CLASS
  #include "DevKitOledDisplay.h"
  #include <helpers/ui/MomentaryButton.h>
  #include <UITask.h>
#endif
#include "DevKitCapBoard.h"

extern DevKitCapBoard board;
extern WRAPPER_CLASS radio_driver;
extern AutoDiscoverRTCClock rtc_clock;
extern EnvironmentSensorManager sensors;

#ifdef DISPLAY_CLASS
  extern DISPLAY_CLASS display;
  extern MomentaryButton user_btn;
  extern UITask ui_task;
#endif

bool radio_init();
mesh::LocalIdentity radio_new_identity();
