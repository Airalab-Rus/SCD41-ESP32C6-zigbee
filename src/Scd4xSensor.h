#pragma once

#if AIRA_SCD4X

#include <Arduino.h>

#ifndef AIRA_SCD4X_SDA
#define AIRA_SCD4X_SDA 5
#endif
#ifndef AIRA_SCD4X_SCL
#define AIRA_SCD4X_SCL 4
#endif

/** SCD41 измеряет 400–5000 ppm — значения вне диапазона считаем выбросом. */
inline bool scd4xCo2Plausible(uint16_t ppm) {
  return ppm >= 400 && ppm <= 5000;
}

struct Scd4xReading {
  uint16_t co2Ppm;
  int16_t temperatureCenti;
  uint16_t humidityCenti;
};

class Scd4xSensor {
public:
  static bool prepareBus(bool reset = false);
  bool begin();
  bool read(Scd4xReading *out);
  bool isReady() const {
    return _ready;
  }
  void invalidate() {
    _ready = false;
  }

private:
  bool _ready;
  uint32_t _beginMs;
  uint8_t _discardsLeft;
  uint8_t _busErrors = 0;
};

#endif
