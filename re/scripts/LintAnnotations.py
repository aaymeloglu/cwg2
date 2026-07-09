#!/usr/bin/env python3
"""Validate the annotation DB (re/annotations/) without Ghidra or the exe.

Checks TSV headers/shape, address format, cross-fragment address and name
uniqueness, per-(address, kind) comment uniqueness, subsystem tags against
subsystems.txt, subsystem-prefixed function names, confidence vocabulary,
evidence-required-for-named-rows, comment kinds, and stale Ghidra-name refs
(FUN_/DAT_/LAB_ tokens in evidence/comments pointing at an address the DB has
since named).

Usage: python3 re/scripts/LintAnnotations.py <annotations_dir>
Exit: 0 clean; 1 with one problem per line on stderr.
"""
import csv
import glob
import os
import re
import sys

ADDR_RE = re.compile(r"^[0-9a-f]{8}$")
NAME_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
# Ghidra auto-names for an unlabeled address. A ref to one in evidence/comment
# text is stale once the DB gives that address a real name.
NAMEREF_RE = re.compile(r"\b(?:FUN|DAT|LAB)_([0-9a-f]{8})\b")
CONFIDENCE = {"confirmed", "probable", "tentative"}
KINDS = {"plate", "pre", "eol"}

FUNC_HEADER = ["address", "name", "subsystem", "confidence", "evidence"]
GLOBAL_HEADER = ["address", "name", "type", "confidence", "evidence"]
COMMENT_HEADER = ["address", "kind", "comment"]


def read_tsv(path, expected_header, problems):
    rows = []
    try:
        with open(path, newline="", encoding="utf-8") as f:
            # QUOTE_NONE: fields are tab-separated raw text, not CSV-quoted;
            # a literal '"' in evidence/comment text must not be treated as a
            # quote-run delimiter.
            reader = csv.reader(f, delimiter="\t", quoting=csv.QUOTE_NONE)
            header = next(reader, None)
            if header != expected_header:
                problems.append("%s: header %r, want %r"
                                % (path, header, expected_header))
                return rows
            for lineno, row in enumerate(reader, start=2):
                if len(row) != len(expected_header):
                    problems.append("%s:%d: %d columns, want %d"
                                    % (path, lineno, len(row), len(expected_header)))
                    continue
                rows.append((path, lineno, dict(zip(expected_header, row))))
    except UnicodeDecodeError as e:
        problems.append("%s: cannot decode as UTF-8: %s" % (path, e))
    return rows


def fragments(ann_dir, subdir, expected_header, problems):
    rows = []
    frag_dir = os.path.join(ann_dir, subdir)
    if not os.path.isdir(frag_dir):
        problems.append("%s: missing fragment directory" % frag_dir)
        return rows
    for path in sorted(glob.glob(os.path.join(frag_dir, "*.tsv"))):
        rows.extend(read_tsv(path, expected_header, problems))
    return rows


def lint(ann_dir, strings_txt=None):
    problems = []
    subs_path = os.path.join(ann_dir, "subsystems.txt")
    try:
        with open(subs_path) as f:
            subsystems = {ln.strip() for ln in f
                          if ln.strip() and not ln.startswith("#")}
    except OSError as e:
        return ["%s: %s" % (subs_path, e)]

    func_rows = fragments(ann_dir, "functions.d", FUNC_HEADER, problems)
    glob_rows = fragments(ann_dir, "globals.d", GLOBAL_HEADER, problems)
    comment_rows = fragments(ann_dir, "comments.d", COMMENT_HEADER, problems)

    def check_common(rows, seen_addrs):
        for path, lineno, row in rows:
            where = "%s:%d" % (path, lineno)
            if not ADDR_RE.match(row["address"]):
                problems.append("%s: bad address %r" % (where, row["address"]))
            elif row["address"] in seen_addrs:
                problems.append("%s: duplicate address %s" % (where, row["address"]))
            else:
                seen_addrs.add(row["address"])
            if row["name"] and not NAME_RE.match(row["name"]):
                problems.append("%s: bad name %r" % (where, row["name"]))
            if row["name"] and not row["evidence"].strip():
                problems.append("%s: named row %s lacks evidence"
                                % (where, row["name"]))
            if row["confidence"] not in CONFIDENCE:
                problems.append("%s: bad confidence %r" % (where, row["confidence"]))

    check_common(func_rows, set())
    check_common(glob_rows, set())

    for path, lineno, row in func_rows:
        if row["subsystem"] not in subsystems:
            problems.append("%s:%d: unknown subsystem %r"
                            % (path, lineno, row["subsystem"]))
        if row["name"] and not row["name"].startswith(row["subsystem"] + "_"):
            problems.append("%s:%d: name %r lacks subsystem prefix %r"
                            % (path, lineno, row["name"],
                               row["subsystem"] + "_"))

    seen_names = {}
    for path, lineno, row in func_rows + glob_rows:
        if not row["name"]:
            continue
        if row["name"] in seen_names:
            problems.append("%s:%d: duplicate name %s (also %s)"
                            % (path, lineno, row["name"], seen_names[row["name"]]))
        else:
            seen_names[row["name"]] = "%s:%d" % (path, lineno)

    seen_comments = {}
    for path, lineno, row in comment_rows:
        where = "%s:%d" % (path, lineno)
        if not ADDR_RE.match(row["address"]):
            problems.append("%s: bad address %r" % (where, row["address"]))
        if row["kind"] not in KINDS:
            problems.append("%s: bad kind %r" % (where, row["kind"]))
        key = (row["address"], row["kind"])
        if key in seen_comments:
            problems.append("%s: duplicate comment (%s %s, also %s)"
                            % (where, row["kind"], row["address"],
                               seen_comments[key]))
        else:
            seen_comments[key] = where

    # Quote-verbatim: a double-quoted substring in an evidence field must
    # occur verbatim in strings.txt (grep -F semantics: plain substring, in
    # the export's escaped form). Backticks mark non-verbatim references and
    # are not checked. Silently skipped when strings.txt is absent (CI has no
    # re/export/), which keeps the check advisory-only there.
    if strings_txt and os.path.isfile(strings_txt):
        with open(strings_txt, encoding="utf-8", errors="replace") as f:
            strings_text = f.read()
        for path, lineno, row in func_rows + glob_rows:
            for quote in re.findall(r'"([^"]*)"', row["evidence"]):
                if quote not in strings_text:
                    problems.append('%s:%d: evidence quote %r not found verbatim '
                                    'in strings.txt' % (path, lineno, quote))

    # Stale Ghidra-name refs: once the DB names an address, a FUN_/DAT_/LAB_
    # token pointing at it in any evidence/comment text is out of date. Refs to
    # addresses the DB never names (e.g. LAB_ fall-through labels) stay legal.
    named = {}
    for path, lineno, row in func_rows + glob_rows:
        if row["name"]:
            named[row["address"]] = row["name"]
    scan = [(path, lineno, row["address"], row["evidence"])
            for path, lineno, row in func_rows + glob_rows]
    scan += [(path, lineno, row["address"], row["comment"])
             for path, lineno, row in comment_rows]
    for path, lineno, addr, text in scan:
        for m in NAMEREF_RE.finditer(text):
            if m.group(1) in named:
                problems.append("%s:%d: stale ref %s — that address is named %s"
                                % (path, lineno, m.group(0), named[m.group(1)]))

    return problems


def main():
    if len(sys.argv) != 2:
        sys.exit("usage: LintAnnotations.py <annotations_dir>")
    ann_dir = sys.argv[1]
    # Quote-verbatim needs the exported strings; CI has no re/export/, so the
    # check runs only when the file is actually present.
    strings_txt = os.path.join(ann_dir, os.pardir, "export", "strings.txt")
    if not os.path.isfile(strings_txt):
        strings_txt = None
    problems = lint(ann_dir, strings_txt=strings_txt)
    for p in problems:
        print(p, file=sys.stderr)
    if problems:
        sys.exit(1)
    print("LintAnnotations: OK")


if __name__ == "__main__":
    main()
