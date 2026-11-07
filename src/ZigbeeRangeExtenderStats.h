#pragma once

#if AIRA_CHILD_STATS

#include "Zigbee.h"
#include "nwk/esp_zigbee_nwk.h"

#if CONFIG_ZB_ENABLED

#define AIRA_STATS_CLUSTER_ID 0xff00
#define AIRA_MANUF_CODE 0x131b

#define AIRA_ATTR_DIRECT_CHILDREN     0x0000
#define AIRA_ATTR_WORST_CHILD_LQI     0x0001
#define AIRA_ATTR_WORST_CHILD_RSSI    0x0002
#define AIRA_ATTR_WORST_NEIGHBOR_LQI   0x0003
#define AIRA_ATTR_WORST_NEIGHBOR_RSSI  0x0004
#define AIRA_ATTR_CHILDREN_TABLE      0x0005
#define AIRA_ATTR_CO2_PPM             0x0006
#define AIRA_ATTR_TEMPERATURE_CENTI   0x0007
#define AIRA_ATTR_HUMIDITY_CENTI      0x0008

#define AIRA_CHILDREN_TABLE_MAX 180
#define AIRA_INVALID_TEMP_CENTI 0x7fff
#define AIRA_INVALID_HUMIDITY_CENTI 0xffff

struct NeighborStats {
  uint8_t childCount;
  uint8_t worstChildLqi;
  int8_t worstChildRssi;
  uint8_t worstNeighborLqi;
  int8_t worstNeighborRssi;
  char childrenTable[AIRA_CHILDREN_TABLE_MAX + 1];
  uint16_t co2Ppm;
  int16_t temperatureCenti;
  uint16_t humidityCenti;
  bool scd4xValid;
};

class ZigbeeRangeExtenderStats : public ZigbeeRangeExtender {
public:
  explicit ZigbeeRangeExtenderStats(uint8_t endpoint);

  bool collectNeighborStats(NeighborStats *out);
  bool updateStatsAttributes(const NeighborStats *stats);
  bool onZigbeeStarted();
  void onNetworkLost();
  bool isStatsReportingReady() const { return _reporting_configured; }
  /** Однократные unicast report на координатор после bind (быстрый state в HA). */
  void tryPushBootReports(bool scdValid);

protected:
  void reportAttrToCoordinator(uint16_t clusterId, uint16_t attrId);

private:
  void addStatsCluster();
  void addLinkStatsClusters();
  void addMeasurementClusters();
  void publishLinkStats(const NeighborStats *stats);
  bool setupLinkReporting();
  bool setupStandardReporting();
  void setStatsAttr(uint16_t attrId, void *value);
  void publishMeasurements(const NeighborStats *stats);
  bool _reporting_configured;
  bool _binds_requested;
  bool _boot_reports_sent;

  esp_zb_attribute_list_t *_stats_cluster;
  uint8_t _attr_children_count;
  uint8_t _attr_worst_child_lqi;
  int8_t _attr_worst_child_rssi;
  uint8_t _attr_worst_neighbor_lqi;
  int8_t _attr_worst_neighbor_rssi;
  uint8_t _attr_children_table[AIRA_CHILDREN_TABLE_MAX + 2];
  uint16_t _attr_co2_ppm;
  int16_t _attr_temperature_centi;
  uint16_t _attr_humidity_centi;

  float _ai_child_count;
  float _ao_neighbor_lqi;
  float _mi_child_lqi;
  float _mo_child_rssi;
  uint8_t _ai_description[AIRA_CHILDREN_TABLE_MAX + 2];
};

#endif  // CONFIG_ZB_ENABLED

#endif  // AIRA_CHILD_STATS
