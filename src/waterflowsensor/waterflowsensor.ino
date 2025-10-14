// --- Type UI placé AVANT les includes pour éviter les soucis de prototypes ---
enum NetUiState { NET_OFF = 0, NET_RECONNECTING = 1, NET_ON = 2 };

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ===== Réseau / Cloud =====
#include <WiFi.h>
#include <WiFiClient.h>
#include <ThingSpeak.h>
#include <WiFiManager.h>
#include <Preferences.h>   // NVS pour stocker la clé ThingSpeak

// ---------- Paramètres Wi-Fi / Portail ----------
#define AP_CONFIG_SSID      "SensorFlow-Setup"
#define AP_CONFIG_PASSWORD  "configureme"
#define CONFIG_PORTAL_TIMEOUT_SEC 180

// ---------- ThingSpeak ----------
#define THINGSPEAK_PERIOD_MS 20000UL  // >= 15000 ms
Preferences prefs;
char TS_WRITE_KEY[33] = "";           // buffer clé TS (jusqu'à 32 chars)
const char* getActiveTsKey() { return TS_WRITE_KEY[0] ? TS_WRITE_KEY : nullptr; }
void loadTsKey() {
  if (prefs.begin("app", true)) {
    String k = prefs.getString("tskey", "");
    prefs.end();
    k.toCharArray(TS_WRITE_KEY, sizeof(TS_WRITE_KEY));
  }
}
void saveTsKey(const char* key) {
  if (prefs.begin("app", false)) { prefs.putString("tskey", key ? key : ""); prefs.end(); }
  strlcpy(TS_WRITE_KEY, key ? key : "", sizeof(TS_WRITE_KEY));
}
void eraseTsKey() {
  if (prefs.begin("app", false)) { prefs.remove("tskey"); prefs.end(); }
  TS_WRITE_KEY[0] = '\0';
}

// Champ personnalisé dans le portail pour saisir la clé TS
WiFiManagerParameter tsKeyParam("tskey", "ThingSpeak WRITE API Key", TS_WRITE_KEY, 32);

// ===== OLED (XIAO ESP32-C3) =====
const int SDA_PIN = 6;
const int SCL_PIN = 7;
const int OLED_WIDTH = 128;
const int OLED_HEIGHT = 64;
const int OLED_RESET = -1;
const byte OLED_ADDR = 0x3C;
Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, OLED_RESET);

// ===== Débitmètre =====
const int FLOW_PIN = 2;
const bool USE_PULLUP = true;
const int EDGE_MODE = FALLING;

// ===== Mesure =====
const float CALIBRATION_K = 7.5;       // adapte selon ton capteur
const uint32_t SAMPLE_PERIOD_MS = 1000;

// ===== Bouton CONFIG (BOOT = GPIO9) =====
const int CONFIG_BTN_PIN = 9;
const uint32_t HOLD_CFG_MS = 3000;     // ≥ 3 s => portail
const uint32_t HOLD_FACTORY_MS = 8000; // ≥ 8 s => reset usine

// ===== Variables =====
volatile uint32_t pulseCount = 0;
uint32_t lastSampleMs = 0;
float flowLpm = 0.0;
float totalLitres = 0.0;

WiFiClient tsClient;
unsigned long lastSendMs = 0;

// --- Indicateur réseau (rond discret) ---
static uint32_t lastRetryMs = 0;
static uint32_t lastBlinkToggleMs = 0;
static bool blinkOn = false;
const uint16_t BLINK_PERIOD_MS = 500;      // 0,5 s
const uint16_t RECONNECT_WINDOW_MS = 4000; // fenêtre "reconnexion"

// --- Portail non bloquant ---
WiFiManager wm;                 // instance globale
bool portalRunning = false;     // vrai si le portail est actif

// --- UI config ---
uint32_t portalStartMs = 0;
const uint32_t CONFIG_MODAL_MS = 5000;  // durée de l’écran plein "MODE CONFIG"

// ---------------- Affichage ----------------
void setDefaultFont() { display.setFont(); display.setTextColor(WHITE); display.setTextWrap(false); }
uint16_t textWidth(const String &s, uint8_t textSize = 1) {
  int16_t x1, y1; uint16_t w, h; display.setTextSize(textSize); display.getTextBounds(s, 0, 0, &x1, &y1, &w, &h); return w;
}
void printCentered(const String &s, int16_t y, uint8_t textSize = 1) {
  setDefaultFont(); uint16_t w = textWidth(s, textSize); int16_t x = (OLED_WIDTH - w) / 2; if (x < 0) x = 0;
  display.setTextSize(textSize); display.setCursor(x, y); display.print(s);
}
void drawWifiIndicator(NetUiState state) {
  const int r = 3, x = OLED_WIDTH - r - 2, y = r + 2;
  if (state == NET_ON) display.fillCircle(x, y, r, WHITE);
  else if (state == NET_RECONNECTING) { if (blinkOn) display.fillCircle(x, y, r, WHITE); else display.drawCircle(x, y, r, WHITE); }
  else display.drawCircle(x, y, r, WHITE);
}
NetUiState getNetUiState(uint32_t nowMs) {
  if (WiFi.isConnected()) return NET_ON;
  if (nowMs - lastRetryMs <= RECONNECT_WINDOW_MS) return NET_RECONNECTING;
  return NET_OFF;
}

void showConfigScreen() {
  display.clearDisplay();
  printCentered("MODE CONFIG", 2, 1);
  display.drawFastHLine(0, 14, OLED_WIDTH, WHITE);

  display.setTextSize(1); setDefaultFont();
  display.setCursor(2, 24);
  display.print("SSID: "); display.print(AP_CONFIG_SSID);
  display.setCursor(2, 36);
  display.print("Ouvrez: 192.168.4.1");

  drawWifiIndicator(getNetUiState(millis()));
  display.display();
}

void showScreen(float flow, float total, NetUiState netState) {
  // --- Ecran plein pendant les premières secondes du portail ---
  if (portalRunning && (millis() - portalStartMs < CONFIG_MODAL_MS)) {
    showConfigScreen();
    return;
  }

  if (!isfinite(flow) || flow < 0) flow = 0;
  if (!isfinite(total) || total < 0) total = 0;

  display.clearDisplay();
  printCentered("DEBITMETRE", 2, 1);
  display.drawFastHLine(0, 14, OLED_WIDTH, WHITE);

  char buf[20];
  snprintf(buf, sizeof(buf), "%.2f L", total);
  printCentered(String(buf), 25, 2);

  display.drawFastHLine(0, 48, OLED_WIDTH, WHITE);
  snprintf(buf, sizeof(buf), "Debit %.1f L/min", flow);
  printCentered(String(buf), 54, 1);

  // Badges discrets en haut à gauche :
  // - "C" si portail actif
  // - "T" si la clé ThingSpeak est absente
  display.setTextSize(1); setDefaultFont();
  display.setCursor(0, 0);
  bool printed = false;
  if (portalRunning) { display.print("C"); printed = true; }
  if (!getActiveTsKey()) {
    if (printed) display.print(" ");
    display.print("T");
    printed = true;
  }

  drawWifiIndicator(netState);
  display.display();
}

// --------------- Pulses ---------------
void IRAM_ATTR onPulse() { pulseCount++; }

// --------------- WiFi : connexion rapide non bloquante ---------------
void tryQuickWifiConnect(unsigned long timeoutMs = 7000) {
  WiFi.mode(WIFI_STA);
  if (WiFi.SSID().length()) WiFi.begin();  // essaie les identifiants stockés
  unsigned long t0 = millis();
  while (!WiFi.isConnected() && (millis() - t0 < timeoutMs)) {
    delay(50);
  }
  if (WiFi.isConnected()) {
    Serial.printf("[WiFi] Connecte a %s | IP=%s | RSSI=%d dBm\n",
                  WiFi.SSID().c_str(),
                  WiFi.localIP().toString().c_str(),
                  WiFi.RSSI());
  } else {
    Serial.println("[WiFi] Pas de connexion (on continue hors-ligne).");
  }
}

// --------------- Portail WiFiManager non bloquant ---------------
void startConfigPortalAsync(const char* apSsid, const char* apPass, unsigned timeoutSec) {
  if (portalRunning) return;
  wm.setConfigPortalTimeout(timeoutSec);
  wm.setConfigPortalBlocking(false);        // non bloquant
  wm.addParameter(&tsKeyParam);             // champ personnalisé "tskey"
  wm.startConfigPortal(apSsid, apPass);
  portalRunning = true;
  portalStartMs = millis();                 // pour l’écran "MODE CONFIG"
  Serial.println("[CFG] Portail lance (non bloquant). Connecte-toi au SSID AP.");
}
void processConfigPortal() {
  if (!portalRunning) return;
  wm.process();                             // sert les requêtes web sans bloquer
  if (!wm.getConfigPortalActive()) {
    portalRunning = false;
    Serial.println("[CFG] Portail ferme.");
    const char* v = tsKeyParam.getValue();
    if (v && v[0]) { saveTsKey(v); Serial.println("[CFG] Cle ThingSpeak enregistree."); }
    if (WiFi.isConnected()) {
      Serial.printf("[WiFi] Connecte a %s | IP=%s\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
    } else {
      Serial.println("[WiFi] Toujours hors-ligne.");
    }
  }
}

// --------------- Envoi ThingSpeak ---------------
bool sendToThingSpeak(float totalL, float flow) {
  const char* key = getActiveTsKey();
  if (!WiFi.isConnected() || !key) return false;
  ThingSpeak.setField(1, totalL);   // field1: Total (L)
  ThingSpeak.setField(2, flow);     // field2: Débit (L/min)
  ThingSpeak.setStatus("ok");
  int http = ThingSpeak.writeFields(0, key);
  if (http == 200) { Serial.printf("[TS] OK  total=%.3f  debit=%.2f\n", totalL, flow); return true; }
  Serial.printf("[TS] Echec HTTP %d\n", http); return false;
}

// --------------- Bouton CONFIG (BOOT/GPIO9) ---------------
// Appuie APRES démarrage pour éviter le bootloader.
void handleBootButtonWindow() {
  pinMode(CONFIG_BTN_PIN, INPUT_PULLUP);
  Serial.println("[CFG] BOOT >=3s: portail | >=8s: reset usine.");
  const uint32_t WINDOW_MS = 9000;
  uint32_t t0 = millis();
  bool handled = false;
  while (millis() - t0 < WINDOW_MS) {
    bool pressed = (digitalRead(CONFIG_BTN_PIN) == LOW);
    if (pressed) {
      uint32_t start = millis();
      while (digitalRead(CONFIG_BTN_PIN) == LOW) {
        if (millis() - start >= HOLD_FACTORY_MS) {
          Serial.println("[CFG] Factory reset demande");
          WiFiManager().resetSettings();  // efface SSID/mdp
          eraseTsKey();
          delay(300);
          Serial.println("[CFG] Redemarrage...");
          ESP.restart();
        }
        delay(10);
      }
      uint32_t held = millis() - start;
      if (held >= HOLD_CFG_MS) {
        startConfigPortalAsync(AP_CONFIG_SSID, AP_CONFIG_PASSWORD, CONFIG_PORTAL_TIMEOUT_SEC);
        handled = true;
        break;
      }
    }
    delay(10);
  }
  if (!handled) Serial.println("[CFG] Fenetre de configuration terminee");
}

// ===================== SETUP =====================
void setup() {
  Serial.begin(115200);
  delay(150);

  // OLED
  Wire.begin(SDA_PIN, SCL_PIN, 400000);
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println("Ecran OLED non detecte !");
    while (true) delay(1000);
  }
  display.clearDisplay();
  printCentered("WaterFlowSensor", 2, 1);
  display.drawFastHLine(0, 14, OLED_WIDTH, WHITE);
  printCentered("Initialisation...", 40, 1);
  display.display();

  // NVS / Clé TS
  prefs.begin("app", true); prefs.end();
  loadTsKey();

  // Capteur
  pinMode(FLOW_PIN, USE_PULLUP ? INPUT_PULLUP : INPUT);
  attachInterrupt(digitalPinToInterrupt(FLOW_PIN), onPulse, EDGE_MODE);

  // Fenêtre d’appui bouton au boot (après que le sketch tourne)
  handleBootButtonWindow();

  // Connexion rapide (non bloquante) puis fonctionnement hors-ligne si besoin
  tryQuickWifiConnect();
  ThingSpeak.begin(tsClient);

  // Option : si aucune clé TS, on ouvre le portail sans bloquer
  if (!getActiveTsKey()) {
    startConfigPortalAsync(AP_CONFIG_SSID, AP_CONFIG_PASSWORD, CONFIG_PORTAL_TIMEOUT_SEC);
  }

  lastSampleMs = millis();
  lastSendMs   = millis();
  lastRetryMs  = 0;
  lastBlinkToggleMs = millis();
}

// ===================== LOOP =====================
void loop() {
  const uint32_t now = millis();
  uint32_t dt = now - lastSampleMs;

  // Échantillonnage débit/total
  if (dt >= SAMPLE_PERIOD_MS) {
    lastSampleMs = now;
    noInterrupts(); uint32_t pulses = pulseCount; pulseCount = 0; interrupts();
    float pulsesPerSec = (dt == 0) ? 0.0f : (1000.0f * pulses) / float(dt);
    flowLpm = pulsesPerSec / CALIBRATION_K;
    float seconds = dt / 1000.0f;
    totalLitres += (flowLpm / 60.0f) * seconds;
  }

  // Reconnexion douce
  static uint32_t lastRetryCheck = 0;
  if (!WiFi.isConnected() && (now - lastRetryCheck >= 5000)) {
    lastRetryCheck = now;
    Serial.println("[WiFi] Tentative de reconnexion...");
    if (WiFi.SSID().length()) { WiFi.begin(); lastRetryMs = now; }
  }

  // Clignotement indicateur
  if (now - lastBlinkToggleMs >= BLINK_PERIOD_MS) {
    lastBlinkToggleMs = now; blinkOn = !blinkOn;
  }

  // Portail non bloquant (si actif)
  processConfigPortal();

  // Affichage
  static uint32_t lastUi = 0;
  if (now - lastUi >= 200) {
    lastUi = now;
    showScreen(flowLpm, totalLitres, getNetUiState(now));
  }

  // Envoi ThingSpeak
  if (WiFi.isConnected() && (now - lastSendMs >= THINGSPEAK_PERIOD_MS)) {
    lastSendMs = now;
    sendToThingSpeak(totalLitres, flowLpm);
  }

  // Commandes série utiles
  if (Serial.available()) {
    char c = Serial.read();
    if (c == 'C') {
      startConfigPortalAsync(AP_CONFIG_SSID, AP_CONFIG_PASSWORD, CONFIG_PORTAL_TIMEOUT_SEC);
    } else if (c == 'W') {
      WiFiManager().resetSettings(); Serial.println("[SER] Wi-Fi efface. Redemarrage."); delay(200); ESP.restart();
    } else if (c == 'K') {
      eraseTsKey(); Serial.println("[SER] Cle ThingSpeak effacee.");
    } else if (c == 'F') {
      WiFiManager().resetSettings(); eraseTsKey(); Serial.println("[SER] Factory reset. Redemarrage."); delay(200); ESP.restart();
    }
  }

  delay(2);
}
