# Пакет для официального добавления в Zigbee2MQTT

## Статус: отклонено мейнтейнером (DIY)

PR закрыты 2026-12-28 без мерджа, комментарий Koenkk:

> Since this is a new DiY device, its better that this stays as an external converter

| PR | Итог |
|---|---|
| [zigbee-herdsman-converters#14296](https://github.com/Koenkk/zigbee-herdsman-converters/pull/14296) | **closed** (CI был зелёный: ci/autofix/device-picture-check ✅) |
| [zigbee2mqtt.io#5853](https://github.com/Koenkk/zigbee2mqtt.io/pull/5853) | **closed** (картинка не нужна без устройства в каталоге) |

Вывод: официальный каталог Z2M рассчитан на серийные устройства, самодельные платы в него не
принимают. Рабочий путь для этого проекта — **внешний конвертер** `co2_sensor.mjs`
(и иконка через `device_icons` / URL в настройках устройства).

Файлы оставлены как заготовка: если когда-нибудь появится серийная версия платы, PR можно
переоткрыть с тем же `aira.ts` — под текущий ZHC он уже приведён (см. ниже).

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
