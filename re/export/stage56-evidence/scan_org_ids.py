#!/usr/bin/env python3
"""#218: does any corpus .ORG (scenarios, campaigns' scenarios, shipped saves) repeat an org id (field 0)?
usage: scan_org_ids.py <iso root>   (e.g. /Users/aaymeloglu/git/cwg2/iso)"""
import collections, pathlib, sys
root = pathlib.Path(sys.argv[1])
files = sorted(p for p in root.rglob("*") if p.suffix.upper() == ".ORG")
dups = {}
for f in files:
    ids = [line.split("\t")[0] for line in f.read_bytes().decode("latin1").splitlines() if line.strip()]
    d = {k: v for k, v in collections.Counter(ids).items() if v > 1}
    if d:
        dups[str(f.relative_to(root))] = d
print(f"{len(files)} .ORG files, {len(dups)} with a repeated org id")
for f, d in dups.items():
    print(f, d)
