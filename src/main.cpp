#include <Arduino.h>
#include <WiFi.h>
#include <esp_log.h>
#include <WiFiManager.h>
#include <NTPClient.h>
#include <WiFiUDP.h>
#include <LittleFS.h>
#include "config.h"
#include "pumps.h"
#include "scheduler.h"
#include "temperature.h"
#include "logger.h"
#include "web_server.h"

// ── NTP ───────────────────────────────────────────────────────────────────────
static WiFiUDP  ntpUDP;
NTPClient       timeClient(ntpUDP);   // server & offset set after config loads

static bool ntpSynced = false;

// ── Time helpers (called from web_server.cpp) ─────────────────────────────────
String getNowTimestamp() {
    if (!ntpSynced) return "1970-01-01T00:00:00";
    time_t epoch = (time_t)timeClient.getEpochTime();
    struct tm* t = gmtime(&epoch);
    char buf[24];
    snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d",
             t->tm_year + 1900, t->tm_mon + 1, t->tm_mday,
             t->tm_hour, t->tm_min, t->tm_sec);
    return String(buf);
}

String getTodayDate() {
    if (!ntpSynced) return "1970-01-01";
    time_t epoch = (time_t)timeClient.getEpochTime();
    struct tm* t = gmtime(&epoch);
    char buf[12];
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d",
             t->tm_year + 1900, t->tm_mon + 1, t->tm_mday);
    return String(buf);
}

uint32_t getUptimeSec() { return millis() / 1000UL; }

// ── setup ─────────────────────────────────────────────────────────────────────
void setup() {
    Serial.begin(115200);
    delay(100);
    Serial.println("\n[BOOT] AquaDose starting...");

    // Mount filesystem
    if (!LittleFS.begin(true)) {   // true = format on first run
        Serial.println("[FS] LittleFS mount failed!");
    } else {
        Serial.println("[FS] Mounted");
    }

    // Pre-create log files — eliminates vfs_api "no permits" errors on first read
    loggerInit();

    // Load config (or defaults on first boot)
    if (loadConfig()) {
        Serial.println("[CFG] Loaded from flash");
    } else {
        Serial.println("[CFG] Using defaults");
        saveConfig();
    }

    // Initialise pump GPIOs
    pumpsInit();

    // WiFiManager — blocking until connected or portal is used
    WiFiManager wm;
    wm.setConfigPortalTimeout(180);  // 3-minute portal timeout; reboots if unused
    wm.setHostname(cfg.systemName);
    if (!wm.autoConnect("AquaDose-Setup")) {
        Serial.println("[WIFI] Config portal timed out, rebooting...");
        ESP.restart();
    }
    Serial.print("[WIFI] Connected, IP: ");
    Serial.println(WiFi.localIP());

    // NTP — use configured server and IST offset
    timeClient.setPoolServerName(cfg.ntpServer);
    timeClient.setTimeOffset(cfg.tzOffsetSec);
    timeClient.setUpdateInterval(3600000UL);   // re-sync every hour
    timeClient.begin();
    if (timeClient.forceUpdate()) {
        ntpSynced = true;
        Serial.print("[NTP] Synced: ");
        Serial.println(getNowTimestamp());
    } else {
        Serial.println("[NTP] Sync failed, will retry in loop");
    }

    // DS18B20 temperature sensor
    tempSetup();

    // Suppress the library-level "request handler not found" spam — this fires for
    // every request that goes through onNotFound (i.e. all our routes) and is harmless.
    esp_log_level_set("WebServer", ESP_LOG_WARN);

    // Web server
    webServerSetup();

    String ts = getNowTimestamp();
    logError("System boot", ts.c_str());
    Serial.println("[BOOT] Ready");
}

// ── loop ──────────────────────────────────────────────────────────────────────
void loop() {
    webServerHandle();
    // Yield 1ms so the FreeRTOS idle task can run and reset the system watchdog.
    // Without this, a busy loop (no delay, no WiFi wait) can trigger TG1WDT_SYS_RESET.
    delay(1);

    // Periodic NTP re-sync
    if (timeClient.update()) ntpSynced = true;

    String ts   = getNowTimestamp();
    String date = getTodayDate();

    // Turn off pumps whose dose period has elapsed
    checkPumps(ts.c_str(), date.c_str());

    // Fire scheduled doses
    if (ntpSynced) {
        time_t epoch = (time_t)timeClient.getEpochTime();
        struct tm* t = gmtime(&epoch);
        checkSchedules(t->tm_hour, t->tm_min, t->tm_wday,
                       date.c_str(), ts.c_str());
    }

    // Non-blocking DS18B20 read
    tempUpdate(ts.c_str());
}
