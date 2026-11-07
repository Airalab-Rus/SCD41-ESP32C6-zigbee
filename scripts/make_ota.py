#!/usr/bin/env python3
# -*- coding: utf-8 -*-
r"""Упаковка firmware.bin в Zigbee OTA-образ (ZCL OTA Upgrade, spec 11.4).

Z2M/herdsman читает стандартный ZCL OTA-файл: заголовок + sub-element (tag 0x0000).
Сырой firmware.bin НЕ подойдёт — нужен этот упаковщик.

Запуск:
  py -3.13 scripts\make_ota.py
  py -3.13 scripts\make_ota.py --bin D:\\pio-bld\\ptichka\\nano_esp32c6_zigbee\\firmware.bin

На выходе: zigbee2mqtt\\ota\\aira-bird-0x0001002d.ota
"""
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "src", "AiraFirmware.h")
OUT_DIR = os.path.join(ROOT, "zigbee2mqtt", "ota")
DEFAULT_BIN = os.path.join(ROOT, ".pio", "build", "co2_sensor", "firmware.bin")

# File identifier Zigbee OTA-файла (ZCL 8, §11.4.1) — little-endian в потоке
# (байты в файле: 1E F1 EE 0B). Было 0xBEFBBEEF — не по спецификации.
OTA_FILE_ID = 0x0BEEF11E
OTA_HEADER_VERSION = 0x0100
# fieldControl=0: без security cred, без destination, без hw-версий (минимальный валидный заголовок)
FIELD_CONTROL = 0x0000
ZIGBEE_STACK_VERSION = 0x0002  # Zigbee Pro; ESP-Zigbee (Z3) примет
TAG_UPGRADE_IMAGE = 0x0000


def parse_define(text, name):
    m = re.search(r"#define\s+%s\s+0x([0-9a-fA-F]+)U?" % name, text)
    if not m:
        raise SystemExit("не найден #define %s в %s" % (name, SRC))
    return int(m.group(1), 16)


def main():
    bin_path = DEFAULT_BIN
    if "--bin" in sys.argv:
        bin_path = sys.argv[sys.argv.index("--bin") + 1]
    if not os.path.isfile(bin_path):
        raise SystemExit("firmware.bin не найден: %s\nСоберите: py -3.13 -m platformio run" % bin_path)

    with open(SRC, "r", encoding="utf-8") as f:
        fw_text = f.read()
    fw_version = parse_define(fw_text, "AIRA_FW_VERSION")
    hw_version = parse_define(fw_text, "AIRA_FW_HW_VERSION")
    manufacturer = parse_define(fw_text, "AIRA_OTA_MANUFACTURER")
    image_type = parse_define(fw_text, "AIRA_OTA_IMAGE_TYPE")

    with open(bin_path, "rb") as f:
        app = f.read()

    header_string = ("CO2 sensor 0x%08x" % fw_version).encode("ascii")[:32]
    header_string = header_string.ljust(32, b"\x00")

    header_len = 56  # базовый заголовок без опциональных полей
    sub_overhead = 2 + 4  # tagId(2) + length(4)
    total_size = header_len + sub_overhead + len(app)

    header = struct.pack(
        "<IHHHHHI H32s I",
        OTA_FILE_ID,
        OTA_HEADER_VERSION,
        header_len,
        FIELD_CONTROL,
        manufacturer,
        image_type,
        fw_version,
        ZIGBEE_STACK_VERSION,
        header_string,
        total_size,
    )
    assert len(header) == header_len, "header size %d != %d" % (len(header), header_len)

    sub = struct.pack("<HI", TAG_UPGRADE_IMAGE, len(app)) + app
    image = header + sub

    os.makedirs(OUT_DIR, exist_ok=True)
    out_name = "co2-sensor-0x%08x.ota" % fw_version
    out_path = os.path.join(OUT_DIR, out_name)
    with open(out_path, "wb") as f:
        f.write(image)

    print("OTA image: %s" % out_path)
    print("  manufacturerCode = 0x%04x" % manufacturer)
    print("  imageType        = 0x%04x" % image_type)
    print("  fileVersion      = 0x%08x" % fw_version)
    print("  hwVersion        = 0x%04x (в заголовке не передаём, fieldControl=0)" % hw_version)
    print("  totalImageSize   = %u (header %u + sub %u + app %u)" % (total_size, header_len, sub_overhead, len(app)))
    print("  magic            = 0x%08x" % OTA_FILE_ID)
    print("Копируйте в HA: /config/zigbee2mqtt/ota/co2-sensor.bin")


if __name__ == "__main__":
    main()