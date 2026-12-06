/**
 * Smart Room IoT Controller (ESP32 + Blynk + OTA)
 *
 * Supports both Wokwi simulation (WOKWI_SIM) and physical ESP32 (PHYSICAL_ESP32).
 * Credentials are loaded at build time from .env into include/secrets.h.
 */

#include "secrets.h"
#include "config.h"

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

// -----------------------------------------------------------------------------
// State & Peripherals
// -----------------------------------------------------------------------------
namespace {

const uint8_t LED_PINS[4] = {
    PIN_LED_RED,
    PIN_LED_GREEN,
    PIN_LED_BLUE,
    PIN_LED_YELLOW,
};

const char *LED_NAMES[4] = {
    "Light 1 (Red)",
    "Light 2 (Green)",
    "Light 3 (Blue)",
    "Light 4 (Yellow)",
};

bool ledStates[4] = {false, false, false, false};
bool autoMode = false;
bool autoLightsActive = false;
int currentLightPct = 0;
int currentServoAngle = 0;

bool buzzerActive = false;
unsigned long buzzerStartedAt = 0;

bool lastRawButton = false;
bool stableButton = false;
unsigned long lastDebounceAt = 0;
unsigned long lastSensorAt = 0;

hd44780_I2Cexp lcd;
bool lcdReady = false;
String lastStatusLine = "Ready";

// -----------------------------------------------------------------------------
// Hardware Helpers
// -----------------------------------------------------------------------------
int readLightPercent(int *rawOut = nullptr) {
    int rawAdc = analogRead(PIN_LIGHT);
    if (rawOut != nullptr) {
        *rawOut = rawAdc;
    }
    // Wokwi LDR outputs higher voltage in dark; invert so 100% = bright
    return map(constrain(rawAdc, 0, 4095), 0, 4095, 100, 0);
}

void updateLcd() {
    if (!lcdReady) return;

    lcd.setCursor(0, 0);
    String line1 = lastStatusLine;
    if (line1.length() > LCD_COLS) line1 = line1.substring(0, LCD_COLS);
    while (line1.length() < LCD_COLS) line1 += ' ';
    lcd.print(line1);

    lcd.setCursor(0, 1);
    char line2[17];
    snprintf(line2, sizeof(line2), "L:%3d%% %s %3d ",
             currentLightPct,
             autoMode ? "AUTO" : "MAN ",
             currentServoAngle);
    lcd.print(line2);
}

void publishStatus(const String &msg) {
    lastStatusLine = msg;
    Serial.printf("[STATUS] %s\n", msg.c_str());
    updateLcd();
    if (Blynk.connected()) {
        Blynk.virtualWrite(VPIN_STATUS_TXT, msg);
    }
}

void setLed(uint8_t index, bool state, bool syncBlynk = false) {
    if (index >= 4) return;
    ledStates[index] = state;
    digitalWrite(LED_PINS[index], state ? HIGH : LOW);

#ifdef PHYSICAL_ESP32
    if (index == 0) {
        digitalWrite(PIN_BUILTIN_LED, state ? HIGH : LOW);
    }
#endif

    Serial.printf("[LED] %s (GPIO %u) -> %s\n",
                  LED_NAMES[index], LED_PINS[index], state ? "ON" : "OFF");

    if (syncBlynk && Blynk.connected()) {
        Blynk.virtualWrite(VPIN_LIGHT_1 + index, state ? 1 : 0);
    }
}

void setServoAngle(int angle) {
    currentServoAngle = constrain(angle, 0, 180);
    uint32_t duty = map(currentServoAngle, 0, 180, SERVO_MIN_DUTY, SERVO_MAX_DUTY);
    ledcWrite(PIN_SERVO, duty);
    Serial.printf("[SERVO] Door/Curtain (GPIO %u) -> %d deg\n", PIN_SERVO, currentServoAngle);
}

void setBuzzer(bool active, bool syncBlynk = false) {
    buzzerActive = active;
    if (active) {
        buzzerStartedAt = millis();
        ledcWriteTone(PIN_BUZZER, BUZZER_FREQ_HZ);
        Serial.printf("[BUZZER] ON (%u Hz, auto-off in %lu ms)\n", BUZZER_FREQ_HZ, BUZZER_MAX_MS);
    } else {
        ledcWriteTone(PIN_BUZZER, 0);
        Serial.println("[BUZZER] OFF");
    }

    if (syncBlynk && Blynk.connected()) {
        Blynk.virtualWrite(VPIN_BUZZER, active ? 1 : 0);
    }
}

void handleAutoLighting(int lightPct) {
    if (!autoMode) return;

    if (!autoLightsActive && lightPct < AUTO_LIGHT_ON_PCT) {
        autoLightsActive = true;
        Serial.printf("[AUTO] Room dark (%d%% < %d%%) -> turning ON Lights 1 & 4\n",
                      lightPct, AUTO_LIGHT_ON_PCT);
        setLed(0, true, true);
        setLed(3, true, true);
        publishStatus("Auto: Lights ON");
    } else if (autoLightsActive && lightPct > AUTO_LIGHT_OFF_PCT) {
        autoLightsActive = false;
        Serial.printf("[AUTO] Room bright (%d%% > %d%%) -> turning OFF Lights 1 & 4\n",
                      lightPct, AUTO_LIGHT_OFF_PCT);
        setLed(0, false, true);
        setLed(3, false, true);
        publishStatus("Auto: Lights OFF");
    }
}

void pollSensors() {
    unsigned long now = millis();
    if (now - lastSensorAt < SENSOR_INTERVAL_MS) return;
    lastSensorAt = now;

    int rawAdc = 0;
    currentLightPct = readLightPercent(&rawAdc);

    Serial.printf("[SENSOR] Light: %3d%% (ADC: %4d) | Mode: %s | Door: %3d deg | Buzzer: %s\n",
                  currentLightPct,
                  rawAdc,
                  autoMode ? "AUTO" : "MANUAL",
                  currentServoAngle,
                  buzzerActive ? "ON" : "OFF");

    if (Blynk.connected()) {
        Blynk.virtualWrite(VPIN_LIGHT_LVL, currentLightPct);
    }
    updateLcd();
    handleAutoLighting(currentLightPct);
}

bool readCombinedButton() {
    bool pressed = (digitalRead(PIN_BUTTON) == HIGH);
#ifdef PHYSICAL_ESP32
    // On physical ESP32 without external button, BOOT button (active LOW) also works
    pressed = pressed || (digitalRead(PIN_BOOT_BTN) == LOW);
#endif
    return pressed;
}

void pollButton() {
    bool raw = readCombinedButton();
    unsigned long now = millis();

    if (raw != lastRawButton) {
        lastRawButton = raw;
        lastDebounceAt = now;
    }

    if ((now - lastDebounceAt) >= DEBOUNCE_MS && raw != stableButton) {
        stableButton = raw;
        Serial.printf("[BTN] Button %s\n", stableButton ? "PRESSED" : "RELEASED");
        if (Blynk.connected()) {
            Blynk.virtualWrite(VPIN_BTN_STATE, stableButton ? 1 : 0);
        }
        if (stableButton) {
            bool nextState = !ledStates[0];
            setLed(0, nextState, true);
            publishStatus(nextState ? "Btn: Light1 ON" : "Btn: Light1 OFF");
        }
    }
}

void pollBuzzerTimeout() {
    if (buzzerActive && (millis() - buzzerStartedAt >= BUZZER_MAX_MS)) {
        Serial.println("[BUZZER] Timeout reached -> stopping automatically");
        setBuzzer(false, true);
        publishStatus("Buzzer: Auto OFF");
    }
}

void performOtaUpdate(const String &url) {
    Serial.printf("[OTA] Starting update from URL: %s\n", url.c_str());
    publishStatus("OTA Updating...");
    Blynk.disconnect();

    HTTPClient http;
    http.begin(url);
    const char *headerKeys[] = {"x-MD5"};
    http.collectHeaders(headerKeys, 1);

    int httpCode = http.GET();
    if (httpCode != HTTP_CODE_OK) {
        Serial.printf("[OTA] HTTP GET failed: %d\n", httpCode);
        http.end();
        Blynk.connect();
        publishStatus("OTA Failed");
        return;
    }

    int contentLength = http.getSize();
    Serial.printf("[OTA] Firmware size: %d bytes\n", contentLength);
    if (contentLength <= 0 || !Update.begin(contentLength)) {
        Serial.println("[OTA] Invalid size or insufficient space");
        http.end();
        Blynk.connect();
        publishStatus("OTA No Space");
        return;
    }

    if (http.hasHeader("x-MD5")) {
        String md5 = http.header("x-MD5");
        md5.toLowerCase();
        if (md5.length() == 32) {
            Update.setMD5(md5.c_str());
            Serial.printf("[OTA] Verifying MD5: %s\n", md5.c_str());
        }
    }

    WiFiClient *stream = http.getStreamPtr();
    size_t written = Update.writeStream(*stream);
    if (written != static_cast<size_t>(contentLength) || !Update.end() || !Update.isFinished()) {
        Serial.printf("[OTA] Write/End error #%d\n", Update.getError());
        Update.abort();
        http.end();
        Blynk.connect();
        publishStatus("OTA Error");
        return;
    }

    http.end();
    Serial.printf("[OTA] Flash complete (%u bytes). Rebooting...\n", static_cast<unsigned>(written));
    publishStatus("OTA OK! Reboot");
    delay(300);
    ESP.restart();
}

void handleRemoteLight(uint8_t index, int value) {
    bool val = (value == 1);
    Serial.printf("[BLYNK] V%u %s -> %s\n", VPIN_LIGHT_1 + index, LED_NAMES[index], val ? "ON" : "OFF");
    setLed(index, val);
    publishStatus("Light" + String(index + 1) + (val ? ": ON" : ": OFF"));
}

}  // namespace

// -----------------------------------------------------------------------------
// Blynk Callbacks
// -----------------------------------------------------------------------------
BLYNK_CONNECTED() {
    Serial.println("[BLYNK] Connected to Blynk Cloud! Syncing state...");
    currentLightPct = readLightPercent();
    Blynk.syncVirtual(VPIN_LIGHT_1, VPIN_LIGHT_2, VPIN_LIGHT_3,
                      VPIN_LIGHT_4, VPIN_SERVO, VPIN_AUTO_MODE);
    Blynk.virtualWrite(VPIN_BUZZER, buzzerActive ? 1 : 0);
    Blynk.virtualWrite(VPIN_BTN_STATE, stableButton ? 1 : 0);
    Blynk.virtualWrite(VPIN_LIGHT_LVL, currentLightPct);
    publishStatus("Online: SmartRoom");
}

BLYNK_DISCONNECTED() {
    Serial.println("[BLYNK] Disconnected from Blynk Cloud!");
    publishStatus("Offline: Blynk");
}

BLYNK_WRITE(VPIN_AUTO_MODE) {
    autoMode = (param.asInt() == 1);
    if (autoMode && currentLightPct > AUTO_LIGHT_OFF_PCT && (ledStates[0] || ledStates[3])) {
        autoLightsActive = true;
    } else {
        autoLightsActive = autoMode && ledStates[0] && ledStates[3];
    }
    Serial.printf("[BLYNK] V0 Auto Mode -> %s\n", autoMode ? "AUTO" : "MANUAL");
    publishStatus(autoMode ? "Mode: AUTO" : "Mode: MANUAL");
    if (autoMode) {
        handleAutoLighting(currentLightPct);
    }
}

BLYNK_WRITE(VPIN_LIGHT_1) { handleRemoteLight(0, param.asInt()); }
BLYNK_WRITE(VPIN_LIGHT_2) { handleRemoteLight(1, param.asInt()); }
BLYNK_WRITE(VPIN_LIGHT_3) { handleRemoteLight(2, param.asInt()); }
BLYNK_WRITE(VPIN_LIGHT_4) { handleRemoteLight(3, param.asInt()); }

BLYNK_WRITE(VPIN_SERVO) {
    int angle = param.asInt();
    Serial.printf("[BLYNK] V5 Door/Curtain -> %d deg\n", angle);
    setServoAngle(angle);
    publishStatus("Door: " + String(currentServoAngle) + " deg");
}

BLYNK_WRITE(VPIN_BUZZER) {
    bool val = (param.asInt() == 1);
    Serial.printf("[BLYNK] V6 Buzzer -> %s\n", val ? "ON" : "OFF");
    setBuzzer(val);
    publishStatus(val ? "Buzzer: ON" : "Buzzer: OFF");
}

BLYNK_WRITE(InternalPinOTA) {
    performOtaUpdate(param.asString());
}

// -----------------------------------------------------------------------------
// Arduino Lifecycle
// -----------------------------------------------------------------------------
void setup() {
    Serial.begin(115200);
    Serial.println("\n=== Smart Room IoT Booting ===");
#ifdef WOKWI_SIM
    Serial.printf("[BOOT] Firmware v%s | Target: Wokwi Simulation\n", BLYNK_FIRMWARE_VERSION);
#else
    Serial.printf("[BOOT] Firmware v%s | Target: Physical ESP32\n", BLYNK_FIRMWARE_VERSION);
#endif

    for (uint8_t pin : LED_PINS) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, LOW);
    }
    Serial.printf("[INIT] LEDs ready (GPIO %u, %u, %u, %u)\n",
                  PIN_LED_RED, PIN_LED_GREEN, PIN_LED_BLUE, PIN_LED_YELLOW);

#ifdef PHYSICAL_ESP32
    pinMode(PIN_BUILTIN_LED, OUTPUT);
    digitalWrite(PIN_BUILTIN_LED, LOW);
    pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
    Serial.printf("[INIT] Physical ESP32 extras ready (Built-in LED: GPIO %u, BOOT btn: GPIO %u)\n",
                  PIN_BUILTIN_LED, PIN_BOOT_BTN);
#endif

    pinMode(PIN_BUTTON, INPUT);
    Serial.printf("[INIT] Button ready (GPIO %u) & LDR ready (GPIO %u)\n", PIN_BUTTON, PIN_LIGHT);

    // Initialize PWM for Servo and Buzzer (Arduino ESP32 Core 3.x API)
    ledcAttach(PIN_SERVO, SERVO_PWM_FREQ, SERVO_PWM_RES);
    setServoAngle(0);

    ledcAttach(PIN_BUZZER, 2000, 8);
    setBuzzer(false);

    // Initialize LCD safely (won't block if absent on physical ESP32)
    Wire.begin();
    if (lcd.begin(LCD_COLS, LCD_ROWS) == 0) {
        lcdReady = true;
        lcd.backlight();
        lcd.clear();
        Serial.println("[LCD] 16x2 I2C LCD detected and initialized.");
    } else {
        Serial.println("[LCD] Not detected, continuing without LCD.");
    }

    int initialRaw = 0;
    currentLightPct = readLightPercent(&initialRaw);
    Serial.printf("[SENSOR] Initial light: %d%% (ADC: %d)\n", currentLightPct, initialRaw);

    publishStatus("Connecting WiFi");
    Serial.printf("[WIFI] Connecting to SSID \"%s\" and Blynk Cloud...\n", WIFI_SSID);
    Blynk.begin(BLYNK_AUTH_TOKEN, WIFI_SSID, WIFI_PASSWORD);
}

void loop() {
    Blynk.run();
    pollSensors();
    pollButton();
    pollBuzzerTimeout();
}
