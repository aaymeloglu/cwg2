#!/usr/bin/env python3
"""Report annotation coverage: which functions in the auto-analysis
inventory (re/functions.txt) have no row in the annotation DB yet.

The summary counts against the inventory: annotated = inventory minus
missing. An annotation row whose address is not in the inventory is
lint/apply's concern and never inflates the numbers here.

Usage: python3 re/scripts/CheckCoverage.py <functions.txt> <annotations_dir> [--strict]
Exit: 0 normally; with --strict, 1 if anything is uncovered (Phase 4 gate).
"""
import csv
import glob
import os
import sys


def read_inventory(functions_txt):
    """Inventory addresses in file order, first occurrence wins."""
    inventory = []
    seen = set()
    with open(functions_txt, encoding="utf-8") as f:
        for line in f:
            parts = line.split()
            if parts and parts[0] not in seen:
                seen.add(parts[0])
                inventory.append(parts[0])
    return inventory


def read_covered(ann_dir):
    """Addresses that have an annotation row (may include non-inventory)."""
    covered = set()
    for path in sorted(glob.glob(os.path.join(ann_dir, "functions.d", "*.tsv"))):
        with open(path, newline="", encoding="utf-8") as f:
            # QUOTE_NONE: fields are tab-separated raw text, not CSV-quoted;
            # mirrors LintAnnotations.py's read_tsv so a literal '"' in an
            # evidence field can't merge rows together here either.
            reader = csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE)
            for row in reader:
                covered.add(row["address"])
    return covered


def coverage(functions_txt, ann_dir):
    inventory = read_inventory(functions_txt)
    covered = read_covered(ann_dir)
    missing = [a for a in inventory if a not in covered]
    return covered, missing


def main():
    args = [a for a in sys.argv[1:] if a != "--strict"]
    strict = "--strict" in sys.argv
    if len(args) != 2:
        sys.exit("usage: CheckCoverage.py <functions.txt> <annotations_dir> [--strict]")
    inventory = read_inventory(args[0])
    covered = read_covered(args[1])
    missing = [a for a in inventory if a not in covered]
    total = len(inventory)
    print("CheckCoverage: %d/%d functions annotated, %d missing"
          % (total - len(missing), total, len(missing)))
    for a in missing:
        print("missing %s" % a)
    if strict and missing:
        sys.exit(1)


if __name__ == "__main__":
    main()
