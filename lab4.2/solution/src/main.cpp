/**
 * Lab 4.2: Embedded Web Server & Interactive IoT Dashboard (Arduino IDE / PlatformIO)
 * Compatible with:
 *  - ESP32 (IPST-WiFi): DHT=33, VR=36, Fan=5, Mist=23, SW1=0, LED=18, OLED=21/22
 *  - ESP8266 (NodeMCU/AX-WiFi): DHT=2(D4), VR=A0, Fan=13(D7), Mist=16(D0), FLASH=0(D3), LED=2, OLED=4/5
 */

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ArduinoJson.h>
#include <DHT.h>
#include <LittleFS.h>

#if defined(ESP8266)
  #include <ESP8266WiFi.h>
  #include <ESP8266WebServer.h>
  ESP8266WebServer server(80);
  #define DHTPIN         2     // GPIO 2 (D4)
  #define VR_PIN         A0    // ADC0 (10-bit: 0-1023)
  #define ADC_MAX        1023.0
  #define FAN_RELAY_PIN  13    // GPIO 13 (D7)
  #define MIST_RELAY_PIN 16    // GPIO 16 (D0)
  #define BUTTON_PIN     0     // GPIO 0 (D3 - FLASH)
  #define STATUS_LED_PIN 2     // Onboard LED (GPIO 2 / D4)
#elif defined(ESP32)
  #include <WiFi.h>
  #include <WebServer.h>
  WebServer server(80);
  #define DHTPIN         33    // GPIO 33 (IPST-WiFi)
  #define VR_PIN         36    // GPIO 36 / VP (12-bit: 0-4095)
  #define ADC_MAX        4095.0
  #define FAN_RELAY_PIN  5     // GPIO 5 (Relay 1)
  #define MIST_RELAY_PIN 23    // GPIO 23 (Relay 2)
  #define BUTTON_PIN     0     // GPIO 0 (SW1)
  #define STATUS_LED_PIN 18    // GPIO 18 (IPST-WiFi Onboard LED)
#endif

#define RELAY_ACTIVE_LOW false
#if RELAY_ACTIVE_LOW
  #define RELAY_ON  LOW
  #define RELAY_OFF HIGH
#else
  #define RELAY_ON  HIGH
  #define RELAY_OFF LOW
#endif

const char* ssid     = "iot_512";
const char* password = "iot123456";

Adafruit_SSD1306 display(128, 64, &Wire, -1);
DHT dht(DHTPIN, DHT11);

// System State
float temperature   = 28.0;
float humidity      = 60.0;
int   vrRaw         = 0;
float vrPercent     = 0.0;
bool  autoMode      = true;
bool  fanState      = false;
bool  mistState     = false;
float tempThreshold = 30.0;
float humThreshold  = 55.0;
bool  oledAvailable = false;

void setRelay(uint8_t pin, bool state) {
  digitalWrite(pin, state ? RELAY_ON : RELAY_OFF);
}

void applyOutputs() {
  setRelay(FAN_RELAY_PIN, fanState);
  setRelay(MIST_RELAY_PIN, mistState);
  #if defined(ESP32)
    digitalWrite(STATUS_LED_PIN, (fanState || mistState) ? HIGH : LOW);
  #endif
}

void updateOled(const char* note = "") {
  if (!oledAvailable) return;
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.printf("WEB DASHBOARD [%s]", autoMode ? "AUTO" : "MAN");
  display.drawLine(0, 10, 128, 10, SSD1306_WHITE);

  display.setCursor(0, 14);
  display.printf("T:%.1fC  H:%.1f%%", temperature, humidity);
  display.setCursor(0, 25);
  display.printf("VR:%.0f%%  Th:%.1fC", vrPercent, tempThreshold);
  display.setCursor(0, 36);
  if (note && strlen(note) > 0) {
    display.print(note);
  } else {
    display.print("IP:");
    display.print(WiFi.localIP());
  }
  display.drawLine(0, 48, 128, 48, SSD1306_WHITE);
  display.setCursor(0, 52);
  display.printf("Fan:%s | Mist:%s", fanState ? "ON " : "OFF", mistState ? "ON" : "OFF");
  display.display();
}

void sendCorsHeaders() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

// GET /api/dashboard -> JSON Telemetry + System Health
void handleDashboard() {
  sendCorsHeaders();
  JsonDocument doc;
  doc["temp"]          = isnan(temperature) ? 0.0 : (round(temperature * 10.0) / 10.0);
  doc["humidity"]      = isnan(humidity) ? 0.0 : (round(humidity * 10.0) / 10.0);
  doc["vrRaw"]         = vrRaw;
  doc["vrPercent"]     = round(vrPercent * 10.0) / 10.0;
  doc["autoMode"]      = autoMode;
  doc["fan"]           = fanState;
  doc["mist"]          = mistState;
  doc["tempThreshold"] = tempThreshold;
  doc["humThreshold"]  = humThreshold;
  doc["ip"]            = WiFi.localIP().toString();
  doc["rssi"]          = WiFi.RSSI();
  doc["freeHeap"]      = ESP.getFreeHeap();
  doc["uptimeSec"]     = millis() / 1000;

  String jsonStr;
  serializeJson(doc, jsonStr);
  server.send(200, "application/json", jsonStr);
}

// POST /api/control -> Update mode, relays, or thresholds
void handleControl() {
  sendCorsHeaders();
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"Missing JSON body\"}");
    return;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, server.arg("plain"));
  if (err) {
    server.send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
    return;
  }

  if (doc["autoMode"].is<bool>())      autoMode = doc["autoMode"];
  if (doc["tempThreshold"].is<float>()) tempThreshold = doc["tempThreshold"];
  if (doc["humThreshold"].is<float>())  humThreshold = doc["humThreshold"];

  if (!autoMode) {
    if (doc["fan"].is<bool>())  fanState = doc["fan"];
    if (doc["mist"].is<bool>()) mistState = doc["mist"];
  }

  applyOutputs();
  updateOled("Dashboard Updated!");

  JsonDocument res;
  res["success"]  = true;
  res["autoMode"] = autoMode;
  res["fan"]      = fanState;
  res["mist"]     = mistState;
  String out;
  serializeJson(res, out);
  server.send(200, "application/json", out);
}

void handleOptions() {
  sendCorsHeaders();
  server.send(204);
}

// Static File Hosting from LittleFS
String getContentType(const String& path) {
  if (path.endsWith(".html")) return "text/html; charset=utf-8";
  if (path.endsWith(".css"))  return "text/css; charset=utf-8";
  if (path.endsWith(".js"))   return "application/javascript; charset=utf-8";
  if (path.endsWith(".json")) return "application/json";
  if (path.endsWith(".svg"))  return "image/svg+xml";
  return "text/plain";
}

void handleFileRequest() {
  String path = server.uri();
  if (path.endsWith("/")) path += "index.html";

  if (LittleFS.exists(path)) {
    File file = LittleFS.open(path, "r");
    server.streamFile(file, getContentType(path));
    file.close();
    return;
  }

  // Fallback Dashboard if LittleFS is not uploaded yet
  if (server.uri() == "/") {
    const char* fallbackHtml =
      "<!DOCTYPE html><html lang='th'><head><meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
      "<title>ESP32 Web Dashboard Fallback</title>"
      "<style>body{font-family:sans-serif;background:#0f172a;color:#f8fafc;padding:2rem;text-align:center;}"
      ".box{max-width:480px;margin:auto;background:#1e293b;padding:1.5rem;border-radius:14px;border:1px solid #334155;}"
      "code{color:#38bdf8;}</style></head><body><div class='box'>"
      "<h2>ESP Web Server Active</h2>"
      "<p>กรุณาอัปโหลดโฟลเดอร์ <code>data/</code> ลง LittleFS เพื่อใช้งาน Dashboard ฉบับเต็ม</p>"
      "<p><a href='/api/dashboard' style='color:#34d399;'>ทดสอบเปิด JSON API: /api/dashboard</a></p>"
      "</div></body></html>";
    server.send(200, "text/html; charset=utf-8", fallbackHtml);
    return;
  }

  server.send(404, "text/plain", "404: File Not Found in LittleFS");
}

void setup() {
  Serial.begin(115200);
  pinMode(FAN_RELAY_PIN, OUTPUT);
  pinMode(MIST_RELAY_PIN, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  #if defined(ESP32)
    pinMode(STATUS_LED_PIN, OUTPUT);
  #endif
  applyOutputs();

  dht.begin();
  if (display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    oledAvailable = true;
    updateOled("Connecting WiFi...");
  }

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\n[WiFi] IP: " + WiFi.localIP().toString());

  #if defined(ESP8266)
    LittleFS.begin();
  #elif defined(ESP32)
    LittleFS.begin(true);
  #endif

  server.on("/api/dashboard", HTTP_GET, handleDashboard);
  server.on("/api/control", HTTP_POST, handleControl);
  server.on("/api/dashboard", HTTP_OPTIONS, handleOptions);
  server.on("/api/control", HTTP_OPTIONS, handleOptions);
  server.onNotFound(handleFileRequest);
  server.begin();

  Serial.println("[HTTP] Web Server + Dashboard Ready!");
  updateOled("Server Ready!");
}

void loop() {
  server.handleClient();

  // Manual Button SW1 (GPIO 0) toggles Auto/Manual mode
  static bool lastBtn = HIGH;
  static unsigned long lastDebounce = 0;
  bool reading = digitalRead(BUTTON_PIN);
  if (reading != lastBtn) lastDebounce = millis();
  if ((millis() - lastDebounce) > 50 && reading == LOW && lastBtn == HIGH) {
    autoMode = !autoMode;
    updateOled(autoMode ? "Mode: AUTO" : "Mode: MANUAL");
  }
  lastBtn = reading;

  // Read Sensors & Hysteresis Auto Control every 2 seconds
  static unsigned long lastRead = 0;
  if (millis() - lastRead >= 2000) {
    lastRead = millis();
    float t = dht.readTemperature();
    float h = dht.readHumidity();
    vrRaw = analogRead(VR_PIN);
    vrPercent = (vrRaw / ADC_MAX) * 100.0;

    if (isnan(t) || isnan(h)) {
      // Fail-Safe: Shutdown relays if sensor disconnects
      fanState = false;
      mistState = false;
      applyOutputs();
      updateOled("SENSOR ERROR!");
      return;
    }

    temperature = t;
    humidity = h;

    if (autoMode) {
      // Hysteresis Band: Fan ON >= tempThreshold, OFF <= tempThreshold - 0.5
      if (temperature >= tempThreshold) fanState = true;
      else if (temperature <= tempThreshold - 0.5) fanState = false;

      // Mist ON <= humThreshold, OFF >= humThreshold + 5.0
      if (humidity <= humThreshold) mistState = true;
      else if (humidity >= humThreshold + 5.0) mistState = false;

      applyOutputs();
    }
    updateOled();
  }
  delay(1);
}
