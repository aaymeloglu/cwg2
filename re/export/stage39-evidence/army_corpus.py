#!/usr/bin/env python3
"""Corpus diff for the campaign roster merge (pins-army.md). Read-only.
usage: army_corpus.py PREV NEXT [NEXT...]   (scenario stems in iso/CWG2DATA/SCENARIO)"""
import sys, os
D = "/Users/aaymeloglu/git/cwg2/iso/CWG2DATA/SCENARIO"
def rows(stem, ext):
    out = {}
    for line in open(os.path.join(D, stem.upper() + "." + ext), encoding="latin-1"):
        f = line.rstrip("\r\n").split("\t")
        if not f or not f[0].strip().lstrip("-").isdigit(): continue
        out[int(f[0])] = f
    return out
prev = sys.argv[1]
P = {e: rows(prev, e) for e in ("ORG", "LDR", "UDT")}
for nxt in sys.argv[2:]:
    N = {e: rows(nxt, e) for e in ("ORG", "LDR", "UDT")}
    print(f"== {prev} -> {nxt}")
    for e in ("ORG", "LDR", "UDT"):
        a, b = set(P[e]), set(N[e])
        print(f"  {e}: prev {len(a)} next {len(b)} shared {len(a&b)} prev-only {len(a-b)} next-only {len(b-a)}")
    o1, o2 = P["ORG"], N["ORG"]
    sh = sorted(set(o1) & set(o2))
    same_type = sum(1 for i in sh if o1[i][3] == o2[i][3])
    print(f"  ORG shared with same f3 unitType (merge 'update' arm): {same_type}/{len(sh)}")
    # fields the merge refreshes from the new file vs keeps from the old record
    for k, lab in ((6,"f6 refresh"),(7,"f7 refresh"),(13,"f13 men refresh"),(14,"f14 refresh"),
                   (8,"f8 KEEP"),(9,"f9 KEEP"),(10,"f10 KEEP"),(11,"f11 KEEP"),(4,"f4 weapon keep(player side)"),(5,"f5 leader"),(23,"f23 KEEP"),(24,"f24 KEEP")):
        diff = sum(1 for i in sh if len(o1[i])>k and len(o2[i])>k and o1[i][k] != o2[i][k])
        print(f"    {lab:28s} differs in {diff}/{len(sh)}")
    u1, u2 = P["UDT"], N["UDT"]
    shu = sorted(set(u1) & set(u2))
    for k, lab in ((1,"orgNodeId"),(7,"u7"),(8,"u8"),(9,"u9"),(10,"u10"),(11,"u11"),(20,"men"),(21,"origMen"),(26,"f26 pips")):
        diff = sum(1 for i in shu if len(u1[i])>k and len(u2[i])>k and u1[i][k] != u2[i][k])
        print(f"    UDT {lab:12s} differs in {diff}/{len(shu)}")
    l1, l2 = P["LDR"], N["LDR"]
    shl = sorted(set(l1) & set(l2))
    for k in (6,7,8,9,10,14,16):
        diff = sum(1 for i in shl if len(l1[i])>k and len(l2[i])>k and l1[i][k] != l2[i][k])
        print(f"    LDR f{k:<2d} differs in {diff}/{len(shl)}")
