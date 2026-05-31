# AquaDose — ESP32 Aquarium Dosing Controller

An ESP32-based automatic aquarium dosing system with up to 8 peristaltic pumps, a web-based UI, REST API, and temperature monitoring. All configuration and scheduling is done through a browser — no app required.

---

## Features

- **Up to 8 peristaltic pumps** — individually named, enabled/disabled, and calibrated
- **Dose scheduling** — day-of-week schedules with hour/minute precision; one-time doses supported
- **Pump calibration** — two-step measured-volume calibration stores mL/sec factor per pump
- **Daily dose limit** — configurable maximum mL per pump per day with midnight reset
- **DS18B20 temperature monitoring** — non-blocking reads, min/max tracking, configurable alerts, °C or °F
- **NTP time sync** — configurable server and timezone offset (default IST UTC+5:30)
- **LittleFS logging** — JSONL dose log, temperature log, and error log; auto-trimmed at 50-write intervals
- **Web UI** — single-page app with 5 tabs: Dashboard, Pumps, Schedules, Logs, Settings
- **OTA firmware update** — browser-based HTTP upload at `/update`
- **WiFi provisioning** — captive-portal AP on first boot (or after WiFi reset)
- **Hardware watchdog** — 30s WDT enabled after WiFi connects

---

## Hardware

### Bill of Materials

| Component | Details |
|-----------|---------|
| Microcontroller | ESP32 DevKit v1 |
| Pumps | 1–8 × 12V DC peristaltic pumps |
| Driver | ULN2003A Darlington array (or equivalent relay board) |
| Temperature sensor | DS18B20 waterproof probe |
| Pull-up resistor | 4.7 kΩ (DS18B20 data line to 3.3V) |
| Power supply | 12V DC |
| Buck converter | LM2596 (12V → 5V for ESP32) |

### GPIO Map

| GPIO | Function |
|------|----------|
| 15 | Pump 1 (ULN2003 IN1) |
| 4 | Pump 2 (IN2) |
| 5 | Pump 3 (IN3) |
| 18 | Pump 4 (IN4) |
| 19 | Pump 5 (IN5) |
| 21 | Pump 6 (IN6) |
| 22 | Pump 7 (IN7) |
| 23 | Pump 8 (IN8) |
| 32 | DS18B20 data (1-Wire) |

### Wiring Overview

```
12V PSU ──► LM2596 buck ──► ESP32 5V pin
        └──► ULN2003 COM (pump common +)

ESP32 GPIO 15/4/5/18/19/21/22/23 ──► ULN2003 IN1–IN8
ULN2003 OUT1–OUT8 ──► Pump – terminals
Pump + terminals ──► 12V rail

ESP32 GPIO 32 ──┬──► DS18B20 DATA
                └── 4.7kΩ ──► 3.3V
ESP32 GND ──────────► DS18B20 GND
ESP32 3.3V ─────────► DS18B20 VCC  (3-wire mode)
```

> The ULN2003 is an open-collector driver — it sinks current through the pump when the ESP32 GPIO is HIGH and the pump's positive terminal is connected to 12V.

---

## Firmware

### Stack

- **Platform:** PlatformIO, Arduino framework, ESP32 core v2.x
- **Filesystem:** LittleFS (`/config.json`, `/dose_log.jsonl`, `/temp_log.jsonl`, `/error_log.jsonl`)
- **Libraries:**
  - `tzapu/WiFiManager ^2.0.17` — captive-portal WiFi provisioning
  - `bblanchon/ArduinoJson ^7.0.0` — config and API serialisation
  - `arduino-libraries/NTPClient ^3.2.1` — time sync
  - `paulstoffregen/OneWire ^2.3.8` + `milesburton/DallasTemperature ^3.11.0` — DS18B20

### Module Layout

```
src/
├── main.cpp          — setup/loop, NTP helpers, time functions
├── config.h/.cpp     — SystemConfig struct, LittleFS JSON load/save/reset
├── pumps.h/.cpp      — non-blocking GPIO control, calibration state machine
├── scheduler.h/.cpp  — once-per-minute check, day-of-week + lastFiredDate guard
├── temperature.h/.cpp— DS18B20 non-blocking state machine (IDLE → REQUESTED → IDLE)
├── logger.h/.cpp     — JSONL append, auto-trim after every 50 writes
└── web_server.h/.cpp — all HTTP routes via onNotFound dispatcher + URI segment parser

data/
├── index.html        — single-page app shell
├── style.css         — UI styles
└── app.js            — tab logic, REST calls, Chart.js temperature graph
```

### Configuration (`SystemConfig`)

| Field | Default | Description |
|-------|---------|-------------|
| `systemName` | `AquaDose` | mDNS hostname and AP name |
| `maxDailyDoseMl` | configurable | Per-pump daily dose cap |
| `doseDelaySec` | configurable | Minimum gap between doses |
| `ntpServer` | `pool.ntp.org` | NTP pool server |
| `tzOffsetSec` | `19800` | UTC+5:30 (IST) |
| `tempEnabled` | `true` | Enable DS18B20 |
| `tempUnit` | `C` | `C` or `F` |
| `tempAlertMin/Max` | configurable | Alert thresholds |
| `tempIntervalSec` | configurable | Sensor polling interval |

---

## REST API

All endpoints return JSON. CORS is open (`*`).

| Method | Endpoint | Description |
|--------|----------|-------------|
| GET | `/api/status` | System status, uptime, IP, NTP sync state |
| GET / POST | `/api/settings` | Read or update SystemConfig fields |
| GET | `/api/pumps` | List all pumps |
| POST | `/api/pumps` | Add a pump |
| GET / PUT / DELETE | `/api/pumps/:id` | Read, update, or delete a pump |
| POST | `/api/pumps/:id/dose` | Trigger a dose `{volume: mL}` |
| POST | `/api/pumps/:id/test` | Run pump for 1 second |
| POST | `/api/pumps/:id/calibrate/start` | Start calibration run |
| POST | `/api/pumps/:id/calibrate/stop` | Stop calibration; optionally pass `{measured: mL}` to save factor |
| GET | `/api/schedules` | List all schedules |
| POST | `/api/schedules` | Create a schedule |
| GET / PUT / DELETE | `/api/schedules/:id` | Read, update, or delete a schedule |
| GET | `/api/temp` | Current temperature, min, max, alert state |
| GET | `/api/temp/history` | Last N temperature readings from log |
| GET | `/api/logs/dose` | Dose log (JSONL) |
| GET | `/api/logs/temp` | Temperature log (JSONL) |
| GET | `/api/logs/errors` | Error log (JSONL) |
| GET | `/api/logs/dose/csv` | Dose log as CSV download |
| GET | `/api/logs/temp/csv` | Temperature log as CSV download |
| POST | `/api/reset` | Factory reset config |
| POST | `/api/wifi/reset` | Erase WiFi credentials and reboot |
| GET | `/update` | OTA firmware upload page |

---

## Web UI

The single-page app is served directly from LittleFS and requires no internet connection (except Chart.js which is loaded from CDN).

| Tab | Description |
|-----|-------------|
| **Dashboard** | Live status, pump states, current temperature, 24h temperature chart |
| **Pumps** | Add/edit/remove pumps, trigger manual dose, run test, calibrate |
| **Schedules** | Create/edit/delete dose schedules with day-of-week selection |
| **Logs** | Browse dose, temperature, and error logs; CSV export |
| **Settings** | Edit system name, dose limits, NTP server, timezone, temp thresholds |

Auto-refresh: status every 5 s, temperature chart every 30 s.

---

## Build & Deploy

### Prerequisites

- [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html) or the PlatformIO IDE extension for VS Code

### Flash firmware

```bash
pio run --target upload
```

### Upload web files to LittleFS

```bash
pio run --target uploadfs
```

### First-boot WiFi setup

1. Power on the ESP32 — it broadcasts an AP named **`AquaDose-Setup`**
2. Connect to that AP and navigate to `192.168.4.1`
3. Enter your WiFi credentials and save
4. The device reboots, connects to your network, and prints its IP to Serial

### Open the UI

```
http://<device-ip>/
```

Serial monitor (115200 baud) prints the assigned IP on boot.

---

## OTA Updates

Navigate to `http://<device-ip>/update`, select the compiled `.bin` file from `.pio/build/esp32dev/firmware.bin`, and click Upload.

---

## License

MIT
