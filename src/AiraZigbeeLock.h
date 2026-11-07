#pragma once

#include <freertos/FreeRTOS.h>
#include "esp_zigbee_core.h"
#include <esp_log.h>

#ifndef AIRA_ZB_LOCK_MS
#define AIRA_ZB_LOCK_MS 2000
#endif

static inline bool airaZbLock(const char *tag, const char *what) {
  if (!esp_zb_lock_acquire(pdMS_TO_TICKS(AIRA_ZB_LOCK_MS))) {
    if (tag != nullptr && what != nullptr) {
      ESP_LOGW(tag, "%s: zigbee lock timeout", what);
    }
    return false;
  }
  return true;
}

static inline void airaZbUnlock() {
  esp_zb_lock_release();
}
