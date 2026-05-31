#include "web_server.h"
#include "config.h"
#include "pumps.h"
#include "scheduler.h"
#include "temperature.h"
#include "logger.h"
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <Update.h>
#include <WiFi.h>
#include <math.h>

// Provided by main.cpp
extern String    getNowTimestamp();
extern String    getTodayDate();
extern uint32_t  getUptimeSec();

WebServer server(80);

// ── helpers ──────────────────────────────────────────────────────────────────

static void addCors() {
    server.sendHeader("Access-Control-Allow-Origin",  "*");
    server.sendHeader("Access-Control-Allow-Methods", "GET,POST,PUT,DELETE,OPTIONS");
    server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

static void sendJson(int code, const String& body) {
    addCors();
    server.send(code, "application/json", body);
}

static void sendOk(const String& extra = "") {
    sendJson(200, extra.length() ? extra : "{\"ok\":true}");
}

static void sendErr(int code, const char* msg) {
    char buf[128];
    snprintf(buf, sizeof(buf), "{\"ok\":false,\"error\":\"%s\"}", msg);
    sendJson(code, buf);
}

static bool parseBody(JsonDocument& doc) {
    if (!server.hasArg("plain")) return false;
    return !deserializeJson(doc, server.arg("plain"));
}

// Split URI "/api/pumps/3/dose" → ["api","pumps","3","dose"]
static std::vector<String> splitUri(const String& uri) {
    std::vector<String> parts;
    int start = 1;  // skip leading '/'
    while (start < (int)uri.length()) {
        int slash = uri.indexOf('/', start);
        if (slash < 0) slash = uri.length();
        parts.push_back(uri.substring(start, slash));
        start = slash + 1;
    }
    return parts;
}

// Serve a file from LittleFS; returns false if not found
static bool serveFile(const String& path) {
    String fullPath = path;
    if (fullPath == "/" || fullPath == "") fullPath = "/index.html";
    if (!LittleFS.exists(fullPath)) return false;
    File f = LittleFS.open(fullPath, "r");
    if (!f) return false;
    String ct = "text/plain";
    if (fullPath.endsWith(".html")) ct = "text/html";
    else if (fullPath.endsWith(".css")) ct = "text/css";
    else if (fullPath.endsWith(".js"))  ct = "application/javascript";
    else if (fullPath.endsWith(".json"))ct = "application/json";
    server.streamFile(f, ct);
    f.close();
    return true;
}

// ── pump JSON serialisation ───────────────────────────────────────────────────

static String pumpToJson(const PumpConfig& p) {
    char buf[192];
    snprintf(buf, sizeof(buf),
        "{\"id\":%d,\"name\":\"%s\",\"gpio\":%d,\"enabled\":%s,"
        "\"calFactor\":%.4f,\"dailyDosedMl\":%.2f,"
        "\"active\":%s,\"calibrating\":%s}",
        p.id, p.name, p.gpio,
        p.enabled ? "true" : "false",
        p.calFactor, p.dailyDosedMl,
        isPumpActive(p.id)      ? "true" : "false",
        isPumpCalibrating(p.id) ? "true" : "false");
    return String(buf);
}

static String schedToJson(const ScheduleConfig& s) {
    char buf[256];
    char days[16];
    snprintf(days, sizeof(days), "[%d,%d,%d,%d,%d,%d,%d]",
             s.days[0],s.days[1],s.days[2],s.days[3],
             s.days[4],s.days[5],s.days[6]);
    // Get pump name for convenience
    const char* pumpName = (s.pumpId < cfg.pumpCount) ? cfg.pumps[s.pumpId].name : "?";
    snprintf(buf, sizeof(buf),
        "{\"id\":%d,\"pumpId\":%d,\"pumpName\":\"%s\",\"volumeMl\":%.2f,"
        "\"hour\":%d,\"minute\":%d,\"days\":%s,"
        "\"enabled\":%s,\"oneTime\":%s,\"lastFiredDate\":\"%s\"}",
        s.id, s.pumpId, pumpName, s.volumeMl,
        s.hour, s.minute, days,
        s.enabled  ? "true" : "false",
        s.oneTime  ? "true" : "false",
        s.lastFiredDate);
    return String(buf);
}

// ── API handlers ──────────────────────────────────────────────────────────────

static void handleGetStatus() {
    float t  = tempGetCurrent();
    float mn = tempGetMin();
    float mx = tempGetMax();
    char buf[512];
    snprintf(buf, sizeof(buf),
        "{\"ok\":true,\"systemName\":\"%s\","
        "\"uptime\":%u,\"rssi\":%d,"
        "\"time\":\"%s\",\"date\":\"%s\","
        "\"temp\":%s,\"tempMin\":%s,\"tempMax\":%s,"
        "\"tempAlert\":%s,\"tempUnit\":\"%c\","
        "\"pumpCount\":%d,\"anyPumpActive\":%s}",
        cfg.systemName,
        getUptimeSec(), WiFi.RSSI(),
        getNowTimestamp().c_str(), getTodayDate().c_str(),
        isnan(t)  ? "null" : String(t,  2).c_str(),
        isnan(mn) ? "null" : String(mn, 2).c_str(),
        isnan(mx) ? "null" : String(mx, 2).c_str(),
        tempIsAlertActive() ? "true" : "false",
        cfg.tempUnit,
        cfg.pumpCount,
        isAnyPumpActive() ? "true" : "false");
    sendJson(200, buf);
}

static void handleGetPumps() {
    String out = "[";
    for (int i = 0; i < cfg.pumpCount; i++) {
        if (i) out += ',';
        out += pumpToJson(cfg.pumps[i]);
    }
    out += "]";
    sendJson(200, out);
}

static void handleAddPump() {
    if (cfg.pumpCount >= MAX_PUMPS) { sendErr(400, "Max pumps reached"); return; }
    JsonDocument doc;
    if (!parseBody(doc)) { sendErr(400, "Invalid JSON"); return; }
    PumpConfig& p = cfg.pumps[cfg.pumpCount];
    p.id           = cfg.pumpCount;
    strlcpy(p.name, doc["name"] | "Pump", sizeof(p.name));
    p.gpio         = doc["gpio"] | PUMP_GPIOS[cfg.pumpCount];
    p.enabled      = doc["enabled"] | true;
    p.calFactor    = doc["calFactor"] | 1.0f;
    p.dailyDosedMl = 0.0f;
    strlcpy(p.lastDoseDate, "", sizeof(p.lastDoseDate));
    cfg.pumpCount++;
    pinMode(p.gpio, OUTPUT);
    digitalWrite(p.gpio, LOW);
    saveConfig();
    sendJson(201, pumpToJson(p));
}

static void handleUpdatePump(int id) {
    if (id < 0 || id >= cfg.pumpCount) { sendErr(404, "Pump not found"); return; }
    JsonDocument doc;
    if (!parseBody(doc)) { sendErr(400, "Invalid JSON"); return; }
    PumpConfig& p = cfg.pumps[id];
    if (!doc["name"].isNull())      strlcpy(p.name, doc["name"], sizeof(p.name));
    if (!doc["enabled"].isNull())   p.enabled   = doc["enabled"];
    if (!doc["calFactor"].isNull()) p.calFactor = doc["calFactor"];
    saveConfig();
    sendJson(200, pumpToJson(p));
}

static void handleDeletePump(int id) {
    if (id < 0 || id >= cfg.pumpCount) { sendErr(404, "Pump not found"); return; }
    stopPump(id);
    // Shift array
    for (int i = id; i < cfg.pumpCount - 1; i++) {
        cfg.pumps[i] = cfg.pumps[i + 1];
        cfg.pumps[i].id = i;
    }
    cfg.pumpCount--;
    // Fix up schedule pump IDs
    for (int i = 0; i < cfg.scheduleCount; i++) {
        if (cfg.schedules[i].pumpId == (uint8_t)id)  cfg.schedules[i].enabled = false;
        if (cfg.schedules[i].pumpId  > (uint8_t)id)  cfg.schedules[i].pumpId--;
    }
    saveConfig();
    sendOk();
}

static void handleDosePump(int id) {
    if (id < 0 || id >= cfg.pumpCount) { sendErr(404, "Pump not found"); return; }
    JsonDocument doc;
    if (!parseBody(doc)) { sendErr(400, "Invalid JSON"); return; }
    float vol = doc["volume"] | 0.0f;
    if (vol <= 0.0f) { sendErr(400, "volume must be > 0"); return; }
    String ts   = getNowTimestamp();
    String date = getTodayDate();
    if (!startDose(id, vol, ts.c_str(), date.c_str())) {
        sendErr(409, "Pump busy or limit exceeded");
        return;
    }
    sendOk("{\"ok\":true,\"started\":true}");
}

static void handleTestPump(int id) {
    if (id < 0 || id >= cfg.pumpCount) { sendErr(404, "Pump not found"); return; }
    testPump(id);
    sendOk();
}

static void handleCalStart(int id) {
    if (id < 0 || id >= cfg.pumpCount) { sendErr(404, "Pump not found"); return; }
    startCalibration(id);
    sendOk("{\"ok\":true,\"calibrating\":true}");
}

static void handleCalStop(int id) {
    if (id < 0 || id >= cfg.pumpCount) { sendErr(404, "Pump not found"); return; }
    JsonDocument doc;
    if (!parseBody(doc)) { sendErr(400, "Invalid JSON"); return; }
    float measured = doc["measured"] | 0.0f;
    if (measured <= 0.0f) { sendErr(400, "measured must be > 0"); return; }
    String ts   = getNowTimestamp();
    String date = getTodayDate();
    if (!stopCalibration(id, measured, ts.c_str(), date.c_str())) {
        sendErr(400, "Calibration not in progress");
        return;
    }
    char buf[64];
    snprintf(buf, sizeof(buf), "{\"ok\":true,\"calFactor\":%.4f}", cfg.pumps[id].calFactor);
    sendJson(200, buf);
}

static void handleGetSchedules() {
    String out = "[";
    for (int i = 0; i < cfg.scheduleCount; i++) {
        if (i) out += ',';
        out += schedToJson(cfg.schedules[i]);
    }
    out += "]";
    sendJson(200, out);
}

static bool schedFromJson(JsonObject& s, ScheduleConfig& sc) {
    if (s["pumpId"].isNull() || s["volumeMl"].isNull() ||
        s["hour"].isNull()   || s["minute"].isNull()) return false;
    sc.pumpId   = s["pumpId"];
    sc.volumeMl = s["volumeMl"];
    sc.hour     = s["hour"];
    sc.minute   = s["minute"];
    sc.enabled  = s["enabled"] | true;
    sc.oneTime  = s["oneTime"] | false;
    strlcpy(sc.lastFiredDate, s["lastFiredDate"] | "", sizeof(sc.lastFiredDate));
    JsonArray days = s["days"].as<JsonArray>();
    for (int d = 0; d < 7; d++) sc.days[d] = days.size() > 0 ? (bool)days[d] : true;
    return true;
}

static void handleAddSchedule() {
    if (cfg.scheduleCount >= MAX_SCHEDULES) { sendErr(400, "Max schedules reached"); return; }
    JsonDocument doc;
    if (!parseBody(doc)) { sendErr(400, "Invalid JSON"); return; }
    ScheduleConfig& sc = cfg.schedules[cfg.scheduleCount];
    sc.id = cfg.scheduleCount;
    JsonObject obj = doc.as<JsonObject>();
    if (!schedFromJson(obj, sc)) { sendErr(400, "Missing fields"); return; }
    cfg.scheduleCount++;
    saveConfig();
    sendJson(201, schedToJson(sc));
}

static void handleUpdateSchedule(int id) {
    if (id < 0 || id >= cfg.scheduleCount) { sendErr(404, "Schedule not found"); return; }
    JsonDocument doc;
    if (!parseBody(doc)) { sendErr(400, "Invalid JSON"); return; }
    ScheduleConfig& sc = cfg.schedules[id];
    JsonObject obj = doc.as<JsonObject>();
    schedFromJson(obj, sc);   // partial update ok; missing keys leave values unchanged
    saveConfig();
    sendJson(200, schedToJson(sc));
}

static void handleDeleteSchedule(int id) {
    if (id < 0 || id >= cfg.scheduleCount) { sendErr(404, "Schedule not found"); return; }
    for (int i = id; i < cfg.scheduleCount - 1; i++) {
        cfg.schedules[i]    = cfg.schedules[i + 1];
        cfg.schedules[i].id = i;
    }
    cfg.scheduleCount--;
    saveConfig();
    sendOk();
}

static void handleGetTemp() {
    float t  = tempGetCurrent();
    float mn = tempGetMin();
    float mx = tempGetMax();
    char buf[256];
    snprintf(buf, sizeof(buf),
        "{\"ok\":true,\"current\":%s,\"min\":%s,\"max\":%s,"
        "\"unit\":\"%c\",\"lastRead\":\"%s\","
        "\"alertMin\":%.1f,\"alertMax\":%.1f,\"alert\":%s}",
        isnan(t)  ? "null" : String(t,  2).c_str(),
        isnan(mn) ? "null" : String(mn, 2).c_str(),
        isnan(mx) ? "null" : String(mx, 2).c_str(),
        cfg.tempUnit,
        tempGetLastReadTimestamp().c_str(),
        cfg.tempAlertMin, cfg.tempAlertMax,
        tempIsAlertActive() ? "true" : "false");
    sendJson(200, buf);
}

static void handleGetTempHistory() {
    sendJson(200, getTempLogs(100));
}

static void handleGetSettings() {
    char unit[2] = {cfg.tempUnit, 0};
    JsonDocument doc;
    doc["systemName"]     = cfg.systemName;
    doc["maxDailyDoseMl"] = cfg.maxDailyDoseMl;
    doc["doseDelaySec"]   = cfg.doseDelaySec;
    doc["ntpServer"]      = cfg.ntpServer;
    doc["tzOffsetSec"]    = cfg.tzOffsetSec;
    doc["tempEnabled"]    = cfg.tempEnabled;
    doc["tempUnit"]       = unit;
    doc["tempAlertMin"]   = cfg.tempAlertMin;
    doc["tempAlertMax"]   = cfg.tempAlertMax;
    doc["tempIntervalSec"]= cfg.tempIntervalSec;
    String out;
    serializeJson(doc, out);
    sendJson(200, out);
}

static void handleUpdateSettings() {
    JsonDocument doc;
    if (!parseBody(doc)) { sendErr(400, "Invalid JSON"); return; }
    if (!doc["systemName"].isNull())     strlcpy(cfg.systemName, doc["systemName"],   sizeof(cfg.systemName));
    if (!doc["ntpServer"].isNull())      strlcpy(cfg.ntpServer,  doc["ntpServer"],    sizeof(cfg.ntpServer));
    if (!doc["maxDailyDoseMl"].isNull()) cfg.maxDailyDoseMl  = doc["maxDailyDoseMl"];
    if (!doc["doseDelaySec"].isNull())   cfg.doseDelaySec    = doc["doseDelaySec"];
    if (!doc["tzOffsetSec"].isNull())    cfg.tzOffsetSec     = doc["tzOffsetSec"];
    if (!doc["tempEnabled"].isNull())    cfg.tempEnabled     = doc["tempEnabled"];
    if (!doc["tempUnit"].isNull()) {
        const char* u = doc["tempUnit"];
        cfg.tempUnit = u[0];
    }
    if (!doc["tempAlertMin"].isNull())    cfg.tempAlertMin    = doc["tempAlertMin"];
    if (!doc["tempAlertMax"].isNull())    cfg.tempAlertMax    = doc["tempAlertMax"];
    if (!doc["tempIntervalSec"].isNull()) cfg.tempIntervalSec = doc["tempIntervalSec"];
    saveConfig();
    handleGetSettings();
}

static void handleReset() {
    clearAllLogs();
    LittleFS.remove("/config.json");
    sendOk("{\"ok\":true,\"rebooting\":true}");
    delay(500);
    ESP.restart();
}

static void handleWifiReset() {
    sendOk("{\"ok\":true,\"rebooting\":true}");
    delay(500);
    WiFi.disconnect(true, true);   // erase stored credentials
    ESP.restart();
}

// ── OTA ──────────────────────────────────────────────────────────────────────

static const char OTA_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head>
<title>AquaDose OTA</title>
<style>body{font-family:sans-serif;max-width:480px;margin:40px auto;padding:0 16px}
button{padding:10px 24px;background:#0d6efd;color:#fff;border:none;border-radius:6px;cursor:pointer}</style>
</head><body>
<h2>Firmware OTA Update</h2>
<form method="POST" action="/update" enctype="multipart/form-data">
  <p><input type="file" name="firmware" accept=".bin" required></p>
  <p><button type="submit">Upload Firmware</button></p>
</form>
<p style="color:#888;font-size:.85em">
  File: <code>.pio/build/esp32dev/firmware.bin</code><br>
  The device reboots automatically after a successful upload.
</p>
<p><a href="/">← Back to dashboard</a></p>
</body></html>
)rawliteral";

static void handleOtaPage() {
    addCors();
    server.send_P(200, "text/html", OTA_HTML);
}

static void handleOtaUploadDone() {
    addCors();
    bool ok = !Update.hasError();
    server.send(200, "text/plain", ok ? "OK – rebooting" : "FAIL");
    delay(200);
    if (ok) ESP.restart();
}

static void handleOtaUpload() {
    HTTPUpload& upload = server.upload();
    if (upload.status == UPLOAD_FILE_START) {
        Serial.printf("[OTA] Start: %s\n", upload.filename.c_str());
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Update.printError(Serial);
    } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (Update.write(upload.buf, upload.currentSize) != upload.currentSize)
            Update.printError(Serial);
    } else if (upload.status == UPLOAD_FILE_END) {
        if (Update.end(true)) Serial.printf("[OTA] Done: %u bytes\n", upload.totalSize);
        else Update.printError(Serial);
    }
}

// ── main dispatcher ───────────────────────────────────────────────────────────

static void handleRequest() {
    // Handle CORS pre-flight
    if (server.method() == HTTP_OPTIONS) {
        addCors();
        server.send(204);
        return;
    }

    String uri    = server.uri();
    HTTPMethod m  = server.method();

    if (!uri.startsWith("/api/")) {
        // Silence browser favicon requests — avoids VFS error log and serves nothing useful
        if (uri == "/favicon.ico") {
            server.send(204);
            return;
        }

        // Serve static file from LittleFS; SPA fallback to index.html.
        // Always send a response — a missing response leaves the TCP connection
        // open and eventually triggers the WDT.
        if (!serveFile(uri) && !serveFile("/index.html")) {
            addCors();
            server.send(503, "text/plain",
                "Filesystem not uploaded. Run: pio run --target uploadfs");
        }
        return;
    }

    auto p = splitUri(uri);
    // p[0]="api", p[1]=resource, p[2]=id/sub, ...

    if (p.size() < 2) { sendErr(404, "Not found"); return; }

    const String& res = p[1];

    // /api/status
    if (res == "status" && m == HTTP_GET) { handleGetStatus(); return; }

    // /api/pumps[/:id[/action]]
    if (res == "pumps") {
        if (p.size() == 2) {
            if (m == HTTP_GET)  { handleGetPumps(); return; }
            if (m == HTTP_POST) { handleAddPump();  return; }
        }
        if (p.size() == 3) {
            int id = p[2].toInt();
            if (m == HTTP_PUT)    { handleUpdatePump(id); return; }
            if (m == HTTP_DELETE) { handleDeletePump(id); return; }
        }
        if (p.size() == 4) {
            int id = p[2].toInt();
            if (p[3] == "dose"  && m == HTTP_POST) { handleDosePump(id); return; }
            if (p[3] == "test"  && m == HTTP_POST) { handleTestPump(id); return; }
        }
        if (p.size() == 5 && p[3] == "calibrate") {
            int id = p[2].toInt();
            if (p[4] == "start" && m == HTTP_POST) { handleCalStart(id); return; }
            if (p[4] == "stop"  && m == HTTP_POST) { handleCalStop(id);  return; }
        }
    }

    // /api/schedules[/:id]
    if (res == "schedules") {
        if (p.size() == 2) {
            if (m == HTTP_GET)  { handleGetSchedules(); return; }
            if (m == HTTP_POST) { handleAddSchedule();  return; }
        }
        if (p.size() == 3) {
            int id = p[2].toInt();
            if (m == HTTP_PUT)    { handleUpdateSchedule(id); return; }
            if (m == HTTP_DELETE) { handleDeleteSchedule(id); return; }
        }
    }

    // /api/temp[/history]
    if (res == "temp") {
        if (p.size() == 2 && m == HTTP_GET) { handleGetTemp(); return; }
        if (p.size() == 3 && p[2] == "history" && m == HTTP_GET) {
            handleGetTempHistory(); return;
        }
    }

    // /api/settings
    if (res == "settings") {
        if (m == HTTP_GET)  { handleGetSettings();    return; }
        if (m == HTTP_POST) { handleUpdateSettings(); return; }
    }

    // /api/logs/*
    if (res == "logs") {
        if (p.size() == 3) {
            if (p[2] == "dose"   && m == HTTP_GET) { sendJson(200, getDoseLogs());  return; }
            if (p[2] == "temp"   && m == HTTP_GET) { sendJson(200, getTempLogs());  return; }
            if (p[2] == "errors" && m == HTTP_GET) { sendJson(200, getErrorLogs()); return; }
        }
        if (p.size() == 4 && p[3] == "csv") {
            addCors();
            server.sendHeader("Content-Disposition", "attachment; filename=dose_log.csv");
            if (p[2] == "dose" && m == HTTP_GET) { server.send(200, "text/csv", getDoseLogCsv()); return; }
            server.sendHeader("Content-Disposition", "attachment; filename=temp_log.csv");
            if (p[2] == "temp" && m == HTTP_GET) { server.send(200, "text/csv", getTempLogCsv()); return; }
        }
    }

    // /api/reset
    if (res == "reset" && m == HTTP_POST) { handleReset(); return; }

    // /api/wifi/reset
    if (res == "wifi" && p.size() == 3 && p[2] == "reset" && m == HTTP_POST) {
        handleWifiReset(); return;
    }

    sendErr(404, "Not found");
}

// ── setup ─────────────────────────────────────────────────────────────────────

void webServerSetup() {
    server.on("/update", HTTP_GET,  handleOtaPage);
    server.on("/update", HTTP_POST, handleOtaUploadDone, handleOtaUpload);
    server.onNotFound(handleRequest);
    server.begin();
    Serial.println("[WEB] Server started on port 80");
}

void webServerHandle() {
    server.handleClient();
}
