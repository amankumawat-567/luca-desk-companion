"""Reads what the battery test (main/app/battery_test.c) wrote into Luca.

  python -m esptool --chip esp32s3 -p PORT read_flash 0x410000 0x100000 battery.bin
  python tools/battery_log.py battery.bin > battery.csv
"""

import datetime
import struct
import sys
import zlib

LINE = struct.Struct("<IIIHHHhBB6xI")
RESETS = {1: "power on", 3: "restart", 4: "crash", 5: "watchdog", 6: "watchdog", 7: "watchdog", 9: "supply too low", 11: "usb"}

data = open(sys.argv[1], "rb").read()
lines = []
for at in range(0, len(data) - LINE.size + 1, LINE.size):
    raw = data[at : at + LINE.size]
    line = LINE.unpack(raw)
    if line[0] not in (0, 0xFFFFFFFF) and line[-1] == zlib.crc32(raw[:-4]):
        lines.append(line)

print("number,start,why_started,clock,uptime_s,on_computer,music,speaking,gpio3_mv,gpio18_mv,chip_c")
for number, clock, uptime, start, a, b, chip, flags, reset, _ in sorted(lines):
    when = datetime.datetime.fromtimestamp(clock).isoformat(" ") if clock > 1704067200 else ""
    print(
        number, start, RESETS.get(reset, reset), when, uptime,
        flags & 1, flags >> 1 & 1, flags >> 2 & 1, a, b, chip / 10, sep=","
    )  # fmt: skip
