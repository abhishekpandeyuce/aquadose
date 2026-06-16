# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

AquaDose is an ESP32-based aquarium dosing controller. The firmware (C++/Arduino) runs on an ESP32 DevKit v1 and exposes a REST API. A vanilla JS single-page app served from LittleFS provides the web UI.

## Build & Deploy

This project uses **PlatformIO** — not a standard Makefile or npm workflow.

```bash
pio run                        # Compile firmware only
pio run --target upload        # Compile and flash firmware to ESP32
pio run --target uploadfs      # Build and upload LittleFS image (web UI files in data/)
pio device monitor             # Open serial monitor at 115200 baud
```

There is no test framework. Validation is done on-device via the REST API and serial monitor.

## Architecture

### Firmware (`src/`)

Each module is a self-contained `.h`/`.cpp` pair. All modules share a single global `cfg` (`SystemConfig`) declared in `config.h`.

| Module | Responsibility |
|--------|---------------|
| `config.h/.cpp` | `SystemConfig` struct — all runtime settings. Persisted to `/config.json` on LittleFS via ArduinoJson. Call `saveConfig()` after any mutation. |
| `pumps.h/.cpp` | GPIO control via ULN2003 Darlington array. Non-blocking: tracks `PumpRunState` per pump (endMs, volumeMl, calibrating). `checkPumps()` is called every loop iteration and deactivates pins when `millis() >= endMs`. |
| `scheduler.h/.cpp` | Fires doses once per minute. Guards with `lastCheckedHour`/`lastCheckedMin` to avoid double-firing. Checks hour, minute, day-of-week, and `lastFiredDate` against each schedule. |
| `temperature.h/.cpp` | Non-blocking DS18B20 on GPIO 32 (OneWire). State machine: IDLE → request conversion → wait 800 ms → IDLE. Logs readings and fires alerts via `logger`. |
| `logger.h/.cpp` | Append-only JSONL logs for dose, temperature, and errors (`/dose_log.jsonl`, `/temp_log.jsonl`, `/error_log.jsonl`). Auto-trims every 50 writes to stay within LittleFS limits (max 200 dose / 2880 temp / 100 error entries). |
| `web_server.h/.cpp` | All HTTP routes handled via a single `onNotFound()` URI dispatcher. URI is split by `/` into segments. Returns JSON with open CORS headers. |

**`main.cpp` responsibilities:** WiFiManager captive-portal setup, NTP sync (hourly re-sync), hardware watchdog (30 s WDT), and the `loop()` calling `checkPumps()`, `checkScheduler()`, `checkTemperature()`.

### Frontend (`data/`)

- `index.html` — SPA shell with 5 tab buttons; all content rendered by JS.
- `app.js` — Global state object `S` (pumps, schedules, settings, status). Each tab has a `render*()` function. Auto-refresh: status every 5 s, temperature chart every 30 s. Chart.js loaded from CDN.
- `style.css` — Responsive CSS grid; no preprocessor.

After editing files in `data/`, run `pio run --target uploadfs` to push them to the device.

### Data Flow

```
NTP → current time → scheduler (once/min) → pump GPIO HIGH
                                          → logger (dose_log)
                                          → pump state machine (millis timeout) → GPIO LOW
```

Config mutations (from REST API) → `ArduinoJson` deserialize into `cfg` → `saveConfig()` → `/config.json` on LittleFS.

### Key Constants

- **GPIO pins for pumps:** 15, 4, 5, 18, 19, 21, 22, 23 (in `config.h`, `DEFAULT_PUMP_GPIOS`)
- **Temperature sensor GPIO:** 32
- **Max pumps:** 8, **Max schedules:** 32
- **Default timezone offset:** 19800 s (IST, UTC+5:30)
- **Logger in-memory buffer limits:** 200 dose, 2880 temp, 100 error entries

## REST API Quick Reference

All endpoints are under `/api/`. Requests and responses use `application/json`.

- `GET /api/status` — uptime, IP, time, temperature summary, pump activity
- `GET|POST /api/pumps` — list pumps / add pump
- `GET|PUT|DELETE /api/pumps/:id` — read / update / delete pump
- `POST /api/pumps/:id/dose` — `{ "volume": <mL> }` — manual dose
- `POST /api/pumps/:id/test` — 1-second test run
- `POST /api/pumps/:id/calibrate/start` and `/stop` — calibration (`stop` takes `{ "measured": <mL> }`)
- `GET|POST /api/schedules` and `GET|PUT|DELETE /api/schedules/:id`
- `GET /api/temp` / `GET /api/temp/history`
- `GET /api/logs/dose|temp|errors` and `/csv` variants
- `GET|POST /api/settings` — read / partial-update `SystemConfig` fields
- `POST /api/reset` — factory reset + reboot
- `POST /api/wifi/reset` — clear WiFi credentials + reboot

## LittleFS Layout

```
/config.json        ← SystemConfig (all settings, pumps, schedules)
/dose_log.jsonl     ← one JSON object per line
/temp_log.jsonl
/error_log.jsonl
```

OTA firmware updates are handled at `GET/POST /update` (multipart upload).
