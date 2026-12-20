#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

void addCloudMonitor(JsonDocument &doc);
void requestCloudUpdate(const String &key, const String &token);
bool serviceCloudUpdate(size_t capacity);
