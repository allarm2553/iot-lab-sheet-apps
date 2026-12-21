/**
 * Lab 4.2: Embedded Web Server & Full System Dashboard (Lab 5 Circuit Standard + Lab 5 Style Dashboard)
 * Hardware Pinout (ESP32 IPST-WiFi / Wokwi Lab 5 Circuit):
 *  - DHT22 (Wokwi) / DHT11 (Real): GPIO 33 (ESP8266: GPIO 2 / D4)
 *  - Analog VR / Soil:             GPIO 36 (ESP8266: A0)
 *  - SW1 (Toggle Fan):             GPIO 0  (INPUT_PULLUP, Active LOW)
 *  - SW2 (Toggle Pump):            GPIO 5  (INPUT_PULLUP, Active LOW)
 *  - Fan Output (LED/Fan):         GPIO 18 หรือ GPIO 19 (ESP8266: GPIO 13 / D7)
 *  - Pump Relay Output:            GPIO 23 (ESP8266: GPIO 16 / D0)
 *  - OLED SSD1306 (I2C 0x3C):      SDA 21 / SCL 22
 */

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>

#define DHTPIN          33
#define DHTTYPE         DHT11   // บอร์ดจริงใช้ DHT11 (Wokwi ใช้ DHT22)
#define ANALOG_PIN      36
#define FAN_PIN         19   // Relay 1: Fan (GPIO 19)
#define LED_PIN         18   // Onboard Status LED (GPIO 18)
#define PUMP_RELAY_PIN  23      // Relay Pump
#define SW1_PIN         0       // SW1 Toggle Fan
#define SW2_PIN         5       // SW2 Toggle Pump

// บอร์ดรีเลย์จริงส่วนใหญ่เป็น Active LOW (true: LOW=เปิด, HIGH=ปิด) | Wokwi default เป็น Active HIGH (false)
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

const char* ssid     = "iot_512";
const char* password = "iot123456";
const char* nodeName = "Smart-Node-01";
String      nodeId   = "";

WebServer server(80);
Adafruit_SSD1306 display(128, 64, &Wire, -1);
DHT dht(DHTPIN, DHTTYPE);

float temperature   = 28.5;
float humidity      = 65.0;
int   vrRaw         = 2048;
float analogPercent = 50.0;
bool  autoMode      = true;
bool  fanState      = false;
bool  pumpState     = false;
float tempThreshold = 30.0;
float humThreshold  = 55.0;
bool  oledAvailable = false;

const char EMBEDDED_DASHBOARD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="th"><head><meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Lab 4.2: Embedded Web Server Dashboard</title>
<style>
  body{font-family:system-ui,sans-serif;background:#0b1120;color:#f8fafc;margin:0;padding:1.25rem;}
  .app{max-width:1020px;margin:auto;}
  .bar{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:0.6rem;background:#1e293b;padding:1rem 1.25rem;border-radius:14px;margin-bottom:1rem;border:1px solid #334155;}
  .idbar{display:flex;gap:0.6rem;flex-wrap:wrap;background:#1e293b;padding:0.7rem 1.1rem;border-radius:12px;margin-bottom:1rem;border:1px solid #334155;font-size:0.85rem;}
  .pill{padding:0.25rem 0.7rem;border-radius:999px;font-weight:700;background:rgba(56,189,248,0.16);color:#38bdf8;border:1px solid rgba(56,189,248,0.4);}
  .grid3{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:1rem;margin-bottom:1rem;}
  .grid2{display:grid;grid-template-columns:1.15fr 1fr;gap:1rem;margin-bottom:1rem;}
  .card{background:#1e293b;border:1px solid #334155;border-radius:14px;padding:1rem 1.15rem;}
  .val{font-size:2rem;font-weight:800;margin:0.3rem 0;}
  .btn{border:none;border-radius:8px;padding:0.5rem 1rem;font-weight:700;color:#fff;cursor:pointer;}
  .on{background:#10b981;} .pon{background:#8b5cf6;} .off{background:#475569;} .auto{background:#6366f1;} .man{background:#f59e0b;}
  .row{display:flex;justify-content:space-between;align-items:center;padding:0.6rem 0.85rem;background:#0f172a;border-radius:10px;margin-bottom:0.55rem;}
  canvas{width:100%;height:175px;background:#0f172a;border-radius:10px;}
  @media(max-width:780px){.grid2{grid-template-columns:1fr;}}
</style></head><body><div class="app">
  <div class="bar"><div><h2 style="margin:0;color:#38bdf8;">Lab 4.2: Embedded Web Server Dashboard</h2><small style="color:#94a3b8;">วงจร Lab 5 (SW1/Fan GPIO 18/19 + SW2/Pump GPIO 23) — LittleFS + System Health</small></div><span id="st" style="color:#34d399;font-weight:700;">● ONLINE</span></div>
  <div class="idbar"><span class="pill">Node Name: <b id="nn">-</b></span><span class="pill" style="color:#c4b5fd;border-color:rgba(167,139,250,0.4);">Node ID: <b id="ni">-</b></span><span style="color:#94a3b8;margin-left:auto;">IP: <b id="ip">-</b> | RSSI: <b id="rs">0</b> dBm | Heap: <b id="hp">0</b> KB</span></div>
  <div class="grid3">
    <div class="card"><div>Temperature (DHT)</div><div class="val" id="t" style="color:#38bdf8;">--.- °C</div></div>
    <div class="card"><div>Humidity (DHT)</div><div class="val" id="h" style="color:#c084fc;">--.- %</div></div>
    <div class="card"><div>Soil / Analog VR (GPIO 36)</div><div class="val" id="s" style="color:#fbbf24;">0.0 %</div></div>
  </div>
  <div class="grid2">
    <div class="card"><div style="font-weight:700;margin-bottom:0.5rem;">Real-Time Trend Chart</div><canvas id="ch" width="460" height="175"></canvas></div>
    <div class="card">
      <div style="font-weight:700;margin-bottom:0.65rem;">Dashboard Control (POST /api/control)</div>
      <div class="row"><span>Mode (AUTO/MANUAL)</span><button id="bMode" class="btn auto" onclick="cmd({autoMode:!st.autoMode})">AUTO</button></div>
      <div class="row"><div><b>Fan (GPIO 18/19)</b><br><small style="color:#94a3b8;">SW1 (GPIO 0)</small></div><button id="bFan" class="btn off" onclick="cmd({autoMode:false,fan:!st.fan})">FAN: OFF</button></div>
      <div class="row"><div><b>Pump Relay (GPIO 23)</b><br><small style="color:#94a3b8;">SW2 (GPIO 5)</small></div><button id="bPump" class="btn off" onclick="cmd({autoMode:false,pump:!st.pump})">PUMP: OFF</button></div>
    </div>
  </div>
</div><script>
let st={autoMode:true,fan:false,pump:false},hT=[],hH=[],hS=[];
function draw(){
  const c=document.getElementById('ch'),x=c.getContext('2d'),w=c.width,h=c.height;x.clearRect(0,0,w,h);
  const p=(a,m,col)=>{if(a.length<2)return;x.strokeStyle=col;x.lineWidth=2;x.beginPath();a.forEach((v,i)=>{const X=(i/23)*(w-16)+8,Y=h-10-(v/m)*(h-20);i?x.lineTo(X,Y):x.moveTo(X,Y);});x.stroke();};
  p(hT,50,'#38bdf8');p(hH,100,'#c084fc');p(hS,100,'#fbbf24');
}
async function poll(){
  try{
    const d=await (await fetch('/api/dashboard')).json();
    if(d.nodeName)document.getElementById('nn').textContent=d.nodeName;
    if(d.nodeId)document.getElementById('ni').textContent=d.nodeId;
    document.getElementById('ip').textContent=d.ip;
    document.getElementById('rs').textContent=d.rssi;
    document.getElementById('hp').textContent=(d.freeHeap/1024).toFixed(1);
    document.getElementById('t').textContent=d.temp.toFixed(1)+' °C';hT.push(d.temp);if(hT.length>24)hT.shift();
    document.getElementById('h').textContent=d.humidity.toFixed(1)+' %';hH.push(d.humidity);if(hH.length>24)hH.shift();
    document.getElementById('s').textContent=d.soil.toFixed(1)+' %';hS.push(d.soil);if(hS.length>24)hS.shift();
    st={autoMode:!!d.autoMode,fan:!!Number(d.fan),pump:!!Number(d.pump)};
    const bm=document.getElementById('bMode');bm.textContent=st.autoMode?'AUTO':'MANUAL';bm.className='btn '+(st.autoMode?'auto':'man');
    const bf=document.getElementById('bFan');bf.textContent=st.fan?'FAN: ON':'FAN: OFF';bf.className='btn '+(st.fan?'on':'off');
    const bp=document.getElementById('bPump');bp.textContent=st.pump?'PUMP: ON':'PUMP: OFF';bp.className='btn '+(st.pump?'pon':'off');
    draw();
  }catch(e){}
}
async function cmd(b){await fetch('/api/control',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b)});poll();}
poll();setInterval(poll,2000);
</script></body></html>
)rawliteral";

void applyOutputs() {
  setRelay(FAN_PIN, fanState);
  setRelay(PUMP_RELAY_PIN, pumpState);
  digitalWrite(LED_PIN, (fanState || pumpState) ? HIGH : LOW);
}

void updateOled(const char* note = "") {
  if (!oledAvailable) return;
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0); display.printf("LAB4.2 DASH [%s]", autoMode ? "AUTO" : "MAN");
  display.drawLine(0, 10, 128, 10, SSD1306_WHITE);
  display.setCursor(0, 14); display.printf("T:%.1fC  H:%.1f%%", temperature, humidity);
  display.setCursor(0, 26); display.printf("Soil/VR: %.1f %%", analogPercent);
  String ipLine = (WiFi.status() == WL_CONNECTED)
      ? ("IP: " + WiFi.localIP().toString())
      : ("AP: " + WiFi.softAPIP().toString());
  display.setCursor(0, 38); display.print((note && strlen(note)) ? note : ipLine.c_str());
  display.drawLine(0, 50, 128, 50, SSD1306_WHITE);
  display.setCursor(0, 54); display.printf("Fan:%s | Pump:%s", fanState ? "ON " : "OFF", pumpState ? "ON" : "OFF");
  display.display();
}

void sendCors() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

void handleDashboard() {
  sendCors();
  JsonDocument doc;
  doc["nodeName"]      = nodeName;
  doc["nodeId"]        = nodeId;
  doc["temp"]          = isnan(temperature) ? 0.0 : (round(temperature * 10.0) / 10.0);
  doc["humidity"]      = isnan(humidity) ? 0.0 : (round(humidity * 10.0) / 10.0);
  doc["vrRaw"]         = vrRaw;
  doc["vrPercent"]     = round(analogPercent * 10.0) / 10.0;
  doc["analog"]        = round(analogPercent * 10.0) / 10.0;
  doc["soil"]          = round(analogPercent * 10.0) / 10.0;
  doc["autoMode"]      = autoMode;
  doc["fan"]           = fanState ? 1 : 0;
  doc["pump"]          = pumpState ? 1 : 0;
  doc["tempThreshold"] = tempThreshold;
  doc["humThreshold"]  = humThreshold;
  doc["ip"]            = WiFi.localIP().toString();
  doc["rssi"]          = WiFi.RSSI();
  doc["freeHeap"]      = ESP.getFreeHeap();
  doc["uptimeSec"]     = millis() / 1000;
  String out; serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void evaluateAutoControl() {
  if (!autoMode) return;
  // Relay 1 (Fan - GPIO 19): ควบคุมตามอุณหภูมิ DHT (มี Fail-Safe เมื่อเซ็นเซอร์หลุด)
  if (!isnan(temperature)) {
    if (temperature >= tempThreshold) fanState = true;
    else if (temperature <= tempThreshold - 0.5) fanState = false;
  } else {
    fanState = false;
  }
  // Relay 2 (Pump - GPIO 23): ควบคุมตามความชื้นดิน / Analog VR (GPIO 36)
  if (analogPercent <= humThreshold) pumpState = true;
  else if (analogPercent >= humThreshold + 5.0) pumpState = false;
}

void handleControl() {
  sendCors();
  if (!server.hasArg("plain")) { server.send(400, "application/json", "{\"error\":\"Missing body\"}"); return; }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) { server.send(400, "application/json", "{\"error\":\"Invalid JSON\"}"); return; }

  if (doc["autoMode"].is<bool>())      autoMode = doc["autoMode"];
  if (doc["tempThreshold"].is<float>()) tempThreshold = doc["tempThreshold"];
  if (doc["humThreshold"].is<float>())  humThreshold = doc["humThreshold"];
  if (doc["soilThreshold"].is<float>()) humThreshold = doc["soilThreshold"];
  if (autoMode) {
    evaluateAutoControl();
  } else {
    if (doc["fan"].is<bool>())  fanState  = doc["fan"];
    if (doc["pump"].is<bool>()) pumpState = doc["pump"];
  }
  applyOutputs();
  updateOled(autoMode ? "AUTO Updated!" : "MANUAL Updated!");
  server.send(200, "application/json", "{\"success\":true}");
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
  if (server.uri() == "/") { server.send_P(200, "text/html; charset=utf-8", EMBEDDED_DASHBOARD_HTML); return; }
  server.send(404, "text/plain", "404 Not Found");
}

void setup() {
  Serial.begin(115200);
  nodeId = "ESP32-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  nodeId.toUpperCase();

  pinMode(FAN_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(PUMP_RELAY_PIN, OUTPUT);
  pinMode(SW1_PIN, INPUT_PULLUP);
  pinMode(SW2_PIN, INPUT_PULLUP);
  applyOutputs();

  dht.begin();
  Wire.begin(21, 22);
  if (display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    oledAvailable = true;
    updateOled("Connecting WiFi...");
  }

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.printf("\n[WiFi] Connecting to %s ", ssid);
  unsigned long wifiStart = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - wifiStart < 15000) {
    delay(250);
    Serial.print(".");
  }

  String activeIp = "";
  if (WiFi.status() == WL_CONNECTED) {
    activeIp = WiFi.localIP().toString();
    Serial.printf("\n[WiFi] Connected! Router IP: http://%s\n", activeIp.c_str());
    updateOled(("IP: " + activeIp).c_str());
  } else {
    WiFi.mode(WIFI_AP);
    WiFi.softAP("ESP32-Lab42-Dash", "12345678");
    activeIp = WiFi.softAPIP().toString();
    Serial.printf("\n[WiFi] Router not found -> AP Mode: ESP32-Lab42-Dash (pass: 12345678)\n");
    Serial.printf("[WiFi] Open Dashboard: http://%s\n", activeIp.c_str());
    updateOled(("AP: " + activeIp).c_str());
  }

  LittleFS.begin(true);
  server.on("/api/dashboard", HTTP_GET, handleDashboard);
  server.on("/api/control", HTTP_POST, handleControl);
  server.on("/api/dashboard", HTTP_OPTIONS, []() { sendCors(); server.send(204); });
  server.on("/api/control", HTTP_OPTIONS, []() { sendCors(); server.send(204); });
  server.onNotFound(handleFileRequest);
  server.begin();
  updateOled(("IP:" + activeIp).c_str());
}

void loop() {
  server.handleClient();

  // SW1 (GPIO 0) Toggle Fan
  static bool lastSw0 = HIGH, currSw0 = HIGH; static unsigned long deb0 = 0;
  bool r0 = digitalRead(SW1_PIN);
  if (r0 != lastSw0) deb0 = millis();
  if ((millis() - deb0) > 50 && r0 != currSw0) {
    currSw0 = r0;
    if (currSw0 == LOW) {
      autoMode = false; fanState = !fanState; applyOutputs();
      updateOled(fanState ? "SW1: Fan ON" : "SW1: Fan OFF");
    }
  }
  lastSw0 = r0;

  // SW2 (GPIO 5) Toggle Pump Relay (GPIO 23)
  static bool lastSw1 = HIGH, currSw1 = HIGH; static unsigned long deb1 = 0;
  bool r1 = digitalRead(SW2_PIN);
  if (r1 != lastSw1) deb1 = millis();
  if ((millis() - deb1) > 50 && r1 != currSw1) {
    currSw1 = r1;
    if (currSw1 == LOW) {
      autoMode = false; pumpState = !pumpState; applyOutputs();
      updateOled(pumpState ? "SW2: Pump ON" : "SW2: Pump OFF");
    }
  }
  lastSw1 = r1;

  static unsigned long lastRead = 0;
  if (millis() - lastRead >= 2000) {
    lastRead = millis();
    float t = dht.readTemperature(), h = dht.readHumidity();
    vrRaw = analogRead(ANALOG_PIN);
    analogPercent = (vrRaw / 4095.0) * 100.0;
    bool dhtOk = !(isnan(t) || isnan(h));
    if (dhtOk) {
      temperature = t;
      humidity = h;
    } else {
      temperature = NAN;
      humidity = NAN;
    }
    if (autoMode) {
      evaluateAutoControl();
      applyOutputs();
    }
    updateOled(dhtOk ? "" : "DHT ERR (Pump OK)");
  }
  delay(1);
}
