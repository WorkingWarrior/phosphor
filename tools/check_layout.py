#!/usr/bin/env python3
"""The flash layout is written down in several places; this checks they still agree with firmware/partitions.csv.

  docs/manifest.json   offsets of the web installer's parts
  build.sh             ASSETS_OFFSET (USB upload of the asset pack)
  core/Assets.cpp      the subtype the firmware looks the "assets" partition up by
  firmware/sdkconfig.defaults   CONFIG_PARTITION_TABLE_OFFSET (the generated sdkconfig is not in git)

Run from the repository root; exits 1 with one line per mismatch.
"""
import csv
import json
import re
import sys

errors = []

parts = {}
with open("firmware/partitions.csv") as f:
    for row in csv.reader(line for line in f if line.strip() and not line.lstrip().startswith("#")):
        name, _type, subtype, offset = (c.strip() for c in row[:4])
        parts[name] = (subtype, int(offset, 0))

table_offset = int(re.search(r"^CONFIG_PARTITION_TABLE_OFFSET=(\S+)", open("firmware/sdkconfig.defaults").read(), re.M).group(1), 0)

expected = {
    "firmware/bootloader.bin": 0,  # ESP32-S3: the bootloader is at 0x0
    "firmware/partitions.bin": table_offset,
    "firmware/ota_data_initial.bin": parts["otadata"][1],
    "firmware/phosphor.bin": parts["app0"][1],
    "firmware/assets.bin": parts["assets"][1],
}
manifest = json.load(open("docs/manifest.json"))
got = {p["path"]: p["offset"] for b in manifest["builds"] for p in b["parts"]}
for path, offset in expected.items():
    if got.get(path) != offset:
        errors.append(f"docs/manifest.json: {path} at {got.get(path)}, partitions.csv says {offset:#x}")

m = re.search(r"^ASSETS_OFFSET=(\S+)", open("build.sh").read(), re.M)
if not m or int(m.group(1), 0) != parts["assets"][1]:
    errors.append(f"build.sh: ASSETS_OFFSET {m and m.group(1)}, partitions.csv says {parts['assets'][1]:#x}")

m = re.search(r"\(esp_partition_subtype_t\)(0x[0-9a-fA-F]+), \"assets\"", open("firmware/src/core/Assets.cpp").read())
if not m or int(m.group(1), 0) != int(parts["assets"][0], 0):
    errors.append(f"core/Assets.cpp: subtype {m and m.group(1)}, partitions.csv says {parts['assets'][0]}")

for e in errors:
    print(e)
print(f"layout: {len(expected) + 2} checks, {len(errors)} mismatch(es)")
sys.exit(1 if errors else 0)
