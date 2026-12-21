/**
 * Lab 2: OLED SSD1306 Display & Multi-Sensor Dashboard (Arduino Sketch Solution)
 * Hardware Circuit Standard: Lab 5 Full System (ESP32 IPST-WiFi / ESP8266 NodeMCU)
 *
 * Features:
 *  - SSD1306 0.96" OLED via I2C (128x64 Pixels, Address 0x3C)
 *  - Configurable DHT Sensor Selection (DHT11 / DHT22)
 *  - Non-blocking Sensor Read & OLED Screen Refresh via millis()
 *  - Potentiometer ADC reading with Graphical Gauge Bar
 *  - Dual Switch Inputs: SW1 (GPIO 0 -> Toggle Fan GPIO 18/19), SW2 (GPIO 5 -> Toggle Pump Relay GPIO 23)
 *  - Supports both Active HIGH and Active LOW Relay Modules via RELAY_ACTIVE_LOW
 */

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>

// ================================================================
// ⚙️ 1. เลือกชนิดเซ็นเซอร์ DHT ที่ใช้งาน (DHT11 / DHT22 Selection)
// ================================================================
// #define USE_DHT22 // [เลือกใช้ DHT22] สำหรับ Wokwi Simulation หรือโมดูลสีขาว AM2302
#define USE_DHT11    // [เลือกใช้ DHT11] สำหรับชุดทดลองบอร์ดจริงที่มีโมดูลสีฟ้า

#if defined(USE_DHT22)
  #define DHTTYPE      DHT22
  #define SENSOR_NAME  "DHT22"
#else
  #define DHTTYPE      DHT11
  #define SENSOR_NAME  "DHT11"
#endif

// ================================================================
// 📟 2. กำหนดค่าหน้าจอ OLED SSD1306 (I2C 0x3C)
// ================================================================
#define SCREEN_WIDTH   128
#define SCREEN_HEIGHT  64
#define OLED_RESET     -1
#define SCREEN_ADDRESS 0x3C
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// ================================================================
// 🔌 3. การกำหนดขาพินฮาร์ดแวร์มาตรฐาน Lab 5 Full System
// ================================================================
#if defined(ESP8266)
  #define BOARD_NAME      "ESP8266 (AX-WiFi / NodeMCU)"
  #define I2C_SDA_PIN     4    // D2 / GPIO 4
  #define I2C_SCL_PIN     5    // D1 / GPIO 5
  #define DHTPIN          2    // D4 / GPIO 2 (ห้ามใช้ GPIO 0 ต่อ DHT)
  #define ANALOG_PIN      A0   // A0 (VR)
  #define SW1_PIN         0    // D3 / GPIO 0 (ปุ่ม FLASH -> Toggle Fan)
  #define SW2_PIN         14   // D5 / GPIO 14 (ปุ่ม SW2 -> Toggle Pump)
  #define FAN_PIN         13   // D7 / GPIO 13 (Fan / LED)
  #define LED_PIN         2    // Onboard LED (D4 / GPIO 2)
  #define PUMP_RELAY_PIN  16   // D0 / GPIO 16 (Pump Relay)
  #define ADC_RESOLUTION  1023.0f
#elif defined(ESP32)
  #define BOARD_NAME      "ESP32 (IPST-WiFi / DevKit)"
  #define I2C_SDA_PIN     21   // GPIO 21
  #define I2C_SCL_PIN     22   // GPIO 22
  #define DHTPIN          33   // GPIO 33
  #define ANALOG_PIN      36   // GPIO 36 (VP / KNOB-S)
  #define SW1_PIN         0    // GPIO 0 (ปุ่ม SW1 -> Toggle Fan)
  #define SW2_PIN         5    // GPIO 5 (ปุ่ม SW2 -> Toggle Pump)
  #define FAN_PIN         19   // Relay 1: Fan (GPIO 19)
#define LED_PIN         18   // Onboard Status LED (GPIO 18)
  #define PUMP_RELAY_PIN  23   // GPIO 23 (Pump Relay)
  #define ADC_RESOLUTION  4095.0f
#endif

// ตั้งค่าลอจิกรีเลย์: true = Active LOW (บอร์ดรีเลย์จริง), false = Active HIGH (Wokwi default)
#define RELAY_ACTIVE_LOW true

DHT dht(DHTPIN, DHTTYPE);

// ตัวแปรข้อมูลเซ็นเซอร์และสถานะ
float temperature = 0.0f;
float humidity = 0.0f;
int rawAnalog = 0;
float analogPercent = 0.0f;
bool sensorError = false;

bool fanState = false;
bool pumpState = false;
int toggleCount = 0;

// Button Debounce Variables (SW1 & SW2)
int lastSw0State = HIGH, stableSw0State = HIGH;
unsigned long lastSw0Debounce = 0;

int lastSw1State = HIGH, stableSw1State = HIGH;
unsigned long lastSw1Debounce = 0;

const unsigned long DEBOUNCE_DELAY = 50;

// OLED Non-blocking Timer
unsigned long lastDisplayTime = 0;
const unsigned long DISPLAY_INTERVAL = 250; // รีเฟรชจอ 4 Hz

void setRelay(int pin, bool state) {
  if (RELAY_ACTIVE_LOW) {
    digitalWrite(pin, state ? LOW : HIGH);
  } else {
    digitalWrite(pin, state ? HIGH : LOW);
  }
}

void updateOLED() {
  display.clearDisplay();

  // 1. แถบ Header ด้านบน (Inverted Bar)
  display.fillRect(0, 0, 128, 10, SSD1306_WHITE);
  display.setTextColor(SSD1306_BLACK, SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(10, 1);
  display.print(F("IoT SMART DASHBOARD"));

  display.setTextColor(SSD1306_WHITE);

  // 2. อุณหภูมิและความชื้น
  display.setCursor(0, 14);
  if (!sensorError) {
    display.printf("T:%.1fC  H:%.1f%%", temperature, humidity);
  } else {
    display.print(F("DHT: SENSOR ERROR!"));
  }

  // 3. ค่าแอนะล็อกและหลอดเกจกราฟิก (Progress Bar)
  display.setCursor(0, 26);
  display.printf("VR : %3.0f%%", analogPercent);
  display.drawRect(58, 26, 69, 8, SSD1306_WHITE);
  int barWidth = (int)((analogPercent / 100.0f) * 65.0f);
  if (barWidth > 65) barWidth = 65;
  if (barWidth > 0) {
    display.fillRect(60, 28, barWidth, 4, SSD1306_WHITE);
  }

  display.drawLine(0, 38, 128, 38, SSD1306_WHITE);

  // 4. สถานะพัดลม (SW1 -> GPIO 18/19) และปั๊มน้ำ (SW2 -> GPIO 23)
  display.setCursor(0, 42);
  display.printf("FAN :[%s]", fanState ? "ON " : "OFF");
  display.setCursor(66, 42);
  display.printf("PUMP:[%s]", pumpState ? "ON " : "OFF");

  display.setCursor(0, 54);
  display.printf("SW1/SW2 Toggle: #%d", toggleCount);

  display.display();
}

void setup() {
  Serial.begin(115200);
  delay(400);

  pinMode(SW1_PIN, INPUT_PULLUP);
  pinMode(SW2_PIN, INPUT_PULLUP);
  pinMode(FAN_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(PUMP_RELAY_PIN, OUTPUT);
  pinMode(ANALOG_PIN, INPUT);

  setRelay(FAN_PIN, false);
  setRelay(PUMP_RELAY_PIN, false);

  #if defined(ESP32)
  analogSetAttenuation(ADC_11db);
  analogReadResolution(12);
  #endif

  dht.begin();
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);

  if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    Serial.println(F("[ERROR] ไม่พบจอ OLED SSD1306 (0x3C)!"));
    for (;;);
  }

  // Splash Screen
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.drawRect(0, 0, 128, 64, SSD1306_WHITE);
  display.setCursor(16, 18);
  display.print(F("LAB 2: OLED I2C"));
  display.setCursor(12, 34);
  display.print(F("Full System Ready"));
  display.display();
  delay(1200);

  Serial.println("=================================================");
  Serial.println(" Lab 2: OLED SSD1306 (Lab 5 Full System Circuit)");
  Serial.printf(" Board : %s\n", BOARD_NAME);
  Serial.printf(" Sensor: %s (Pin %d) | VR: Pin %d\n", SENSOR_NAME, DHTPIN, ANALOG_PIN);
  Serial.printf(" SW1(%d)->Fan(%d) | SW2(%d)->Pump(%d)\n", SW1_PIN, FAN_PIN, SW2_PIN, PUMP_RELAY_PIN);
  Serial.println("=================================================");
}

void loop() {
  unsigned long now = millis();

  // 1. SW1 (GPIO 0) -> Toggle Fan (GPIO 18/19)
  int r0 = digitalRead(SW1_PIN);
  if (r0 != lastSw0State) lastSw0Debounce = now;
  if ((now - lastSw0Debounce) > DEBOUNCE_DELAY) {
    if (r0 != stableSw0State) {
      stableSw0State = r0;
      if (stableSw0State == LOW) {
        fanState = !fanState;
        setRelay(FAN_PIN, fanState);
        digitalWrite(LED_PIN, fanState ? HIGH : LOW);
        toggleCount++;
        Serial.printf(">> [SW1] Toggle #%d | Fan (GPIO %d): %s\n",
                      toggleCount, FAN_PIN, fanState ? "ON" : "OFF");
        updateOLED();
      }
    }
  }
  lastSw0State = r0;

  // 2. SW2 (GPIO 5) -> Toggle Pump Relay (GPIO 23)
  int r1 = digitalRead(SW2_PIN);
  if (r1 != lastSw1State) lastSw1Debounce = now;
  if ((now - lastSw1Debounce) > DEBOUNCE_DELAY) {
    if (r1 != stableSw1State) {
      stableSw1State = r1;
      if (stableSw1State == LOW) {
        pumpState = !pumpState;
        setRelay(PUMP_RELAY_PIN, pumpState);
        toggleCount++;
        Serial.printf(">> [SW2] Toggle #%d | Pump Relay (GPIO %d): %s\n",
                      toggleCount, PUMP_RELAY_PIN, pumpState ? "ON" : "OFF");
        updateOLED();
      }
    }
  }
  lastSw1State = r1;

  // 3. รอบอ่านเซ็นเซอร์และรีเฟรชจอ OLED (Non-blocking Timer)
  if (now - lastDisplayTime >= DISPLAY_INTERVAL) {
    lastDisplayTime = now;

    float t = dht.readTemperature();
    float h = dht.readHumidity();
    rawAnalog = analogRead(ANALOG_PIN);

    if (isnan(t) || isnan(h)) {
      sensorError = true;
    } else {
      sensorError = false;
      temperature = t;
      humidity = h;
    }

    analogPercent = ((float)rawAnalog / ADC_RESOLUTION) * 100.0f;
    updateOLED();
  }
}
