/**
 * Lab 5: Cloud MQTT Full System Solution (ESP32 / ESP8266 + OLED + Dual Switch + Fan & Pump Relay)
 * Hardware Pinout (ESP32 IPST-WiFi Full System):
 *  - DHT11 Sensor:         GPIO 33 (ESP8266: GPIO 2 / D4)
 *  - Analog VR / Soil:     GPIO 36 (ESP8266: A0)
 *  - SW1 (Toggle Fan):     GPIO 0  (INPUT_PULLUP, Active LOW)
 *  - SW2 (Toggle Pump):    GPIO 5  (INPUT_PULLUP, Active LOW)
 *  - Fan Output (LED/Fan): GPIO 18 หรือ GPIO 19 (ESP8266: GPIO 13 / D7)
 *  - Pump Relay Output:    GPIO 23 (ESP8266: GPIO 16 / D0)
 *  - OLED SSD1306 (I2C):   SDA 21 / SCL 22 (0x3C)
 *
 * MQTT Topics (broker.emqx.io:1883):
 *  - Publish (Telemetry & Event State): esp-node/state
 *  - Subscribe (Remote Control):        esp-node/control/cmd
 *    {"action":"toggle_fan","value":true/false}
 *    {"action":"toggle_pump","value":true/false}
 */

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#if defined(ESP8266)
  #include <ESP8266WiFi.h>
  #define DHTPIN          2     // GPIO 2 / D4
  #define ANALOG_PIN      A0
  #define FAN_PIN         13    // D7 / GPIO 13
  #define LED_PIN         2    // Onboard LED (D4 / GPIO 2)
  #define PUMP_RELAY_PIN  16    // D0 / GPIO 16
  #define SW1_PIN         0     // D3 / GPIO 0 (FLASH)
  #define SW2_PIN         14    // D5 / GPIO 14
  #define ADC_RESOLUTION  1023.0
#elif defined(ESP32)
  #include <WiFi.h>
  #define DHTPIN          33    // GPIO 33
  #define ANALOG_PIN      36    // GPIO 36 / KNOB-S
  #define FAN_PIN         19   // Relay 1: Fan (GPIO 19)
#define LED_PIN         18   // Onboard Status LED (GPIO 18)
  #define PUMP_RELAY_PIN  23    // GPIO 23 (Relay Pump)
  #define SW1_PIN         0     // GPIO 0 (SW1 Toggle Fan)
  #define SW2_PIN         5     // GPIO 5 (SW2 Toggle Pump)
  #define ADC_RESOLUTION  4095.0
#endif
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <DHT.h>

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
const char* subTopic     = "esp-node/control/cmd";
const char* pubTopic     = "esp-node/state";
const char* mqttUser     = "elec";
const char* mqttPassword = "elec1234";
const char* nodeName     = "Smart-Node-01";
String      nodeId       = "";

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

void updateOledDisplay(const char* statusMsg = "") {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  display.setCursor(10, 0);
  display.print("MQTT FULL SYSTEM");
  display.drawLine(0, 10, 128, 10, SSD1306_WHITE);

  display.setCursor(0, 14);
  if (isnan(temperature)) display.print("Temp: -- C");
  else display.printf("T:%.1fC  H:%.1f%%", temperature, humidity);

  display.setCursor(0, 26);
  display.printf("Soil/VR: %.1f %%", analogPercent);

  display.setCursor(0, 38);
  if (statusMsg && strlen(statusMsg) > 0) display.print(statusMsg);
  else display.printf("MQTT: %s", mqttClient.connected() ? "Connected" : "Offline");

  display.drawLine(0, 50, 128, 50, SSD1306_WHITE);
  display.setCursor(0, 54);
  display.printf("Fan:%s | Pump:%s", fanState ? "ON " : "OFF", pumpState ? "ON" : "OFF");
  display.display();
}

// Event-Driven Instant Publish (does NOT wait for 5s loop or block on DHT)
void publishDeviceState(const char* src = "EVENT") {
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

  String output;
  serializeJson(doc, output);
  mqttClient.publish(pubTopic, output.c_str());
  Serial.printf("[MQTT EVENT PUB - %s] %s\n", src, output.c_str());
}

// Periodic Full Sensor Telemetry (every 5 seconds)
void publishSensorState() {
  float t = dht.readTemperature();
  float h = dht.readHumidity();
  if (!isnan(t)) temperature = t;
  if (!isnan(h)) humidity = h;
  analogPercent = (analogRead(ANALOG_PIN) / ADC_RESOLUTION) * 100.0;

  updateOledDisplay();
  publishDeviceState("PERIODIC");
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String rawMsg;
  rawMsg.reserve(length);
  for (unsigned int i = 0; i < length; i++) rawMsg += (char)payload[i];
  Serial.printf("[MQTT SUB <- %s] %s\n", topic, rawMsg.c_str());

  JsonDocument doc;
  if (deserializeJson(doc, rawMsg)) {
    Serial.println("[MQTT] Invalid JSON");
    return;
  }

  if (String(topic) == subTopic) {
    bool changed = false;
    if (doc["action"].is<const char*>()) {
      String action = doc["action"].as<String>();
      if (action == "toggle_fan") {
        fanState = doc["value"].as<bool>();
        setRelay(FAN_PIN, fanState);
        digitalWrite(LED_PIN, (fanState || pumpState) ? HIGH : LOW);
        updateOledDisplay(fanState ? "MQTT: Fan ON" : "MQTT: Fan OFF");
        publishDeviceState("MQTT_FAN");
        changed = true;
      } else if (action == "toggle_pump") {
        pumpState = doc["value"].as<bool>();
        setRelay(PUMP_RELAY_PIN, pumpState);
        digitalWrite(LED_PIN, (fanState || pumpState) ? HIGH : LOW);
        updateOledDisplay(pumpState ? "MQTT: Pump ON" : "MQTT: Pump OFF");
        publishDeviceState("MQTT_PUMP");
        changed = true;
      }
    }
    if (!changed && doc["fan"].is<bool>()) {
      fanState = doc["fan"].as<bool>();
      setRelay(FAN_PIN, fanState);
      digitalWrite(LED_PIN, (fanState || pumpState) ? HIGH : LOW);
      updateOledDisplay(fanState ? "MQTT: Fan ON" : "MQTT: Fan OFF");
      publishDeviceState("MQTT_FAN");
    }
    if (!changed && doc["pump"].is<bool>()) {
      pumpState = doc["pump"].as<bool>();
      setRelay(PUMP_RELAY_PIN, pumpState);
      digitalWrite(LED_PIN, (fanState || pumpState) ? HIGH : LOW);
      updateOledDisplay(pumpState ? "MQTT: Pump ON" : "MQTT: Pump OFF");
      publishDeviceState("MQTT_PUMP");
    }
  }
}

void reconnectMqtt() {
  while (!mqttClient.connected()) {
    #if defined(ESP8266)
      String clientId = "ESP8266-" + String(ESP.getChipId(), HEX);
    #else
      String clientId = "ESP32-" + String((uint32_t)ESP.getEfuseMac(), HEX);
    #endif
    if (mqttClient.connect(clientId.c_str(), mqttUser, mqttPassword)) {
      mqttClient.subscribe(subTopic);
      updateOledDisplay("Broker Connected");
      publishSensorState();
    } else {
      delay(2000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  #if defined(ESP8266)
    nodeId = "ESP8266-" + String(ESP.getChipId(), HEX);
  #else
    nodeId = "ESP32-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  #endif
  nodeId.toUpperCase();
  dht.begin();

  pinMode(FAN_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(PUMP_RELAY_PIN, OUTPUT);
  pinMode(SW1_PIN, INPUT_PULLUP);
  pinMode(SW2_PIN, INPUT_PULLUP);
  setRelay(FAN_PIN, false);
  setRelay(PUMP_RELAY_PIN, false);

  #if defined(ESP8266)
    Wire.begin(4, 5);
  #else
    Wire.begin(21, 22);
    analogSetPinAttenuation(ANALOG_PIN, ADC_11db);
  #endif

  display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  updateOledDisplay("Connecting WiFi...");

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) { delay(400); Serial.print("."); }
  Serial.println("\n[WiFi] IP: " + WiFi.localIP().toString());

  mqttClient.setBufferSize(512);
  mqttClient.setServer(mqttServer, mqttPort);
  mqttClient.setCallback(mqttCallback);
}

void loop() {
  if (!mqttClient.connected()) reconnectMqtt();
  mqttClient.loop();

  // 1. SW1 (GPIO 0) -> Toggle FAN + Instant MQTT Publish (outside 5s loop)
  static bool lastSw0 = HIGH, currSw0 = HIGH;
  static unsigned long debSw0 = 0;
  bool r0 = digitalRead(SW1_PIN);
  if (r0 != lastSw0) debSw0 = millis();
  if ((millis() - debSw0) > 50 && r0 != currSw0) {
    currSw0 = r0;
    if (currSw0 == LOW) {
      fanState = !fanState;
      toggleCount++;
      setRelay(FAN_PIN, fanState);
      updateOledDisplay(fanState ? "SW1: Fan ON" : "SW1: Fan OFF");
      publishDeviceState("SW1");
    }
  }
  lastSw0 = r0;

  // 2. SW2 (GPIO 5) -> Toggle PUMP Relay (GPIO 23) + Instant MQTT Publish (outside 5s loop)
  static bool lastSw1 = HIGH, currSw1 = HIGH;
  static unsigned long debSw1 = 0;
  bool r1 = digitalRead(SW2_PIN);
  if (r1 != lastSw1) debSw1 = millis();
  if ((millis() - debSw1) > 50 && r1 != currSw1) {
    currSw1 = r1;
    if (currSw1 == LOW) {
      pumpState = !pumpState;
      toggleCount++;
      setRelay(PUMP_RELAY_PIN, pumpState);
      updateOledDisplay(pumpState ? "SW2: Pump ON" : "SW2: Pump OFF");
      publishDeviceState("SW2");
    }
  }
  lastSw1 = r1;

  // 3. Periodic Full Telemetry Publish every 5 seconds
  static unsigned long lastUpdate = 0;
  if (millis() - lastUpdate >= 5000) {
    lastUpdate = millis();
    publishSensorState();
  }
  delay(1);
}
