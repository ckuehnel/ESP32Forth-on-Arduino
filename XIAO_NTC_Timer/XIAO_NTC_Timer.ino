#include <Arduino.h>
#include <U8g2lib.h>
#include <esp_log.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef DEBUG_MODE
#define DEBUG_MODE 0   // 0 = JSONL, 1 = human-readable diagnostics
#endif

constexpr int NTC_PIN = A0;
constexpr int LED_PIN = D10;  // External LED: D10 through 330 ohms to the anode. Connect the cathode to GND.
constexpr uint32_t LED_PULSE_MS = 60;
constexpr uint32_t TIMER_HZ = 1000000;
constexpr long MAX_INTERVAL_S = 900;
constexpr float SUPPLY_MV = 3300.0f;
constexpr float FIXED_OHM = 100000.0f;
constexpr float NTC_R25_OHM = 100000.0f;
constexpr float NTC_BETA_K = 4250.0f;
constexpr float T25_K = 298.15f;

U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R2, U8X8_PIN_NONE);
hw_timer_t *sampleTimer = nullptr;
portMUX_TYPE timerMux = portMUX_INITIALIZER_UNLOCKED;
volatile bool sampleDue = false;
uint32_t intervalSeconds = 1;

bool ledOn = false;
uint32_t ledStartedMs = 0;
char commandLine[48];
size_t commandLength = 0;
bool commandOverflow = false;

enum class FilterMode { Raw, MA5, EMA };
void selectFilter(FilterMode mode);

FilterMode filterMode = FilterMode::Raw;

int32_t ma5Values[5];
int32_t ma5Sum = 0;
uint8_t ma5Index = 0;
uint8_t ma5Count = 0;
bool emaReady = false;
int32_t emaState = 0;  // Thousandths of a degree Celsius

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

bool setInterval(uint32_t seconds) {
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

const char *filterName() {
  switch (filterMode) {
    case FilterMode::MA5: return "ma5";
    case FilterMode::EMA: return "ema";
    default: return "raw";
  }
}

void selectFilter(FilterMode mode) {
  filterMode = mode;
  ma5Sum = 0;
  ma5Index = 0;
  ma5Count = 0;
  emaReady = false;
}

int32_t roundedDivide(int32_t value, int32_t divisor) {
  const int32_t half = divisor / 2;
  return (value < 0 ? value - half : value + half) / divisor;
}

int32_t filterTemperature(int32_t raw) {
  switch (filterMode) {
    case FilterMode::MA5:
      if (ma5Count == 5) {
        ma5Sum -= ma5Values[ma5Index];
      } else {
        ++ma5Count;
      }
      ma5Values[ma5Index] = raw;
      ma5Sum += raw;
      ma5Index = (ma5Index + 1) % 5;
      return roundedDivide(ma5Sum, ma5Count);

    case FilterMode::EMA:
      if (emaReady) {
        emaState += (raw * 100 - emaState) / 4;  // Alpha = 0.25
      } else {
        emaState = raw * 100;
        emaReady = true;
      }
      return roundedDivide(emaState, 100);

    default:
      return raw;
  }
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

void printStatus() {
#if DEBUG_MODE
  Serial.printf("Interval=%lu s, Filter=%s, Timer=%s\n",
                static_cast<unsigned long>(intervalSeconds), filterName(),
                sampleTimer ? "active" : "inactive");
#else
  Serial.printf("{\"type\":\"status\",\"interval_s\":%lu,\"filter\":\"%s\",\"timer_active\":%s}\n",
                static_cast<unsigned long>(intervalSeconds), filterName(),
                sampleTimer ? "true" : "false");
#endif
}

void printError(const char *code) {
#if DEBUG_MODE
  Serial.printf("Error: %s\n", code);
#else
  Serial.printf("{\"type\":\"error\",\"code\":\"%s\"}\n", code);
#endif
}

void processCommand(const char *line) {
  if (line[0] == '\0') {
    return;
  }
  if (strcmp(line, "interval") == 0 || strcmp(line, "filter") == 0) {
    printStatus();
    return;
  }
  if (strncmp(line, "interval ", 9) == 0) {
    char *end;
    const long seconds = strtol(line + 9, &end, 10);
    if (*end != '\0' || seconds < 1 || seconds > MAX_INTERVAL_S) {
      printError("interval_expected_1_to_900_seconds");
    } else if (!setInterval(static_cast<uint32_t>(seconds))) {
      printError("timer_init_failed");
    } else {
      printStatus();
    }
    return;
  }

  if (strcmp(line, "filter raw") == 0) {
    selectFilter(FilterMode::Raw);
  } else if (strcmp(line, "filter ma5") == 0) {
    selectFilter(FilterMode::MA5);
  } else if (strcmp(line, "filter ema") == 0) {
    selectFilter(FilterMode::EMA);
  } else {
    printError("unknown_command");
    return;
  }
  printStatus();
}

void pollSerial() {
  // Limit serial processing per loop to keep sampling and LED timing responsive.
  for (uint8_t i = 0; i < 32 && Serial.available(); ++i) {
    const int ch = Serial.read();
    if (ch == '\r' || ch == '\n') {
      if (commandOverflow) {
        printError("command_too_long");
      } else {
        commandLine[commandLength] = '\0';
        processCommand(commandLine);
      }
      commandLength = 0;
      commandOverflow = false;
    } else if (commandLength < sizeof(commandLine) - 1) {
      commandLine[commandLength++] = static_cast<char>(ch);
    } else {
      commandOverflow = true;
    }
  }
}

void measureTemperature() {
#if !DEBUG_MODE
  const uint32_t timestampMs = millis();
#endif
  const uint32_t mv = analogReadMilliVolts(NTC_PIN);
  const bool valid = mv >= 100 && mv <= 2450 && mv < SUPPLY_MV;

  oled.clearBuffer();
  oled.setFont(u8g2_font_6x12_tf);
  oled.drawStr(0, 11, "Temperature");

  if (valid) {
    const float resistance = FIXED_OHM * (SUPPLY_MV - mv) / mv;
    const float inverseK = 1.0f / T25_K + logf(resistance / NTC_R25_OHM) / NTC_BETA_K;
    const int32_t raw = lroundf((1.0f / inverseK - 273.15f) * 10.0f);
    const int32_t filtered = filterTemperature(raw);

    char label[24];
    snprintf(label, sizeof(label), "%.1f \xC2\xB0" "C", filtered / 10.0);
    oled.setFont(u8g2_font_helvB18_tf);
    const int x = (128 - static_cast<int>(oled.getUTF8Width(label))) / 2;
    oled.drawUTF8(x, 46, label);
#if DEBUG_MODE
    Serial.printf("A0=%lu mV, Raw=%.1f C, Filter=%.1f C\n",
                  static_cast<unsigned long>(mv), raw / 10.0, filtered / 10.0);
#else
    Serial.printf("{\"type\":\"measurement\",\"ms\":%lu,\"interval_s\":%lu,\"mv\":%lu,"
                  "\"raw_c\":%.1f,\"filtered_c\":%.1f,\"filter\":\"%s\"}\n",
                  static_cast<unsigned long>(timestampMs), static_cast<unsigned long>(intervalSeconds),
                  static_cast<unsigned long>(mv), raw / 10.0, filtered / 10.0,
                  filterName());
#endif
  } else {
    oled.drawStr(0, 34, "A0: Out of range");
#if DEBUG_MODE
    Serial.printf("A0=%lu mV, out of range.\n", static_cast<unsigned long>(mv));
#else
    Serial.printf("{\"type\":\"measurement\",\"ms\":%lu,\"interval_s\":%lu,\"mv\":%lu,"
                  "\"raw_c\":null,\"filtered_c\":null,\"filter\":\"%s\",\"error\":\"adc_range\"}\n",
                  static_cast<unsigned long>(timestampMs), static_cast<unsigned long>(intervalSeconds),
                  static_cast<unsigned long>(mv), filterName());
#endif
  }

  pulseLed();
  oled.sendBuffer();
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  analogSetPinAttenuation(NTC_PIN, ADC_11db);
#if !DEBUG_MODE
  // Suppress library diagnostics in JSONL mode.
  esp_log_level_set("*", ESP_LOG_NONE);
#endif
  oled.begin();

  if (setInterval(intervalSeconds)) {
    printStatus();
  } else {
    printError("timer_init_failed");
  }
}

void loop() {
  updateLed();
  pollSerial();
  if (takeSampleRequest()) {
    measureTemperature();
  }
  delay(1);
}
