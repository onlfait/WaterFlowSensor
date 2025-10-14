# SensorFlow – Water Flow Meter

## Overview
This project turns a **Seeed XIAO ESP32-C3** into a portable water-flow meter with an **OLED display** and optional **ThingSpeak** upload.  
It works fully **offline** (local display only). When Wi-Fi and a ThingSpeak **Write API Key** are configured, it periodically uploads:

- **Field 1**: Total volume (liters)  
- **Field 2**: Flow rate (L/min)

## Features
- **Flow sensor pulse input** → live **L/min** and cumulative **liters**.
- **OLED UI (128×64, I²C)** with:
- Title + large total volume, and current flow rate.
- **Top-right circle** network indicator:
  - empty = offline
  - blinking = reconnecting
  - filled = connected

- **Top-left badges**:
  - `C` when the configuration portal is running
  - `T` only if the ThingSpeak key is **missing**

- **WiFiManager captive portal** (non-blocking):
- SSID: `SensorFlow-Setup`, password: `configureme`
- Lets you enter the **ThingSpeak Write API Key** (stored in NVS)
- **BOOT button (GPIO 9)** actions after power-up:
- Hold **≥ 3 s** → open the configuration portal
- Hold **≥ 8 s** → factory reset (erase saved Wi-Fi + ThingSpeak key)

## Hardware
- **MCU**: Seeed **XIAO ESP32-C3**
- **Display**: SSD1306 128×64 OLED over **I²C**
- SDA → **GPIO 6**
- SCL → **GPIO 7**
- Address `0x3C`
- **Flow sensor**: open-collector / hall effect type
- Signal output → **GPIO 2**
- `USE_PULLUP = true` (internal pull-up enabled)
- **Button**: on-board **BOOT** button (GPIO 9) is used for configuration

> Power the flow sensor as specified by its datasheet (typically 5 V or 3.3 V) and connect **GNDs** together.

## Pinout Summary
| Function        | Pin         |
|-----------------|-------------|
| OLED SDA        | GPIO **6**  |
| OLED SCL        | GPIO **7**  |
| Flow signal     | GPIO **2**  |
| Config button   | GPIO **9** (BOOT) |

<p align="center">
  <img src="docs/WaterFlowSensor_schematic.png" title="WaterFlowSensor Schematic" width="250">
</p>

## Software Requirements
### Arduino IDE & Board Package
1. **Arduino IDE** (2.x recommended).  
2. Install **ESP32** core by Espressif:  
 - File → Preferences → *Additional Boards Manager URLs*:
   ```
   https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
   ```
 - Tools → Board → Boards Manager… → search **esp32** → Install.

3. Select board: **Seeed XIAO ESP32C3**  
 (Tools → Board → esp32 → *XIAO_ESP32C3*)

### Libraries (Install via Library Manager)
- **Adafruit GFX Library**
- **Adafruit SSD1306**
- **Adafruit BusIO** (dependency)
- **WiFiManager** (tzapu + @khoih-prog variant used by ESP32 core)
- **ThingSpeak**
- **Preferences** is included with ESP32 core (no extra install)

## Build & Flash
1. Open the provided `.ino` in Arduino IDE.  
2. Tools → select the correct **Port** and **Board** = *XIAO_ESP32C3*.  
3. Click **Upload**.

If compilation fails, ensure all libraries above are installed and the board package is **ESP32 core 3.3.0** (or a recent 3.x).

## ThingSpeak Setup
1. Create a **ThingSpeak Channel**.
2. Add (or confirm) fields:
 - **Field 1**: *Total liters*
 - **Field 2**: *Flow rate (L/min)*
3. Copy the **Write API Key**.
4. You will enter this key in the device’s config portal (see below).

## First Run & Configuration
### On-screen behavior
- On boot, the device shows **“WaterFlowSensor”** then **“Initialisation…”**.
- If you open the portal, a **full-screen “MODE CONFIG”** message appears for ~5 s:  
shows SSID `SensorFlow-Setup` and the portal URL `192.168.4.1`.

### Open the config portal (two ways)
- **Press & hold BOOT (GPIO 9) ≥ 3 s** shortly after power-up.  
The device starts an access point:
- SSID: `SensorFlow-Setup`
- Password: `configureme`
- Or via **Serial Monitor** (`115200` baud), send character **`C`**.

Then:
1. Connect your phone/PC to **SensorFlow-Setup**.  
2. A captive page should appear; if not, browse to `http://192.168.4.1`.  
3. Select your Wi-Fi, enter password.  
4. In the custom field **“ThingSpeak WRITE API Key”**, paste your key.  
5. Save → the device stores settings in NVS and resumes operation.

> The portal is **non-blocking**. Measurements and screen updates continue while it’s open. The top-left badge `C` remains visible while the portal is running.

## Normal Operation
The display shows:
- **Total** volume (liters) centered in large font.
- **Flow** (L/min) at the bottom.
- **Top-right circle** shows Wi-Fi state:
-   empty: offline
-   blinking: trying to reconnect
-   filled: connected

- **Top-left badges**:
- `C`: configuration portal running
- `T`: no ThingSpeak key set  
  (hidden when a key is present)

### Cloud upload
- If **Wi-Fi is connected** and a **ThingSpeak Write API Key** is set, the device posts **every 20 s**:
- Field 1 → total liters
- Field 2 → flow (L/min)

## Calibration
The constant `CALIBRATION_K` converts pulse rate to L/min:
```
flowLpm = pulsesPerSecond / CALIBRATION_K
```

Typical values:
| Sensor model | Pulses per second @ 1 L/min | `CALIBRATION_K` |
|--------------|------------------------------|------------------|
| YF-S201      | 7.5                          | 7.5              |
| YF-S401      | 4.5                          | 4.5              |
| YF-S402      | 6.6                          | 6.6              |
| FS300A       | 5.5                          | 5.5              |

Adjust `CALIBRATION_K` in the code to match your sensor and verify with a measured volume.

## Button & Serial Shortcuts
### BOOT (GPIO 9)
- **Hold ≥ 3 s** → start config portal (keeps existing Wi-Fi if you don’t save changes)
- **Hold ≥ 8 s** → **factory reset** (erases saved Wi-Fi + ThingSpeak key) and reboots

> Press after the sketch has started (avoid holding it during power-up to not enter bootloader mode).

### Serial commands (115200 baud)
- `C` → start config portal
- `W` → erase saved Wi-Fi, then reboot
- `K` → erase ThingSpeak key (keep Wi-Fi)
- `F` → full factory reset (Wi-Fi + ThingSpeak key), then reboot

## Configuration Reference
- **Config AP SSID**: `SensorFlow-Setup`  
- **Config AP Password**: `configureme`  
- **Portal timeout**: `CONFIG_PORTAL_TIMEOUT_SEC = 180` s  
- **ThingSpeak period**: `THINGSPEAK_PERIOD_MS = 20000` ms

You can edit these at the top of the sketch.

## Troubleshooting
- **Portal doesn’t show up**: connect manually to `SensorFlow-Setup` and open `http://192.168.4.1`. Some phones require turning off cellular data to prefer captive portals.
- **No Wi-Fi icon filled**: device is offline. Check credentials or network availability.
- **Badge `T` visible**: enter the ThingSpeak **Write API Key** in the portal.
- **No OLED output**: confirm wiring (SDA=6, SCL=7) and I²C address `0x3C`. Make sure the display is 128×64 SSD1306.
- **Flow always zero**: verify the sensor output goes to **GPIO 2**, and `USE_PULLUP = true` if the sensor is open-collector.

## Safety & Notes
- The config portal is **non-blocking**; the device remains usable during setup.  
- The ThingSpeak key is stored in **NVS** (Preferences). Use `K` or 8 s BOOT hold to clear it.
- No default ThingSpeak key is embedded in this build.

## License
CC-BY-SA GPLv3

## Acknowledgments
- Espressif **ESP32 Arduino Core**
- **WiFiManager** for captive portal
- **ThingSpeak** client library
- **Adafruit GFX / SSD1306** libraries

- The `.ino` sketch (from your repository)



