#pragma once
#include <Arduino.h>

#define MAX_PUMPS        8
#define MAX_SCHEDULES    32
#define MAX_PUMP_NAME    24
#define MAX_SCHED_DATE   12   // "YYYY-MM-DD\0"

// GPIO assignments: IN1..IN8 of ULN2003
static const uint8_t PUMP_GPIOS[MAX_PUMPS] = {15, 4, 5, 18, 19, 21, 22, 23};

struct PumpConfig {
    uint8_t  id;
    char     name[MAX_PUMP_NAME];
    uint8_t  gpio;
    bool     enabled;
    float    calFactor;        // mL per second
    float    dailyDosedMl;     // running total, reset at midnight
    char     lastDoseDate[MAX_SCHED_DATE];
};

struct ScheduleConfig {
    uint8_t  id;
    uint8_t  pumpId;
    float    volumeMl;
    uint8_t  hour;
    uint8_t  minute;
    bool     days[7];          // index 0=Sun … 6=Sat
    bool     enabled;
    bool     oneTime;
    char     lastFiredDate[MAX_SCHED_DATE];
};

struct SystemConfig {
    char     systemName[32];
    float    maxDailyDoseMl;
    uint16_t doseDelaySec;
    char     ntpServer[64];
    long     tzOffsetSec;      // 19800 = UTC+5:30 IST
    bool     tempEnabled;
    char     tempUnit;         // 'C' or 'F'
    float    tempAlertMin;
    float    tempAlertMax;
    uint16_t tempIntervalSec;
    uint8_t  pumpCount;
    uint8_t  scheduleCount;
    PumpConfig     pumps[MAX_PUMPS];
    ScheduleConfig schedules[MAX_SCHEDULES];
};

extern SystemConfig cfg;

bool loadConfig();
bool saveConfig();
void resetConfig();
