#include "logger.h"
#include <LittleFS.h>
#include <vector>

#define DOSE_LOG_PATH   "/dose_log.jsonl"
#define TEMP_LOG_PATH   "/temp_log.jsonl"
#define ERROR_LOG_PATH  "/error_log.jsonl"

#define DOSE_MAX_LINES  200
#define TEMP_MAX_LINES  2880   // 24h @ 30s
#define ERROR_MAX_LINES 100

void loggerInit() {
    // Pre-create all log files so subsequent "r" opens never hit a missing-file error.
    // Opening a non-existent file in "r" mode on ESP32 core v2.x logs an E-level
    // VFS error every time — pre-creating eliminates that noise.
    const char* files[] = {DOSE_LOG_PATH, TEMP_LOG_PATH, ERROR_LOG_PATH, nullptr};
    for (int i = 0; files[i]; i++) {
        File f = LittleFS.open(files[i], "r");
        if (!f) {
            // File missing — create it empty with "w", then it will persist for "a" writes
            File g = LittleFS.open(files[i], "w");
            if (g) g.close();
        } else {
            f.close();
        }
    }
}

static void trimFile(const char* path, int keepLines) {
    File f = LittleFS.open(path, "r");
    if (!f) return;

    std::vector<String> lines;
    lines.reserve(keepLines + 50);
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (line.length() > 0) lines.push_back(line);
    }
    f.close();

    if ((int)lines.size() <= keepLines) return;

    File out = LittleFS.open(path, "w");
    if (!out) return;
    int start = (int)lines.size() - keepLines;
    for (int i = start; i < (int)lines.size(); i++) {
        out.println(lines[i]);
    }
    out.close();
}

static int countLines(const char* path) {
    File f = LittleFS.open(path, "r");
    if (!f) return 0;
    int count = 0;
    while (f.available()) {
        if (f.read() == '\n') count++;
    }
    f.close();
    return count;
}

static void appendLine(const char* path, const String& line, int maxLines) {
    // Try "a" (append); if the file is missing on ESP32 core v2.x "a" returns null.
    // Fall back to "w" (create empty) then re-open with "a".
    File f = LittleFS.open(path, "a");
    if (!f) {
        File c = LittleFS.open(path, "w");
        if (c) c.close();
        f = LittleFS.open(path, "a");
    }
    if (f) {
        f.println(line);
        f.close();
    }
    // Trim only when well over limit to avoid frequent rewrites
    static uint16_t doseCnt = 0, tempCnt = 0, errCnt = 0;
    uint16_t* cnt = (path[1] == 'd') ? &doseCnt : (path[1] == 't') ? &tempCnt : &errCnt;
    (*cnt)++;
    if (*cnt >= 50) {
        *cnt = 0;
        if (countLines(path) > maxLines + 50) {
            trimFile(path, maxLines);
        }
    }
}

// Returns JSON array of last N lines from a JSONL file
static String readLastLines(const char* path, int maxEntries) {
    File f = LittleFS.open(path, "r");
    if (!f) return "[]";

    std::vector<String> lines;
    lines.reserve(maxEntries + 10);
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (line.length() > 0) lines.push_back(line);
    }
    f.close();

    String result = "[";
    int start = (int)lines.size() > maxEntries ? (int)lines.size() - maxEntries : 0;
    for (int i = start; i < (int)lines.size(); i++) {
        if (i > start) result += ',';
        result += lines[i];
    }
    result += "]";
    return result;
}

void logDose(const char* pumpName, float volumeMl, unsigned long durationMs, const char* timestamp) {
    char buf[128];
    snprintf(buf, sizeof(buf),
        "{\"ts\":\"%s\",\"pump\":\"%s\",\"vol\":%.2f,\"dur\":%lu}",
        timestamp, pumpName, volumeMl, durationMs);
    appendLine(DOSE_LOG_PATH, buf, DOSE_MAX_LINES);
}

void logTemp(float tempC, const char* timestamp) {
    char buf[64];
    snprintf(buf, sizeof(buf), "{\"ts\":\"%s\",\"t\":%.2f}", timestamp, tempC);
    appendLine(TEMP_LOG_PATH, buf, TEMP_MAX_LINES);
}

void logError(const char* message, const char* timestamp) {
    char buf[160];
    snprintf(buf, sizeof(buf), "{\"ts\":\"%s\",\"msg\":\"%s\"}", timestamp, message);
    appendLine(ERROR_LOG_PATH, buf, ERROR_MAX_LINES);
}

String getDoseLogs(int maxEntries)  { return readLastLines(DOSE_LOG_PATH,  maxEntries); }
String getTempLogs(int maxEntries)  { return readLastLines(TEMP_LOG_PATH,  maxEntries); }
String getErrorLogs(int maxEntries) { return readLastLines(ERROR_LOG_PATH, maxEntries); }

String getDoseLogCsv() {
    String csv = "Timestamp,Pump,Volume_mL,Duration_ms\n";
    File f = LittleFS.open(DOSE_LOG_PATH, "r");
    if (!f) return csv;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (line.length() == 0) continue;
        // Parse: {"ts":"...","pump":"...","vol":...,"dur":...}
        int ts1   = line.indexOf('"', line.indexOf("\"ts\"")  + 5);
        int ts2   = line.indexOf('"', ts1 + 1);
        int pu1   = line.indexOf('"', line.indexOf("\"pump\"") + 7);
        int pu2   = line.indexOf('"', pu1 + 1);
        int vo1   = line.indexOf(':', line.indexOf("\"vol\"")) + 1;
        int vo2   = line.indexOf(',', vo1);
        int du1   = line.indexOf(':', line.indexOf("\"dur\"")) + 1;
        int du2   = line.indexOf('}', du1);
        if (ts1 < 0 || pu1 < 0 || vo1 < 0 || du1 < 0) continue;
        csv += line.substring(ts1 + 1, ts2) + ',';
        csv += line.substring(pu1 + 1, pu2) + ',';
        csv += line.substring(vo1, vo2) + ',';
        csv += line.substring(du1, du2) + '\n';
    }
    f.close();
    return csv;
}

String getTempLogCsv() {
    String csv = "Timestamp,Temperature_C\n";
    File f = LittleFS.open(TEMP_LOG_PATH, "r");
    if (!f) return csv;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (line.length() == 0) continue;
        int ts1 = line.indexOf('"', line.indexOf("\"ts\"") + 5);
        int ts2 = line.indexOf('"', ts1 + 1);
        int t1  = line.indexOf(':', line.indexOf("\"t\"")) + 1;
        int t2  = line.indexOf('}', t1);
        if (ts1 < 0 || t1 < 0) continue;
        csv += line.substring(ts1 + 1, ts2) + ',';
        csv += line.substring(t1, t2) + '\n';
    }
    f.close();
    return csv;
}

void clearAllLogs() {
    LittleFS.remove(DOSE_LOG_PATH);
    LittleFS.remove(TEMP_LOG_PATH);
    LittleFS.remove(ERROR_LOG_PATH);
}
