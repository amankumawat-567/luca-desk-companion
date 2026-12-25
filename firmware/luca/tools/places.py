"""Makes main/time/places.bin, the towns to choose from on Luca's setup page.

    python3 places.py FOLDER     with cities15000.txt and admin1CodesASCII.txt in it, from
                                 https://download.geonames.org/export/dump/ (CC BY 4.0)

The file: how many parts (2 bytes), then for each its two letters, where it starts and how long it is
(4 bytes each, little-endian), then the parts, gzipped JSON. A country's part is {state: [towns]}. The
part "zz" is {"zones": {time zone: country}, "countries": [countries]}.
"""

import collections
import gzip
import json
import pathlib
import struct
import sys

TZDATA = pathlib.Path("/usr/share/zoneinfo.default/tzdata.zi")  # for the older names, such as Asia/Calcutta
if not TZDATA.exists():
    TZDATA = pathlib.Path("/usr/share/zoneinfo/tzdata.zi")
OUT = pathlib.Path(__file__).parent.parent / "main/time/places.bin"
LONGEST = 64  # bytes for "Town, State, CC", as Luca keeps it

folder = pathlib.Path(sys.argv[1])
states = {}
for line in (folder / "admin1CodesASCII.txt").read_text().splitlines():
    code, _, plain, _ = line.split("\t")
    states[code] = plain

towns = collections.defaultdict(lambda: collections.defaultdict(set))
zones = collections.defaultdict(collections.Counter)
for line in (folder / "cities15000.txt").read_text().strip().split("\n"):
    f = line.split("\t")
    name, kind, country, state, people, zone = f[2], f[7], f[8], f[10], int(f[14]), f[17]
    zones[zone][country] += people
    if kind in ("PPLX", "PPLH", "PPLW", "PPLQ") or not name:  # a part of a town, or no longer there
        continue
    state = states.get(f"{country}.{state}", "")
    if len(f"{name}, {state}, {country}") <= LONGEST and "," not in name:
        towns[country][state].add(name)

zone_country = {z: c.most_common(1)[0][0] for z, c in zones.items()}
for line in TZDATA.read_text().splitlines():
    if line.startswith("L "):
        _, real, old = line.split()
        if real in zone_country:
            zone_country.setdefault(old, zone_country[real])

parts = {c: {s: sorted(t) for s, t in sorted(by.items())} for c, by in towns.items()} | {
    "zz": {"zones": zone_country, "countries": sorted(towns)}
}
packed = {
    c: gzip.compress(json.dumps(p, separators=(",", ":"), ensure_ascii=False).encode(), 9, mtime=0)
    for c, p in sorted(parts.items())
}
at = 2 + 10 * len(packed)
head = struct.pack("<H", len(packed))
for c, data in packed.items():
    head += struct.pack("<2sII", c.encode(), at, len(data))
    at += len(data)
OUT.write_bytes(head + b"".join(packed.values()))
print(f"{len(packed)} parts, {sum(len(t) for by in towns.values() for t in by.values())} towns, {at} bytes")
