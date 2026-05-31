#pragma once
#include <Arduino.h>

void pumpsInit();
void checkPumps(const char* nowTimestamp, const char* todayDate);

// Returns false if pump id invalid, not enabled, or already active
bool startDose(uint8_t pumpId, float volumeMl,
               const char* timestamp, const char* todayDate);
void stopPump(uint8_t pumpId);
void testPump(uint8_t pumpId);

void startCalibration(uint8_t pumpId);
// Returns false if calibration was not in progress or id invalid
bool stopCalibration(uint8_t pumpId, float measuredMl,
                     const char* timestamp, const char* todayDate);

bool isAnyPumpActive();
bool isPumpActive(uint8_t pumpId);
bool isPumpCalibrating(uint8_t pumpId);
float pumpCalibrationElapsedSec(uint8_t pumpId);
