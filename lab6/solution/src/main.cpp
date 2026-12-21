/**
 * Lab 6: Hybrid Dual-Mode IoT Node (Local WebSockets Port 81 + Cloud MQTT Port 1883 Coexistence)
 * Built on Lab 5 Full System Hardware:
 *  - DHT11 Sensor:         GPIO 33 (ESP8266: GPIO 2 / D4)
 *  - Analog VR / Soil:     GPIO 36 (ESP8266: A0)
 *  - SW1 (Toggle Fan):     GPIO 0  (INPUT_PULLUP, Active LOW)
 *  - SW2 (Toggle Pump):    GPIO 5  (INPUT_PULLUP, Active LOW)
 *  - Fan Output (LED/Fan): GPIO 18 หรือเลือกใช้ GPIO 19 (ESP8266: GPIO 13 / D7)
 *  - Pump Relay Output:    GPIO 23 (ESP8266: GPIO 16 / D0)
 *  - OLED SSD1306 (I2C):   SDA 21 / SCL 22 (0x3C)
 */

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <LittleFS.h>
#include <WebSocketsServer.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <DHT.h>

#if defined(ESP8266)
  #include <ESP8266WiFi.h>
  #include <ESP8266WebServer.h>
  ESP8266WebServer server(80);
  #define DHTPIN          2
  #define ANALOG_PIN      A0
  #define FAN_PIN         13
  #define LED_PIN         2    // Onboard LED (D4 / GPIO 2)
  #define PUMP_RELAY_PIN  16
  #define SW1_PIN         0
  #define SW2_PIN         14
  #define ADC_RESOLUTION  1023.0
#elif defined(ESP32)
  #include <WiFi.h>
  #include <WebServer.h>
  WebServer server(80);
  #define DHTPIN          33
  #define ANALOG_PIN      36
  #define FAN_PIN         19   // Relay 1: Fan (GPIO 19)
#define LED_PIN         18   // Onboard Status LED (GPIO 18)
  #define PUMP_RELAY_PIN  23    // Relay Pump (GPIO 23)
  #define SW1_PIN         0     // SW1 Toggle Fan
  #define SW2_PIN         5     // SW2 Toggle Pump
  #define ADC_RESOLUTION  4095.0
#endif

// ตั้งค่าตรรกะรีเลย์: true = Active LOW (บอร์ดรีเลย์จริง / Wokwi pnp), false = Active HIGH (Wokwi default)
#define RELAY_ACTIVE_LOW true
#if RELAY_ACTIVE_LOW
  #define RELAY_ON  LOW
  #define RELAY_OFF HIGH
#else
  #define RELAY_ON  HIGH
  #define RELAY_OFF LOW
#endif

void setRelay(uint8_t pin, bool state) {
  digitalWrite(pin, state ? RELAY_ON : RELAY_OFF);
}

const char* ssid         = "iot_512";
const char* password     = "iot123456";
const char* mqttServer   = "broker.emqx.io";
const int   mqttPort     = 1883;
const char* pubTopic     = "esp-node/state";
const char* subTopic     = "esp-node/control/cmd";
const char* mqttUser     = "elec";
const char* mqttPassword = "elec1234";
const char* nodeName     = "Smart-Node-01";
String      nodeId       = "";

WebSocketsServer webSocket(81);
WiFiClient espClient;
PubSubClient mqttClient(espClient);
Adafruit_SSD1306 display(128, 64, &Wire, -1);
DHT dht(DHTPIN, DHT11);

float temperature   = 0.0;
float humidity      = 0.0;
float analogPercent = 0.0;
bool  fanState      = false;
bool  pumpState     = false;
int   toggleCount   = 0;

void updateOledDisplay(const char* note = "") {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(8, 0);
  display.print("HYBRID WS + MQTT");
  display.drawLine(0, 10, 128, 10, SSD1306_WHITE);

  display.setCursor(0, 14);
  if (isnan(temperature)) display.print("Temp: -- C");
  else display.printf("T:%.1fC  H:%.1f%%", temperature, humidity);

  display.setCursor(0, 26);
  display.printf("WS:%d | MQTT:%s", webSocket.connectedClients(), mqttClient.connected() ? "OK" : "OFF");

  display.setCursor(0, 38);
  if (note && strlen(note) > 0) display.print(note);
  else { display.print("IP:"); display.print(WiFi.localIP()); }

  display.drawLine(0, 50, 128, 50, SSD1306_WHITE);
  display.setCursor(0, 54);
  display.printf("Fan:%s | Pump:%s", fanState ? "ON " : "OFF", pumpState ? "ON" : "OFF");
  display.display();
}

// Instant Dual-Channel Event Sync (WebSocket + MQTT outside 5s loop)
void broadcastDeviceState(const char* src = "EVENT") {
  JsonDocument doc;
  doc["nodeName"] = nodeName;
  doc["nodeId"]   = nodeId;
  if (!isnan(temperature)) doc["temp"] = round(temperature * 10.0) / 10.0;
  if (!isnan(humidity))    doc["humidity"] = round(humidity * 10.0) / 10.0;
  doc["analog"] = round(analogPercent * 10.0) / 10.0;
  doc["soil"]   = round(analogPercent * 10.0) / 10.0;
  doc["fan"]    = fanState ? 1 : 0;
  doc["pump"]   = pumpState ? 1 : 0;
  doc["press"]  = toggleCount;
  doc["source"] = src;
  doc["mqtt"]   = mqttClient.connected();

  String payload;
  serializeJson(doc, payload);
  webSocket.broadcastTXT(payload);
  if (mqttClient.connected()) {
    mqttClient.publish(pubTopic, payload.c_str());
  }
  Serial.printf("[HYBRID PUB - %s] %s\n", src, payload.c_str());
}

void broadcastHybridState() {
  float t = dht.readTemperature();
  float h = dht.readHumidity();
  if (!isnan(t)) temperature = t;
  if (!isnan(h)) humidity = h;
  analogPercent = (analogRead(ANALOG_PIN) / ADC_RESOLUTION) * 100.0;
  updateOledDisplay();
  broadcastDeviceState("PERIODIC");
}

void applyCommand(JsonDocument& doc, const char* channel) {
  if (!doc["action"].is<const char*>()) return;
  String action = doc["action"].as<String>();
  if (action == "toggle_fan") {
    fanState = doc["value"].as<bool>();
    setRelay(FAN_PIN, fanState);
    digitalWrite(LED_PIN, (fanState || pumpState) ? HIGH : LOW);
    updateOledDisplay(fanState ? "Fan: ON" : "Fan: OFF");
    broadcastDeviceState(channel);
  } else if (action == "toggle_pump") {
    pumpState = doc["value"].as<bool>();
    setRelay(PUMP_RELAY_PIN, pumpState);
    digitalWrite(LED_PIN, (fanState || pumpState) ? HIGH : LOW);
    updateOledDisplay(pumpState ? "Pump: ON" : "Pump: OFF");
    broadcastDeviceState(channel);
  }
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  JsonDocument doc;
  if (!deserializeJson(doc, payload, length)) applyCommand(doc, "MQTT");
}

void webSocketEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t length) {
  if (type == WStype_CONNECTED) {
    broadcastDeviceState("WS_JOIN");
  } else if (type == WStype_TEXT) {
    JsonDocument doc;
    if (!deserializeJson(doc, payload, length)) applyCommand(doc, "WEBSOCKET");
  }
}

void handleFileRequest() {
  String path = server.uri();
  if (path.endsWith("/")) path += "index.html";
  if (LittleFS.exists(path)) {
    File f = LittleFS.open(path, "r");
    server.streamFile(f, path.endsWith(".css") ? "text/css" : "text/html; charset=utf-8");
    f.close();
    return;
  }
  server.send(404, "text/plain", "Upload LittleFS data/index.html");
}

void setup() {
  Serial.begin(115200);
  #if defined(ESP8266)
    nodeId = "ESP8266-" + String(ESP.getChipId(), HEX);
  #else
    nodeId = "ESP32-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  #endif
  nodeId.toUpperCase();
  pinMode(FAN_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(PUMP_RELAY_PIN, OUTPUT);
  pinMode(SW1_PIN, INPUT_PULLUP);
  pinMode(SW2_PIN, INPUT_PULLUP);
  setRelay(FAN_PIN, false);
  setRelay(PUMP_RELAY_PIN, false);

  dht.begin();
  #if defined(ESP8266)
    Wire.begin(4, 5);
    LittleFS.begin();
  #else
    Wire.begin(21, 22);
    analogSetPinAttenuation(ANALOG_PIN, ADC_11db);
    LittleFS.begin(true);
  #endif

  display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  updateOledDisplay("Connecting WiFi...");

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) { delay(400); Serial.print("."); }
  Serial.println("\n[WiFi] Connected! IP: http://" + WiFi.localIP().toString() + " (WS :81 + Cloud MQTT)");

  server.onNotFound(handleFileRequest);
  server.begin();
  webSocket.begin();
  webSocket.onEvent(webSocketEvent);

  mqttClient.setBufferSize(512);
  mqttClient.setServer(mqttServer, mqttPort);
  mqttClient.setCallback(mqttCallback);
  updateOledDisplay(("IP:" + WiFi.localIP().toString()).c_str());
}

void loop() {
  server.handleClient();
  webSocket.loop();

  // Non-blocking MQTT Reconnection (never blocks WebSocket or Buttons)
  static unsigned long lastMqttTry = 0;
  if (!mqttClient.connected() && (millis() - lastMqttTry >= 5000)) {
    lastMqttTry = millis();
    #if defined(ESP8266)
      String cid = "ESP8266-Hybrid-" + String(ESP.getChipId(), HEX);
    #else
      String cid = "ESP32-Hybrid-" + String((uint32_t)ESP.getEfuseMac(), HEX);
    #endif
    if (mqttClient.connect(cid.c_str(), mqttUser, mqttPassword)) {
      mqttClient.subscribe(subTopic);
      broadcastDeviceState("MQTT_ONLINE");
    }
  }
  if (mqttClient.connected()) mqttClient.loop();

  // SW1 (GPIO 0) Toggle Fan + Instant WS & MQTT Sync
  static bool lastSw0 = HIGH, currSw0 = HIGH;
  static unsigned long deb0 = 0;
  bool r0 = digitalRead(SW1_PIN);
  if (r0 != lastSw0) deb0 = millis();
  if ((millis() - deb0) > 50 && r0 != currSw0) {
    currSw0 = r0;
    if (currSw0 == LOW) {
      fanState = !fanState; toggleCount++;
      setRelay(FAN_PIN, fanState);
      updateOledDisplay(fanState ? "SW1: Fan ON" : "SW1: Fan OFF");
      broadcastDeviceState("SW1");
    }
  }
  lastSw0 = r0;

  // SW2 (GPIO 5) Toggle Pump Relay (GPIO 23) + Instant WS & MQTT Sync
  static bool lastSw1 = HIGH, currSw1 = HIGH;
  static unsigned long deb1 = 0;
  bool r1 = digitalRead(SW2_PIN);
  if (r1 != lastSw1) deb1 = millis();
  if ((millis() - deb1) > 50 && r1 != currSw1) {
    currSw1 = r1;
    if (currSw1 == LOW) {
      pumpState = !pumpState; toggleCount++;
      setRelay(PUMP_RELAY_PIN, pumpState);
      updateOledDisplay(pumpState ? "SW2: Pump ON" : "SW2: Pump OFF");
      broadcastDeviceState("SW2");
    }
  }
  lastSw1 = r1;

  // Periodic Full Telemetry every 5s
  static unsigned long lastMsg = 0;
  if (millis() - lastMsg >= 5000) {
    lastMsg = millis();
    broadcastHybridState();
  }
  delay(1);
}
