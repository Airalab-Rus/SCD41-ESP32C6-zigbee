#if AIRA_SCD4X

#include "Scd4xSensor.h"
#include <math.h>
#include <Wire.h>
#include <SensirionI2cScd4x.h>
#include <esp_log.h>

static const char *SCD_TAG = "AIRA";

#ifndef NO_ERROR
#define NO_ERROR 0
#endif

static SensirionI2cScd4x s_scd4x;

static const uint32_t SCD4X_MIN_READY_MS = 6000;
static const uint8_t SCD4X_DISCARD_READINGS = 2;
static const uint8_t SCD4X_BUS_ERR_MAX = 3;
static const uint8_t SCD41_ADDR = SCD41_I2C_ADDR_62;

static const uint32_t I2C_SPEEDS[] = {50000UL, 100000UL, 25000UL};

static void shutdownBus() {
  Wire.end();
  delay(120);
}

static bool i2cBegin(uint32_t hz) {
  pinMode(AIRA_SCD4X_SDA, INPUT_PULLUP);
  pinMode(AIRA_SCD4X_SCL, INPUT_PULLUP);
  delay(20);
  const bool ok = Wire.begin(AIRA_SCD4X_SDA, AIRA_SCD4X_SCL, hz);
  if (ok) {
    delay(80);
  }
  return ok;
}

static bool runSensorInit() {
  s_scd4x.begin(Wire, SCD41_ADDR);
  delay(50);

  int16_t err = s_scd4x.wakeUp();
  if (err != NO_ERROR) {
    ESP_LOGW(SCD_TAG, "wakeUp err=%d", err);
    return false;
  }
  err = s_scd4x.stopPeriodicMeasurement();
  if (err != NO_ERROR) {
    ESP_LOGW(SCD_TAG, "stopPeriodic err=%d", err);
    return false;
  }
  err = s_scd4x.startPeriodicMeasurement();
  if (err != NO_ERROR) {
    ESP_LOGW(SCD_TAG, "startPeriodic err=%d", err);
    return false;
  }
  return true;
}

bool Scd4xSensor::prepareBus(bool reset) {
  if (reset) {
    shutdownBus();
  }
  for (size_t i = 0; i < sizeof(I2C_SPEEDS) / sizeof(I2C_SPEEDS[0]); i++) {
    shutdownBus();
    if (!i2cBegin(I2C_SPEEDS[i])) {
      continue;
    }
    ESP_LOGI(SCD_TAG, "I2C bus SDA=%d SCL=%d @%lukHz", AIRA_SCD4X_SDA, AIRA_SCD4X_SCL, I2C_SPEEDS[i] / 1000UL);
    return true;
  }
  ESP_LOGW(SCD_TAG, "I2C Wire.begin failed SDA=%d SCL=%d", AIRA_SCD4X_SDA, AIRA_SCD4X_SCL);
  return false;
}

/** Сканер шины: показывает, есть ли вообще устройства (SCD41 должен быть 0x62). */
static void scanI2cBus() {
  int found = 0;
  for (uint8_t addr = 0x08; addr < 0x78; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      ESP_LOGI(SCD_TAG, "I2C device found at 0x%02x", addr);
      found++;
    }
  }
  if (found == 0) {
    ESP_LOGW(SCD_TAG, "I2C: на шине нет ни одного устройства (питание/провода SDA=%d SCL=%d)", AIRA_SCD4X_SDA,
             AIRA_SCD4X_SCL);
  } else {
    ESP_LOGW(SCD_TAG, "I2C: найдено %d устройств, SCD41 ожидается на 0x62", found);
  }
}

bool Scd4xSensor::begin() {
  _ready = false;
  _beginMs = 0;
  _discardsLeft = SCD4X_DISCARD_READINGS;
  _busErrors = 0;

  bool scanned = false;
  for (size_t i = 0; i < sizeof(I2C_SPEEDS) / sizeof(I2C_SPEEDS[0]); i++) {
    shutdownBus();
    if (!i2cBegin(I2C_SPEEDS[i])) {
      continue;
    }
    if (!scanned) {
      scanned = true;
      scanI2cBus();
    }
    if (!runSensorInit()) {
      ESP_LOGW(SCD_TAG, "SCD4X init failed @%lukHz", I2C_SPEEDS[i] / 1000UL);
      continue;
    }
    _beginMs = millis();
    ESP_LOGI(SCD_TAG, "SCD4X OK @%lukHz", I2C_SPEEDS[i] / 1000UL);
    _ready = true;
    return true;
  }
  ESP_LOGW(SCD_TAG, "SCD4X: все скорости I2C неудачны — проверьте SDA/SCL/питание");
  return false;
}

bool Scd4xSensor::read(Scd4xReading *out) {
  if (!_ready || out == nullptr) {
    return false;
  }

  bool dataReady = false;
  int16_t err = s_scd4x.getDataReadyStatus(dataReady);
  if (err != NO_ERROR) {
    _busErrors++;
    if (_busErrors >= SCD4X_BUS_ERR_MAX) {
      ESP_LOGW(SCD_TAG, "SCD4X bus errors — reinit");
      _ready = false;
      _busErrors = 0;
    }
    return false;
  }
  if (!dataReady) {
    return false;
  }

  uint16_t co2 = 0;
  float tempC = 0.0f;
  float rh = 0.0f;
  err = s_scd4x.readMeasurement(co2, tempC, rh);

  if (err != NO_ERROR) {
    _busErrors++;
    if (_busErrors >= SCD4X_BUS_ERR_MAX) {
      ESP_LOGW(SCD_TAG, "SCD4X read errors — reinit");
      _ready = false;
      _busErrors = 0;
    }
    return false;
  }
  _busErrors = 0;

  if (_beginMs != 0 && millis() - _beginMs < SCD4X_MIN_READY_MS) {
    return false;
  }
  if (_discardsLeft > 0) {
    _discardsLeft--;
    return false;
  }

  if (!scd4xCo2Plausible(co2)) {
    ESP_LOGW(SCD_TAG, "SCD4X discard implausible CO2=%u", co2);
    return false;
  }

  out->co2Ppm = co2;
  out->temperatureCenti = (int16_t)lroundf(tempC * 100.0f);
  out->humidityCenti = (uint16_t)lroundf(rh * 100.0f);
  return true;
}

#endif
