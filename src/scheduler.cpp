#include "scheduler.h"
#include "config.h"
#include "pumps.h"
#include "logger.h"

// Guard: only check schedules once per minute
static uint8_t lastCheckedMin  = 255;
static uint8_t lastCheckedHour = 255;

void checkSchedules(uint8_t nowHour, uint8_t nowMin, uint8_t nowDow,
                    const char* todayDate, const char* nowTimestamp) {
    // Run at most once per minute
    if (nowHour == lastCheckedHour && nowMin == lastCheckedMin) return;
    lastCheckedHour = nowHour;
    lastCheckedMin  = nowMin;

    bool configDirty = false;

    for (int i = 0; i < cfg.scheduleCount; i++) {
        ScheduleConfig& sc = cfg.schedules[i];
        if (!sc.enabled) continue;
        if (sc.pumpId >= cfg.pumpCount) continue;
        if (!cfg.pumps[sc.pumpId].enabled) continue;
        if (sc.hour != nowHour || sc.minute != nowMin) continue;
        if (!sc.days[nowDow]) continue;
        if (strcmp(sc.lastFiredDate, todayDate) == 0) continue;  // Already fired today

        bool ok = startDose(sc.pumpId, sc.volumeMl, nowTimestamp, todayDate);
        if (!ok) {
            char msg[80];
            snprintf(msg, sizeof(msg), "Schedule %d skipped: pump %s busy or limit reached",
                     i, cfg.pumps[sc.pumpId].name);
            logError(msg, nowTimestamp);
        }

        strlcpy(sc.lastFiredDate, todayDate, MAX_SCHED_DATE);
        if (sc.oneTime) sc.enabled = false;
        configDirty = true;
    }

    if (configDirty) saveConfig();
}
