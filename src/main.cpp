/*
 * AIRA CO2 Router — Zigbee router + SCD41 (CO2/температура/влажность) + child link stats.
 * Z2M: external_converters/co2_sensor.mjs
 */

#ifndef ZIGBEE_MODE_ZCZR
#error "Zigbee coordinator/router mode is not selected (ZIGBEE_MODE_ZCZR)"
#endif
#ifndef AIRA_CHILD_STATS
#error "AIRA_CHILD_STATS=1 is required (src/ZigbeeRangeExtenderStats.*)"
#endif
#ifndef AIRA_SCD4X
#error "AIRA_SCD4X=1 is required (src/Scd4xSensor.*)"
#endif

#include <Arduino.h>
#include "Zigbee.h"
#include "esp_zigbee_core.h"
#include "bdb/esp_zigbee_bdb_commissioning.h"
#include "esp_zigbee_secur.h"
#include "zdo/esp_zigbee_zdo_command.h"
#include "zcl/esp_zigbee_zcl_command.h"
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include "AiraFirmware.h"
#include "AiraZigbeeLock.h"
#include "ZigbeeRangeExtenderStats.h"
#include "Scd4xSensor.h"
#include <esp_task_wdt.h>

SET_LOOP_TASK_STACK_SIZE(56 * 1024);

#define ZIGBEE_ENDPOINT 1
#define CO2_TICK_MS 30000   /* читаем/публикуем CO2 раз в 30 с */
#define STATS_TICK_MS 60000  /* статистика соседей раз в минуту */
#define OTA_QUERY_DELAY_MS 120000
#define ZIGBEE_INIT_RETRY_MS 500
#define ZIGBEE_WAIT_LOG_MS 10000
#define SCD4X_INIT_RETRY_MS 10000
#define SCD4X_FIRST_TRY_MS 10000
#define SCD4X_MAX_ATTEMPTS 12
/* После SCD4X_MAX_ATTEMPTS быстрых попыток — редкие повторы (датчик могли подключить позже). */
#define SCD4X_SLOW_RETRY_MS 60000
/* Данные SCD41 старше этого — считаем отсутствующими (temp/hum → invalid). */
#define SCD_STALE_MS 90000
#define PARENT_READY_DELAY_MS 3000
#define STATS_GRACE_MS 8000
#define HEARTBEAT_MS 30000
#define ANNOUNCE_RETRY_MS 30000

static const char *TAG = "AIRA";

/* LED статуса: после join горит, при Identify мигает. */
#ifndef AIRA_LED_PIN
#define AIRA_LED_PIN 15
#endif
static const uint8_t led = AIRA_LED_PIN;

static const uint8_t button = BOOT_PIN;
static volatile bool zigbeeJoined = false;
static ZigbeeRangeExtenderStats zbStats(ZIGBEE_ENDPOINT);
static Scd4xSensor scd4x;
static volatile bool otaRunning = false;

static const char *resetReasonStr(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON:
      return "power-on";
    case ESP_RST_SW:
      return "software";
    case ESP_RST_PANIC:
      return "panic";
    case ESP_RST_INT_WDT:
      return "int_wdt";
    case ESP_RST_TASK_WDT:
      return "task_wdt";
    case ESP_RST_WDT:
      return "wdt";
    case ESP_RST_BROWNOUT:
      return "brownout";
    case ESP_RST_SDIO:
      return "sdio";
    default:
      return "other";
  }
}

static void onOtaState(bool active) {
  otaRunning = active;
  ESP_LOGI(TAG, "OTA %s", active ? "start" : "finish");
}

static bool zigbeeNetworkReady() {
  static bool lastJoined = false;
  if (!airaZbLock(TAG, "networkReady")) {
    return lastJoined;
  }
  lastJoined = esp_zb_bdb_dev_joined();
  airaZbUnlock();
  return lastJoined;
}

static void logZigbeeIdentity() {
  esp_zb_ieee_addr_t ieee = {};
  esp_zb_get_long_address(ieee);
  Serial.printf(
    "[AIRA] EUI64=0x%02x%02x%02x%02x%02x%02x%02x%02x\n", ieee[7], ieee[6], ieee[5], ieee[4], ieee[3], ieee[2], ieee[1],
    ieee[0]
  );
  ESP_LOGI(
    TAG, "Zigbee EUI64=0x%02x%02x%02x%02x%02x%02x%02x%02x", ieee[7], ieee[6], ieee[5], ieee[4], ieee[3], ieee[2],
    ieee[1], ieee[0]
  );
  if (airaZbLock(TAG, "zigbeeIdentity")) {
    const int factoryNew = esp_zb_bdb_is_factory_new() ? 1 : 0;
    const int joined = esp_zb_bdb_dev_joined() ? 1 : 0;
    Serial.printf("[AIRA] factory_new=%d joined=%d — Z2M friendly_name по этому IEEE\n", factoryNew, joined);
    ESP_LOGI(
      TAG, "Zigbee factory_new=%d joined=%d — в Z2M devices: \"0x%02x%02x%02x%02x%02x%02x%02x%02x\": friendly_name: co2_router_...",
      factoryNew, joined, ieee[7], ieee[6], ieee[5], ieee[4], ieee[3], ieee[2], ieee[1], ieee[0]
    );
    airaZbUnlock();
  }
}

static void logNetworkInfo(const char *event) {
  esp_zb_ieee_addr_t ieee = {};
  esp_zb_get_long_address(ieee);
  ESP_LOGI(
    TAG, "%s IEEE=0x%02x%02x%02x%02x%02x%02x%02x%02x PAN=0x%04x ch=%u short=0x%04x", event, ieee[7], ieee[6], ieee[5],
    ieee[4], ieee[3], ieee[2], ieee[1], ieee[0], esp_zb_get_pan_id(), esp_zb_get_current_channel(), esp_zb_get_short_address()
  );
  ESP_LOGI(TAG, "Z2M: devices: \"0x%02x%02x%02x%02x%02x%02x%02x%02x\": friendly_name: co2_router_...", ieee[7], ieee[6],
           ieee[5], ieee[4], ieee[3], ieee[2], ieee[1], ieee[0]);
}

static void printNeighborStats(const NeighborStats *stats) {
  ESP_LOGI(TAG, "--- child link stats ---");
  if (stats->childrenTable[0]) {
    ESP_LOGI(TAG, "%s", stats->childrenTable);
  } else {
    ESP_LOGI(TAG, "(no direct children)");
  }
  ESP_LOGI(TAG, "child_count=%u neighbor_lqi_min=%u", stats->childCount,
           stats->worstNeighborLqi < 255 ? stats->worstNeighborLqi : 0);
}

/* LED (GPIO15): в норме погашен; мигает только при ошибке датчика и на Identify. */
static volatile uint32_t identifyUntilMs = 0;

static void identify(uint16_t time) {
  identifyUntilMs = (time == 0) ? 0 : (millis() + (uint32_t)time * 1000U);
}

static void refreshZigbeeStats(const Scd4xReading *scd, bool scdValid) {
  NeighborStats stats = {};
  if (!zbStats.collectNeighborStats(&stats)) {
    /* Нулевая структура опубликовала бы child_count=0 и убила бы историю — лучше пропустить тик. */
    ESP_LOGW(TAG, "collectNeighborStats failed — тик пропущен");
    return;
  }

  if (scdValid && scd != nullptr) {
    stats.scd4xValid = true;
    stats.co2Ppm = scd->co2Ppm;
    stats.temperatureCenti = scd->temperatureCenti;
    stats.humidityCenti = scd->humidityCenti;
  }

  printNeighborStats(&stats);
  if (!zbStats.updateStatsAttributes(&stats)) {
    ESP_LOGW(TAG, "updateStatsAttributes failed");
    return;
  }
  ESP_LOGI(TAG, "ZCL updated (sensors)");
}

void setup() {
  Serial.begin(115200);
  delay(300);
  esp_task_wdt_config_t twdt_config = {
      .timeout_ms = 5000,
      .idle_core_mask = 1,
      .trigger_panic = true
  };
  esp_task_wdt_init(&twdt_config);
  esp_task_wdt_add(NULL);
  Serial.println();
  Serial.println("[AIRA] boot — нажмите RESET если строк нет");

  ESP_LOGI(TAG, "=== AIRA CO2 router fw=0x%05x ===", (unsigned)AIRA_FW_VERSION);
  ESP_LOGI(TAG, "Build timestamp: %s %s", __DATE__, __TIME__);
  ESP_LOGI(TAG, "Reset reason: %s (%d)", resetReasonStr(esp_reset_reason()), (int)esp_reset_reason());
  ESP_LOGI(TAG, "I2C SDA=%d SCL=%d BOOT=%d", AIRA_SCD4X_SDA, AIRA_SCD4X_SCL, button);

  pinMode(led, OUTPUT);
  digitalWrite(led, LOW);
  pinMode(button, INPUT_PULLUP);

  zbStats.onIdentify(identify);
  zbStats.setManufacturerAndModel("AIRA", "CO₂ sensor");
  zbStats.setPowerSource(ZB_POWER_SOURCE_MAINS);
  if (!zbStats.addOTAClient(AIRA_FW_VERSION, AIRA_FW_VERSION, AIRA_FW_HW_VERSION, AIRA_OTA_MANUFACTURER, AIRA_OTA_IMAGE_TYPE)) {
    ESP_LOGW(TAG, "OTA client init failed");
  }
  zbStats.onOTAStateChange(onOtaState);
  Zigbee.addEndpoint(&zbStats);

  esp_zb_cfg_t zigbeeConfig = ZIGBEE_DEFAULT_ROUTER_CONFIG();
  zigbeeConfig.nwk_cfg.zczr_cfg.max_children = 20;
  esp_zb_secur_network_min_join_lqi_set(0);
  if (!Zigbee.begin(&zigbeeConfig)) {
    ESP_LOGE(TAG, "Zigbee.begin failed");
    delay(1000);
    ESP.restart();
  }
  if (airaZbLock(TAG, "resetReportingBoot")) {
    esp_zb_zcl_reset_all_reporting_info();
    airaZbUnlock();
    ESP_LOGI(TAG, "ZCL reporting table cleared (stale manuf entries)");
  }
  logZigbeeIdentity();

  ESP_LOGI(TAG, "Waiting for Zigbee join (Permit join ON, steering auto, ESP <1 m from coordinator)");
}

void loop() {
  static bool networkReady = false;
  static bool reportingReady = false;
  static bool otaQuerySent = false;
  static uint32_t lastCo2TickMs = 0;
  static uint32_t lastStatsTickMs = 0;
  static Scd4xReading lastScd = {};
  static bool lastScdValid = false;
  static uint32_t networkReadyAtMs = 0;
  static uint32_t lastWaitLogMs = 0;
  static uint32_t lastInitTryMs = 0;
  static bool bootPressed = false;
  static uint32_t bootPressMs = 0;
  static bool factoryResetDone = false;
  static bool scd4xInitDone = false;
  static uint8_t scd4xInitAttempts = 0;
  static uint32_t lastScd4xInitMs = 0;
  static uint32_t lastHeartbeatMs = 0;
  static uint32_t lastScdMs = 0;
  static uint32_t lastStaleLogMs = 0;
  static uint32_t lastConfigLogMs = 0;
  static bool reportingTableCleared = false;
  static uint32_t lastAnnounceMs = 0;

  const bool ready = zigbeeNetworkReady();
  const uint32_t now = millis();

  const bool scd4xWindowOpen = now >= SCD4X_FIRST_TRY_MS;
  if (scd4xInitDone && !scd4x.isReady()) {
    scd4xInitDone = false;
    Serial.println("[AIRA] SCD4X lost — reinit");
  }
  if (!scd4xInitDone && scd4xWindowOpen) {
    const uint32_t retryMs = (scd4xInitAttempts < SCD4X_MAX_ATTEMPTS) ? SCD4X_INIT_RETRY_MS : SCD4X_SLOW_RETRY_MS;
    if (scd4xInitAttempts == 0 || now - lastScd4xInitMs >= retryMs) {
      lastScd4xInitMs = now;
      scd4xInitAttempts++;
      Serial.printf("[AIRA] SCD4X init %u (uptime %lus, retry %lus)\n", (unsigned)scd4xInitAttempts,
                    (unsigned long)(now / 1000U), (unsigned long)(retryMs / 1000U));
      esp_task_wdt_reset();  // begin() с повторами по шине может занять ~3 с
      if (scd4x.begin()) {
        scd4xInitDone = true;
        scd4xInitAttempts = 0;
        Serial.println("[AIRA] SCD4X OK");
      } else {
        Serial.printf("[AIRA] SCD4X init attempt %u FAILED\n", (unsigned)scd4xInitAttempts);
        ESP_LOGW(TAG, "SCD4X init attempt %u failed", (unsigned)scd4xInitAttempts);
      }
    }
  }

  if (!ready) {
    if (networkReady) {
      zbStats.onNetworkLost();
      zigbeeJoined = false;
      digitalWrite(led, LOW);
    }
    networkReady = false;
    reportingReady = false;
    reportingTableCleared = false;
    otaQuerySent = false;
    networkReadyAtMs = 0;
    lastCo2TickMs = 0;
    lastStatsTickMs = 0;
    lastInitTryMs = 0;
    lastAnnounceMs = 0;
    if (now - lastWaitLogMs >= ZIGBEE_WAIT_LOG_MS) {
      lastWaitLogMs = now;
      esp_zb_bdb_commissioning_status_t bdbSt = ESP_ZB_BDB_STATUS_NOT_ON_A_NETWORK;
      if (airaZbLock(TAG, "bdbStatus")) {
        bdbSt = esp_zb_get_bdb_commissioning_status();
        airaZbUnlock();
      }
      ESP_LOGI(TAG, "waiting join... (bdb status=%d, permit join ON?)", (int)bdbSt);
    }
  } else if (!networkReady) {
    networkReady = true;
    zigbeeJoined = true;
    networkReadyAtMs = now;
    if (!reportingTableCleared && airaZbLock(TAG, "resetReportingJoin")) {
      esp_zb_zcl_reset_all_reporting_info();
      airaZbUnlock();
      reportingTableCleared = true;
      ESP_LOGI(TAG, "ZCL reporting cleared on join");
    }
    logNetworkInfo("Connected");
    if (airaZbLock(TAG, "deviceAnnounce")) {
      esp_zb_zdo_device_announcement_req();
      airaZbUnlock();
    }
  }

  if (networkReady) {
    const bool parentReady = (now - networkReadyAtMs >= PARENT_READY_DELAY_MS);
    if (!reportingReady && parentReady && (lastInitTryMs == 0 || now - lastInitTryMs >= ZIGBEE_INIT_RETRY_MS)) {
      lastInitTryMs = now;
      reportingReady = zbStats.onZigbeeStarted();
    }
    if (!reportingReady && parentReady && now - lastConfigLogMs >= ZIGBEE_WAIT_LOG_MS) {
      lastConfigLogMs = now;
      ESP_LOGI(TAG, "joined, configuring clusters...");
    }
    if (!reportingReady && parentReady && (lastAnnounceMs == 0 || now - lastAnnounceMs >= ANNOUNCE_RETRY_MS)) {
      lastAnnounceMs = now;
      if (airaZbLock(TAG, "deviceAnnounce")) {
        esp_zb_zdo_device_announcement_req();
        airaZbUnlock();
      }
    }
    if (!otaQuerySent && zbStats.isStatsReportingReady() && now - networkReadyAtMs >= OTA_QUERY_DELAY_MS) {
      otaQuerySent = true;
      zbStats.requestOTAUpdate();
    }
  }

  if (now - lastHeartbeatMs >= HEARTBEAT_MS) {
    lastHeartbeatMs = now;
    Serial.printf("[AIRA] alive joined=%d stats=%d scd=%d uptime=%lus\n", ready ? 1 : 0,
                  zbStats.isStatsReportingReady() ? 1 : 0, scd4x.isReady() ? 1 : 0, (unsigned long)(now / 1000U));
    ESP_LOGI(TAG, "alive: joined=%d stats=%d scd=%d uptime=%lus", ready ? 1 : 0,
             zbStats.isStatsReportingReady() ? 1 : 0, scd4x.isReady() ? 1 : 0, (unsigned long)(now / 1000U));
  }

  const bool statsAllowed =
    networkReady && zbStats.isStatsReportingReady() && (now - networkReadyAtMs >= STATS_GRACE_MS);
  if (scd4xInitDone && (lastCo2TickMs == 0 || now - lastCo2TickMs >= CO2_TICK_MS)) {
    lastCo2TickMs = now;
    Scd4xReading scd;
    if (scd4x.read(&scd)) {
      lastScd = scd;
      lastScdValid = true;
      lastScdMs = now;
      ESP_LOGI(TAG, "SCD41 CO2=%u T=%.2f RH=%.2f", scd.co2Ppm, scd.temperatureCenti / 100.0, scd.humidityCenti / 100.0);
    }
  }
  if (statsAllowed && (lastStatsTickMs == 0 || now - lastStatsTickMs >= STATS_TICK_MS)) {
    lastStatsTickMs = now;
    /* Протухшие данные не выдаём за живые: temp/hum уйдут в invalid, CO2 не обновляется. */
    const bool scdFresh = lastScdValid && lastScdMs != 0 && (now - lastScdMs <= SCD_STALE_MS);
    if (scdFresh) {
      lastStaleLogMs = now;
    } else if (lastScdValid && (lastStaleLogMs == 0 || now - lastStaleLogMs >= 60000U)) {
      lastStaleLogMs = now;
      ESP_LOGW(TAG, "SCD41 данные устарели (%lus) — temp/hum invalid", (unsigned long)((now - lastScdMs) / 1000U));
    }
    refreshZigbeeStats(scdFresh ? &lastScd : nullptr, scdFresh);
  }

  const bool down = digitalRead(button) == LOW;
  if (down) {
    if (!bootPressed) {
      bootPressed = true;
      bootPressMs = millis();
      factoryResetDone = false;
    } else if (!factoryResetDone && millis() - bootPressMs >= 3000) {
      if (otaRunning) {
        ESP_LOGW(TAG, "OTA in progress, factory reset ignored");
      } else {
        factoryResetDone = true;
        ESP_LOGW(TAG, "Factory reset (BOOT held 3s)");
        Zigbee.factoryReset();
      }
    }
  } else {
    bootPressed = false;
    factoryResetDone = false;
  }
  /* LED: погашен в норме, мигает 2 Гц при ошибке датчика и при Identify. */
  {
    static uint32_t lastBlinkMs = 0;
    static bool blinkOn = false;
    const bool identifyActive = identifyUntilMs != 0 && (int32_t)(now - identifyUntilMs) < 0;
    const bool sensorStale = lastScdValid && lastScdMs != 0 && (now - lastScdMs > SCD_STALE_MS);
    const bool sensorError = !scd4x.isReady() || sensorStale;
    if (identifyActive || sensorError) {
      if (now - lastBlinkMs >= 500U) {
        lastBlinkMs = now;
        blinkOn = !blinkOn;
        digitalWrite(led, blinkOn ? HIGH : LOW);
      }
    } else if (blinkOn) {
      blinkOn = false;
      digitalWrite(led, LOW);
    }
  }

  esp_task_wdt_reset();
  delay(10);
}
