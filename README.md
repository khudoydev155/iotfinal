# Smart Room IoT (ESP32 + Blynk + OTA)

Internet-connected **Smart Room** controller built with **ESP32**, **Blynk IoT** (Web & Mobile Dashboard), **Wokwi Simulation**, and **Blynk OTA** firmware updates.

---

## Project Goal & Assignment Requirements (Topshiriq maqsadi va talablari)

**Goal:** Build an internet-connected IoT system with both a physical/simulated device and a remote user interface that can **monitor** environment/device data and **control** hardware remotely, then present the working solution.

| Assignment Requirement | How This Project Fulfills It |
|---|---|
| **Work with IoT (Internet)** | ESP32 connects over Wi-Fi to **Blynk Cloud** over the Internet (works in both Wokwi and physical ESP32). |
| **Both Device & Interface** | **Device:** ESP32 + sensors/actuators (`diagram.json` / physical board). **Interface:** Blynk Web Dashboard (`blynk.cloud`) and Blynk Mobile App. |
| **Control Something Remotely** | Remote control of 4 room lights (`V1`–`V4`), Door/Curtain Servo (`V5`, `0°–180°`), Buzzer (`V6`), and Auto/Manual lighting mode (`V0`). |
| **Monitor Something Remotely** | Real-time Ambient Light level (`V7`, `0–100%`), physical button state (`V8`), and live status/event log (`V9` + 16x2 I2C LCD). |
| **Communication Protocol** | MQTT is recommended (not strictly required); this project uses **Blynk Cloud** + **Blynk.Air OTA** firmware updates. |
| **Team & Grading Rules** | Max 2 people with clear tasks (1-person project encouraged). Maximum score: **20 points**. |
| **Presentation** | Requires a well-prepared presentation and live demo (see [Presentation Outline](#presentation-outline-taqdimot-rejasi)). |

---

## Features

- **Remote Control (Blynk Web & Mobile App):**
  - 4 room light channels (Red, Green, Blue, Yellow LEDs)
  - Door / Curtain Servo Motor (`0°–180°` slider)
  - Doorbell / Alert Buzzer (auto-stops after 3 seconds)
  - **Auto / Manual Mode:** automatically turns lights ON when the room gets dark (`< 35%`) and OFF when bright (`> 50%`) using hysteresis
- **Remote Monitoring:**
  - Real-time Light Sensor level (`0–100%`) pushed every 2 seconds
  - Physical/Wokwi button state (`V8`) — pressing toggles Light 1
  - Live status & event log (`V9`) mirrored on the local 16x2 I2C LCD
- **Over-The-Air (OTA) Updates:**
  - Update ESP32 firmware remotely through Blynk.Air (`InternalPinOTA`)
- **Dual-Environment Support:**
  - `wokwi` environment for Wokwi simulation (`Wokwi-GUEST`)
  - `esp32` environment for physical ESP32 (also maps `GPIO 2` built-in LED & `GPIO 0` BOOT button)

---

## Blynk Virtual Pins

Configure these Datastreams in your **Blynk Template** (`blynk.cloud`):

| Virtual Pin | Name | Type | Range / Values | Widget |
|---|---|---|---|---|
| `V0` | Auto Mode | Integer | `0` / `1` | Switch |
| `V1` | Light 1 (Red) | Integer | `0` / `1` | Switch |
| `V2` | Light 2 (Green) | Integer | `0` / `1` | Switch |
| `V3` | Light 3 (Blue) | Integer | `0` / `1` | Switch |
| `V4` | Light 4 (Yellow) | Integer | `0` / `1` | Switch |
| `V5` | Door / Curtain | Integer | `0` – `180` | Slider |
| `V6` | Buzzer | Integer | `0` / `1` | Switch |
| `V7` | Light Level | Integer | `0` – `100` (`%`) | Gauge / Chart |
| `V8` | Button State | Integer | `0` / `1` | LED Indicator |
| `V9` | Status Log | String | Text | Label |

---

## Hardware Pinout

| Component | ESP32 Pin | Notes |
|---|---|---|
| Red LED (Light 1) | `GPIO 26` | Mirrored to `GPIO 2` on physical ESP32 |
| Green LED (Light 2) | `GPIO 27` | |
| Blue LED (Light 3) | `GPIO 14` | |
| Yellow LED (Light 4) | `GPIO 12` | |
| Button | `GPIO 25` | Active HIGH (`GPIO 0` BOOT also works on physical ESP32) |
| Light Sensor (LDR) | `GPIO 33` | Analog ADC |
| Servo Motor | `GPIO 5` | 50 Hz PWM |
| Buzzer | `GPIO 32` | Tone PWM |
| LCD 16x2 (I2C) | `SDA: 21`, `SCL: 22` | Optional on physical ESP32 |

---

## Setup & Build

1. **Configure credentials:**
   ```bash
   cp .env.example .env
   ```
   Edit `.env` and fill in `WIFI_SSID`, `WIFI_PASSWORD`, `BLYNK_TEMPLATE_ID`, `BLYNK_TEMPLATE_NAME`, and `BLYNK_AUTH_TOKEN`.

2. **Build for Wokwi:**
   ```bash
   pio run -e wokwi
   ```
   Then start Wokwi simulation in VS Code (`Wokwi: Start Simulator`).

3. **Build & Upload to Physical ESP32:**
   ```bash
   pio run -e esp32 -t upload
   pio device monitor -e esp32
   ```

---

## Presentation Outline (Taqdimot rejasi)

Presentation files: [PowerPoint (.pptx)](presentation/Smart_Room_IoT_Presentation.pptx) | [PDF Preview (.pdf)](presentation/Smart_Room_IoT_Presentation.pdf)

1. **Problem & Goal:** Managing room lighting, ventilation/door, and monitoring ambient light remotely over the Internet.
2. **System Architecture:** ESP32 ↔ Wi-Fi ↔ Blynk Cloud ↔ Mobile App / Web Dashboard (+ OTA).
3. **Hardware / Wokwi Setup:** Pin diagram, sensors (LDR, Button), actuators (4 LEDs, Servo, Buzzer, I2C LCD).
4. **Key Features:** Remote control, real-time monitoring, Auto-lighting with hysteresis, non-blocking firmware, OTA updates.
5. **Live Demo:** Show Wokwi/ESP32 + Blynk dashboard working together in real time.
