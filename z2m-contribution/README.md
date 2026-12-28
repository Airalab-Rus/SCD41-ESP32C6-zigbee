# Пакет для официального добавления в Zigbee2MQTT

## Статус: PR открыты, CI зелёный

| PR | Что | Статус |
|---|---|---|
| [zigbee-herdsman-converters#14296](https://github.com/Koenkk/zigbee-herdsman-converters/pull/14296) | `src/devices/aira.ts` + регистрация в `src/devices/index.ts` | open, **ci/autofix/pr-title — success**, mergeable_state: clean |
| [zigbee2mqtt.io#5853](https://github.com/Koenkk/zigbee2mqtt.io/pull/5853) | `public/images/devices/AIRA-CO2-Sensor.png` | open, mergeable: clean |

Что пришлось поправить под текущий ZHC (по логам CI):

- `export const definitions` (именованный экспорт), а не `export default`;
- файл обязан быть зарегистрирован в `src/devices/index.ts` (тест «all definitions are imported»);
- `onEvent` теперь принимает `event` (`event.type`, `event.data.device`), а не `(type, data, device)`;
- `ota: true` вместо `{manufacturerCode, imageType}` — образы берутся из OTA-индекса;
- без `any`: biome падает на `noExplicitAny`, чтение кластеров — литеральными вызовами;
- `icon` в определении больше не существует (картинка — только через zigbee2mqtt.io/`device_icons`).

## Состав

| Файл | Куда кладётся |
|---|---|
| `aira.ts` | `zigbee-herdsman-converters/src/devices/aira.ts` |
| `AIRA-CO2-Sensor.png` | `zigbee2mqtt.io/public/images/devices/AIRA-CO2-Sensor.png` |

Модель в официальном определении — **`AIRA-CO2-Sensor`** (латиница, без пробелов и `₂`),
`vendor: 'AIRA'`. `fingerprint`/`zigbeeModel` по-прежнему матчат реальный `modelID = CO₂ sensor`,
поэтому прошивку менять не нужно.

## PR №1 — определение устройства

1. Форк: <https://github.com/Koenkk/zigbee-herdsman-converters/fork>
2. В форке добавить файл `src/devices/aira.ts` (содержимое — из этой папки).
3. Commit → **Propose changes** → **Create pull request**.

Заголовок:

```
Add AIRA CO2 sensor (SCD41) with Zigbee router stats
```

Текст:

```
Adds support for the AIRA CO2 sensor — a Zigbee router (ESP32-C6) with a Sensirion SCD41.

- standard clusters: msCO2, msTemperature, msRelativeHumidity
- custom cluster 0xFF00 (read-only): co2_ppm, temperature_centi, humidity_centi and link stats
- diagnostics: child_count, child_lqi_min, child_rssi_min, neighbor_lqi_min, children_table
- OTA (manufacturerCode 0x131b, imageType 0x0001); reporting/bind are done by the firmware
- configure is a no-op on purpose: the firmware binds to 0x0000:1 itself

Tested with Zigbee2MQTT 1.40/2.x and Home Assistant. Firmware and docs:
https://github.com/Airalab-Rus/SCD41-ESP32C6-zigbee
```

## PR №2 — картинка устройства

1. Форк: <https://github.com/Koenkk/zigbee2mqtt.io/fork>
2. Добавить `public/images/devices/AIRA-CO2-Sensor.png` (512×512, прозрачный фон).
3. PR с заголовком:

```
Device image for AIRA-CO2-Sensor
```

Текст:

```
Adds the device image for the AIRA CO2 sensor (zigbee-herdsman-converters PR: <ссылка на PR №1>).
PNG 512x512, transparent background.
```

## Что будет после мерджа

- устройство появится на <https://www.zigbee2mqtt.io/supported-devices/> с картинкой;
- картинку Z2M будет отдавать сам (локальный `device_icons` и `icon:` в конвертере станут не нужны);
- внешний конвертер `zigbee2mqtt/external_converters/co2_sensor.mjs` можно оставить для тестов
  (внешний конвертер имеет приоритет над встроенным).

## Риски

- Каталог ориентирован на устройства, которые можно купить/воспроизвести: **DIY-устройства
  иногда отклоняют**. Если откажут — остаётся внешний конвертер + `icon:` (уже работает).
- Ревью занимает от дней до недель; мейнтейнеры могут попросить правки в `aira.ts`
  (импорты, стиль, отказ от `m.poll`).
