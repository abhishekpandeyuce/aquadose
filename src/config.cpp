#include "config.h"
#include <LittleFS.h>
#include <ArduinoJson.h>

SystemConfig cfg;

void resetConfig() {
    strlcpy(cfg.systemName, "AquaDose", sizeof(cfg.systemName));
    cfg.maxDailyDoseMl  = 50.0f;
    cfg.doseDelaySec    = 5;
    strlcpy(cfg.ntpServer, "pool.ntp.org", sizeof(cfg.ntpServer));
    cfg.tzOffsetSec     = 19800;
    cfg.tempEnabled     = true;
    cfg.tempUnit        = 'C';
    cfg.tempAlertMin    = 22.0f;
    cfg.tempAlertMax    = 30.0f;
    cfg.tempIntervalSec = 30;
    cfg.pumpCount       = 0;
    cfg.scheduleCount   = 0;
}

bool loadConfig() {
    File f = LittleFS.open("/config.json", "r");
    if (!f) {
        resetConfig();
        return false;
    }

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) {
        resetConfig();
        return false;
    }

    strlcpy(cfg.systemName,  doc["systemName"]  | "AquaDose",    sizeof(cfg.systemName));
    strlcpy(cfg.ntpServer,   doc["ntpServer"]   | "pool.ntp.org", sizeof(cfg.ntpServer));
    cfg.maxDailyDoseMl  = doc["maxDailyDoseMl"]  | 50.0f;
    cfg.doseDelaySec    = doc["doseDelaySec"]    | 5;
    cfg.tzOffsetSec     = doc["tzOffsetSec"]     | 19800;
    cfg.tempEnabled     = doc["tempEnabled"]     | true;
    const char* unit    = doc["tempUnit"]        | "C";
    cfg.tempUnit        = unit[0];
    cfg.tempAlertMin    = doc["tempAlertMin"]    | 22.0f;
    cfg.tempAlertMax    = doc["tempAlertMax"]    | 30.0f;
    cfg.tempIntervalSec = doc["tempIntervalSec"] | 30;

    cfg.pumpCount = 0;
    JsonArray pumps = doc["pumps"].as<JsonArray>();
    for (JsonObject p : pumps) {
        if (cfg.pumpCount >= MAX_PUMPS) break;
        PumpConfig& pc = cfg.pumps[cfg.pumpCount];
        pc.id        = cfg.pumpCount;
        strlcpy(pc.name, p["name"] | "Pump", sizeof(pc.name));
        pc.gpio      = p["gpio"]      | PUMP_GPIOS[cfg.pumpCount];
        pc.enabled   = p["enabled"]   | true;
        pc.calFactor = p["calFactor"] | 1.0f;
        pc.dailyDosedMl = 0.0f;
        strlcpy(pc.lastDoseDate, "", sizeof(pc.lastDoseDate));
        cfg.pumpCount++;
    }

    cfg.scheduleCount = 0;
    JsonArray scheds = doc["schedules"].as<JsonArray>();
    for (JsonObject s : scheds) {
        if (cfg.scheduleCount >= MAX_SCHEDULES) break;
        ScheduleConfig& sc = cfg.schedules[cfg.scheduleCount];
        sc.id       = cfg.scheduleCount;
        sc.pumpId   = s["pumpId"]   | 0;
        sc.volumeMl = s["volumeMl"] | 1.0f;
        sc.hour     = s["hour"]     | 8;
        sc.minute   = s["minute"]   | 0;
        JsonArray days = s["days"].as<JsonArray>();
        for (int i = 0; i < 7; i++) sc.days[i] = days[i] | true;
        sc.enabled  = s["enabled"]  | true;
        sc.oneTime  = s["oneTime"]  | false;
        strlcpy(sc.lastFiredDate, s["lastFiredDate"] | "", sizeof(sc.lastFiredDate));
        cfg.scheduleCount++;
    }
    return true;
}

bool saveConfig() {
    JsonDocument doc;
    doc["systemName"]     = cfg.systemName;
    doc["ntpServer"]      = cfg.ntpServer;
    doc["maxDailyDoseMl"] = cfg.maxDailyDoseMl;
    doc["doseDelaySec"]   = cfg.doseDelaySec;
    doc["tzOffsetSec"]    = cfg.tzOffsetSec;
    doc["tempEnabled"]    = cfg.tempEnabled;
    char unit[2]          = {cfg.tempUnit, 0};
    doc["tempUnit"]       = unit;
    doc["tempAlertMin"]   = cfg.tempAlertMin;
    doc["tempAlertMax"]   = cfg.tempAlertMax;
    doc["tempIntervalSec"]= cfg.tempIntervalSec;

    JsonArray pumps = doc["pumps"].to<JsonArray>();
    for (int i = 0; i < cfg.pumpCount; i++) {
        JsonObject p = pumps.add<JsonObject>();
        p["name"]      = cfg.pumps[i].name;
        p["gpio"]      = cfg.pumps[i].gpio;
        p["enabled"]   = cfg.pumps[i].enabled;
        p["calFactor"] = cfg.pumps[i].calFactor;
    }

    JsonArray scheds = doc["schedules"].to<JsonArray>();
    for (int i = 0; i < cfg.scheduleCount; i++) {
        JsonObject s    = scheds.add<JsonObject>();
        s["pumpId"]     = cfg.schedules[i].pumpId;
        s["volumeMl"]   = cfg.schedules[i].volumeMl;
        s["hour"]       = cfg.schedules[i].hour;
        s["minute"]     = cfg.schedules[i].minute;
        JsonArray days  = s["days"].to<JsonArray>();
        for (int d = 0; d < 7; d++) days.add(cfg.schedules[i].days[d]);
        s["enabled"]        = cfg.schedules[i].enabled;
        s["oneTime"]        = cfg.schedules[i].oneTime;
        s["lastFiredDate"]  = cfg.schedules[i].lastFiredDate;
    }

    File f = LittleFS.open("/config.json", "w");
    if (!f) return false;
    serializeJson(doc, f);
    f.close();
    return true;
}
