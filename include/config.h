#pragma once

#include <Arduino.h>

// Firmware version for Blynk OTA
#define BLYNK_FIRMWARE_VERSION "1.0.0"

// Hardware Pins (matches diagram.json for Wokwi & standard ESP32 DevKit)
constexpr uint8_t PIN_LED_RED     = 26;
constexpr uint8_t PIN_LED_GREEN   = 27;
constexpr uint8_t PIN_LED_BLUE    = 14;
constexpr uint8_t PIN_LED_YELLOW  = 12;
constexpr uint8_t PIN_BUILTIN_LED = 2;   // On-board LED on physical ESP32

constexpr uint8_t PIN_BUTTON      = 25;  // Active-HIGH external button (Wokwi)
constexpr uint8_t PIN_BOOT_BTN    = 0;   // Active-LOW BOOT button (physical ESP32)
constexpr uint8_t PIN_LIGHT       = 33;  // Analog light sensor (LDR)
constexpr uint8_t PIN_SERVO       = 5;   // Door / curtain servo PWM
constexpr uint8_t PIN_BUZZER      = 32;  // Doorbell / alert buzzer

// LCD I2C geometry (SDA = 21, SCL = 22)
constexpr int LCD_COLS = 16;
constexpr int LCD_ROWS = 2;

// Blynk Virtual Pins (macros so BLYNK_WRITE token-pasting expands cleanly)
#define VPIN_AUTO_MODE   0   // V0 Switch: Auto lighting mode (0/1)
#define VPIN_LIGHT_1     1   // V1 Switch: Room Light 1 - Red (0/1)
#define VPIN_LIGHT_2     2   // V2 Switch: Room Light 2 - Green (0/1)
#define VPIN_LIGHT_3     3   // V3 Switch: Room Light 3 - Blue (0/1)
#define VPIN_LIGHT_4     4   // V4 Switch: Room Light 4 - Yellow (0/1)
#define VPIN_SERVO       5   // V5 Slider: Door / Curtain angle (0-180)
#define VPIN_BUZZER      6   // V6 Switch: Doorbell / Alert buzzer (0/1)
#define VPIN_LIGHT_LVL   7   // V7 Gauge/Chart: Light level (0-100%)
#define VPIN_BTN_STATE   8   // V8 Virtual LED: Button state (0/1)
#define VPIN_STATUS_TXT  9   // V9 Label: Latest status / event message

// Timing & Thresholds
constexpr unsigned long SENSOR_INTERVAL_MS = 2000;
constexpr unsigned long DEBOUNCE_MS        = 50;
constexpr unsigned long BUZZER_MAX_MS      = 3000;
constexpr uint16_t      BUZZER_FREQ_HZ     = 880;

// Auto-lighting hysteresis thresholds (0-100% light level)
constexpr int AUTO_LIGHT_ON_PCT  = 35;   // Turn lights ON when darker than 35%
constexpr int AUTO_LIGHT_OFF_PCT = 50;   // Turn lights OFF when brighter than 50%

// Servo PWM (50 Hz, 16-bit resolution: 0.5 ms .. 2.5 ms pulse)
constexpr uint32_t SERVO_PWM_FREQ = 50;
constexpr uint8_t  SERVO_PWM_RES  = 16;
constexpr uint32_t SERVO_MIN_DUTY = 1638;  // ~0.5 ms (0 deg)
constexpr uint32_t SERVO_MAX_DUTY = 8192;  // ~2.5 ms (180 deg)
