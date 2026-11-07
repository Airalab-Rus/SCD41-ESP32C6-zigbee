"""Читает Serial 45 с и ищет [AIRA] EUI64=0x..."""
import re
import sys
import time

PORT = sys.argv[1] if len(sys.argv) > 1 else "COM19"
BAUD = 115200
WAIT_SEC = 45

try:
    import serial
except ImportError:
    print("ERROR: pip install pyserial", file=sys.stderr)
    sys.exit(2)

pat = re.compile(r"EUI64=0x([0-9a-fA-F]{16})")

ser = serial.Serial(PORT, BAUD, timeout=0.5)
time.sleep(0.3)
ser.reset_input_buffer()
deadline = time.time() + WAIT_SEC
found = None
while time.time() < deadline:
    line = ser.readline().decode("utf-8", errors="ignore")
    m = pat.search(line)
    if m:
        found = "0x" + m.group(1).lower()
        break
ser.close()

if not found:
    print("ERROR: EUI64 не найден за %d с — откройте monitor и проверьте плату" % WAIT_SEC, file=sys.stderr)
    sys.exit(1)

print(found)
