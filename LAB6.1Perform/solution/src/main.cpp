/**
 * Lab 6.1: Full System Modular WebConfig (Sensors + Actuators Enable/Pin + Active HIGH/LOW)
 *          + AP/STA Provisioning + Hybrid (WebSocket :81 + Cloud MQTT :1883) + PWA
 */

#include <Arduino.h>
#include <Wire.h>
#include <DNSServer.h>
#include <LittleFS.h>
#include <WebSocketsServer.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>

#if defined(ESP8266)
  #include <ESP8266WiFi.h>
  #include <ESP8266WebServer.h>
  ESP8266WebServer server(80);
  #define ADC_MAX 1023.0
#elif defined(ESP32)
  #include <WiFi.h>
  #include <WebServer.h>
  WebServer server(80);
  #define ADC_MAX 4095.0
#endif

#define STATUS_LED_PIN 18

struct SystemConfig {
  // Network & MQTT
  String nodeName   = "Smart-Node-01";
  String ssid       = "";
  String password   = "";
  String mqttServer = "broker.emqx.io";
  int    mqttPort   = 1883;
  String mqttUser   = "elec";
  String mqttPass   = "elec1234";
  String pubTopic   = "esp-node/state";
  String subTopic   = "esp-node/control/cmd";

  // Sensors (Enable + Pin + ADC Min/Max Calibration)
  bool   enDht      = true;  int dhtPin = 33; String dhtType = "DHT11";
  bool   enAnalog   = true;  int analogPin = 36; int analogMin = 0; int analogMax = 4095;
  bool   enSoil     = true;  int soilPin = 34;   int soilMin = 0;   int soilMax = 4095;
  bool   enBme      = false; String bmeAddr = "0x76";
  bool   enDs18     = false; int ds18Pin = 4;
  bool   enLdr      = false; int ldrPin = 35;
  bool   enPir      = false; int pirPin = 27;
  bool   enUltra    = false; int trigPin = 12; int echoPin = 14;

  // Actuators & Switches (Enable + Pin + Active HIGH/LOW)
  bool   enFan      = true;  int fanPin = 19;  bool fanActiveLow  = true;
  bool   enPump     = true;  int pumpPin = 23; bool pumpActiveLow = true;
  bool   enSw0      = true;  int sw0Pin = 0;   // SW1: GPIO 0 (Short=Relay 1 Fan, Hold 3s=AP Config)
  bool   enSw1      = true;  int sw1Pin = 5;   // SW2: GPIO 5 (Toggle Relay 2 Pump)
  bool   enOled     = true;  int sdaPin = 21;  int sclPin = 22;
} config;

DNSServer dnsServer;
WebSocketsServer webSocket(81);
WiFiClient espClient;
PubSubClient mqttClient(espClient);
Adafruit_SSD1306 display(128, 64, &Wire, -1);
DHT* dhtPtr = nullptr;

bool   isApConfigMode = false;
bool   fanState       = false;
bool   pumpState      = false;
String cleanMac       = "";

void setRelayOutput(int pin, bool state, bool activeLow) {
  digitalWrite(pin, state ? (activeLow ? LOW : HIGH) : (activeLow ? HIGH : LOW));
  digitalWrite(STATUS_LED_PIN, (fanState || pumpState) ? HIGH : LOW);
}

float mapCalibratedPercent(int raw, int adcMin, int adcMax) {
  if (adcMax == adcMin) return 0.0f;
  float pct = ((float)(raw - adcMin) / (float)(adcMax - adcMin)) * 100.0f;
  if (pct < 0.0f) pct = 0.0f;
  if (pct > 100.0f) pct = 100.0f;
  return round(pct * 10.0f) / 10.0f;
}

float readUltrasonicCm(int trig, int echo) {
  digitalWrite(trig, LOW); delayMicroseconds(2);
  digitalWrite(trig, HIGH); delayMicroseconds(10);
  digitalWrite(trig, LOW);
  long dur = pulseIn(echo, HIGH, 25000);
  return dur > 0 ? (dur * 0.0343f) / 2.0f : 0.0f;
}

void updateOled(const char* note = "") {
  if (!config.enOled) return;
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  if (isApConfigMode) {
    display.print("AP WEBCONFIG MODE");
    display.drawLine(0, 10, 128, 10, SSD1306_WHITE);
    display.setCursor(0, 18); display.print("WiFi: ESP32-IoT-Setup");
    display.setCursor(0, 30); display.print("Pass: 12345678");
    display.setCursor(0, 44); display.print("Open: 192.168.4.1");
    display.display();
    return;
  }
  display.print(config.nodeName.substring(0, 20));
  display.drawLine(0, 10, 128, 10, SSD1306_WHITE);
  display.setCursor(0, 16);
  display.printf("WS:%d | MQTT:%s", webSocket.connectedClients(), mqttClient.connected() ? "OK" : "OFF");
  display.setCursor(0, 30);
  if (note && strlen(note) > 0) display.print(note);
  else { display.print("IP:"); display.print(WiFi.localIP()); }
  display.drawLine(0, 48, 128, 48, SSD1306_WHITE);
  display.setCursor(0, 54);
  display.printf("Fan:%s | Pump:%s", fanState ? "ON " : "OFF", pumpState ? "ON" : "OFF");
  display.display();
}

void loadConfig() {
  if (!LittleFS.exists("/config.json")) return;
  File f = LittleFS.open("/config.json", "r");
  if (!f) return;
  JsonDocument doc;
  if (!deserializeJson(doc, f)) {
    config.nodeName   = doc["nodeName"] | "Smart-Node-01";
    config.ssid       = doc["ssid"] | "";
    config.password   = doc["password"] | "";
    config.mqttServer = doc["mqttServer"] | "broker.emqx.io";
    config.mqttPort   = doc["mqttPort"] | 1883;
    config.pubTopic   = doc["pubTopic"] | "esp-node/state";
    config.subTopic   = doc["subTopic"] | "esp-node/control/cmd";

    JsonObject s = doc["sensors"];
    if (!s.isNull()) {
      config.enDht = s["dht"]["enabled"] | true;     config.dhtPin = s["dht"]["pin"] | 33; config.dhtType = s["dht"]["type"] | "DHT11";
      config.enAnalog = s["analog"]["enabled"] | true; config.analogPin = s["analog"]["pin"] | 36;
      config.analogMin = s["analog"]["min"] | 0;       config.analogMax = s["analog"]["max"] | 4095;
      config.enSoil = s["soil"]["enabled"] | true;     config.soilPin = s["soil"]["pin"] | 34;
      config.soilMin = s["soil"]["min"] | 0;           config.soilMax = s["soil"]["max"] | 4095;
      config.enBme = s["bme"]["enabled"] | false;    config.bmeAddr = s["bme"]["addr"] | "0x76";
      config.enDs18 = s["ds18"]["enabled"] | false;  config.ds18Pin = s["ds18"]["pin"] | 4;
      config.enLdr = s["ldr"]["enabled"] | false;    config.ldrPin = s["ldr"]["pin"] | 35;
      config.enPir = s["pir"]["enabled"] | false;    config.pirPin = s["pir"]["pin"] | 27;
      config.enUltra = s["ultra"]["enabled"] | false; config.trigPin = s["ultra"]["trig"] | 12; config.echoPin = s["ultra"]["echo"] | 14;
    }
    JsonObject a = doc["actuators"];
    if (!a.isNull()) {
      config.enFan = a["fan"]["enabled"] | true;     config.fanPin = a["fan"]["pin"] | 19;
      config.fanActiveLow = String(a["fan"]["active"] | "LOW") == "LOW";
      config.enPump = a["pump"]["enabled"] | true;   config.pumpPin = a["pump"]["pin"] | 23;
      config.pumpActiveLow = String(a["pump"]["active"] | "LOW") == "LOW";
      config.enSw0 = a["sw0"]["enabled"] | true;     config.sw0Pin = a["sw0"]["pin"] | 0;
      config.enSw1 = a["sw1"]["enabled"] | true;     config.sw1Pin = a["sw1"]["pin"] | 5;
      config.enOled = a["oled"]["enabled"] | true;   config.sdaPin = a["oled"]["sda"] | 21; config.sclPin = a["oled"]["scl"] | 22;
    }
  }
  f.close();
}

void broadcastState(const char* src = "EVENT", bool includeSensors = false) {
  JsonDocument doc;
  doc["nodeName"] = config.nodeName;
  doc["nodeId"]   = "ESP32-" + cleanMac;
  doc["source"]   = src;
  if (config.enFan)  doc["fan"]  = fanState ? 1 : 0;
  if (config.enPump) doc["pump"] = pumpState ? 1 : 0;

  if (includeSensors) {
    if (config.enDht && dhtPtr) {
      float t = dhtPtr->readTemperature(), h = dhtPtr->readHumidity();
      if (!isnan(t)) doc["temp"] = round(t * 10.0) / 10.0;
      if (!isnan(h)) doc["humidity"] = round(h * 10.0) / 10.0;
    }
    if (config.enAnalog) {
      int rawA = analogRead(config.analogPin);
      float pctA = mapCalibratedPercent(rawA, config.analogMin, config.analogMax);
      doc["analogRaw"] = rawA;
      doc["analog"]    = pctA;
      Serial.printf("[ADC] Analog (GPIO %d): Raw=%d -> %.1f%% (Cal %d..%d)\n",
                    config.analogPin, rawA, pctA, config.analogMin, config.analogMax);
    }
    if (config.enSoil) {
      int rawS = analogRead(config.soilPin);
      float pctS = mapCalibratedPercent(rawS, config.soilMin, config.soilMax);
      doc["soilRaw"] = rawS;
      doc["soil"]    = pctS;
      Serial.printf("[ADC] Soil   (GPIO %d): Raw=%d -> %.1f%% (Cal %d..%d)\n",
                    config.soilPin, rawS, pctS, config.soilMin, config.soilMax);
    }
    if (config.enLdr) {
      int rawL = analogRead(config.ldrPin);
      float pctL = mapCalibratedPercent(rawL, 0, (int)ADC_MAX);
      doc["ldrRaw"] = rawL;
      doc["light"]  = pctL;
      Serial.printf("[ADC] LDR    (GPIO %d): Raw=%d -> %.1f%%\n", config.ldrPin, rawL, pctL);
    }
    if (config.enPir)    doc["motion"]   = digitalRead(config.pirPin) == HIGH ? 1 : 0;
    if (config.enUltra)  doc["distance"] = round(readUltrasonicCm(config.trigPin, config.echoPin) * 10.0) / 10.0;
  }

  String out;
  serializeJson(doc, out);
  webSocket.broadcastTXT(out);
  if (mqttClient.connected()) mqttClient.publish(config.pubTopic.c_str(), out.c_str());
}

void applyCommand(JsonDocument& doc, const char* ch) {
  if (!doc["action"].is<const char*>()) return;
  String act = doc["action"].as<String>();
  if (act == "toggle_fan" && config.enFan) {
    fanState = doc["value"].as<bool>();
    setRelayOutput(config.fanPin, fanState, config.fanActiveLow);
    updateOled(fanState ? "Fan: ON" : "Fan: OFF");
    broadcastState(ch, false);
  } else if (act == "toggle_pump" && config.enPump) {
    pumpState = doc["value"].as<bool>();
    setRelayOutput(config.pumpPin, pumpState, config.pumpActiveLow);
    updateOled(pumpState ? "Pump: ON" : "Pump: OFF");
    broadcastState(ch, false);
  } else if (act == "set_all") {
    bool v = doc["value"].as<bool>();
    if (config.enFan)  { fanState = v;  setRelayOutput(config.fanPin, fanState, config.fanActiveLow); }
    if (config.enPump) { pumpState = v; setRelayOutput(config.pumpPin, pumpState, config.pumpActiveLow); }
    updateOled(v ? "ALL: ON" : "ALL: OFF");
    broadcastState(ch, false);
  }
}

void sendCors() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

void handleGetConfig() {
  sendCors();
  if (LittleFS.exists("/config.json")) {
    File f = LittleFS.open("/config.json", "r");
    server.streamFile(f, "application/json");
    f.close();
    return;
  }
  server.send(200, "application/json", "{\"nodeName\":\"Smart-Node-01\"}");
}

void handleSaveConfig() {
  sendCors();
  if (!server.hasArg("plain")) { server.send(400, "application/json", "{\"error\":\"no body\"}"); return; }
  File f = LittleFS.open("/config.json", "w");
  if (!f) { server.send(500, "application/json", "{\"error\":\"fs error\"}"); return; }
  f.print(server.arg("plain")); f.close();
  server.send(200, "application/json", "{\"success\":true}");
  delay(800); ESP.restart();
}

void handleResetConfig() {
  sendCors();
  LittleFS.remove("/config.json");
  server.send(200, "application/json", "{\"success\":true}");
  delay(600); ESP.restart();
}

void handleStaticFile() {
  String path = server.uri();
  if (path.endsWith("/")) path += "index.html";
  if (LittleFS.exists(path)) {
    String mime = path.endsWith(".json") ? "application/json" : (path.endsWith(".js") ? "application/javascript" : (path.endsWith(".css") ? "text/css" : "text/html; charset=utf-8"));
    File f = LittleFS.open(path, "r"); server.streamFile(f, mime); f.close(); return;
  }
  if (isApConfigMode) { server.sendHeader("Location", "http://192.168.4.1/", true); server.send(302, "text/plain", ""); return; }
  server.send(404, "text/plain", "404 Not Found");
}

void startApMode() {
  isApConfigMode = true;
  WiFi.mode(WIFI_AP);
  WiFi.softAP("ESP32-IoT-Setup", "12345678");
  dnsServer.start(53, "*", WiFi.softAPIP());
  updateOled();
}

void setup() {
  Serial.begin(115200);
  #if defined(ESP8266)
    LittleFS.begin();
  #else
    LittleFS.begin(true);
  #endif
  loadConfig();

  pinMode(STATUS_LED_PIN, OUTPUT); digitalWrite(STATUS_LED_PIN, LOW);
  if (config.enOled) { Wire.begin(config.sdaPin, config.sclPin); display.begin(SSD1306_SWITCHCAPVCC, 0x3C); }
  if (config.enFan)  { pinMode(config.fanPin, OUTPUT);  setRelayOutput(config.fanPin, false, config.fanActiveLow); }
  if (config.enPump) { pinMode(config.pumpPin, OUTPUT); setRelayOutput(config.pumpPin, false, config.pumpActiveLow); }
  if (config.enSw0 && config.sw0Pin != config.fanPin && config.sw0Pin != config.pumpPin) pinMode(config.sw0Pin, INPUT_PULLUP);
  if (config.enSw1 && config.sw1Pin != config.fanPin && config.sw1Pin != config.pumpPin) pinMode(config.sw1Pin, INPUT_PULLUP);
  if (config.enPir)  pinMode(config.pirPin, INPUT);
  if (config.enUltra){ pinMode(config.trigPin, OUTPUT); pinMode(config.echoPin, INPUT); }
  if (config.enDht)  { dhtPtr = new DHT(config.dhtPin, config.dhtType == "DHT22" ? DHT22 : DHT11); dhtPtr->begin(); }

  WiFi.mode(WIFI_STA);
  #if defined(ESP8266)
    cleanMac = String(ESP.getChipId(), HEX);
  #else
    uint64_t mac = ESP.getEfuseMac();
    char macBuf[13];
    snprintf(macBuf, sizeof(macBuf), "%02X%02X%02X%02X%02X%02X",
             (uint8_t)(mac & 0xFF), (uint8_t)((mac >> 8) & 0xFF),
             (uint8_t)((mac >> 16) & 0xFF), (uint8_t)((mac >> 24) & 0xFF),
             (uint8_t)((mac >> 32) & 0xFF), (uint8_t)((mac >> 40) & 0xFF));
    cleanMac = String(macBuf);
  #endif
  cleanMac.toUpperCase();

  server.on("/api/config", HTTP_GET, handleGetConfig);
  server.on("/api/config", HTTP_POST, handleSaveConfig);
  server.on("/api/config", HTTP_OPTIONS, []() { sendCors(); server.send(204); });
  server.on("/api/reset-config", HTTP_POST, handleResetConfig);
  server.on("/api/reset-config", HTTP_OPTIONS, []() { sendCors(); server.send(204); });
  server.onNotFound(handleStaticFile);

  if (config.ssid.length() == 0) { startApMode(); server.begin(); return; }
  WiFi.mode(WIFI_STA); WiFi.begin(config.ssid.c_str(), config.password.c_str());
  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) delay(300);
  if (WiFi.status() != WL_CONNECTED) { startApMode(); server.begin(); return; }

  server.begin();
  webSocket.begin();
  webSocket.onEvent([](uint8_t num, WStype_t type, uint8_t* payload, size_t len) {
    if (type == WStype_CONNECTED) broadcastState("WS_JOIN", true);
    else if (type == WStype_TEXT) { JsonDocument doc; if (!deserializeJson(doc, payload, len)) applyCommand(doc, "WEBSOCKET"); }
  });
  mqttClient.setBufferSize(512);
  mqttClient.setServer(config.mqttServer.c_str(), config.mqttPort);
  mqttClient.setCallback([](char* topic, byte* payload, unsigned int len) {
    JsonDocument doc; if (!deserializeJson(doc, payload, len)) applyCommand(doc, "MQTT");
  });
  updateOled("STA Hybrid Ready");
}

void loop() {
  server.handleClient();

  if (config.enSw0) {
    static unsigned long sw0Start = 0; static bool sw0Long = false;
    if (digitalRead(config.sw0Pin) == LOW) {
      if (sw0Start == 0) { sw0Start = millis(); sw0Long = false; }
      if (!sw0Long && millis() - sw0Start >= 3000) { sw0Long = true; LittleFS.remove("/config.json"); ESP.restart(); }
    } else if (sw0Start != 0) {
      if (!sw0Long && !isApConfigMode && config.enFan && (millis() - sw0Start > 50)) {
        fanState = !fanState; setRelayOutput(config.fanPin, fanState, config.fanActiveLow);
        updateOled(fanState ? "SW_FAN: ON" : "SW_FAN: OFF"); broadcastState("SW_FAN", false);
      }
      sw0Start = 0;
    }
  }
  if (isApConfigMode) { dnsServer.processNextRequest(); delay(1); return; }

  webSocket.loop();
  static unsigned long lastMqtt = 0;
  if (!mqttClient.connected() && millis() - lastMqtt >= 5000) {
    lastMqtt = millis();
    if (mqttClient.connect(("ESP32-61-" + cleanMac).c_str(), config.mqttUser.c_str(), config.mqttPass.c_str())) {
      mqttClient.subscribe(config.subTopic.c_str()); broadcastState("MQTT_ONLINE", true);
    }
  }
  if (mqttClient.connected()) mqttClient.loop();

  if (config.enSw1 && config.enPump) {
    static bool lastSw1 = HIGH, currSw1 = HIGH; static unsigned long deb1 = 0;
    bool r1 = digitalRead(config.sw1Pin);
    if (r1 != lastSw1) deb1 = millis();
    if ((millis() - deb1) > 50 && r1 != currSw1) {
      currSw1 = r1;
      if (currSw1 == LOW) {
        pumpState = !pumpState; setRelayOutput(config.pumpPin, pumpState, config.pumpActiveLow);
        updateOled(pumpState ? "SW_PUMP: ON" : "SW_PUMP: OFF"); broadcastState("SW_PUMP", false);
      }
    }
    lastSw1 = r1;
  }

  static unsigned long lastMsg = 0;
  if (millis() - lastMsg >= 5000) { lastMsg = millis(); updateOled(); broadcastState("PERIODIC", true); }
  delay(1);
}
