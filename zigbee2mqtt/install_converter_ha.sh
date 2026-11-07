#!/bin/bash
# Установка конвертера "CO₂ sensor" в external_converters (Z2M должен быть остановлен).
set -e
NAME="co2_sensor.mjs"
SRC="/config/zigbee2mqtt/converter_backup/$NAME"
if [ ! -s "$SRC" ]; then
  echo "ERROR: backup missing: $SRC"
  exit 1
fi
install_one() {
  local dir="$1/external_converters"
  mkdir -p "$dir"
  cp -f "$SRC" "$dir/$NAME"
  # чистим старые имена и битые файлы — иначе Z2M видит два определения
  rm -f "$dir/co2_sensor.mjs" "$dir/co2_sensor.mjs" \
        "$dir/aira_bird.js" "$dir/co2_sensor.js" \
        "$dir/aira_test_load.mjs" "$dir"/*.invalid 2>/dev/null || true
  chmod 644 "$dir/$NAME"
  echo "OK $(wc -c < "$dir/$NAME") bytes -> $dir/$NAME"
}
install_one /config/zigbee2mqtt
for base in /addon_configs/*/zigbee2mqtt /addon_configs/*; do
  [ -f "$base/configuration.yaml" ] || continue
  install_one "$base"
done
echo "Done. Start Z2M. Expect log: Loaded external converter '$NAME'"
