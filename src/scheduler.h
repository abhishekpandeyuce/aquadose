#pragma once
#include <Arduino.h>

// Call once per loop(). Requires NTP to be synced.
// nowHour/nowMin/nowDow: current IST time (dow 0=Sun…6=Sat)
// todayDate: "YYYY-MM-DD"
// nowTimestamp: "YYYY-MM-DDTHH:MM:SS"
void checkSchedules(uint8_t nowHour, uint8_t nowMin, uint8_t nowDow,
                    const char* todayDate, const char* nowTimestamp);
