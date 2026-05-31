#include "temperature.h"
#include "config.h"
#include "logger.h"
#include <OneWire.h>
#include <DallasTemperature.h>
#include <math.h>

static OneWire          oneWire(ONEWIRE_PIN);
static DallasTemperature sensor(&oneWire);

enum TempState { TEMP_IDLE, TEMP_REQUESTED };
static TempState      tState         = TEMP_IDLE;
static unsigned long  lastIntervalMs = 0;
static unsigned long  requestMs      = 0;

static float   currentTemp  = NAN;
static float   minTemp      = 999.0f;
static float   maxTemp      = -999.0f;
static bool    alertActive  = false;
static String  lastReadTs;

#define CONVERSION_MS 800UL   // 12-bit DS18B20 needs ~750ms; add margin

void tempSetup() {
    sensor.begin();
    sensor.setResolution(12);
    sensor.setWaitForConversion(false);   // non-blocking mode
}

void tempUpdate(const char* nowTimestamp) {
    if (!cfg.tempEnabled) return;
    unsigned long now = millis();

    if (tState == TEMP_IDLE) {
        unsigned long intervalMs = (unsigned long)cfg.tempIntervalSec * 1000UL;
        if (now - lastIntervalMs >= intervalMs) {
            lastIntervalMs = now;
            sensor.requestTemperatures();
            requestMs = now;
            tState    = TEMP_REQUESTED;
        }
    } else if (tState == TEMP_REQUESTED) {
        if (now - requestMs >= CONVERSION_MS) {
            float raw = sensor.getTempCByIndex(0);
            tState = TEMP_IDLE;

            // Reject known error sentinels: disconnected=-127, power-on=85
            if (raw == DEVICE_DISCONNECTED_C || raw == 85.0f || isnan(raw)) {
                logError("DS18B20 read error", nowTimestamp);
                return;
            }

            // Range sanity check
            if (raw < -10.0f || raw > 50.0f) {
                char msg[48];
                snprintf(msg, sizeof(msg), "DS18B20 out-of-range: %.2f", raw);
                logError(msg, nowTimestamp);
                return;
            }

            currentTemp = raw;
            lastReadTs  = String(nowTimestamp);

            if (currentTemp < minTemp) minTemp = currentTemp;
            if (currentTemp > maxTemp) maxTemp = currentTemp;

            logTemp(currentTemp, nowTimestamp);

            // Alert check
            bool wasAlert = alertActive;
            alertActive = (currentTemp < cfg.tempAlertMin || currentTemp > cfg.tempAlertMax);
            if (alertActive && !wasAlert) {
                char msg[64];
                snprintf(msg, sizeof(msg), "Temp alert: %.2f°C (limits %.1f–%.1f)",
                         currentTemp, cfg.tempAlertMin, cfg.tempAlertMax);
                logError(msg, nowTimestamp);
            }
        }
    }
}

float  tempGetCurrent()           { return currentTemp; }
float  tempGetMin()               { return (minTemp == 999.0f)  ? NAN : minTemp; }
float  tempGetMax()               { return (maxTemp == -999.0f) ? NAN : maxTemp; }
bool   tempIsAlertActive()        { return alertActive; }
String tempGetLastReadTimestamp() { return lastReadTs; }
