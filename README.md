SensorFlow – Water Flow Meter (v2)
Overview

This project turns a Seeed XIAO ESP32-C3 into a portable water-flow meter with a 128×64 OLED and periodic uploads to ThingSpeak.

Works offline (local display only) if Wi-Fi or the ThingSpeak key is missing.

Works online as soon as Wi-Fi is available and a valid Write API Key is stored via the serial console.

Multiple stations share one ThingSpeak channel: each station writes its total volume (L) into its own field (1–8).

Features

Hall/open-collector flow sensor → live flow rate (L/min) and cumulative volume (L).

OLED UI (I²C 128×64):

Top: STATION N

Center: large total volume (XX.XX L)

Bottom: flow rate (Debit X.X L/min)

Top-right circular network indicator:

empty = offline

blinking = reconnecting

filled = connected

Top-left badge: T shows when the ThingSpeak key is missing

Serial commands for station ID and key management.

Automatic upload to ThingSpeak every 20 s.

Hardware
Part	Notes
MCU	Seeed XIAO ESP32-C3
OLED SSD1306 128×64 (I²C)	SDA → GPIO 6, SCL → GPIO 7, addr 0x3C
Flow sensor (open-collector / Hall)	Signal → GPIO 2, INPUT_PULLUP enabled
Power	Power the sensor per its datasheet (3.3 V or 5 V). Common GND with the MCU is required.
Software Requirements
Arduino IDE

Arduino IDE 2.x recommended

ESP32 core (Espressif):

File → Preferences → Additional Boards Manager URLs

https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json


Tools → Board → Boards Manager… → search esp32 → Install

Select board: Tools → Board → esp32 → Seeed XIAO ESP32C3

Libraries (Library Manager)

Adafruit GFX Library

Adafruit SSD1306

Adafruit BusIO (dependency)

ThingSpeak

Preferences (bundled with ESP32 core)

Build & Flash

Open the .ino in Arduino IDE.

Select the correct Port and Board (Seeed XIAO ESP32C3).

Click Upload.

If compilation fails, ensure the libraries above are installed and you’re on a recent ESP32 3.x core.

Configuration
1) Wi-Fi (fixed in code)

Edit these lines if needed:

#define WIFI_SSID     "OLF"
#define WIFI_PASSWORD "WEDOIT2025"


The device connects at boot and retries every 5 s if disconnected.

2) ThingSpeak channel & fields

Shared channel (in code):

#define CHANNEL_ID 3114959


Each station writes its total liters to its own field (1..8).

Upload period:

#define THINGSPEAK_PERIOD_MS 20000UL

3) Serial console (115200 baud)

Available commands:

Command	Description
SETKEY <key>	Save the ThingSpeak Write API Key
SETID <n>	Set station ID (and hence the Field) with n in 1..8
GETID	Print current station ID
K	Erase the stored ThingSpeak key
WIFI	Print Wi-Fi status and IP
SEND	Force an immediate ThingSpeak upload

Examples

SETKEY ABCDEFGHIJKLMNOP1234567890ABCD
SETID 3
GETID
SEND

Display Behavior

Line 1: STATION N

Line 2 (large): total volume, %.2f L

Bottom: flow rate, Debit %.1f L/min

Top-right circle: Wi-Fi status (empty / blinking / filled)

Top-left T: ThingSpeak key missing

Data Model (ThingSpeak)

Field N (1..8): Total volume (L) of Station N

Flow rate is displayed locally but not uploaded in this version.

Calibration

Pulse-to-flow conversion:

flowLpm = pulsesPerSec / CALIBRATION_K;   // default 7.5


Reference values:

Sensor model	Pulses/s @ 1 L/min	CALIBRATION_K
YF-S201	7.5	7.5
YF-S401	4.5	4.5
YF-S402	6.6	6.6
FS300A	5.5	5.5

Tip: Validate by measuring a known volume and adjusting CALIBRATION_K.

Persistence (NVS)

Stored under the app namespace:

tskey – ThingSpeak Write API Key

station_id – Station ID (clamped to 1..8)

Key Constants (for reference)
// Pins (XIAO ESP32-C3)
const int SDA_PIN = 6, SCL_PIN = 7;   // OLED I²C
const int FLOW_PIN = 2;               // Flow sensor (INPUT_PULLUP)

// Measurement
const float    CALIBRATION_K       = 7.5;
const uint32_t SAMPLE_PERIOD_MS    = 1000;

// ThingSpeak
#define CHANNEL_ID               3114959
#define THINGSPEAK_PERIOD_MS     20000UL
#define MAX_TS_FIELDS            8

Troubleshooting
Symptom	Likely Cause	Fix
No OLED output	Wrong I²C wiring or address	Use SDA=6, SCL=7, address 0x3C
Wi-Fi stays offline	Wrong SSID/password	Edit WIFI_SSID, WIFI_PASSWORD in code
T badge on screen	Missing ThingSpeak key	Run SETKEY <key> over serial
HTTP code ≠ 200	Wrong key or channel access	Verify the Write API Key and CHANNEL_ID
Flow/total stuck at 0	Sensor not powered/wired	Confirm sensor power and signal on GPIO 2 (with pull-up)
Safety & Notes

Share GND between the flow sensor and the MCU.

Some flow sensors are 5 V devices: check that the signal is open-collector and safe for the ESP32-C3 input with pull-up to 3.3 V.

License

CC-BY-SA / GPLv3

Acknowledgments

Espressif ESP32 Arduino Core

ThingSpeak client library

Adafruit GFX / SSD1306 libraries