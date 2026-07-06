#!/usr/bin/env python3
"""Report annotation coverage: which functions in the auto-analysis
inventory (re/functions.txt) have no row in the annotation DB yet.

Usage: python3 re/scripts/CheckCoverage.py <functions.txt> <annotations_dir> [--strict]
Exit: 0 normally; with --strict, 1 if anything is uncovered (Phase 4 gate).
"""
import csv
import glob
import os
import sys


def coverage(functions_txt, ann_dir):
    inventory = []
    with open(functions_txt) as f:
        for line in f:
            parts = line.split()
            if parts:
                inventory.append(parts[0])
    covered = set()
    for path in sorted(glob.glob(os.path.join(ann_dir, "functions.d", "*.tsv"))):
        with open(path, newline="", encoding="utf-8") as f:
            # QUOTE_NONE: fields are tab-separated raw text, not CSV-quoted;
            # mirrors LintAnnotations.py's read_tsv so a literal '"' in an
            # evidence field can't merge rows together here either.
            reader = csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE)
            for row in reader:
                covered.add(row["address"])
    missing = [a for a in inventory if a not in covered]
    return covered, missing


def main():
    args = [a for a in sys.argv[1:] if a != "--strict"]
    strict = "--strict" in sys.argv
    if len(args) != 2:
        sys.exit("usage: CheckCoverage.py <functions.txt> <annotations_dir> [--strict]")
    covered, missing = coverage(args[0], args[1])
    total = len(covered) + len(missing)
    print("CheckCoverage: %d/%d functions annotated, %d missing"
          % (len(covered), total, len(missing)))
    for a in missing:
        print("missing %s" % a)
    if strict and missing:
        sys.exit(1)


if __name__ == "__main__":
    main()
