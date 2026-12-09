#pragma once

#include <Arduino.h>

void networkInit();
void networkLoop();
void mqttSetConnectionMode(uint8_t mode);
uint8_t mqttGetConnectionMode();
bool mqttPublishTelemetryNow();
