#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>

// ================================================================
// 📟 1. กำหนดค่าหน้าจอ OLED SSD1306 (I2C 0x3C)
// ================================================================
#define SCREEN_WIDTH   128
#define SCREEN_HEIGHT  64
#define OLED_RESET     -1
#define SCREEN_ADDRESS 0x3C

// ================================================================
// 🔌 2. ขาพินมาตรฐาน Lab 5 Full System (ESP32 IPST-WiFi / Wokwi)
// ================================================================
#define PIN_OLED_SDA   21   // I2C SDA
#define PIN_OLED_SCL   22   // I2C SCL
#define PIN_DHT        33   // DHT22 (Wokwi) / DHT11 (บอร์ดจริง)
#define PIN_POT        36   // Analog VR / KNOB-S (0–4095)
#define SW1_PIN        0    // ปุ่ม SW1: กดสลับสถานะ Fan (Active LOW, INPUT_PULLUP)
#define SW2_PIN        5    // ปุ่ม SW2: กดสลับสถานะ Pump Relay (Active LOW, INPUT_PULLUP)
#define FAN_PIN        19   // Relay 1: Fan (GPIO 19)
#define LED_PIN         18   // Onboard Status LED (GPIO 18)
#define PUMP_RELAY_PIN 23   // รีเลย์ปั๊มน้ำ (Relay Module)

// รองรับทั้ง Relay แบบ Active HIGH (false) และ Active LOW (true)
#define RELAY_ACTIVE_LOW false

// Wokwi ใช้ DHT22 (หากใช้บอร์ดจริงโมดูลสีฟ้าให้เปลี่ยนเป็น DHT11)
#define DHTTYPE DHT22

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
DHT dht(PIN_DHT, DHTTYPE);

// ตัวแปรสถานะระบบ
int pressCount = 0;
bool fanState = false;
bool pumpState = false;
String customMsg = "";

// ตัวแปร Debounce สำหรับ SW1 และ SW2
int lastSw0Reading = HIGH;
int stableSw0State = HIGH;
unsigned long lastSw0Debounce = 0;

int lastSw1Reading = HIGH;
int stableSw1State = HIGH;
unsigned long lastSw1Debounce = 0;

const unsigned long DEBOUNCE_DELAY = 50;

// Non-blocking OLED Timer (4 Hz)
unsigned long lastDisplayTime = 0;
const unsigned long DISPLAY_INTERVAL = 250;

void setRelay(int pin, bool state) {
  if (RELAY_ACTIVE_LOW) {
    digitalWrite(pin, state ? LOW : HIGH);
  } else {
    digitalWrite(pin, state ? HIGH : LOW);
  }
}

void renderOLED(float temp, float humid, int potPercent) {
  display.clearDisplay();

  // 1. Inverted Header Bar (128x10 px)
  display.fillRect(0, 0, 128, 10, SSD1306_WHITE);
  display.setTextColor(SSD1306_BLACK, SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(10, 1);
  display.print(F("IoT SMART DASHBOARD"));

  // 2. DHT Sensor Readings
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 14);
  if (isnan(temp) || isnan(humid)) {
    display.print(F("DHT: Sensor Error!"));
  } else {
    display.printf("T:%.1fC  H:%.1f%%", temp, humid);
  }

  // 3. ADC / Soil Graphic Progress Bar
  display.setCursor(0, 26);
  display.printf("VR : %3d%%", potPercent);
  display.drawRect(58, 26, 69, 8, SSD1306_WHITE);
  int barWidth = map(potPercent, 0, 100, 0, 65);
  if (barWidth > 0) {
    display.fillRect(60, 28, barWidth, 4, SSD1306_WHITE);
  }

  // Separator Line
  display.drawLine(0, 38, 128, 38, SSD1306_WHITE);

  // 4. Fan & Pump Actuator Status (Lab 5 Full System)
  display.setCursor(0, 42);
  display.printf("FAN :[%s]", fanState ? "ON " : "OFF");
  display.setCursor(66, 42);
  display.printf("PUMP:[%s]", pumpState ? "ON " : "OFF");

  // 5. Bottom Status / Custom Serial Message
  display.setCursor(0, 54);
  if (customMsg.length() > 0) {
    display.print(customMsg.substring(0, 21));
  } else {
    display.printf("SW1/1 Press: %d", pressCount);
  }

  display.display();
}

void handleSerialCommand() {
  if (!Serial.available()) return;
  String cmd = Serial.readStringUntil('\n');
  cmd.trim();
  if (cmd.length() == 0) return;

  if (cmd == "FAN=1") {
    fanState = true;
    setRelay(FAN_PIN, true);
    Serial.println("[SERIAL] FAN -> ON (GPIO 19)");
  } else if (cmd == "FAN=0") {
    fanState = false;
    setRelay(FAN_PIN, false);
    Serial.println("[SERIAL] FAN -> OFF (GPIO 19)");
  } else if (cmd == "PUMP=1") {
    pumpState = true;
    setRelay(PUMP_RELAY_PIN, true);
    Serial.println("[SERIAL] PUMP -> ON (GPIO 23)");
  } else if (cmd == "PUMP=0") {
    pumpState = false;
    setRelay(PUMP_RELAY_PIN, false);
    Serial.println("[SERIAL] PUMP -> OFF (GPIO 23)");
  } else if (cmd.startsWith("MSG=")) {
    customMsg = cmd.substring(4);
    Serial.printf("[SERIAL] OLED MSG -> %s\n", customMsg.c_str());
  } else if (cmd == "CLEAR_OLED") {
    customMsg = "";
    display.clearDisplay();
    display.display();
    Serial.println("[SERIAL] OLED Cleared");
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n[LAB 2] ESP32 OLED SSD1306 & Lab 5 Full System Circuit Initializing...");

  pinMode(SW1_PIN, INPUT_PULLUP);
  pinMode(SW2_PIN, INPUT_PULLUP);
  pinMode(FAN_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(PUMP_RELAY_PIN, OUTPUT);

  setRelay(FAN_PIN, false);
  setRelay(PUMP_RELAY_PIN, false);

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    Serial.println(F("[ERROR] SSD1306 allocation failed (0x3C)!"));
    for (;;);
  }

  dht.begin();

  // Splash Screen
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.drawRect(0, 0, 128, 64, SSD1306_WHITE);
  display.setCursor(16, 18);
  display.println(F("LAB 2: OLED I2C"));
  display.setCursor(12, 34);
  display.println(F("Full System Ready"));
  display.display();
  delay(1200);

  Serial.println("[SYSTEM] Ready! Press SW1 (GPIO 0) for Fan, SW2 (GPIO 5) for Pump.");
}

void loop() {
  unsigned long now = millis();
  handleSerialCommand();

  // 1. SW1 (GPIO 0) Debounce -> Toggle Fan (GPIO 18)
  int sw0Read = digitalRead(SW1_PIN);
  if (sw0Read != lastSw0Reading) lastSw0Debounce = now;
  if ((now - lastSw0Debounce) > DEBOUNCE_DELAY) {
    if (sw0Read != stableSw0State) {
      stableSw0State = sw0Read;
      if (stableSw0State == LOW) {
        fanState = !fanState;
        pressCount++;
        setRelay(FAN_PIN, fanState);
        Serial.printf("[SW1] Toggle Fan (GPIO %d): %s | Total Press: %d\n",
                      FAN_PIN, fanState ? "ON" : "OFF", pressCount);
      }
    }
  }
  lastSw0Reading = sw0Read;

  // 2. SW2 (GPIO 5) Debounce -> Toggle Pump Relay (GPIO 23)
  int sw1Read = digitalRead(SW2_PIN);
  if (sw1Read != lastSw1Reading) lastSw1Debounce = now;
  if ((now - lastSw1Debounce) > DEBOUNCE_DELAY) {
    if (sw1Read != stableSw1State) {
      stableSw1State = sw1Read;
      if (stableSw1State == LOW) {
        pumpState = !pumpState;
        pressCount++;
        setRelay(PUMP_RELAY_PIN, pumpState);
        Serial.printf("[SW2] Toggle Pump Relay (GPIO %d): %s | Total Press: %d\n",
                      PUMP_RELAY_PIN, pumpState ? "ON" : "OFF", pressCount);
      }
    }
  }
  lastSw1Reading = sw1Read;

  // 3. Non-blocking OLED Display Refresh (4 Hz)
  if (now - lastDisplayTime >= DISPLAY_INTERVAL) {
    lastDisplayTime = now;

    float temp = dht.readTemperature();
    float humid = dht.readHumidity();
    int potRaw = analogRead(PIN_POT);
    int potPercent = map(potRaw, 0, 4095, 0, 100);

    renderOLED(temp, humid, potPercent);

    Serial.printf("[TELEMETRY] Temp: %.1f C | Humid: %.1f %% | VR: %d%% (%d) | Fan: %s | Pump: %s\n",
                  temp, humid, potPercent, potRaw,
                  fanState ? "ON" : "OFF", pumpState ? "ON" : "OFF");
  }
}
