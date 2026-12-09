#pragma once

#include <Arduino.h>
#include "app_state.h"

void hardwareInit();
void hardwareReadSensors();
void hardwareSetFan(bool on);
void hardwareSetPump(bool on);
void hardwareSetLocalAuto(bool enabled);
void hardwareSetRgbMode(RgbMode mode);
void hardwareUpdateIndicators(uint32_t tick);
const char *rgbModeToString(RgbMode mode);
RgbMode rgbModeFromString(const char *str);
