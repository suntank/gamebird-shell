#!/usr/bin/env python3
"""Inventory the installed package database and verify staged versions."""
import csv
from pathlib import Path
import subprocess
import sys

root = Path(sys.argv[1])
release = Path(sys.argv[2])
assert root.is_file()
database = subprocess.check_output(["debugfs", "-R", "cat /var/lib/dpkg/status", root], text=True)
packages = {}
for paragraph in database.split("\n\n"):
    fields = dict(line.split(": ", 1) for line in paragraph.splitlines()
                  if not line.startswith(" ") and ": " in line)
    if not fields.get("Status", "").endswith(" ok installed"):
        continue
    name = fields["Package"]
    packages[(name, fields["Architecture"])] = (fields["Version"], fields.get("Source", name), fields["Status"])
for row in csv.DictReader((release / "packages.tsv").open(), delimiter="\t"):
    if not any(name == row["package"] and value[0] == row["installed"]
               for (name, arch), value in packages.items()):
        sys.exit("Wrong version for " + row["package"])
if packages[("libretro-bsnes-mercury-performance", "armhf")][2] != "hold ok installed":
    sys.exit("Missing hold on the clean SNES core")
with (release / "os-packages.tsv").open("w") as out:
    table = csv.writer(out, delimiter="\t", lineterminator="\n")
    table.writerow(["package", "architecture", "version", "source package", "dpkg status"])
    for key, value in sorted(packages.items()):
        table.writerow([*key, *value])
print("Installed packages verified", len(packages))
