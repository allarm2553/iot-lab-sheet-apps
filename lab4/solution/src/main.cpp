/**
 * Lab 4: Local WebSockets Full System (Lab 5 Circuit Standard + Lab 5 Style Dashboard)
 * Hardware Pinout (ESP32 IPST-WiFi / Wokwi Lab 5 Circuit):
 *  - DHT22 (Wokwi) / DHT11 (Real): GPIO 33 (ESP8266: GPIO 2 / D4)
 *  - Analog VR / Soil:             GPIO 36 (ESP8266: A0)
 *  - SW1 (Toggle Fan):             GPIO 0  (INPUT_PULLUP, Active LOW)
 *  - SW2 (Toggle Pump):            GPIO 5  (INPUT_PULLUP, Active LOW)
 *  - Fan Output (LED/Fan):         GPIO 18 หรือ GPIO 19 (ESP8266: GPIO 13 / D7)
 *  - Pump Relay Output:            GPIO 23 (ESP8266: GPIO 16 / D0)
 *  - OLED SSD1306 (I2C 0x3C):      SDA 21 / SCL 22
 *
 * Wokwi Access:
 *  - Open http://localhost:8180 (WebSocket auto-connects to ws://localhost:8181)
 */

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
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

// ตั้งค่าตรรกะรีเลย์: false = Active HIGH (Wokwi default), true = Active LOW (บอร์ดรีเลย์จริง / Wokwi pnp)
#define RELAY_ACTIVE_LOW false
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
WebSocketsServer webSocket(81);
Adafruit_SSD1306 display(128, 64, &Wire, -1);
DHT dht(DHTPIN, DHTTYPE);

float temperature   = 28.5;
float humidity      = 65.0;
float analogPercent = 50.0;
bool  fanState      = false;
bool  pumpState     = false;
int   toggleCount   = 0;
bool  oledAvailable = false;

// Embedded Lab 5-style Local WebSocket Dashboard HTML (PROGMEM Fallback for Wokwi)
const char WS_DASHBOARD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="th"><head><meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Lab 4: Local WebSocket Full System Dashboard</title>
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
  .on{background:#10b981;} .pon{background:#8b5cf6;} .off{background:#475569;}
  .row{display:flex;justify-content:space-between;align-items:center;padding:0.65rem 0.85rem;background:#0f172a;border-radius:10px;margin-bottom:0.6rem;}
  canvas{width:100%;height:175px;background:#0f172a;border-radius:10px;}
  @media(max-width:780px){.grid2{grid-template-columns:1fr;}}
</style></head><body><div class="app">
  <div class="bar"><div><h2 style="margin:0;color:#38bdf8;">Lab 4: Local WebSocket Full System Dashboard</h2><small style="color:#94a3b8;">วงจร Lab 5 (SW1/Fan GPIO 18/19 + SW2/Pump GPIO 23) — WebSocket Port 81</small></div><span id="st" style="color:#fbbf24;font-weight:700;">Connecting...</span></div>
  <div class="idbar"><span class="pill">Node Name: <b id="nn">-</b></span><span class="pill" style="color:#c4b5fd;border-color:rgba(167,139,250,0.4);">Node ID: <b id="ni">-</b></span><span style="color:#94a3b8;margin-left:auto;">Event: <b id="src" style="color:#34d399;">-</b></span></div>
  <div class="grid3">
    <div class="card"><div>Temperature (DHT)</div><div class="val" id="t" style="color:#38bdf8;">--.- °C</div></div>
    <div class="card"><div>Humidity (DHT)</div><div class="val" id="h" style="color:#c084fc;">--.- %</div></div>
    <div class="card"><div>Soil / Analog VR (GPIO 36)</div><div class="val" id="s" style="color:#fbbf24;">0.0 %</div></div>
  </div>
  <div class="grid2">
    <div class="card"><div style="font-weight:700;margin-bottom:0.5rem;">Real-Time Trend Chart</div><canvas id="ch" width="460" height="175"></canvas></div>
    <div class="card">
      <div style="font-weight:700;margin-bottom:0.65rem;">Two-Way WebSocket Control</div>
      <div class="row"><div><b>Fan (GPIO 18/19)</b><br><small style="color:#94a3b8;">SW1 (GPIO 0)</small></div><button id="bFan" class="btn off" onclick="cmd('toggle_fan',!st.fan)">FAN: OFF</button></div>
      <div class="row"><div><b>Pump Relay (GPIO 23)</b><br><small style="color:#94a3b8;">SW2 (GPIO 5)</small></div><button id="bPump" class="btn off" onclick="cmd('toggle_pump',!st.pump)">PUMP: OFF</button></div>
      <div style="display:flex;gap:0.5rem;"><button class="btn on" style="flex:1;" onclick="allDev(true)">เปิดทั้งหมด</button><button class="btn off" style="flex:1;" onclick="allDev(false)">ปิดทั้งหมด</button></div>
    </div>
  </div>
</div><script>
let st={fan:false,pump:false},hT=[],hH=[],hS=[];
const wsPort=(location.port==='8180')?8181:81;
const ws=new WebSocket('ws://'+location.hostname+':'+wsPort);
ws.onopen=()=>{document.getElementById('st').textContent='● WS CONNECTED';document.getElementById('st').style.color='#34d399';};
ws.onclose=()=>{document.getElementById('st').textContent='● WS OFFLINE';document.getElementById('st').style.color='#f87171';};
function draw(){
  const c=document.getElementById('ch'),x=c.getContext('2d'),w=c.width,h=c.height;x.clearRect(0,0,w,h);
  const p=(a,m,col)=>{if(a.length<2)return;x.strokeStyle=col;x.lineWidth=2;x.beginPath();a.forEach((v,i)=>{const X=(i/23)*(w-16)+8,Y=h-10-(v/m)*(h-20);i?x.lineTo(X,Y):x.moveTo(X,Y);});x.stroke();};
  p(hT,50,'#38bdf8');p(hH,100,'#c084fc');p(hS,100,'#fbbf24');
}
ws.onmessage=(e)=>{
  const d=JSON.parse(e.data);
  if(d.nodeName)document.getElementById('nn').textContent=d.nodeName;
  if(d.nodeId)document.getElementById('ni').textContent=d.nodeId;
  if(d.source)document.getElementById('src').textContent=d.source;
  if(typeof d.temp==='number'){document.getElementById('t').textContent=d.temp.toFixed(1)+' °C';hT.push(d.temp);if(hT.length>24)hT.shift();}
  if(typeof d.humidity==='number'){document.getElementById('h').textContent=d.humidity.toFixed(1)+' %';hH.push(d.humidity);if(hH.length>24)hH.shift();}
  if(typeof d.soil==='number'){document.getElementById('s').textContent=d.soil.toFixed(1)+' %';hS.push(d.soil);if(hS.length>24)hS.shift();}
  if(d.fan!==undefined)st.fan=!!Number(d.fan);
  if(d.pump!==undefined)st.pump=!!Number(d.pump);
  const bf=document.getElementById('bFan');bf.textContent=st.fan?'FAN: ON':'FAN: OFF';bf.className='btn '+(st.fan?'on':'off');
  const bp=document.getElementById('bPump');bp.textContent=st.pump?'PUMP: ON':'PUMP: OFF';bp.className='btn '+(st.pump?'pon':'off');
  draw();
};
function cmd(a,v){if(ws.readyState===1)ws.send(JSON.stringify({action:a,value:v}));}
function allDev(v){cmd('toggle_fan',v);cmd('toggle_pump',v);}
</script></body></html>
)rawliteral";

void updateOled(const char* note = "") {
  if (!oledAvailable) return;
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.printf("LAB4 WS FULL C:%d", webSocket.connectedClients());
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

void broadcastDeviceState(const char* src = "EVENT") {
  JsonDocument doc;
  doc["nodeName"] = nodeName;
  doc["nodeId"]   = nodeId;
  if (!isnan(temperature)) doc["temp"] = round(temperature * 10.0) / 10.0;
  if (!isnan(humidity))    doc["humidity"] = round(humidity * 10.0) / 10.0;
  doc["analog"]   = round(analogPercent * 10.0) / 10.0;
  doc["soil"]     = round(analogPercent * 10.0) / 10.0;
  doc["fan"]      = fanState ? 1 : 0;
  doc["pump"]     = pumpState ? 1 : 0;
  doc["press"]    = toggleCount;
  doc["source"]   = src;

  String out;
  serializeJson(doc, out);
  webSocket.broadcastTXT(out);
  Serial.printf("[WS BROADCAST - %s] %s\n", src, out.c_str());
}

void webSocketEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t length) {
  if (type == WStype_CONNECTED) {
    Serial.printf("[WS #%u] Connected\n", num);
    broadcastDeviceState("WS_JOIN");
  } else if (type == WStype_TEXT) {
    JsonDocument doc;
    if (!deserializeJson(doc, payload, length) && doc["action"].is<const char*>()) {
      String act = doc["action"].as<String>();
      if (act == "toggle_fan") {
        fanState = doc["value"].as<bool>();
        setRelay(FAN_PIN, fanState);
        updateOled(fanState ? "WS: Fan ON" : "WS: Fan OFF");
        broadcastDeviceState("WS_FAN");
      } else if (act == "toggle_pump") {
        pumpState = doc["value"].as<bool>();
        setRelay(PUMP_RELAY_PIN, pumpState);
        updateOled(pumpState ? "WS: Pump ON" : "WS: Pump OFF");
        broadcastDeviceState("WS_PUMP");
      }
    }
  }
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
  setRelay(FAN_PIN, false);
  setRelay(PUMP_RELAY_PIN, false);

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
    Serial.printf("\n[WiFi] Connected! Router IP: http://%s (WS Port 81)\n", activeIp.c_str());
    updateOled(("IP: " + activeIp).c_str());
  } else {
    WiFi.mode(WIFI_AP);
    WiFi.softAP("ESP32-Lab4-WS", "12345678");
    activeIp = WiFi.softAPIP().toString();
    Serial.printf("\n[WiFi] Router not found -> AP Mode: ESP32-Lab4-WS (pass: 12345678)\n");
    Serial.printf("[WiFi] Open Dashboard: http://%s (WS Port 81)\n", activeIp.c_str());
    updateOled(("AP: " + activeIp).c_str());
  }

  LittleFS.begin(true);
  server.on("/", []() {
    if (LittleFS.exists("/index.html")) {
      File f = LittleFS.open("/index.html", "r");
      server.streamFile(f, "text/html; charset=utf-8");
      f.close();
    } else {
      server.send_P(200, "text/html; charset=utf-8", WS_DASHBOARD_HTML);
    }
  });
  server.begin();

  webSocket.begin();
  webSocket.onEvent(webSocketEvent);
  updateOled(("IP:" + activeIp).c_str());
}

void loop() {
  server.handleClient();
  webSocket.loop();

  // 1. SW1 (GPIO 0) Toggle Fan + Instant WebSocket Broadcast (outside 5s loop)
  static bool lastSw0 = HIGH, currSw0 = HIGH; static unsigned long deb0 = 0;
  bool r0 = digitalRead(SW1_PIN);
  if (r0 != lastSw0) deb0 = millis();
  if ((millis() - deb0) > 50 && r0 != currSw0) {
    currSw0 = r0;
    if (currSw0 == LOW) {
      fanState = !fanState; toggleCount++;
      setRelay(FAN_PIN, fanState);
      updateOled(fanState ? "SW1: Fan ON" : "SW1: Fan OFF");
      broadcastDeviceState("SW1");
    }
  }
  lastSw0 = r0;

  // 2. SW2 (GPIO 5) Toggle Pump Relay (GPIO 23) + Instant WebSocket Broadcast (outside 5s loop)
  static bool lastSw1 = HIGH, currSw1 = HIGH; static unsigned long deb1 = 0;
  bool r1 = digitalRead(SW2_PIN);
  if (r1 != lastSw1) deb1 = millis();
  if ((millis() - deb1) > 50 && r1 != currSw1) {
    currSw1 = r1;
    if (currSw1 == LOW) {
      pumpState = !pumpState; toggleCount++;
      setRelay(PUMP_RELAY_PIN, pumpState);
      updateOled(pumpState ? "SW2: Pump ON" : "SW2: Pump OFF");
      broadcastDeviceState("SW2");
    }
  }
  lastSw1 = r1;

  // 3. Periodic Full Telemetry every 5s
  static unsigned long lastRead = 0;
  if (millis() - lastRead >= 5000) {
    lastRead = millis();
    float t = dht.readTemperature(), h = dht.readHumidity();
    if (!isnan(t)) temperature = t;
    if (!isnan(h)) humidity = h;
    analogPercent = (analogRead(ANALOG_PIN) / 4095.0) * 100.0;
    updateOled();
    broadcastDeviceState("PERIODIC");
  }
  delay(1);
}
