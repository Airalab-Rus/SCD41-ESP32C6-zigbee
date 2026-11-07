#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Проверка контракта проекта: прошивка ↔ Z2M-конвертер ↔ документация ↔ OTA-образ.

Запуск:
  py -3.13 scripts/check_contract.py
  py -3.13 scripts/check_contract.py --bin path/to/firmware.bin

Код возврата 0 — всё сходится, 1 — есть расхождения.
"""
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_BIN = os.path.join(ROOT, ".pio", "build", "co2_sensor", "firmware.bin")
OTA_MAGIC = 0x0BEEF11E  # fileIdentifier ZCL OTA (ZCL 8, §11.4.1)

OK = FAIL = 0


def check(name, cond, extra=""):
    global OK, FAIL
    if cond:
        OK += 1
        print(f"  PASS  {name}" + (f"  [{extra}]" if extra else ""))
    else:
        FAIL += 1
        print(f"  FAIL  {name}" + (f"  [{extra}]" if extra else ""))


def read(rel):
    with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
        return f.read()


def main():
    bin_path = DEFAULT_BIN
    if "--bin" in sys.argv:
        bin_path = sys.argv[sys.argv.index("--bin") + 1]

    ini = read("platformio.ini")
    main_cpp = read("src/main.cpp")
    stats_h = read("src/ZigbeeRangeExtenderStats.h")
    stats_cpp = read("src/ZigbeeRangeExtenderStats.cpp")
    fw_h = read("src/AiraFirmware.h")
    conv = read("zigbee2mqtt/external_converters/co2_sensor.mjs")
    readme = read("README.md")
    pins = read("PINS.txt")

    print("\n== 1. Пины ==")
    sda = re.search(r"-DAIRA_SCD4X_SDA=(\d+)", ini)
    scl = re.search(r"-DAIRA_SCD4X_SCL=(\d+)", ini)
    check("SDA/SCL заданы в platformio.ini", bool(sda and scl),
          f"SDA={sda and sda.group(1)}, SCL={scl and scl.group(1)}")
    check("SDA=19, SCL=20", bool(sda and scl) and sda.group(1) == "19" and scl.group(1) == "20")
    check("README: SDA 19 / SCL 20", "GPIO19" in readme and "GPIO20" in readme)
    check("PINS: GPIO19 / GPIO20", "GPIO19" in pins and "GPIO20" in pins)

    print("\n== 2. Флаги сборки ==")
    for flag in ("-DZIGBEE_MODE_ZCZR=1", "-DAIRA_CHILD_STATS=1", "-DAIRA_SCD4X=1"):
        check(flag, flag in ini)
    check("4-МБ таблица разделов", "partitions_4mb.csv" in ini and os.path.isfile(os.path.join(ROOT, "partitions_4mb.csv")))

    print("\n== 3. Версия и модель ==")
    fw = int(re.search(r"AIRA_FW_VERSION\s+0x([0-9A-Fa-f]+)U", fw_h).group(1), 16)
    manuf = int(re.search(r"AIRA_OTA_MANUFACTURER\s+0x([0-9A-Fa-f]+)U", fw_h).group(1), 16)
    itype = int(re.search(r"AIRA_OTA_IMAGE_TYPE\s+0x([0-9A-Fa-f]+)U", fw_h).group(1), 16)
    ver = "0x%08x" % fw
    check("README: версия " + ver, ver in readme)
    check("PINS: версия " + ver, ver in pins)

    model = re.search(r'setManufacturerAndModel\("([^"]+)",\s*"([^"]+)"\)', main_cpp)
    check("прошивка: setManufacturerAndModel", bool(model))
    if model:
        m_manuf, m_model = model.group(1), model.group(2)
        conv_model = re.search(r"model:\s*'([^']+)'", conv)
        conv_fp = re.search(r"fingerprint:\s*\[\{modelID:\s*'([^']+)',\s*manufacturerName:\s*'([^']+)'\}\]", conv)
        check("model прошивки = model конвертера",
              bool(conv_model) and conv_model.group(1) == m_model,
              f"{m_model!r}")
        check("modelID в fingerprint", bool(conv_fp) and conv_fp.group(1) == m_model)
        check("manufacturerName в fingerprint", bool(conv_fp) and conv_fp.group(2) == m_manuf)

    conv_ota = re.search(r"ota:\s*\{manufacturerCode:\s*0x([0-9a-fA-F]+),\s*imageType:\s*0x([0-9a-fA-F]+)\}", conv)
    check("конвертер: ota {manufacturerCode, imageType}", bool(conv_ota))
    if conv_ota:
        check("manufacturerCode: прошивка = конвертер", int(conv_ota.group(1), 16) == manuf)
        check("imageType: прошивка = конвертер", int(conv_ota.group(2), 16) == itype)

    print("\n== 4. ZCL-контракт ==")
    cluster = re.search(r"#define\s+AIRA_STATS_CLUSTER_ID\s+0x([0-9a-fA-F]+)", stats_h).group(1)
    check("кластер 0xFF00 в прошивке", cluster.lower() == "ff00", cluster)
    check("кластер 0xff00 в конвертере", "STATS_CLUSTER = 0xff00" in conv)
    for attr, cid in (("CO2_PPM", "0006"), ("TEMPERATURE_CENTI", "0007"), ("HUMIDITY_CENTI", "0008")):
        m = re.search(r"#define\s+AIRA_ATTR_%s\s+0x([0-9a-fA-F]{4})" % attr, stats_h)
        check(f"attr {attr} = 0x{cid}", bool(m) and m.group(1) == cid)
    for field, cid in (("co2_ppm", "0x0006"), ("temperature_centi", "0x0007"), ("humidity_centi", "0x0008")):
        check(f"конвертер: {field} {cid}", re.search(rf"{field}:.*ID: {cid}", conv) is not None)
    for cl, name in (("genAnalogInput", "child_count"), ("genAnalogOutput", "neighbor_lqi_min"),
                     ("genMultistateInput", "child_lqi_min"), ("genMultistateOutput", "child_rssi_min")):
        check(f"конвертер: {name} ← {cl}", f"cluster: '{cl}'" in conv)
    for cl in ("ANALOG_INPUT", "ANALOG_OUTPUT", "MULTI_INPUT", "MULTI_OUTPUT"):
        check(f"прошивка публикует {cl}", f"ESP_ZB_ZCL_CLUSTER_ID_{cl}" in stats_cpp)

    print("\n== 5. OTA-образ ==")
    ota_path = os.path.join(ROOT, "zigbee2mqtt", "ota", "co2-sensor-%s.ota" % ver)
    if os.path.isfile(ota_path):
        data = open(ota_path, "rb").read()
        magic, _hver, hlen, _fctl, m, it, fv, _sv = struct.unpack("<IHHHHHIH", data[:20])
        total = struct.unpack("<I", data[52:56])[0]
        tag, slen = struct.unpack("<HI", data[56:62])
        check("headerLength = 56", hlen == 56, str(hlen))
        check("manufacturerCode", m == manuf, f"0x{m:04x}")
        check("imageType", it == itype, f"0x{it:04x}")
        check("fileVersion", fv == fw, f"0x{fv:08x}")
        check("totalImageSize = размер файла", total == len(data))
        check("sub-element tag 0x0000", tag == 0x0000)
        check("fileIdentifier 0x0BEEF11E", magic == OTA_MAGIC, f"0x{magic:08X}")
        if os.path.isfile(bin_path):
            check("payload == firmware.bin", data[62:] == open(bin_path, "rb").read())
        else:
            print("  SKIP  payload == firmware.bin (нет %s)" % bin_path)
    else:
        print("  SKIP  OTA-образ не собран — py -3.13 scripts/make_ota.py")

    print("\n== 6. Структура ==")
    expected = {"main.cpp", "ZigbeeRangeExtenderStats.cpp", "ZigbeeRangeExtenderStats.h",
                "Scd4xSensor.cpp", "Scd4xSensor.h", "AiraFirmware.h", "AiraZigbeeLock.h",
                "idf_component.yml"}
    actual = set(os.listdir(os.path.join(ROOT, "src")))
    check("src: ожидаемый набор файлов", expected == actual, ", ".join(sorted(actual ^ expected)))
    check("конвертер на месте", os.path.isfile(os.path.join(ROOT, "zigbee2mqtt/external_converters/co2_sensor.mjs")))

    print(f"\nИТОГ: {OK} PASS, {FAIL} FAIL")
    return 1 if FAIL else 0


if __name__ == "__main__":
    sys.exit(main())
