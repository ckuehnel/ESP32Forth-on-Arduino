#pragma once

#include <Arduino.h>
#include <U8g2lib.h>
#include <Wire.h>
#include <esp_log.h>
#include <math.h>
#include <stdio.h>

constexpr int NTC_PIN = 2;  // XIAO ESP32-C3 A0
constexpr int LED_PIN = 10;  // XIAO ESP32-C3 D10. External LED: D10 through 330 ohms to the anode. Connect the cathode to GND.
constexpr uint32_t LED_PULSE_MS = 60;
constexpr uint32_t TIMER_HZ = 1000000;
constexpr long MAX_INTERVAL_S = 900;
constexpr float SUPPLY_MV = 3300.0f;
constexpr float FIXED_OHM = 100000.0f;
constexpr float NTC_R25_OHM = 100000.0f;
constexpr float NTC_BETA_K = 4250.0f;
constexpr float T25_K = 298.15f;

hw_timer_t *sampleTimer = nullptr;
portMUX_TYPE timerMux = portMUX_INITIALIZER_UNLOCKED;
volatile bool sampleDue = false;
uint32_t intervalSeconds = 1;

bool ledOn = false;
uint32_t ledStartedMs = 0;
void ARDUINO_ISR_ATTR onSampleTimer() {
  portENTER_CRITICAL_ISR(&timerMux);
  sampleDue = true;
  portEXIT_CRITICAL_ISR(&timerMux);
}

bool takeSampleRequest() {
  portENTER_CRITICAL(&timerMux);
  const bool due = sampleDue;
  sampleDue = false;
  portEXIT_CRITICAL(&timerMux);
  return due;
}

bool setInterval(long seconds) {
  if (seconds < 1 || seconds > MAX_INTERVAL_S) {
    return false;
  }

  if (sampleTimer == nullptr) {
    sampleTimer = timerBegin(TIMER_HZ);
    if (sampleTimer == nullptr) {
      return false;
    }
    timerAttachInterrupt(sampleTimer, &onSampleTimer);
  }

  timerStop(sampleTimer);
  timerWrite(sampleTimer, 0);
  timerAlarm(sampleTimer, static_cast<uint64_t>(seconds) * TIMER_HZ, true, 0);
  takeSampleRequest();  // Discard any pending sample request from the previous interval.
  intervalSeconds = seconds;
  timerStart(sampleTimer);
  return true;
}

void pulseLed() {
  digitalWrite(LED_PIN, HIGH);
  ledStartedMs = millis();
  ledOn = true;
}

void updateLed() {
  if (ledOn && millis() - ledStartedMs >= LED_PULSE_MS) {
    digitalWrite(LED_PIN, LOW);
    ledOn = false;
  }
}

static constexpr int NTC_SDA = 6;
static constexpr int NTC_SCL = 7;
static constexpr uint32_t NTC_I2C_CLOCK = 100000;

static U8G2_SSD1306_128X64_NONAME_F_HW_I2C ntc_oled_hw(
    U8G2_R2, U8X8_PIN_NONE, NTC_SCL, NTC_SDA);
static U8G2_SSD1306_128X64_NONAME_F_SW_I2C ntc_oled_sw(
    U8G2_R2, NTC_SCL, NTC_SDA);
static U8G2 *ntc_oled = &ntc_oled_hw;

static uint8_t ntcProbeI2c(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission();
}

static void ntcStartOled() {
  Wire.end();
  uint8_t address = 0x3C;
  ntc_oled = &ntc_oled_sw;

  if (Wire.begin(NTC_SDA, NTC_SCL, NTC_I2C_CLOCK)) {
    const uint8_t oled3c = ntcProbeI2c(0x3C);
    const uint8_t oled3d = ntcProbeI2c(0x3D);
    if (oled3c == 0 || oled3d == 0) {
      address = oled3c == 0 ? 0x3C : 0x3D;
      ntc_oled = &ntc_oled_hw;
    }
  }

  if (ntc_oled == &ntc_oled_sw) {
    Wire.end();
  }

  ntc_oled->setI2CAddress(address << 1);
  ntc_oled->setBusClock(NTC_I2C_CLOCK);
  ntc_oled->begin();
  ntc_oled->clearBuffer();
  ntc_oled->setFont(u8g2_font_6x12_tf);
  ntc_oled->drawStr(0, 14, "Temperature");
  ntc_oled->sendBuffer();
}

static bool ntc_debug = false;
static bool ntc_log = true;
static bool consoleLineOpen = false;
static uint32_t ntc_timestamp_ms;
static uint32_t ntc_mv;
static float ntc_resistance;
static int32_t ntc_raw_t10;

static void ntcConsoleWrite(const uint8_t *bytes, size_t length) {
  const size_t written = Serial.write(bytes, length);
  if (written != 0) {
    const uint8_t last = bytes[written - 1];
    consoleLineOpen = last != '\n' && last != '\r';
  }
}

static void ntcLogNewLine() {
  if (consoleLineOpen) {
    Serial.print("\r\n");
    consoleLineOpen = false;
  }
}

static void ntcInitialize() {
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  analogSetPinAttenuation(NTC_PIN, ADC_11db);
  esp_log_level_set("*", ESP_LOG_NONE);
  ntcStartOled();
  if (!setInterval(intervalSeconds)) {
    ntcLogNewLine();
    Serial.print("{\"type\":\"error\",\"code\":\"timer_init_failed\"}\n");
  }
}

static void ntcDrawHeading() {
  ntc_oled->clearBuffer();
  ntc_oled->setFont(u8g2_font_6x12_tf);
  ntc_oled->drawStr(0, 11, "Temperature");
}

static void ntcPrintJsonName(const char *name, size_t length) {
  Serial.print("\"");
  for (size_t i = 0; i < length; ++i) {
    const uint8_t ch = static_cast<uint8_t>(name[i]);
    if (ch == '"' || ch == '\\') {
      Serial.printf("\\%c", ch);
    } else if (ch < 0x20) {
      Serial.printf("\\u%04x", static_cast<unsigned>(ch));
    } else {
      Serial.write(&ch, 1);
    }
  }
  Serial.print("\"");
}

static void ntcPresent(int32_t filtered, const char *filterName, size_t filterNameLength,
                       int32_t filterError = 0) {
  ntcDrawHeading();
  char label[24];
  snprintf(label, sizeof(label), "%.1f \xC2\xB0" "C", filtered / 10.0);
  ntc_oled->setFont(u8g2_font_helvB18_tf);
  const int width = ntc_oled->getUTF8Width(label);
  ntc_oled->drawUTF8(width < 128 ? (128 - width) / 2 : 0, 46, label);

  if (ntc_log) {
    ntcLogNewLine();
    if (ntc_debug) {
      if (filterError) {
        Serial.printf("Forth filter error %ld. Using the raw value.\n",
                      static_cast<long>(filterError));
      }
      Serial.printf("A0=%lu mV, Raw=%.1f C, Filter=%.1f C\n",
                    static_cast<unsigned long>(ntc_mv), ntc_raw_t10 / 10.0, filtered / 10.0);
    } else {
      Serial.printf("{\"type\":\"measurement\",\"ms\":%lu,\"interval_s\":%lu,\"mv\":%lu,"
                    "\"resistance_ohm\":%.0f,\"raw_c\":%.1f,\"filtered_c\":%.1f,\"filter\":",
                    static_cast<unsigned long>(ntc_timestamp_ms),
                    static_cast<unsigned long>(intervalSeconds), static_cast<unsigned long>(ntc_mv),
                    ntc_resistance, ntc_raw_t10 / 10.0, filtered / 10.0);
      ntcPrintJsonName(filterName, filterNameLength);
      if (filterError) {
        Serial.printf(",\"filter_error\":%ld", static_cast<long>(filterError));
      }
      Serial.print("}\n");
    }
    pulseLed();
  }
  ntc_oled->sendBuffer();
}

static bool ntcPoll() {
  if (!takeSampleRequest()) {
    return false;
  }

  ntc_timestamp_ms = millis();
  ntc_mv = analogReadMilliVolts(NTC_PIN);
  if (ntc_mv < 100 || ntc_mv > 2450 || ntc_mv >= SUPPLY_MV) {
    ntcDrawHeading();
    ntc_oled->drawStr(0, 34, "A0: Out of range");
    if (ntc_log) {
      ntcLogNewLine();
      if (ntc_debug) {
        Serial.printf("A0=%lu mV, out of range.\n", static_cast<unsigned long>(ntc_mv));
      } else {
        Serial.printf("{\"type\":\"measurement\",\"ms\":%lu,\"interval_s\":%lu,\"mv\":%lu,"
                      "\"raw_c\":null,\"filtered_c\":null,\"error\":\"adc_range\"}\n",
                      static_cast<unsigned long>(ntc_timestamp_ms),
                      static_cast<unsigned long>(intervalSeconds), static_cast<unsigned long>(ntc_mv));
      }
      pulseLed();
    }
    ntc_oled->sendBuffer();
    return false;
  }

  ntc_resistance = FIXED_OHM * (SUPPLY_MV - ntc_mv) / ntc_mv;
  const float inverseK = 1.0f / T25_K + logf(ntc_resistance / NTC_R25_OHM) / NTC_BETA_K;
  ntc_raw_t10 = lroundf((1.0f / inverseK - 273.15f) * 10.0f);
  return true;
}
