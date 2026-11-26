#if AIRA_CHILD_STATS

#include "ZigbeeRangeExtenderStats.h"

#if CONFIG_ZB_ENABLED

#include "AiraZigbeeLock.h"
#include "esp_zigbee_attribute.h"
#include "esp_zigbee_cluster.h"
#include "esp_zigbee_core.h"
#include "zdo/esp_zigbee_zdo_command.h"
#include "zcl/esp_zigbee_zcl_command.h"
#include <Arduino.h>
#include <esp_log.h>
#include <string.h>

static const char *STATS_TAG = "AIRA";

static constexpr uint16_t kSensorReportMinSec = 60;
static constexpr uint16_t kSensorReportMaxSec = 120;
static constexpr uint16_t kLinkReportMinSec = 30;
static constexpr uint16_t kLinkReportMaxSec = 60;

static void setReportDstCoordinator(esp_zb_zcl_reporting_info_t *info) {
  info->dst.short_addr = 0x0000;
  info->dst.endpoint = 1;
  info->dst.profile_id = ESP_ZB_AF_HA_PROFILE_ID;
}

static bool isActiveChild(uint8_t relationship) {
  return relationship == ESP_ZB_NWK_RELATIONSHIP_CHILD ||
         relationship == ESP_ZB_NWK_RELATIONSHIP_UNAUTHENTICATED_CHILD;
}

static size_t formatIeeeHex(const esp_zb_ieee_addr_t addr, char *out, size_t outMax) {
  if (outMax < 17) {
    return 0;
  }
  size_t pos = 0;
  for (int i = 7; i >= 0; i--) {
    pos += (size_t)snprintf(out + pos, outMax - pos, "%02X", addr[i]);
  }
  return pos;
}

ZigbeeRangeExtenderStats::ZigbeeRangeExtenderStats(uint8_t endpoint)
  : ZigbeeRangeExtender(endpoint),
    _reporting_configured(false),
    _binds_requested(false),
    _boot_reports_sent(false) {
  _attr_children_count = 0;
  _attr_worst_child_lqi = 255;
  _attr_worst_child_rssi = 127;
  _attr_worst_neighbor_lqi = 255;
  _attr_worst_neighbor_rssi = 127;
  _attr_children_table[0] = 0;
  _attr_co2_ppm = 0;
  _attr_temperature_centi = AIRA_INVALID_TEMP_CENTI;
  _attr_humidity_centi = AIRA_INVALID_HUMIDITY_CENTI;
  _ai_child_count = 0;
  _ao_neighbor_lqi = 255;
  _mi_child_lqi = 255;
  _mo_child_rssi = 127;
  _ai_description[0] = 0;
  addStatsCluster();
  addMeasurementClusters();
  addLinkStatsClusters();
}

void ZigbeeRangeExtenderStats::setStatsAttr(uint16_t attrId, void *value) {
  esp_zb_zcl_set_attribute_val(_endpoint, AIRA_STATS_CLUSTER_ID, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, attrId, value, false);
}

void ZigbeeRangeExtenderStats::addStatsCluster() {
  _stats_cluster = esp_zb_zcl_attr_list_create(AIRA_STATS_CLUSTER_ID);

  /* Только чтение: reporting для кастомного кластера роняет ZBOSS
     (zb_zcl_get_next_reporting_info → NULL attr), см. AGENT_LOG 2026-11-06. */
  const uint8_t access = ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY;
  esp_zb_cluster_add_attr(
    _stats_cluster, AIRA_STATS_CLUSTER_ID, AIRA_ATTR_DIRECT_CHILDREN, ESP_ZB_ZCL_ATTR_TYPE_U8, access, &_attr_children_count);
  esp_zb_cluster_add_attr(
    _stats_cluster, AIRA_STATS_CLUSTER_ID, AIRA_ATTR_WORST_CHILD_LQI, ESP_ZB_ZCL_ATTR_TYPE_U8, access, &_attr_worst_child_lqi);
  esp_zb_cluster_add_attr(
    _stats_cluster, AIRA_STATS_CLUSTER_ID, AIRA_ATTR_WORST_CHILD_RSSI, ESP_ZB_ZCL_ATTR_TYPE_S8, access, &_attr_worst_child_rssi);
  esp_zb_cluster_add_attr(
    _stats_cluster, AIRA_STATS_CLUSTER_ID, AIRA_ATTR_WORST_NEIGHBOR_LQI, ESP_ZB_ZCL_ATTR_TYPE_U8, access, &_attr_worst_neighbor_lqi);
  esp_zb_cluster_add_attr(
    _stats_cluster, AIRA_STATS_CLUSTER_ID, AIRA_ATTR_WORST_NEIGHBOR_RSSI, ESP_ZB_ZCL_ATTR_TYPE_S8, access, &_attr_worst_neighbor_rssi);
  esp_zb_cluster_add_attr(
    _stats_cluster, AIRA_STATS_CLUSTER_ID, AIRA_ATTR_CHILDREN_TABLE, ESP_ZB_ZCL_ATTR_TYPE_CHAR_STRING, access,
    _attr_children_table);
  esp_zb_cluster_add_attr(
    _stats_cluster, AIRA_STATS_CLUSTER_ID, AIRA_ATTR_CO2_PPM, ESP_ZB_ZCL_ATTR_TYPE_U16, access, &_attr_co2_ppm);
  esp_zb_cluster_add_attr(
    _stats_cluster, AIRA_STATS_CLUSTER_ID, AIRA_ATTR_TEMPERATURE_CENTI, ESP_ZB_ZCL_ATTR_TYPE_S16, access,
    &_attr_temperature_centi);
  esp_zb_cluster_add_attr(
    _stats_cluster, AIRA_STATS_CLUSTER_ID, AIRA_ATTR_HUMIDITY_CENTI, ESP_ZB_ZCL_ATTR_TYPE_U16, access, &_attr_humidity_centi);

  esp_zb_cluster_list_add_custom_cluster(_cluster_list, _stats_cluster, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
}

void ZigbeeRangeExtenderStats::addMeasurementClusters() {
  int16_t tempMin = -4000;
  int16_t tempMax = 12500;
  int16_t tempValue = (int16_t)0x8000;
  esp_zb_attribute_list_t *tempCluster = esp_zb_zcl_attr_list_create(ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT);
  esp_zb_temperature_meas_cluster_add_attr(tempCluster, ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_MIN_VALUE_ID, &tempMin);
  esp_zb_temperature_meas_cluster_add_attr(tempCluster, ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_MAX_VALUE_ID, &tempMax);
  esp_zb_temperature_meas_cluster_add_attr(tempCluster, ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_VALUE_ID, &tempValue);
  esp_zb_cluster_list_add_temperature_meas_cluster(_cluster_list, tempCluster, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);

  uint16_t humMin = 0;
  uint16_t humMax = 10000;
  uint16_t humValue = 0xFFFF;
  esp_zb_attribute_list_t *humCluster = esp_zb_zcl_attr_list_create(ESP_ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT);
  esp_zb_humidity_meas_cluster_add_attr(humCluster, ESP_ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_MIN_VALUE_ID, &humMin);
  esp_zb_humidity_meas_cluster_add_attr(humCluster, ESP_ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_MAX_VALUE_ID, &humMax);
  esp_zb_humidity_meas_cluster_add_attr(humCluster, ESP_ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_VALUE_ID, &humValue);
  esp_zb_cluster_list_add_humidity_meas_cluster(_cluster_list, humCluster, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);

  esp_zb_carbon_dioxide_measurement_cluster_cfg_t co2Cfg = {
    .measured_value = 0.0f,
    .min_measured_value = 0.0f,
    .max_measured_value = 5000.0f / 1000000.0f,
  };
  esp_zb_cluster_list_add_carbon_dioxide_measurement_cluster(
    _cluster_list, esp_zb_carbon_dioxide_measurement_cluster_create(&co2Cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
}

void ZigbeeRangeExtenderStats::addLinkStatsClusters() {
  esp_zb_analog_input_cluster_cfg_t aiCfg = {.out_of_service = false, .present_value = 0, .status_flags = 0};
  esp_zb_attribute_list_t *aiCluster = esp_zb_analog_input_cluster_create(&aiCfg);
  esp_zb_analog_input_cluster_add_attr(aiCluster, ESP_ZB_ZCL_ATTR_ANALOG_INPUT_DESCRIPTION_ID, _ai_description);
  esp_zb_cluster_list_add_analog_input_cluster(_cluster_list, aiCluster, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);

  esp_zb_analog_output_cluster_cfg_t aoCfg = {.out_of_service = false, .present_value = 255, .status_flags = 0};
  esp_zb_cluster_list_add_analog_output_cluster(
    _cluster_list, esp_zb_analog_output_cluster_create(&aoCfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);

  esp_zb_multistate_input_cluster_cfg_t miCfg = {
    .number_of_states = 256, .out_of_service = false, .present_value = 255, .status_flags = 0};
  esp_zb_cluster_list_add_multistate_input_cluster(
    _cluster_list, esp_zb_multistate_input_cluster_create(&miCfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);

  esp_zb_multistate_output_cluster_cfg_t moCfg = {
    .number_of_states = 256, .out_of_service = false, .present_value = 127, .status_flags = 0};
  esp_zb_cluster_list_add_multistate_output_cluster(
    _cluster_list, esp_zb_multistate_output_cluster_create(&moCfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
}

static void bindCb(esp_zb_zdp_status_t status, void *) {
  ESP_LOGI(STATS_TAG, "bind coordinator status=0x%02x", status);
}

static bool getParentIeee(esp_zb_ieee_addr_t out) {
  if (!airaZbLock(STATS_TAG, "getParentIeee")) {
    return false;
  }
  esp_zb_nwk_info_iterator_t it = ESP_ZB_NWK_INFO_ITERATOR_INIT;
  esp_zb_nwk_neighbor_info_t nbr;
  while (esp_zb_nwk_get_next_neighbor(&it, &nbr) == ESP_OK) {
    if (nbr.relationship == ESP_ZB_NWK_RELATIONSHIP_PARENT) {
      memcpy(out, nbr.ieee_addr, sizeof(esp_zb_ieee_addr_t));
      airaZbUnlock();
      return true;
    }
  }
  const esp_err_t coord = esp_zb_ieee_address_by_short(0, (uint8_t *)out);
  airaZbUnlock();
  return coord == ESP_OK;
}

static void bindClusterToCoordinator(uint8_t endpoint, uint16_t clusterId, const esp_zb_ieee_addr_t coordIeee) {
  esp_zb_zdo_bind_req_param_t bindReq = {};
  esp_zb_get_long_address(bindReq.src_address);
  bindReq.src_endp = endpoint;
  bindReq.cluster_id = clusterId;
  bindReq.dst_addr_mode = ESP_ZB_ZDO_BIND_DST_ADDR_MODE_64_BIT_EXTENDED;
  memcpy(bindReq.dst_address_u.addr_long, coordIeee, sizeof(esp_zb_ieee_addr_t));
  bindReq.dst_endp = 1;
  bindReq.req_dst_addr = 0x0000;
  esp_zb_zdo_device_bind_req(&bindReq, bindCb, nullptr);
}

static void bindReportingToCoordinator(uint8_t endpoint, const esp_zb_ieee_addr_t coordIeee) {
  const uint16_t clusters[] = {
    ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT, ESP_ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT,
    ESP_ZB_ZCL_CLUSTER_ID_CARBON_DIOXIDE_MEASUREMENT, ESP_ZB_ZCL_CLUSTER_ID_ANALOG_INPUT,
    ESP_ZB_ZCL_CLUSTER_ID_ANALOG_OUTPUT, ESP_ZB_ZCL_CLUSTER_ID_MULTI_INPUT, ESP_ZB_ZCL_CLUSTER_ID_MULTI_OUTPUT,
    AIRA_STATS_CLUSTER_ID,
  };
  for (size_t i = 0; i < sizeof(clusters) / sizeof(clusters[0]); i++) {
    bindClusterToCoordinator(endpoint, clusters[i], coordIeee);
  }
}

bool ZigbeeRangeExtenderStats::setupLinkReporting() {
  const uint16_t minSec = kLinkReportMinSec;
  const uint16_t maxSec = kLinkReportMaxSec;

  auto addFloatReporting = [&](uint16_t clusterId, uint16_t attrId) {
    esp_zb_zcl_reporting_info_t info = {};
    info.direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV;
    info.ep = _endpoint;
    info.cluster_id = clusterId;
    info.cluster_role = ESP_ZB_ZCL_CLUSTER_SERVER_ROLE;
    info.attr_id = attrId;
    info.manuf_code = ESP_ZB_ZCL_ATTR_NON_MANUFACTURER_SPECIFIC;
    setReportDstCoordinator(&info);
    info.u.send_info.min_interval = minSec;
    info.u.send_info.max_interval = maxSec;
    info.u.send_info.def_min_interval = minSec;
    info.u.send_info.def_max_interval = maxSec;
    info.u.send_info.delta.f32 = 1.0f;
    esp_zb_zcl_update_reporting_info(&info);
  };

  if (!airaZbLock(STATS_TAG, "setupLinkReporting")) {
    return false;
  }
  addFloatReporting(ESP_ZB_ZCL_CLUSTER_ID_ANALOG_INPUT, ESP_ZB_ZCL_ATTR_ANALOG_INPUT_PRESENT_VALUE_ID);
  addFloatReporting(ESP_ZB_ZCL_CLUSTER_ID_ANALOG_OUTPUT, ESP_ZB_ZCL_ATTR_ANALOG_OUTPUT_PRESENT_VALUE_ID);
  addFloatReporting(ESP_ZB_ZCL_CLUSTER_ID_MULTI_INPUT, ESP_ZB_ZCL_ATTR_MULTI_INPUT_PRESENT_VALUE_ID);
  addFloatReporting(ESP_ZB_ZCL_CLUSTER_ID_MULTI_OUTPUT, ESP_ZB_ZCL_ATTR_MULTI_OUTPUT_PRESENT_VALUE_ID);
  airaZbUnlock();
  return true;
}

void ZigbeeRangeExtenderStats::publishLinkStats(const NeighborStats *stats) {
  if (stats == nullptr) {
    return;
  }

  _ai_child_count = (float)stats->childCount;
  _ao_neighbor_lqi = stats->worstNeighborLqi < 255 ? (float)stats->worstNeighborLqi : 255.0f;
  _mi_child_lqi = stats->childCount > 0 ? (float)stats->worstChildLqi : 255.0f;
  _mo_child_rssi = stats->childCount > 0 ? (float)(stats->worstChildRssi + 128) : 127.0f;

  size_t tableLen = strnlen(stats->childrenTable, AIRA_CHILDREN_TABLE_MAX);
  if (tableLen > AIRA_CHILDREN_TABLE_MAX) {
    tableLen = AIRA_CHILDREN_TABLE_MAX;
  }
  _ai_description[0] = (uint8_t)tableLen;
  if (tableLen > 0) {
    memcpy(&_ai_description[1], stats->childrenTable, tableLen);
  } else {
    _ai_description[1] = 0;
  }

  if (!airaZbLock(STATS_TAG, "publishLinkStats")) {
    return;
  }
  esp_zb_zcl_set_attribute_val(
    _endpoint, ESP_ZB_ZCL_CLUSTER_ID_ANALOG_INPUT, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, ESP_ZB_ZCL_ATTR_ANALOG_INPUT_PRESENT_VALUE_ID,
    &_ai_child_count, false);
  esp_zb_zcl_set_attribute_val(
    _endpoint, ESP_ZB_ZCL_CLUSTER_ID_ANALOG_INPUT, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, ESP_ZB_ZCL_ATTR_ANALOG_INPUT_DESCRIPTION_ID,
    _ai_description, false);
  esp_zb_zcl_set_attribute_val(
    _endpoint, ESP_ZB_ZCL_CLUSTER_ID_ANALOG_OUTPUT, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, ESP_ZB_ZCL_ATTR_ANALOG_OUTPUT_PRESENT_VALUE_ID,
    &_ao_neighbor_lqi, false);
  esp_zb_zcl_set_attribute_val(
    _endpoint, ESP_ZB_ZCL_CLUSTER_ID_MULTI_INPUT, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, ESP_ZB_ZCL_ATTR_MULTI_INPUT_PRESENT_VALUE_ID, &_mi_child_lqi,
    false);
  esp_zb_zcl_set_attribute_val(
    _endpoint, ESP_ZB_ZCL_CLUSTER_ID_MULTI_OUTPUT, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, ESP_ZB_ZCL_ATTR_MULTI_OUTPUT_PRESENT_VALUE_ID,
    &_mo_child_rssi, false);
  airaZbUnlock();

  /* Attributes updated; bound reporting + Z2M poll — no manual report flood (ESP_ERR_NO_MEM). */
}

bool ZigbeeRangeExtenderStats::onZigbeeStarted() {
  if (_reporting_configured) {
    return true;
  }
  esp_zb_ieee_addr_t parent = {};
  if (!getParentIeee(parent)) {
    ESP_LOGW(STATS_TAG, "defer stats init: parent IEEE not ready");
    return false;
  }
  if (!_binds_requested) {
    bindReportingToCoordinator(_endpoint, parent);
    _binds_requested = true;
  }
  if (!setupStandardReporting()) {
    ESP_LOGW(STATS_TAG, "defer stats init: standard reporting failed");
    return false;
  }
  /* Link stats — по опросу из Z2M (converter poll), без reporting:
     записи reporting на служебные кластеры роняют ZBOSS. */
  _reporting_configured = true;
  ESP_LOGI(STATS_TAG, "bind + reporting (std + link) to coordinator configured");
  return true;
}

void ZigbeeRangeExtenderStats::onNetworkLost() {
  _reporting_configured = false;
  _binds_requested = false;
  _boot_reports_sent = false;
  ESP_LOGW(STATS_TAG, "network lost — re-bind on reconnect");
}

void ZigbeeRangeExtenderStats::reportAttrToCoordinator(uint16_t clusterId, uint16_t attrId) {
  esp_zb_zcl_report_attr_cmd_t cmd = {};
  cmd.zcl_basic_cmd.dst_addr_u.addr_short = 0x0000;
  cmd.zcl_basic_cmd.dst_endpoint = 1;
  cmd.zcl_basic_cmd.src_endpoint = _endpoint;
  cmd.address_mode = ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT;
  cmd.clusterID = clusterId;
  cmd.attributeID = attrId;
  cmd.manuf_specific = 0;
  cmd.direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_CLI;
  cmd.dis_default_resp = 1;
  esp_zb_zcl_report_attr_cmd_req(&cmd);
}

void ZigbeeRangeExtenderStats::tryPushBootReports(bool scdValid) {
  if (_boot_reports_sent || !_reporting_configured || !scdValid) {
    return;
  }
  if (!airaZbLock(STATS_TAG, "bootReports")) {
    return;
  }
  reportAttrToCoordinator(ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT, ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_VALUE_ID);
  reportAttrToCoordinator(ESP_ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT, ESP_ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_VALUE_ID);
  reportAttrToCoordinator(
    ESP_ZB_ZCL_CLUSTER_ID_CARBON_DIOXIDE_MEASUREMENT, ESP_ZB_ZCL_ATTR_CARBON_DIOXIDE_MEASUREMENT_MEASURED_VALUE_ID);
  airaZbUnlock();
  _boot_reports_sent = true;
  ESP_LOGI(STATS_TAG, "boot sensor reports → coordinator");
}

void ZigbeeRangeExtenderStats::publishMeasurements(const NeighborStats *stats) {
  if (stats == nullptr) {
    return;
  }

  int16_t tempZb = stats->scd4xValid ? stats->temperatureCenti : (int16_t)0x8000;
  uint16_t humZb = stats->scd4xValid ? stats->humidityCenti : 0xFFFF;
  float co2Zb = stats->scd4xValid ? ((float)stats->co2Ppm / 1000000.0f) : 0.0f;

  if (stats->scd4xValid) {
    if (!airaZbLock(STATS_TAG, "publishMeasurements")) {
      return;
    }
    esp_zb_zcl_set_attribute_val(
      _endpoint, ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_VALUE_ID, &tempZb,
      false);
    esp_zb_zcl_set_attribute_val(
      _endpoint, ESP_ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
      ESP_ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_VALUE_ID, &humZb, false);
    esp_zb_zcl_set_attribute_val(
      _endpoint, ESP_ZB_ZCL_CLUSTER_ID_CARBON_DIOXIDE_MEASUREMENT, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
      ESP_ZB_ZCL_ATTR_CARBON_DIOXIDE_MEASUREMENT_MEASURED_VALUE_ID, &co2Zb, false);
    airaZbUnlock();
  } else {
    if (!airaZbLock(STATS_TAG, "publishMeasurements")) {
      return;
    }
    esp_zb_zcl_set_attribute_val(
      _endpoint, ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_VALUE_ID,
      &tempZb, false);
    esp_zb_zcl_set_attribute_val(
      _endpoint, ESP_ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
      ESP_ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_VALUE_ID, &humZb, false);
    airaZbUnlock();
  }

  publishLinkStats(stats);
}

bool ZigbeeRangeExtenderStats::setupStandardReporting() {
  const uint16_t minSec = kSensorReportMinSec;
  const uint16_t maxSec = kSensorReportMaxSec;

  if (!airaZbLock(STATS_TAG, "setupStandardReporting")) {
    return false;
  }

  esp_zb_zcl_reporting_info_t tempInfo = {};
  tempInfo.direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV;
  tempInfo.ep = _endpoint;
  tempInfo.cluster_id = ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT;
  tempInfo.cluster_role = ESP_ZB_ZCL_CLUSTER_SERVER_ROLE;
  tempInfo.attr_id = ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_VALUE_ID;
  tempInfo.manuf_code = ESP_ZB_ZCL_ATTR_NON_MANUFACTURER_SPECIFIC;
  setReportDstCoordinator(&tempInfo);
  tempInfo.u.send_info.min_interval = minSec;
  tempInfo.u.send_info.max_interval = maxSec;
  tempInfo.u.send_info.def_min_interval = minSec;
  tempInfo.u.send_info.def_max_interval = maxSec;
  tempInfo.u.send_info.delta.s16 = 50;
  esp_zb_zcl_update_reporting_info(&tempInfo);

  esp_zb_zcl_reporting_info_t humInfo = {};
  humInfo.direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV;
  humInfo.ep = _endpoint;
  humInfo.cluster_id = ESP_ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT;
  humInfo.cluster_role = ESP_ZB_ZCL_CLUSTER_SERVER_ROLE;
  humInfo.attr_id = ESP_ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_VALUE_ID;
  humInfo.manuf_code = ESP_ZB_ZCL_ATTR_NON_MANUFACTURER_SPECIFIC;
  setReportDstCoordinator(&humInfo);
  humInfo.u.send_info.min_interval = minSec;
  humInfo.u.send_info.max_interval = maxSec;
  humInfo.u.send_info.def_min_interval = minSec;
  humInfo.u.send_info.def_max_interval = maxSec;
  humInfo.u.send_info.delta.u16 = 100;
  esp_zb_zcl_update_reporting_info(&humInfo);

  esp_zb_zcl_reporting_info_t co2Info = {};
  co2Info.direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV;
  co2Info.ep = _endpoint;
  co2Info.cluster_id = ESP_ZB_ZCL_CLUSTER_ID_CARBON_DIOXIDE_MEASUREMENT;
  co2Info.cluster_role = ESP_ZB_ZCL_CLUSTER_SERVER_ROLE;
  co2Info.attr_id = ESP_ZB_ZCL_ATTR_CARBON_DIOXIDE_MEASUREMENT_MEASURED_VALUE_ID;
  co2Info.manuf_code = ESP_ZB_ZCL_ATTR_NON_MANUFACTURER_SPECIFIC;
  setReportDstCoordinator(&co2Info);
  co2Info.u.send_info.min_interval = minSec;
  co2Info.u.send_info.max_interval = maxSec;
  co2Info.u.send_info.def_min_interval = minSec;
  co2Info.u.send_info.def_max_interval = maxSec;
  co2Info.u.send_info.delta.f32 = 0.00005f;
  esp_zb_zcl_update_reporting_info(&co2Info);
  airaZbUnlock();
  return true;
}

bool ZigbeeRangeExtenderStats::collectNeighborStats(NeighborStats *out) {
  if (out == nullptr) {
    return false;
  }

  out->childCount = 0;
  out->worstChildLqi = 255;
  out->worstChildRssi = 127;
  out->worstNeighborLqi = 255;
  out->worstNeighborRssi = 127;
  out->childrenTable[0] = '\0';
  out->co2Ppm = 0;
  out->temperatureCenti = AIRA_INVALID_TEMP_CENTI;
  out->humidityCenti = AIRA_INVALID_HUMIDITY_CENTI;
  out->scd4xValid = false;

  char *table = out->childrenTable;
  size_t tableLen = 0;

  esp_zb_nwk_info_iterator_t it = ESP_ZB_NWK_INFO_ITERATOR_INIT;
  esp_zb_nwk_neighbor_info_t nbr;
  uint8_t nbrTotal = 0;

  if (!airaZbLock(STATS_TAG, "collectNeighborStats")) {
    return false;
  }
  while (esp_zb_nwk_get_next_neighbor(&it, &nbr) == ESP_OK) {
    nbrTotal++;
    if (nbr.relationship == ESP_ZB_NWK_RELATIONSHIP_PREVIOUS_CHILD) {
      continue;
    }

    if (nbr.lqi < out->worstNeighborLqi) {
      out->worstNeighborLqi = nbr.lqi;
      out->worstNeighborRssi = nbr.rssi;
    }

    if (nbr.relationship == ESP_ZB_NWK_RELATIONSHIP_PARENT) {
      continue;
    }

    if (!isActiveChild(nbr.relationship)) {
      continue;
    }

    out->childCount++;
    if (nbr.lqi < out->worstChildLqi) {
      out->worstChildLqi = nbr.lqi;
      out->worstChildRssi = nbr.rssi;
    }

    if (tableLen + 40 < AIRA_CHILDREN_TABLE_MAX) {
      char ieeeHex[17];
      formatIeeeHex(nbr.ieee_addr, ieeeHex, sizeof(ieeeHex));
      int written = snprintf(
        table + tableLen, AIRA_CHILDREN_TABLE_MAX - tableLen, "%s0x%04X:%s:%u:%d", tableLen ? ";" : "", nbr.short_addr, ieeeHex, nbr.lqi,
        (int)nbr.rssi
      );
      if (written > 0) {
        tableLen += (size_t)written;
      }
    }
  }
  airaZbUnlock();

  ESP_LOGI(
    STATS_TAG, "neighbors=%u children=%u nbr_lqi_min=%u child_lqi_min=%u table_len=%u", nbrTotal, out->childCount,
    out->worstNeighborLqi < 255 ? out->worstNeighborLqi : 0, out->childCount > 0 ? out->worstChildLqi : 0,
    (unsigned)strnlen(out->childrenTable, AIRA_CHILDREN_TABLE_MAX)
  );

  return true;
}

bool ZigbeeRangeExtenderStats::updateStatsAttributes(const NeighborStats *stats) {
  if (stats == nullptr) {
    return false;
  }

  _attr_children_count = stats->childCount;
  _attr_worst_child_lqi = stats->childCount > 0 ? stats->worstChildLqi : 255;
  _attr_worst_child_rssi = stats->childCount > 0 ? stats->worstChildRssi : 127;
  _attr_worst_neighbor_lqi = stats->worstNeighborLqi < 255 ? stats->worstNeighborLqi : 255;
  _attr_worst_neighbor_rssi = stats->worstNeighborRssi < 127 ? stats->worstNeighborRssi : 127;

  size_t tableLen = strnlen(stats->childrenTable, AIRA_CHILDREN_TABLE_MAX);
  if (tableLen > AIRA_CHILDREN_TABLE_MAX) {
    tableLen = AIRA_CHILDREN_TABLE_MAX;
  }
  _attr_children_table[0] = (uint8_t)tableLen;
  if (tableLen > 0) {
    memcpy(&_attr_children_table[1], stats->childrenTable, tableLen);
  } else {
    _attr_children_table[1] = 0;
  }

  if (stats->scd4xValid) {
    _attr_co2_ppm = stats->co2Ppm;
    _attr_temperature_centi = stats->temperatureCenti;
    _attr_humidity_centi = stats->humidityCenti;
  }

  if (!_reporting_configured) {
    return true;
  }

  if (!airaZbLock(STATS_TAG, "updateStatsAttributes")) {
    return false;
  }
  setStatsAttr(AIRA_ATTR_DIRECT_CHILDREN, &_attr_children_count);
  setStatsAttr(AIRA_ATTR_WORST_CHILD_LQI, &_attr_worst_child_lqi);
  setStatsAttr(AIRA_ATTR_WORST_CHILD_RSSI, &_attr_worst_child_rssi);
  setStatsAttr(AIRA_ATTR_WORST_NEIGHBOR_LQI, &_attr_worst_neighbor_lqi);
  setStatsAttr(AIRA_ATTR_WORST_NEIGHBOR_RSSI, &_attr_worst_neighbor_rssi);
  setStatsAttr(AIRA_ATTR_CHILDREN_TABLE, _attr_children_table);
  if (stats->scd4xValid) {
    setStatsAttr(AIRA_ATTR_CO2_PPM, &_attr_co2_ppm);
    setStatsAttr(AIRA_ATTR_TEMPERATURE_CENTI, &_attr_temperature_centi);
    setStatsAttr(AIRA_ATTR_HUMIDITY_CENTI, &_attr_humidity_centi);
  }
  airaZbUnlock();

  publishMeasurements(stats);
  tryPushBootReports(stats->scd4xValid);
  return true;
}

#endif  // CONFIG_ZB_ENABLED

#endif  // AIRA_CHILD_STATS
