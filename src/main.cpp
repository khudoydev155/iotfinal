#include "secrets.h"

#ifndef BLYNK_FIRMWARE_VERSION
#define BLYNK_FIRMWARE_VERSION "1.0.0"
#endif

#define BLYNK_PRINT Serial

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <BlynkSimpleEsp32.h>
#include <HTTPClient.h>
#include <Update.h>
#include <Wire.h>
#include <hd44780.h>
#include <hd44780ioClass/hd44780_I2Cexp.h>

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




namespace {

constexpr uint8_t LED_COUNT = 4;
constexpr uint32_t LCD_PRINT_DELAY_MS = 100;

const uint8_t ledPins[LED_COUNT] = {
    PIN_LED_RED,
    PIN_LED_GREEN,
    PIN_LED_BLUE,
    PIN_LED_YELLOW,
};

const char *ledNames[LED_COUNT] = {
    "Light 1 (Red)",
    "Light 2 (Green)",
    "Light 3 (Blue)",
    "Light 4 (Yellow)",
};

bool ledStates[LED_COUNT] = {};
bool autoMode = false;
bool autoLightsActive = false;
bool buzzerActive = false;
bool lcdReady = false;
bool lastRawButton = false;
bool stableButton = false;

int lightPercent = 0;
int servoAngle = 0;

unsigned long buzzerStartedAt = 0;
unsigned long lastDebounceAt = 0;
unsigned long lastSensorAt = 0;

String statusLine = "Ready";
hd44780_I2Cexp lcd;

int readLightPercent(int *rawOutput = nullptr) {
    const int raw = analogRead(PIN_LIGHT);
    if (rawOutput != nullptr) {
        *rawOutput = raw;
    }

    const int limitedRaw = constrain(raw, 0, 4095);
    return map(limitedRaw, 0, 4095, 100, 0);
}

void updateLcd() {
    if (!lcdReady) {
        return;
    }

    String line1 = statusLine;
    if (line1.length() > LCD_COLS) {
        line1 = line1.substring(0, LCD_COLS);
    }
    while (line1.length() < LCD_COLS) {
        line1 += ' ';
    }

    char line2[LCD_COLS + 1];
    snprintf(line2, sizeof(line2), "L:%3d%% %s %3d ",
             lightPercent,
             autoMode ? "AUTO" : "MAN ",
             servoAngle);

    lcd.setCursor(0, 0);
    lcd.print(line1);
    lcd.setCursor(0, 1);
    lcd.print(line2);
}

void publishStatus(const String &message) {
    statusLine = message;
    Serial.printf("[STATUS] %s\r\n", message.c_str());
    updateLcd();

    if (Blynk.connected()) {
        Blynk.virtualWrite(VPIN_STATUS_TXT, message);
    }
}

void setLed(uint8_t index, bool state, bool syncBlynk = false) {
    if (index >= LED_COUNT) {
        return;
    }

    ledStates[index] = state;
    digitalWrite(ledPins[index], state ? HIGH : LOW);

#ifdef PHYSICAL_ESP32
    if (index == 0) {
        digitalWrite(PIN_BUILTIN_LED, state ? HIGH : LOW);
    }
#endif

    Serial.printf("[LED] %s (GPIO %u) -> %s\r\n",
                  ledNames[index],
                  ledPins[index],
                  state ? "ON" : "OFF");

    if (syncBlynk && Blynk.connected()) {
        Blynk.virtualWrite(VPIN_LIGHT_1 + index, state ? 1 : 0);
    }
}

void setServoAngle(int angle) {
    servoAngle = constrain(angle, 0, 180);
    const uint32_t duty = map(servoAngle, 0, 180,
                              SERVO_MIN_DUTY,
                              SERVO_MAX_DUTY);
    ledcWrite(PIN_SERVO, duty);
    Serial.printf("[SERVO] Door/Curtain (GPIO %u) -> %d deg\r\n",
                  PIN_SERVO,
                  servoAngle);
}

void setBuzzer(bool active, bool syncBlynk = false) {
    buzzerActive = active;

    if (active) {
        buzzerStartedAt = millis();
        ledcWriteTone(PIN_BUZZER, BUZZER_FREQ_HZ);
        Serial.printf("[BUZZER] ON (%u Hz, auto-off in %lu ms)\r\n",
                      BUZZER_FREQ_HZ,
                      BUZZER_MAX_MS);
    } else {
        ledcWriteTone(PIN_BUZZER, 0);
        Serial.println("[BUZZER] OFF");
    }

    if (syncBlynk && Blynk.connected()) {
        Blynk.virtualWrite(VPIN_BUZZER, active ? 1 : 0);
    }
}

void handleAutoLighting() {
    if (!autoMode) {
        return;
    }

    if (!autoLightsActive && lightPercent < AUTO_LIGHT_ON_PCT) {
        autoLightsActive = true;
        setLed(0, true, true);
        setLed(3, true, true);
        publishStatus("Auto: Lights ON");
        return;
    }

    if (autoLightsActive && lightPercent > AUTO_LIGHT_OFF_PCT) {
        autoLightsActive = false;
        setLed(0, false, true);
        setLed(3, false, true);
        publishStatus("Auto: Lights OFF");
    }
}

bool readCombinedButton() {
    bool pressed = digitalRead(PIN_BUTTON) == HIGH;

#ifdef PHYSICAL_ESP32
    pressed = pressed || digitalRead(PIN_BOOT_BTN) == LOW;
#endif

    return pressed;
}

void pollSensors() {
    const unsigned long now = millis();
    if (now - lastSensorAt < SENSOR_INTERVAL_MS) {
        return;
    }
    lastSensorAt = now;

    int rawAdc = 0;
    lightPercent = readLightPercent(&rawAdc);

    Serial.printf(
        "[SENSOR] Light: %3d%% (ADC: %4d) | Mode: %s | "
        "Door: %3d deg | Buzzer: %s\r\n",
        lightPercent,
        rawAdc,
        autoMode ? "AUTO" : "MANUAL",
        servoAngle,
        buzzerActive ? "ON" : "OFF");

    if (Blynk.connected()) {
        Blynk.virtualWrite(VPIN_LIGHT_LVL, lightPercent);
    }

    updateLcd();
    handleAutoLighting();
}

void pollButton() {
    const bool raw = readCombinedButton();
    const unsigned long now = millis();

    if (raw != lastRawButton) {
        lastRawButton = raw;
        lastDebounceAt = now;
    }

    if (now - lastDebounceAt >= DEBOUNCE_MS && raw != stableButton) {
        stableButton = raw;
        Serial.printf("[BTN] Button %s\r\n",
                      stableButton ? "PRESSED" : "RELEASED");

        if (Blynk.connected()) {
            Blynk.virtualWrite(VPIN_BTN_STATE, stableButton ? 1 : 0);
        }

        if (stableButton) {
            const bool nextState = !ledStates[0];
            setLed(0, nextState, true);
            publishStatus(nextState ? "Btn: Light1 ON" : "Btn: Light1 OFF");
        }
    }
}

void pollBuzzerTimeout() {
    if (buzzerActive && millis() - buzzerStartedAt >= BUZZER_MAX_MS) {
        setBuzzer(false, true);
        publishStatus("Buzzer: Auto OFF");
    }
}

void reconnectBlynk() {
    Blynk.connect();
}

bool otaStart(const String &url) {
    Serial.printf("[OTA] Starting update from URL: %s\r\n", url.c_str());
    publishStatus("OTA Updating...");
    Blynk.disconnect();

    HTTPClient http;
    http.begin(url);

    const char *headerKeys[] = {"x-MD5"};
    http.collectHeaders(headerKeys, 1);

    const int httpCode = http.GET();
    if (httpCode != HTTP_CODE_OK) {
        Serial.printf("[OTA] HTTP GET failed: %d\r\n", httpCode);
        http.end();
        reconnectBlynk();
        publishStatus("OTA Failed");
        return false;
    }

    const int contentLength = http.getSize();
    if (contentLength <= 0 || !Update.begin(contentLength)) {
        Serial.println("[OTA] Invalid size or insufficient space");
        http.end();
        reconnectBlynk();
        publishStatus("OTA No Space");
        return false;
    }

    if (http.hasHeader("x-MD5")) {
        String md5 = http.header("x-MD5");
        md5.toLowerCase();
        if (md5.length() == 32) {
            Update.setMD5(md5.c_str());
        }
    }

    WiFiClient *stream = http.getStreamPtr();
    const size_t written = Update.writeStream(*stream);
    const bool updateValid =
        written == static_cast<size_t>(contentLength) &&
        Update.end() &&
        Update.isFinished();

    if (!updateValid) {
        Serial.printf("[OTA] Write/End error #%d\r\n", Update.getError());
        Update.abort();
        http.end();
        reconnectBlynk();
        publishStatus("OTA Error");
        return false;
    }

    http.end();
    publishStatus("OTA OK! Reboot");
    delay(LCD_PRINT_DELAY_MS);
    ESP.restart();
    return true;
}

void handleRemoteLight(uint8_t index, int value) {
    const bool state = value == 1;
    Serial.printf("[BLYNK] V%u %s -> %s\r\n",
                  VPIN_LIGHT_1 + index,
                  ledNames[index],
                  state ? "ON" : "OFF");
    setLed(index, state);
    publishStatus("Light" + String(index + 1) + (state ? ": ON" : ": OFF"));
}

void syncBlynkState() {
    Blynk.virtualWrite(VPIN_BUZZER, buzzerActive ? 1 : 0);
    Blynk.virtualWrite(VPIN_BTN_STATE, stableButton ? 1 : 0);
    Blynk.virtualWrite(VPIN_LIGHT_LVL, lightPercent);
    for (uint8_t index = 0; index < LED_COUNT; ++index) {
        Blynk.virtualWrite(VPIN_LIGHT_1 + index, ledStates[index] ? 1 : 0);
    }
}

} // namespace

BLYNK_CONNECTED() {
    Serial.println("[BLYNK] Connected to Blynk Cloud");
    lightPercent = readLightPercent();
    Blynk.syncVirtual(VPIN_LIGHT_1,
                      VPIN_LIGHT_2,
                      VPIN_LIGHT_3,
                      VPIN_LIGHT_4,
                      VPIN_SERVO,
                      VPIN_AUTO_MODE,
                      VPIN_BUZZER);
    syncBlynkState();
    publishStatus("Online: SmartRoom");
}

BLYNK_DISCONNECTED() {
    Serial.println("[BLYNK] Disconnected from Blynk Cloud");
    publishStatus("Offline: Blynk");
}

BLYNK_WRITE(VPIN_AUTO_MODE) {
    autoMode = param.asInt() == 1;

    if (autoMode && lightPercent > AUTO_LIGHT_OFF_PCT &&
        (ledStates[0] || ledStates[3])) {
        autoLightsActive = true;
    } else {
        autoLightsActive = autoMode && ledStates[0] && ledStates[3];
    }

    Serial.printf("[BLYNK] V0 Auto Mode -> %s\r\n",
                  autoMode ? "AUTO" : "MANUAL");
    publishStatus(autoMode ? "Mode: AUTO" : "Mode: MANUAL");

    if (autoMode) {
        handleAutoLighting();
    }
}

BLYNK_WRITE(VPIN_LIGHT_1) { handleRemoteLight(0, param.asInt()); }
BLYNK_WRITE(VPIN_LIGHT_2) { handleRemoteLight(1, param.asInt()); }
BLYNK_WRITE(VPIN_LIGHT_3) { handleRemoteLight(2, param.asInt()); }
BLYNK_WRITE(VPIN_LIGHT_4) { handleRemoteLight(3, param.asInt()); }

BLYNK_WRITE(VPIN_SERVO) {
    setServoAngle(param.asInt());
    publishStatus("Door: " + String(servoAngle) + " deg");
}

BLYNK_WRITE(VPIN_BUZZER) {
    const bool state = param.asInt() == 1;
    setBuzzer(state);
    publishStatus(state ? "Buzzer: ON" : "Buzzer: OFF");
}

BLYNK_WRITE(InternalPinOTA) {
    otaStart(param.asString());
}

void setup() {
    Serial.begin(115200);
    Serial.println("\r\n=== Smart Room IoT Booting ===");

#ifdef WOKWI_SIM
    Serial.printf("[BOOT] Firmware v%s | Target: Wokwi Simulation\r\n",
                  BLYNK_FIRMWARE_VERSION);
#else
    Serial.printf("[BOOT] Firmware v%s | Target: Physical ESP32\r\n",
                  BLYNK_FIRMWARE_VERSION);
#endif

    for (uint8_t pin : ledPins) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, LOW);
    }

#ifdef PHYSICAL_ESP32
    pinMode(PIN_BUILTIN_LED, OUTPUT);
    digitalWrite(PIN_BUILTIN_LED, LOW);
    pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
#endif

    pinMode(PIN_BUTTON, INPUT);

    ledcAttach(PIN_SERVO, SERVO_PWM_FREQ, SERVO_PWM_RES);
    setServoAngle(0);

    ledcAttach(PIN_BUZZER, 2000, 8);
    setBuzzer(false);

    Wire.begin();
    if (lcd.begin(LCD_COLS, LCD_ROWS) == 0) {
        lcdReady = true;
        lcd.backlight();
        lcd.clear();
        Serial.println("[LCD] I2C LCD initialized");
    } else {
        Serial.println("[LCD] Not detected, continuing without LCD");
    }

    int initialRaw = 0;
    lightPercent = readLightPercent(&initialRaw);
    Serial.printf("[SENSOR] Initial light: %d%% (ADC: %d)\r\n",
                  lightPercent,
                  initialRaw);

    publishStatus("Connecting WiFi");
    Serial.printf("[WIFI] Connecting to SSID \"%s\"\r\n", WIFI_SSID);
    Blynk.begin(BLYNK_AUTH_TOKEN, WIFI_SSID, WIFI_PASSWORD);
}

void loop() {
    Blynk.run();
    pollSensors();
    pollButton();
    pollBuzzerTimeout();
}
