# 🌐 คู่มือการปฏิบัติการ ใบงานที่ 4.2: การสร้างระบบ Web Server พร้อม Interactive Dashboard บน ESP32 / ESP8266

คู่มือการทดลองพัฒนาระบบ **Embedded Web Server + Real-Time IoT Dashboard** แบบครบวงจรบนไมโครคอนโทรลเลอร์ ESP32 / ESP8266 โดยจัดเก็บไฟล์หน้าเว็บ (`index.html`, `styles.css`) ลงในหน่วยความจำ Flash ด้วยระบบไฟล์ **LittleFS** พร้อมให้บริการ RESTful JSON API (`/api/dashboard` และ `/api/control`) สำหรับแสดงผลมาตรวัด SVG Gauge, กราฟแนวโน้ม HTML5 Canvas แบบออฟไลน์, ควบคุมโหมด `AUTO/MANUAL`, สั่งงานรีเลย์คู่ (พัดลม/พ่นหมอก) และติดตามสุขภาพระบบ (`RSSI`, `Free Heap`, `Uptime`)

---

## 🎯 1. วัตถุประสงค์การเรียนรู้ (Objectives)

1. เข้าใจสถาปัตยกรรม **Embedded Full-Stack Web Server** ที่รวมการให้บริการ Static Files (HTML/CSS/JS) จาก **LittleFS** ร่วมกับ **JSON REST API** บน Port 80
2. สามารถใช้คำสั่ง `LittleFS.open()` และ `server.streamFile()` ส่งหน้าเว็บ Dashboard ไปยังเบราว์เซอร์ได้อย่างประหยัด RAM
3. สามารถพัฒนา Dashboard ที่มี **SVG Gauge**, **Offline HTML5 Canvas Trend Chart**, แผงควบคุม **AUTO/MANUAL**, สไลเดอร์ตั้งเกณฑ์ (Threshold) และแถบ **System Health Telemetry**
4. สามารถออกแบบตรรกะ **Hysteresis Control + Fail-Safe (`isnan`)** ทำงานร่วมกับการสั่งงานจากหน้าเว็บและหน้าจอ **OLED SSD1306** ได้อย่างเสถียร

---

## 🔌 2. รายการอุปกรณ์และการเชื่อมต่อวงจร (Hardware Wiring)

| อุปกรณ์ / โมดูล | ขาสัญญาณ | ESP32 (IPST-WiFi) | ESP8266 (AX-WiFi / NodeMCU) | หมายเหตุ |
| :--- | :--- | :--- | :--- | :--- |
| **DHT11 Sensor** | DATA | `GPIO 33` | `GPIO 2 (D4)` | วัดอุณหภูมิและความชื้นสัมพัทธ์ (3.3V) |
| **Potentiometer (VR)** | Signal | `GPIO 36 (VP / KNOB-S)` | `A0 (ADC0)` | 12-bit (`0–4095`) / 10-bit (`0–1023`) |
| **Relay 1 (พัดลม)** | IN | `GPIO 5` | `GPIO 13 (D7)` | ควบคุมพัดลมระบายอากาศ (Active HIGH) |
| **Relay 2 (พ่นหมอก)** | IN | `GPIO 23` | `GPIO 16 (D0)` | ควบคุมปั๊มพ่นหมอก (Active HIGH) |
| **Push Button** | SW / Input | `GPIO 0 (SW1)` | `GPIO 0 (D3 / FLASH)` | กดสลับโหมด `AUTO / MANUAL` (`INPUT_PULLUP`) |
| **Onboard LED** | Status LED | `GPIO 18` | `GPIO 2 (D4)` | แสดงสถานะเมื่อรีเลย์ทำงาน |
| **OLED SSD1306** | SDA / SCL | `GPIO 21 / GPIO 22` | `GPIO 4 (D2) / GPIO 5 (D1)` | I2C Address `0x3C` แสดง IP และสถานะระบบ |

---

## 🏗️ 3. สถาปัตยกรรม Embedded Web Server & Dashboard

```mermaid
flowchart LR
    Browser["🌐 Web Browser Dashboard<br>(SVG Gauge + Canvas Chart + Controls)"]
    Server["⚡ ESP32 / ESP8266 Web Server (Port 80)"]
    FS["💾 LittleFS Flash<br>(data/index.html, styles.css)"]
    HW["🔌 Hardware Layer<br>(DHT11, VR, Relay 1/2, OLED)"]

    Browser -- "1. GET / & /styles.css" --> Server
    Server -- "server.streamFile()" --> FS
    FS -- "HTML/CSS/JS" --> Browser
    Browser -- "2. GET /api/dashboard (ทุก 2s)" --> Server
    Server -- "JSON Telemetry + Health" --> Browser
    Browser -- "3. POST /api/control (JSON)" --> Server
    Server <--> HW
```

---

## ✍️ 4. เฉลยช่องว่างโค้ดโปรแกรม (Code Blanks)

1. **ช่องที่ 1:** `LittleFS.open(path, "r")` — เปิดไฟล์หน้าเว็บจากหน่วยความจำ Flash ในโหมดอ่าน
2. **ช่องที่ 2:** `server.streamFile(file, contentType)` — สตรีมไฟล์ไปยังเบราว์เซอร์ทีละก้อนเพื่อประหยัด RAM
3. **ช่องที่ 3:** `server.on("/api/dashboard", HTTP_GET, handleDashboard)` — ลงทะเบียน Endpoint ดึงข้อมูล Telemetry สำหรับ Dashboard
4. **ช่องที่ 4:** `server.on("/api/control", HTTP_POST, handleControl)` — ลงทะเบียน Endpoint รับคำสั่งควบคุมรีเลย์และเกณฑ์จาก Dashboard
5. **ช่องที่ 5:** `fetch('/api/dashboard')` — ดึงข้อมูล JSON จาก ESP32 มาอัปเดตมาตรวัดและกราฟแบบเรียลไทม์

---

## 🧠 5. เฉลยแบบทดสอบและคำถามวิเคราะห์

### แบบทดสอบปรนัย (5 ข้อ):
- **ข้อ 1 (ข - `1b`):** แยกโค้ดหน้าเว็บออกจากเฟิร์มแวร์ C++ ช่วยประหยัด RAM แก้ไข UI ได้สะดวก และอัปโหลดเฉพาะส่วน File System ได้
- **ข้อ 2 (ก - `2a`):** `streamFile()` อ่านและส่งข้อมูลทีละก้อน (Chunked Streaming) ไม่ต้องโหลดไฟล์ทั้งก้อนเข้า Heap RAM ป้องกันอาการ Out of Memory / Reboot
- **ข้อ 3 (ค - `3c`):** ทำงานได้ 100% ในเครือข่าย LAN แบบออฟไลน์ที่ไม่มีอินเทอร์เน็ต โดยไม่ต้องโหลด Chart.js หรือ Bootstrap จาก CDN ภายนอก
- **ข้อ 4 (ข - `4b`):** ส่งคำขอ `HTTP POST` ไปยัง `/api/control` พร้อมแนบ JSON Payload ใน Request Body
- **ข้อ 5 (ก - `5a`):** ช่วยให้ผู้ดูแลตรวจสอบความแรงสัญญาณ Wi-Fi, ปัญหา Memory Leak (Free Heap ลดลงเรื่อยๆ) และความเสถียรของระบบ (Uptime) ได้แบบเรียลไทม์

### คำถามวิเคราะห์เชิงลึก (3 ข้อ):
1. **เหตุใดการเก็บหน้าเว็บ Dashboard ไว้ใน LittleFS และส่งด้วย `server.streamFile()` จึงเสถียรกว่าการต่อ `String html += ...` ในโค้ด C++?**
2. **การออกแบบ Dashboard แบบ Offline-First (ใช้ SVG/Canvas แทน CDN) มีความสำคัญอย่างไรในระบบ IoT โรงงานหรือสมาร์ทฟาร์ม?**
3. **หากพบว่าค่า `freeHeap` บนหน้า Dashboard ลดลงเรื่อยๆ ทุกนาทีจนบอร์ดรีสตาร์ทเอง สาเหตุที่เป็นไปได้และแนวทางแก้ไขมีอะไรบ้าง?**
