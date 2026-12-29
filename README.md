# SCD41 · ESP32-C6 · Zigbee

![PlatformIO](https://img.shields.io/badge/PlatformIO-6.x-FF7F00?logo=platformio&logoColor=white)
![ESP32-C6](https://img.shields.io/badge/MCU-ESP32--C6-red)
![Zigbee](https://img.shields.io/badge/Zigbee-3.0%20router-EA5A1E)
![Home Assistant](https://img.shields.io/badge/Home%20Assistant-Zigbee2MQTT-41BDF5?logo=homeassistant&logoColor=white)
![Firmware](https://img.shields.io/badge/firmware-0x00010034-success)

<p align="center">
  <img src="homeassistant/device_icons/co2_sensor_512.png" alt="CO₂ sensor" width="200">
</p>

**CO₂-сенсор на ESP32-C6 с Zigbee-роутером и диагностикой mesh-связи.**
Датчик Sensirion **SCD41** (CO₂ 400–5000 ppm, температура, влажность) + работа роутером
(до 20 дочерних узлов) + статистика качества связи детей и соседей — всё через
**Zigbee2MQTT → Home Assistant**. Полностью локально, без облаков.

Прошивка: `0x00010034` · `modelID = CO₂ sensor` · `manufacturerName = AIRA`.

---

## Содержание

- [Возможности](#возможности)
- [Железо](#железо)
- [Схема подключения](#схема-подключения)
- [Сборка и прошивка](#сборка-и-прошивка)
- [Zigbee2MQTT](#zigbee2mqtt)
- [Home Assistant](#home-assistant)
- [Иконка устройства](#иконка-устройства)
- [OTA-обновление](#ota-обновление)
- [Диагностика](#диагностика)
- [Структура проекта](#структура-проекта)
- [Ограничения](#ограничения)

## Возможности

- **SCD41**: CO₂, температура, влажность — отчёты по стандартным ZCL-кластерам
  (`msCO2`, `msTemperature`, `msRelativeHumidity`).
- **Zigbee-роутер**: `max_children = 20`, автоматический steering, join-LQI не ограничен.
- **Child link stats**: число детей, худший LQI/RSSI ребёнка, худший LQI соседа,
  таблица детей (`short:ieee:lqi:rssi;…`) — видно в HA как диагностика.
- **OTA по Zigbee**: два слота, стандартный ZCL OTA-образ.
- **Factory reset** кнопкой BOOT (3 с); LED мигает только при ошибке датчика.
- Авто-восстановление I2C: 50 → 100 → 25 кГц, повторная инициализация при потере датчика.
- **Низкая нагрузка**: отчёты 60–120 с, статистика соседей 60 с, опрос из Z2M 120 с,
  чтение SCD41 раз в 30 с — чип не греется от вычислений.

## Железо

| Параметр | Значение |
|---|---|
| Плата | **ESP32-C6** (SuperMini / devkit), **4 МБ** flash, USB-Serial-JTAG |
| Датчик | **Sensirion SCD41** (I²C, адрес `0x62`, 3.3 В) |
| SCD41 SDA | **GPIO19** |
| SCD41 SCL | **GPIO20** |
| LED статуса | **GPIO15** (в норме погашен, мигает при ошибке датчика) |
| BOOT / factory reset | **GPIO9** (удержание 3 с) |
| Питание | USB 5 В или внешние 5 В → LDO платы |

Обвязка, подтяжки и BOM — [`HARDWARE_RU.txt`](HARDWARE_RU.txt), распиновка — [`PINS.txt`](PINS.txt).

## Схема подключения

```
        ESP32-C6                     SCD41
     ┌─────────────┐              ┌──────────┐
     │        3V3 ─┼──────────────┤ VCC      │
     │        GND ─┼──────────────┤ GND      │
     │   GPIO19 ───┼──────────────┤ SDA      │
     │   GPIO20 ───┼──────────────┤ SCL      │
     │   GPIO15 ───┼── LED        └──────────┘
     │    GPIO9 ───┼── BOOT
     └─────────────┘
```

Подтяжки 4.7 кОм на SDA/SCL к 3.3 В (на большинстве модулей SCD41 уже установлены),
провода короче 20 см.

## Сборка и прошивка

Требуется [PlatformIO Core](https://platformio.org) и Python 3.13.

```powershell
cd "путь\к\проекту"

py -3.13 -m platformio run                                 # сборка
py -3.13 -m platformio run -t upload --upload-port COM10    # прошивка
py -3.13 -m platformio device monitor --port COM10 --baud 115200
```

- Env: **`co2_sensor`** — `board = esp32-c6-devkitm-1`, таблица разделов
  [`partitions_4mb.csv`](partitions_4mb.csv) (два слота OTA + `zb_storage`).
- Прошивка **стирает flash** целиком (`scripts/erase_before_upload.py`).
  Сохранить привязку к сети: `$env:AIRA_SKIP_ERASE="1"` перед `upload`.
- После прошивки — **RESET** (BOOT не держать), иначе чип останется в загрузчике.
- Если путь к проекту содержит не-ASCII символы и линковщик не может открыть `firmware.map`:
  ```powershell
  $env:PLATFORMIO_BUILD_DIR="C:/pio-bld/co2_sensor"
  ```
- Ядро и платформа зафиксированы в `platformio.ini`
  (pioarduino platform 55.03.38 + arduino-esp32 3.3.7).
- Если PlatformIO Core падает на `littlefs`/`fatfs` (нет бинарных колёс под Python 3.14),
  создайте venv на **Python 3.11** с `platformio littlefs-python fatfs` и запускайте оттуда,
  задав `PLATFORMIO_CORE_DIR` в отдельную папку.

## Zigbee2MQTT

1. Скопировать конвертер:

   ```
   zigbee2mqtt/external_converters/co2_sensor.mjs → /config/zigbee2mqtt/external_converters/
   ```
2. Перезапустить Zigbee2MQTT (`Loaded external converter 'co2_sensor.mjs'`).
3. Включить **Permit join** и нажать на плате **BOOT 3 секунды** — устройство выйдет
   из сети и войдёт заново как `CO₂ sensor`.
4. Если менялась модель прошивки — **Re-interview** в Z2M.

Конвертер подхватывает устройство по `manufacturerName = AIRA` и `modelID = CO₂ sensor`
и добавляет сенсоры плюс диагностику link stats.

Подробнее: [`zigbee2mqtt/CONVERTERS_RU.txt`](zigbee2mqtt/CONVERTERS_RU.txt),
[`zigbee2mqtt/INSTALL_HA_RU.txt`](zigbee2mqtt/INSTALL_HA_RU.txt).

## Home Assistant

| Сущность | Кластер | Ед. | Что это |
|---|---|---|---|
| `temperature` | msTemperature | °C | температура |
| `humidity` | msRelativeHumidity | % | влажность |
| `co2` | msCO2 | ppm | концентрация CO₂ |
| `child_count` | genAnalogInput | — | прямые дочерние узлы роутера |
| `neighbor_lqi_min` | genAnalogOutput | LQI | худший LQI среди соседей |
| `child_lqi_min` | genMultistateInput | LQI | худший LQI среди детей |
| `child_rssi_min` | genMultistateOutput | дБм | RSSI ребёнка |
| `children_table` | genAnalogInput.description | — | `short:ieee:lqi:rssi;…` |

Плюс стандартный `linkquality` от Zigbee2MQTT (качество связи с координатором).

Кластер `0xFF00` отдаёт те же величины для прямого чтения:
`co2_ppm` (0x0006), `temperature_centi` (0x0007), `humidity_centi` (0x0008),
`direct_children` (0x0000), `worst_child_lqi` (0x0001), `worst_child_rssi` (0x0002),
`worst_neighbor_lqi` (0x0003), `worst_neighbor_rssi` (0x0004), `children_table` (0x0005).


### Иконка устройства

Изображения — в [`homeassistant/device_icons/`](homeassistant/device_icons/):

| Файл | Для чего |
|---|---|
| `co2_sensor_512.png` / `co2_sensor_transparent_512.png` | **основная иконка** (512×512, прозрачный фон) |
| `co2_sensor_dark_512.png` | белые глифы для тёмной темы |
| `z2m-contribution/AIRA-CO2-Sensor.png` | та же картинка (заготовка для официального каталога Z2M) |

**Иконка уже встроена в конвертер** — `icon:` с публичным URL, поэтому при использовании
`co2_sensor.mjs` картинка появляется в фронтенде Z2M без копирования файлов.

#### Если нужна локальная иконка (официальный способ Zigbee2MQTT)

По документации Z2M поле `icon` принимает либо путь **внутри папки `device_icons`**
(рядом с `configuration.yaml`), либо полный URL. Другие каталоги запрещены.

1. Скопировать файл на HA:
   `homeassistant/device_icons/co2_sensor_transparent_512.png`
   → `/config/zigbee2mqtt/device_icons/co2_sensor.png`
2. Указать иконку у устройства — любым из двух способов:
   - в `/config/zigbee2mqtt/configuration.yaml` (Z2M должен быть остановлен):

     ```yaml
     devices:
       '0x…':
         friendly_name: CO2 sensor
         icon: device_icons/co2_sensor.png
     ```
   - или в веб-интерфейсе Z2M: устройство → **Settings** → поле **Icon** →
     `device_icons/co2_sensor.png` → **Submit**.
3. Перезапустить Zigbee2MQTT — картинка появится в списке устройств Z2M.

#### Home Assistant

Иконка Z2M отображается в его фронтенде. В самом Home Assistant картинку можно задать
независимо: положить файл в `/config/www/co2_sensor.png` и указать
`entity_picture: /local/co2_sensor.png` в `customize.yaml` для нужной сущности
(или загрузить изображение устройства в настройках устройства, если версия HA это умеет).

## OTA-обновление

```powershell
py -3.13 scripts/make_ota.py     # → zigbee2mqtt/ota/co2-sensor-0x00010034.ota
```

Образ: ZCL OTA, `fileId = 0x0BEEF11E`, `manufacturerCode = 0x131b`, `imageType = 0x0001`,
`fileVersion = 0x00010034`. Заливка — через Z2M (OTA → Update) или MQTT
`zigbee2mqtt/bridge/request/device/ota_update/update`.
Инструкция: [`zigbee2mqtt/OTA_RU.txt`](zigbee2mqtt/OTA_RU.txt).

## Диагностика

| Симптом | Причина | Решение |
|---|---|---|
| `-327.68 °C / 655.35 % / 0 ppm` в HA, LED мигает | SCD41 не отвечает (ZCL-маркеры «нет данных») | проверить SDA=19, SCL=20, 3.3 В, подтяжки; в логе должно быть `I2C device found at 0x62` |
| В COM-порту нет ни строки | чип в загрузчике (BOOT/GPIO9 притянут) | отпустить BOOT, нажать RESET |
| `partition … exceeds flash chip size` | таблица разделов на 8 МБ на 4-МБ плате | используется `partitions_4mb.csv` |
| Устройство в сети, но его нет в HA | запись удалена в Z2M, устройство входит по старым ключам | Permit join + factory reset (BOOT 3 с) |
| `Guru Meditation … zb_zcl_get_next_reporting_info` | reporting на кастомный кластер (`0xFF00`) | прошивка `0x00010034+` |

Проверка контракта «прошивка ↔ конвертер ↔ документация» без устройства:

```powershell
py -3.13 scripts/check_contract.py
```

## Структура проекта

```
platformio.ini                  — сборка (env co2_sensor)
partitions_4mb.csv              — таблица разделов (2 × OTA, zb_storage, zb_fct)
sdkconfig.defaults              — настройки ESP-IDF

src/main.cpp                    — цикл: SCD41 → ZCL, статистика соседей, OTA, factory reset
src/ZigbeeRangeExtenderStats.*  — Zigbee-роутер, кластер 0xFF00, bind/reporting
src/Scd4xSensor.*               — драйвер SCD41 (I²C, авто-reinit)
src/AiraFirmware.h              — версия прошивки и OTA-параметры
src/AiraZigbeeLock.h            — мьютекс доступа к Zigbee-стеку

scripts/make_ota.py             — упаковка firmware.bin в ZCL OTA-образ
scripts/check_contract.py       — аудит контракта прошивка ↔ конвертер ↔ доки
scripts/erase_before_upload.py  — полное стирание перед прошивкой
scripts/capture_eui64.py        — чтение EUI64 из Serial

zigbee2mqtt/external_converters/co2_sensor.mjs  — конвертер для Zigbee2MQTT
zigbee2mqtt/converter_backup/                   — копия для установочного скрипта
zigbee2mqtt/OTA_RU.txt, CONVERTERS_RU.txt, INSTALL_HA_RU.txt

homeassistant/device_icons/  — логотип устройства (для Z2M/HA)
```

## Ограничения

- Прошивка рассчитана на платы **с 4 МБ flash** (таблица разделов `partitions_4mb.csv`).
- CO₂ читается в диапазоне 400–5000 ppm; значения вне диапазона отбрасываются как выброс.
- При отвале датчика температура/влажность уходят в «недоступно», CO₂ остаётся последним
  (в ZCL-кластере `msCO2` нет маркера «нет данных»).
- `children_table` — строковый атрибут до 180 байт; передаётся чтением, а не report'ом.
