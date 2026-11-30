#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>

// ================= CONFIG =================
const char* WIFI_SSID = "Anirudh Phone";       //
const char* WIFI_PASS = "B0UNDL3SS";

// ntfy topics are public, so this is long and random
const char* NTFY_URL  = "https://ntfy.sh/tmu-odor-xyu23h5001-8f3k2x";

const int pumpPin  = 4;    // TIP122 base (through resistor)
const int resetPin = 14;   // button to GND: hold 3 s after refilling the tank

const unsigned long sprayDuration = 4000;
const unsigned long waitInterval  = 30000;

// Liquid estimate (no level sensor, so we count pump runtime)
const float TANK_ML         = 9.0;  // tank volume (temporary)
const float PUMP_ML_PER_SEC = 1.0;    // calibrate: run pump 10 s into a cup, measure ml / 10
const float LOW_FRACTION    = 0.20;   // alert at 20% left

const bool TEST_MODE = false;  // true = send a test notification at boot
// ==========================================

Preferences prefs;
unsigned long previousMillis = 0;
bool isSpraying = false;

unsigned long totalSprayMs = 0;  // pump runtime since last refill
bool lowAlertSent = false;

unsigned long buttonDownAt = 0;

float liquidFraction() {
  float usedMl = (totalSprayMs / 1000.0) * PUMP_ML_PER_SEC;
  float left = (TANK_ML - usedMl) / TANK_ML;
  return left < 0 ? 0 : left;
}

bool connectWiFi(unsigned long timeoutMs = 10000) {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) {
    delay(250);
  }
  return WiFi.status() == WL_CONNECTED;
}

void wifiOff() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

bool sendNotification(const String& title, const String& message) {
  if (!connectWiFi()) {
    Serial.println("WiFi failed, will retry later");
    wifiOff();
    return false;
  }

  WiFiClientSecure client;
  client.setInsecure();  // fine for a prototype; skips certificate checking

  HTTPClient http;
  http.begin(client, NTFY_URL);
  http.addHeader("Title", title);
  http.addHeader("Priority", "high");
  http.addHeader("Tags", "warning");
  int code = http.POST(message);
  http.end();
  wifiOff();

  Serial.printf("ntfy response: %d\n", code);
  return code == 200;
}

void checkLiquid() {
  float frac = liquidFraction();
  if (frac <= LOW_FRACTION && !lowAlertSent) {
    String msg = "Odor unit liquid is low (about " + String((int)(frac * 100)) + "% left). Please refill.";
    if (sendNotification("Odor unit: refill needed", msg)) {
      lowAlertSent = true;
      prefs.putBool("alertSent", true);
    }
  }
}

void handleResetButton() {
  if (digitalRead(resetPin) == LOW) {
    if (buttonDownAt == 0) buttonDownAt = millis();
    if (millis() - buttonDownAt >= 3000) {
      totalSprayMs = 0;
      lowAlertSent = false;
      prefs.putULong("sprayMs", 0);
      prefs.putBool("alertSent", false);
      Serial.println("Tank marked as refilled");
      buttonDownAt = 0;
      delay(1000);  // avoid repeat triggers while still held
    }
  } else {
    buttonDownAt = 0;
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(pumpPin, OUTPUT);
  digitalWrite(pumpPin, LOW);
  pinMode(resetPin, INPUT_PULLUP);

  prefs.begin("odor", false);
  totalSprayMs = prefs.getULong("sprayMs", 0);
  lowAlertSent = prefs.getBool("alertSent", false);

  if (TEST_MODE) {
    sendNotification("Odor unit: test", "ESP32 notifications are working.");
  }
}

void loop() {
  unsigned long currentMillis = millis();

  handleResetButton();

  if (!isSpraying && (currentMillis - previousMillis >= waitInterval)) {
    isSpraying = true;
    previousMillis = currentMillis;
    digitalWrite(pumpPin, HIGH);
  }
  else if (isSpraying && (currentMillis - previousMillis >= sprayDuration)) {
    isSpraying = false;
    digitalWrite(pumpPin, LOW);

    totalSprayMs += currentMillis - previousMillis;
    prefs.putULong("sprayMs", totalSprayMs);  // saved every spray; fine for a prototype

    checkLiquid();  // may block ~10 s on WiFi, but the pump is off here
    previousMillis = millis();
  }
}
