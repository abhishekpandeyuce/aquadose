#pragma once
#include <Arduino.h>

// Call once after LittleFS.begin() to ensure log files exist.
// Prevents VFS "no permits for creation" errors on every read.
void loggerInit();

void logDose(const char* pumpName, float volumeMl, unsigned long durationMs, const char* timestamp);
void logTemp(float tempC, const char* timestamp);
void logError(const char* message, const char* timestamp);

// Returns JSON array string of last N entries
String getDoseLogs(int maxEntries = 50);
String getTempLogs(int maxEntries = 100);
String getErrorLogs(int maxEntries = 50);

String getDoseLogCsv();
String getTempLogCsv();
void   clearAllLogs();
