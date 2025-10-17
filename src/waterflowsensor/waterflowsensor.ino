// --- Type UI placé AVANT les includes ---
enum NetUiState { NET_OFF = 0, NET_RECONNECTING = 1, NET_ON = 2 };

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <ThingSpeak.h>
#include <Preferences.h>

// ---------- Réseau ----------
#define WIFI_SSID     "OLF"
#define WIFI_PASSWORD "WEDOIT2025"

// ---------- ThingSpeak ----------
#define CHANNEL_ID 3114959      // Channel commun pour toutes les stations
#define THINGSPEAK_PERIOD_MS 20000UL
#define MAX_TS_FIELDS 8

Preferences prefs;

// --- Clé ThingSpeak persistée ---
char TS_WRITE_KEY[33] = "";
const char* getActiveTsKey() {
  return TS_WRITE_KEY[0] ? TS_WRITE_KEY : nullptr;
}
void loadTsKey() {
  if (prefs.begin("app", true)) {
    String k = prefs.getString("tskey", "");
    prefs.end();
    k.toCharArray(TS_WRITE_KEY, sizeof(TS_WRITE_KEY));
  }
}
void saveTsKey(const char* key) {
  if (prefs.begin("app", false)) {
    prefs.putString("tskey", key ? key : "");
    prefs.end();
  }
  strlcpy(TS_WRITE_KEY, key ? key : "", sizeof(TS_WRITE_KEY));
}
void eraseTsKey() {
  if (prefs.begin("app", false)) {
    prefs.remove("tskey");
    prefs.end();
  }
  TS_WRITE_KEY[0] = '\0';
}

// --- Station ID persistante ---
int stationId = 1;
int clampStationId(int id) {
  if (id < 1) return 1;
  if (id > MAX_TS_FIELDS) return MAX_TS_FIELDS;
  return id;
}
int loadStationId() {
  int id = 1;
  if (prefs.begin("app", true)) {
    id = prefs.getInt("station_id", 1);
    prefs.end();
  }
  return clampStationId(id);
}
void saveStationId(int id) {
  id = clampStationId(id);
  if (prefs.begin("app", false)) {
    prefs.putInt("station_id", id);
    prefs.end();
  }
  stationId = id;
}

// --- OLED (XIAO ESP32-C3) ---
const int SDA_PIN = 6, SCL_PIN = 7;
const int OLED_WIDTH = 128, OLED_HEIGHT = 64;
Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);

// --- Débitmètre ---
const int FLOW_PIN = 2;
const bool USE_PULLUP = true;
const int EDGE_MODE = FALLING;

// --- Mesure ---
const float CALIBRATION_K = 7.5;
const uint32_t SAMPLE_PERIOD_MS = 1000;
volatile uint32_t pulseCount = 0;
uint32_t lastSampleMs = 0;
float flowLpm = 0.0;
float totalLitres = 0.0;

WiFiClient tsClient;
unsigned long lastSendMs = 0;

// --- Indicateur réseau ---
static uint32_t lastRetryMs = 0;
static uint32_t lastBlinkToggleMs = 0;
static bool blinkOn = false;

// ---------- Fonctions utilitaires ----------
void setDefaultFont() {
  display.setFont();
  display.setTextColor(WHITE);
  display.setTextWrap(false);
}
uint16_t textWidth(const String& s, uint8_t textSize = 1) {
  int16_t x1, y1; uint16_t w, h;
  display.setTextSize(textSize);
  display.getTextBounds(s, 0, 0, &x1, &y1, &w, &h);
  return w;
}
void printCentered(const String& s, int16_t y, uint8_t textSize = 1) {
  setDefaultFont();
  uint16_t w = textWidth(s, textSize);
  int16_t x = (OLED_WIDTH - w) / 2;
  if (x < 0) x = 0;
  display.setTextSize(textSize);
  display.setCursor(x, y);
  display.print(s);
}
void drawWifiIndicator(NetUiState state) {
  const int r = 3, x = OLED_WIDTH - r - 2, y = r + 2;
  if (state == NET_ON) display.fillCircle(x, y, r, WHITE);
  else if (state == NET_RECONNECTING) {
    if (blinkOn) display.fillCircle(x, y, r, WHITE);
    else display.drawCircle(x, y, r, WHITE);
  } else display.drawCircle(x, y, r, WHITE);
}
NetUiState getNetUiState(uint32_t nowMs) {
  if (WiFi.isConnected()) return NET_ON;
  if (nowMs - lastRetryMs <= 4000) return NET_RECONNECTING;
  return NET_OFF;
}
void showScreen(float flow, float total, NetUiState netState) {
  if (!isfinite(flow) || flow < 0) flow = 0;
  if (!isfinite(total) || total < 0) total = 0;
  display.clearDisplay();
  char title[20];
  snprintf(title, sizeof(title), "STATION %d", stationId);
  printCentered(title, 2, 1);
  display.drawFastHLine(0, 14, OLED_WIDTH, WHITE);
  char buf[20];
  snprintf(buf, sizeof(buf), "%.2f L", total);
  printCentered(String(buf), 25, 2);
  display.drawFastHLine(0, 48, OLED_WIDTH, WHITE);
  snprintf(buf, sizeof(buf), "Debit %.1f L/min", flow);
  printCentered(String(buf), 54, 1);
  if (!getActiveTsKey()) {
    display.setCursor(0, 0);
    display.print("T");
  }
  drawWifiIndicator(netState);
  display.display();
}

// ---------- Pulses ----------
void IRAM_ATTR onPulse() { pulseCount++; }

// ---------- Connexion Wi-Fi ----------
void connectWifiFixed(unsigned long timeoutMs = 7000) {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  unsigned long t0 = millis();
  while (!WiFi.isConnected() && (millis() - t0 < timeoutMs)) delay(50);
  if (WiFi.isConnected()) {
    Serial.printf("[WiFi] Connecte a %s | IP=%s | RSSI=%d dBm\n",
                  WIFI_SSID, WiFi.localIP().toString().c_str(), WiFi.RSSI());
  } else {
    Serial.println("[WiFi] Pas de connexion (hors-ligne).");
  }
}

// ---------- Envoi ThingSpeak ----------
bool sendToThingSpeak(float totalL) {
  const char* key = getActiveTsKey();
  if (!WiFi.isConnected() || !key) return false;
  int myField = clampStationId(stationId);
  ThingSpeak.setField(myField, totalL);
  ThingSpeak.setStatus(String("id=") + myField);
  int http = ThingSpeak.writeFields(CHANNEL_ID, key);
  if (http == 200) {
    Serial.printf("[TS] OK Field%d=%.3f\n", myField, totalL);
    return true;
  } else {
    Serial.printf("[TS] Echec HTTP %d (verifie la cle)\n", http);
    return false;
  }
}

// ---------- SETUP ----------
void setup() {
  Serial.begin(115200);
  delay(150);
  Wire.begin(SDA_PIN, SCL_PIN, 400000);
  display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  display.clearDisplay();
  printCentered("WaterFlowSensor", 2, 1);
  display.display();
  prefs.begin("app", true); prefs.end();
  loadTsKey();
  stationId = loadStationId();
  pinMode(FLOW_PIN, USE_PULLUP ? INPUT_PULLUP : INPUT);
  attachInterrupt(digitalPinToInterrupt(FLOW_PIN), onPulse, EDGE_MODE);
  connectWifiFixed();
  ThingSpeak.begin(tsClient);
  Serial.printf("[CFG] Station ID = %d (Field=%d)\n", stationId, stationId);
  Serial.println("[SER] SETID 1..8 | SETKEY <cle> | GETID | WIFI | SEND | K");
}

// ---------- LOOP ----------
void loop() {
  uint32_t now = millis();
  if (now - lastSampleMs >= SAMPLE_PERIOD_MS) {
    lastSampleMs = now;
    noInterrupts();
    uint32_t pulses = pulseCount;
    pulseCount = 0;
    interrupts();
    float pulsesPerSec = (1000.0f * pulses) / float(SAMPLE_PERIOD_MS);
    flowLpm = pulsesPerSec / CALIBRATION_K;
    totalLitres += (flowLpm / 60.0f);
  }
  if (!WiFi.isConnected() && (now - lastRetryMs >= 5000)) {
    lastRetryMs = now;
    Serial.println("[WiFi] Reconnexion...");
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
  if (now - lastBlinkToggleMs >= 500) { lastBlinkToggleMs = now; blinkOn = !blinkOn; }
  static uint32_t lastUi = 0;
  if (now - lastUi >= 200) { lastUi = now; showScreen(flowLpm, totalLitres, getNetUiState(now)); }
  if (WiFi.isConnected() && (now - lastSendMs >= THINGSPEAK_PERIOD_MS)) {
    lastSendMs = now;
    sendToThingSpeak(totalLitres);
  }
  // Commandes série
  if (Serial.available()) {
    String line = Serial.readStringUntil('\n'); line.trim();
    if (line.equalsIgnoreCase("K")) { eraseTsKey(); Serial.println("[SER] Cle ThingSpeak effacee."); }
    else if (line.startsWith("SETKEY ")) {
      String key = line.substring(7); key.trim();
      if (key.length() > 0 && key.length() <= 32) { saveTsKey(key.c_str()); Serial.println("[SER] Cle ThingSpeak enregistree."); }
      else Serial.println("[SER] Cle invalide.");
    }
    else if (line.startsWith("SETID ")) {
      int n = line.substring(6).toInt(); if (n >= 1 && n <= MAX_TS_FIELDS) { saveStationId(n); Serial.printf("[SER] Station ID=%d\n", stationId); }
      else Serial.printf("[SER] ID invalide (1..%d)\n", MAX_TS_FIELDS);
    }
    else if (line.equalsIgnoreCase("GETID")) Serial.printf("[SER] Station ID=%d\n", stationId);
    else if (line.equalsIgnoreCase("WIFI")) Serial.printf("[SER] WiFi=%s | IP=%s\n", WiFi.isConnected()?"OK":"KO", WiFi.localIP().toString().c_str());
    else if (line.equalsIgnoreCase("SEND")) { lastSendMs = 0; Serial.println("[SER] Envoi force."); }
  }
}
