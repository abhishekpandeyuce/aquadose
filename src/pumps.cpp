#include "pumps.h"
#include "config.h"
#include "logger.h"

struct PumpRunState {
    bool          active;
    unsigned long endMs;          // millis() when to deactivate
    float         volumeMl;       // volume being dosed (for logging)
    unsigned long startMs;        // when dose started
    bool          calibrating;
    unsigned long calStartMs;
    bool          calPending;     // pump stopped, measured volume not yet entered
    unsigned long calElapsedMs;   // elapsed ms saved at stop time
};

static PumpRunState state[MAX_PUMPS];

void pumpsInit() {
    for (int i = 0; i < MAX_PUMPS; i++) {
        state[i] = {false, 0, 0.0f, 0, false, 0, false, 0};
    }
    // Configure GPIOs for configured pumps
    for (int i = 0; i < cfg.pumpCount; i++) {
        pinMode(cfg.pumps[i].gpio, OUTPUT);
        digitalWrite(cfg.pumps[i].gpio, LOW);
    }
}

static void deactivatePump(uint8_t i, const char* ts, const char* today) {
    digitalWrite(cfg.pumps[i].gpio, LOW);
    unsigned long dur = millis() - state[i].startMs;
    logDose(cfg.pumps[i].name, state[i].volumeMl, dur, ts);
    // Accumulate daily dose
    if (strcmp(cfg.pumps[i].lastDoseDate, today) != 0) {
        cfg.pumps[i].dailyDosedMl = 0.0f;
        strlcpy(cfg.pumps[i].lastDoseDate, today, MAX_SCHED_DATE);
    }
    cfg.pumps[i].dailyDosedMl += state[i].volumeMl;
    state[i].active = false;
}

void checkPumps(const char* nowTimestamp, const char* todayDate) {
    unsigned long now = millis();
    for (int i = 0; i < cfg.pumpCount; i++) {
        if (state[i].active && !state[i].calibrating) {
            if (now >= state[i].endMs) {
                deactivatePump(i, nowTimestamp, todayDate);
            }
        }
    }
}

bool startDose(uint8_t pumpId, float volumeMl,
               const char* timestamp, const char* todayDate) {
    if (pumpId >= cfg.pumpCount) return false;
    PumpConfig& p = cfg.pumps[pumpId];
    if (!p.enabled) return false;
    if (state[pumpId].active || state[pumpId].calibrating) return false;
    if (p.calFactor <= 0.0f) return false;

    // Enforce max daily dose (reset at day boundary)
    if (strcmp(p.lastDoseDate, todayDate) != 0) {
        p.dailyDosedMl = 0.0f;
        strlcpy(p.lastDoseDate, todayDate, MAX_SCHED_DATE);
    }
    if (cfg.maxDailyDoseMl > 0 && p.dailyDosedMl + volumeMl > cfg.maxDailyDoseMl) {
        char msg[64];
        snprintf(msg, sizeof(msg), "Max daily dose exceeded for %s", p.name);
        logError(msg, timestamp);
        return false;
    }

    unsigned long durationMs = (unsigned long)((volumeMl / p.calFactor) * 1000UL);
    state[pumpId].active     = true;
    state[pumpId].startMs    = millis();
    state[pumpId].endMs      = state[pumpId].startMs + durationMs;
    state[pumpId].volumeMl   = volumeMl;
    state[pumpId].calibrating = false;
    digitalWrite(p.gpio, HIGH);
    return true;
}

void stopPump(uint8_t pumpId) {
    if (pumpId >= cfg.pumpCount) return;
    digitalWrite(cfg.pumps[pumpId].gpio, LOW);
    state[pumpId].active      = false;
    state[pumpId].calibrating = false;
}

void testPump(uint8_t pumpId) {
    if (pumpId >= cfg.pumpCount) return;
    if (state[pumpId].active || state[pumpId].calibrating) return;
    unsigned long now = millis();
    state[pumpId].active    = true;
    state[pumpId].startMs   = now;
    state[pumpId].endMs     = now + 500;
    state[pumpId].volumeMl  = 0.0f;
    state[pumpId].calibrating = false;
    digitalWrite(cfg.pumps[pumpId].gpio, HIGH);
}

void startCalibration(uint8_t pumpId) {
    if (pumpId >= cfg.pumpCount) return;
    if (state[pumpId].active) return;
    state[pumpId].calibrating = true;
    state[pumpId].active      = true;
    state[pumpId].calStartMs  = millis();
    digitalWrite(cfg.pumps[pumpId].gpio, HIGH);
}

bool stopCalibration(uint8_t pumpId, float measuredMl,
                     const char* timestamp, const char* /*todayDate*/) {
    if (pumpId >= cfg.pumpCount) return false;

    // Step 1: stop the pump, save elapsed time
    if (state[pumpId].calibrating) {
        digitalWrite(cfg.pumps[pumpId].gpio, LOW);
        state[pumpId].calElapsedMs = millis() - state[pumpId].calStartMs;
        state[pumpId].active       = false;
        state[pumpId].calibrating  = false;
        state[pumpId].calPending   = true;
        if (measuredMl <= 0.0f) return true;   // Pump stopped; caller will send measured vol later
    }

    // Step 2: save calibration factor (calPending=true or measuredMl>0 in one-shot call)
    if (!state[pumpId].calPending) return false;
    if (measuredMl <= 0.0f) return false;

    unsigned long elapsed = state[pumpId].calElapsedMs;
    state[pumpId].calPending = false;
    if (elapsed > 0) {
        cfg.pumps[pumpId].calFactor = measuredMl / (elapsed / 1000.0f);
        saveConfig();
        char msg[80];
        snprintf(msg, sizeof(msg), "Calibrated %s: %.4f mL/s",
                 cfg.pumps[pumpId].name, cfg.pumps[pumpId].calFactor);
        logError(msg, timestamp);
    }
    return true;
}

bool isAnyPumpActive() {
    for (int i = 0; i < cfg.pumpCount; i++)
        if (state[i].active) return true;
    return false;
}

bool isPumpActive(uint8_t pumpId) {
    if (pumpId >= cfg.pumpCount) return false;
    return state[pumpId].active;
}

bool isPumpCalibrating(uint8_t pumpId) {
    if (pumpId >= cfg.pumpCount) return false;
    return state[pumpId].calibrating || state[pumpId].calPending;
}

float pumpCalibrationElapsedSec(uint8_t pumpId) {
    if (pumpId >= cfg.pumpCount || !state[pumpId].calibrating) return 0.0f;
    return (millis() - state[pumpId].calStartMs) / 1000.0f;
}
