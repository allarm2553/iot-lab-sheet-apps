# Lab 4.2: ESP32 Web Server & Interactive Dashboard (VS Code + Wokwi Template)

## วิธีรันจำลองบน VS Code + Wokwi
1. ติดตั้งส่วนขยาย **PlatformIO IDE** และ **Wokwi for VS Code**
2. กดปุ่ม **Build (✓)** ของ PlatformIO หรือใช้ Firmware ที่คอมไพล์ไว้ล่วงหน้าใน `.pio/build/esp32dev/`
3. เปิดไฟล์ `diagram.json` แล้วกดปุ่ม **Play (▶)** เพื่อเริ่มจำลอง ESP32
4. เมื่อ Serial Monitor แสดง `[DASHBOARD] Open http://localhost:8180 in your browser!` ให้เปิดเบราว์เซอร์ไปที่ **`http://localhost:8180`** เพื่อใช้งานหน้า Web Dashboard เชื่อมต่อกับบอร์ด ESP32 จำลองแบบเรียลไทม์!

## พินฮาร์ดแวร์มาตรฐาน (IPST-WiFi / ESP32)
- **DHT22:** `GPIO 33`
- **Potentiometer (VR):** `GPIO 36 (VP)`
- **Relay 1 (พัดลม):** `GPIO 5`
- **Relay 2 (พ่นหมอก):** `GPIO 23`
- **Push Button (SW1):** `GPIO 0` (กดสลับโหมด AUTO / MANUAL)
- **Onboard Status LED:** `GPIO 18`
- **OLED SSD1306 (I2C 0x3C):** `SDA = GPIO 21`, `SCL = GPIO 22`
