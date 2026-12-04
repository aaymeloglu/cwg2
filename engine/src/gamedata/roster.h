#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace cwg2 {

// The .UDT/.LDR/.ORG "none" id (docs/formats/udt.md, org.md).
inline constexpr int kNoneId = 99999;

// One .UDT row = one unit. 35 canonical tab fields. Pinned columns are named
// per evidence (see docs/formats/udt.md, Stage 3 code-correct rename). The
// full raw row is retained so semantics can be added without reparsing.
struct UnitRecord {
    int id = 0;                    // field 0: unique unit id
    // field 1: the unit's own .ORG command-chart node (joins sibling .ORG id;
    // NOT a leader reference — see udt.md's "id-overlap trap").
    int orgNodeId = 0;
    std::string name;              // field 2
    std::string commandStructure;  // field 3: "corps/division/brigade" path
    // field 4: joins SPREAD/UNITTYPE.TXT's id column (type/echelon; NOT an
    // org reference — see udt.md).
    int unitTypeId = 0;
    // field 5: joins SPREAD/WEAPON.TXT's id column (verified corpus-wide,
    // 15,982 of 15,982 rows, zero exceptions — docs/formats/udt.md).
    int weaponId = 0;
    // field 6: the unit's commanding leader, joins sibling .LDR id; 99999 =
    // none (verified corpus-wide, zero exceptions — docs/formats/udt.md).
    int leaderId = 0;
    // field 12: the unit's map position, column*100+row (same encoding as
    // .MHX field 0); 99999 = off-board (docs/formats/udt.md).
    int hexId = 0;
    // field 13: reinforcement arrival turn; 0 = on the map from the start
    // (docs/formats/udt.md).
    int arrivalTurn = 0;
    int movePoints = 0;            // field 15: current movement-point pool
    // fields 7/8: unpromoted "org/health/quality/exp stat cluster" candidates
    // (udt.md, Read_Arm.wri) -- kept at udt.md's own placeholder names since
    // neither is individually pinned, but BOTH are corpus-verified inputs to
    // the panel strength-display formula (FUN_00475180/00475250,
    // re/notes/battlefield.md "STRENGTH NUMBER -- ANSWERED", Task 13 pin):
    // rules/combat.h's effectiveStrength() multiplies f(u7)*f(u8)*men.
    int u7 = 0;                    // field 7
    int u8 = 0;                    // field 8
    // field 18: initial formation, 0 = march/dismounted, 1 = line/mounted
    // (direction per rules/battle_state.h's own BattleUnit::formation
    // citation). Pinned Stage 7 Task 2: corpus-diff of this column against
    // re/extracted/dyntrace-2026-07-11/roster.bin's pristine BULL1 turn-1
    // +0xb0 vector matches 43/43 exact; independently confirmed by the
    // loader itself (00405ff0's field-18 case writes piVar6[8], i.e.
    // record_base+0x90 + 8*4 = +0xb0 -- the same offset the dyntrace dump
    // reads). udt.md's own field-18 row previously recorded only the value
    // domain ({0,1}, unidentified) -- this is the semantic pin.
    int formation = 0;             // field 18
    int side = 0;                  // field 19: 0 = Confederate, 1 = Union
    int men = 0;                   // field 20 ("Men" per Read_Arm.wri)
    int origMen = 0;               // field 21 ("Orig Men")
    // field 22: attachedOrgId, an .ORG id or 99999 (udt.md). 00408b70 sets that
    // org's +0xd0 "has a unit" index from it as well as from field 1 (408c1b), which
    // the leader chain's tiers 3/4 test.
    int attachedOrgId = kNoneId;
    // Stage 40 (re/export/stage40-evidence/pins-reload.md §11, §6): cols 10, 11 and 14, which
    // the reload's org->unit copy 004ad3b0 writes (+0x84 from org f9, +0x88 from org f10, +0x9c
    // the weapon's Full Supply). nullopt = not set: makeBattleUnit then reads the column from
    // `raw`, as hand-built fixtures that set only `raw` expect. The loader fills them.
    // optional rather than a sentinel, since the copy can write any int, 0 included.
    std::optional<int> stat10;     // col 10 -> +0x84
    std::optional<int> stat11;     // col 11 -> +0x88
    std::optional<int> supply;     // col 14 -> +0x9c
    std::vector<std::string> raw;  // all 35 fields, verbatim
};

// One .LDR row = one leader. 19 canonical fields.
struct LeaderRecord {
    int id = 0;            // field 0
    std::string name;      // field 1
    std::string unitName;  // field 2
    // field 4: joins SPREAD/BRANCH.TXT's id column (verified corpus-wide,
    // 413,027 of 413,027 rows, zero exceptions — docs/formats/ldr.md).
    int branchId = 0;
    // field 5: joins SPREAD/RANK.TXT's id column (verified corpus-wide,
    // 413,027 of 413,027 rows, zero exceptions — docs/formats/ldr.md).
    int rankId = 0;
    // field 3 -> +0x54 (00407040 jump table, f3 case 0040719a): side, 0 Confederate,
    // 1 Union. Equals the side of every unit and pool that names the leader
    // (corpus: 15,982 unit and 67,338 pool references, no exception).
    int side = 0;
    // field 12: the id of the unit or org node this leader commands — joins
    // sibling .UDT (14,234) or .ORG (326,182) ids, or the 99999 "none"
    // sentinel (71,492); 1,119 of 413,027 (0.27%) resolve to neither, the
    // same campaign-carryover phenomenon documented for UDT::parentOrgId —
    // docs/formats/ldr.md.
    int commandId = 0;
    // field 11: the leader's own portrait/graphic id, indexing
    // CLEADER.LBM (Confederate) / ULEADER.LBM (Union)'s 43x54 14-column grid
    // (col=gfx%14, row=gfx/14) -- the same grid ui_LoadLeaderPortrait
    // (0041de70) uses for the briefing screen. Verified 2/2 exact against
    // .SCF's independently-sourced supreme-commander gfx ids (docs/formats/
    // ldr.md, battlefield.md "Leader portrait graphic id -- ANSWERED").
    int portraitGfxId = 0;
    // fields 6/7/8: the "influence/organization/loyalty" stat-cluster triad
    // Read_Arm.wri names (docs/formats/ldr.md "The influence/organization/
    // loyalty/'body' cluster") -- statistically identical (same range 4-99,
    // same 45-distinct-value count), so WHICH of the three is influence vs.
    // organization vs. loyalty is still open; kept at ldr.md's own
    // placeholder names, not guessed semantic ones. Stage 8 W2-D pin: these
    // are the SAME three raw columns `combat_DrlBuildLeaderInfluenceBlock`
    // (`0044aed0`) copies (as part of a straight positional 40-dword record
    // copy, no reordering) into its own `+0x68`/`+0x6c`/`+0x70` output slots
    // before any org/adjacency blending -- combat.h's own leaderInfluenceValue
    // citation has the full disasm trail. `u7` (the `+0x6c` slot's own
    // column) now has TWO live port-side readers: `combat_DrlRollStatDamage`'s
    // own difficulty-2 success-probability arm (`rules::
    // statDamageSuccessProbability`, combat.h/cpp, Stage 8 W3) via
    // `leaderU7For`, and `FUN_00466640`'s rest/dig-in leader/strength cap
    // (`orders::applyRestDigInCap`, Stage 9 Task 10 -- orders.cpp's own
    // citation has the full disasm trail), its ORIGINAL, first-in-the-binary
    // reader, now ported too.
    int u6 = 0;  // field 6 -- feeds +0x68 (refreshUnitMorale's leaderBlend)
    int u7 = 0;  // field 7 -- feeds +0x6c (statDamageSuccessProbability's difficulty-2 arm; applyRestDigInCap)
    int u8 = 0;  // field 8 -- feeds +0x70 (calcAttackNumber/routCheck's breakPoint input)
    // field 10 -> +0x78 (f10 case 0040720b): live health, which 00462b80 lowers. 99
    // in 412,890 of 413,027 corpus rows; no row holds 100. The default only serves
    // hand-built fixtures.
    int health = 99;
    // field 14 -> +0x90 (f14 case 00407243): out-of-action flag. The loader keeps
    // 0 and 1 and stores 0 for any other value (407284..40728f). 00462cf0 sets it
    // when a leader is replaced; the leader chain's tier 5 skips a set flag (Q9).
    bool outOfAction = false;
    // Stage 40 typed fields (pins-reload §11; pins-writeback §6). A carried leader keeps its whole
    // record (pins-reload §3), so the army's record holds every field buildBattleState reads.
    // The loader fills them; f15 and f16 keep 0/1 and read any other value as 0 (00407040).
    int f9 = 99;                     // field 9 -> +0x74 ("body", 99 in 99.97% of rows); the mint writes 99
    int f13 = 0;                     // field 13 -> +0x8c (0 in every shipped row); the mint writes 0
    bool woundedThisBattle = false;  // field 15 -> +0x94 (pins-writeback §6); 00462cf0 sets it
    bool minted = false;             // field 16 -> +0x98 (pins-writeback §6); 00462f90 sets it
    std::vector<std::string> raw;  // all 19 fields
    bool operator==(const LeaderRecord&) const = default;
};

// One .ORG row = one command-structure node. 25 canonical fields; field 19 is
// a comma sub-list.
struct OrgRecord {
    int id = 0;        // field 0
    std::string name;  // field 1
    // field 3: the org's SPREAD/UNITTYPE.TXT id (234,923 of 234,923 corpus values are in
    // that 16-id set; docs/formats/org.md). 00408b70 resolves it against UNITTYPE ids
    // (org +0x58); that row's Branch column (+0x44) is the org's branch.
    int unitTypeId = 0;
    // field 4: joins SPREAD/WEAPON.TXT's id column (234,914 of 234,923; the 9
    // exceptions are all weapon id 152 in TUTOR1.ORG, which SPREAD/WEAPON.TXT
    // does not define — docs/formats/org.md).
    int weaponId = 0;
    // field 5: joins sibling .LDR id (verified corpus-wide, 234,923 of
    // 234,923 rows, zero exceptions, zero use of the 99999 sentinel — every
    // org node has a leader — docs/formats/org.md).
    int leaderId = 0;
    // field 12: this node's side, 0 = Confederate, 1 = Union (same
    // convention as UnitRecord::side) -- **pinned Task 13** (battlefield.md
    // "SELECTION LOGIC"), not previously in org.md: FUN_00449cb0's org-side
    // filter reads org record +0x84, which loader_ReadOrgChart (00406580)
    // writes from this field (case 12, piVar8[-0x17]); org.md's own field-12
    // row ("u12", range {0,1}) already recorded the right value domain, just
    // not the semantics. Corroborated corpus-side: BULL1.ORG's Confederate
    // top org (id 1000, "Potomac Army") has field12==0; its Union
    // counterpart (id 2000, "Army of NE VA") has field12==1.
    int side = 0;
    // fields 15/16/17: the node's own command-chain ancestor ids, self-
    // inclusive at the node's own echelon (org.md's corpsOrgId/
    // divisionOrgId/brigadeOrgId, raw @+0x90/+0x98/+0xa0 -- SAME loader,
    // `00408b70`) -- e.g. BULL1.ORG id 1000 "Potomac Army" has
    // corpsOrgId==1000; org.md's own worked example (2FRED1.ORG "13th GA
    // Reg", id 10077): f15->"2nd Corps", f16->"Early's Division",
    // f17->"Gordon's Bde"; "Gordon's Bde" (id 10076) itself has f17==10076
    // (self-inclusive at brigade level). `99999` = "no such ancestor" for
    // divisionOrgId/brigadeOrgId (org.md: e.g. a corps-level node has no
    // division ancestor) -- corpusre-join 2026-07-06 (org.md field rows):
    // corpsOrgId 234,923/234,923 (100%), divisionOrgId 230,189/230,189
    // non-sentinel (100%), brigadeOrgId 219,090/219,173 non-sentinel
    // (99.96%, 83 corpus-wide exceptions -- the residue, not the rule).
    int corpsOrgId = 0;
    int divisionOrgId = 0;
    int brigadeOrgId = 0;
    // field 18 -> +0xa8: a second leader slot (org.md). 00408b70 joins it against
    // leader ids exactly like field 5 and marks the leader referenced (408d60..408d80);
    // nothing in the leader chain writes it. 99999 = none.
    int u18 = kNoneId;
    // field 20: echelon level, 0=Corps/1=Division/2=Brigade/3=Regiment
    // (org.md's orgLevel, raw @+0xd4, BRIGADE==2 proven by assert).
    int orgLevel = 0;
    // field 19 (comma sub-list): leader pool. Every non-99999 entry resolves
    // to a sibling .LDR id (67,338 of 67,338 non-sentinel entries; 872,354
    // sentinel entries of 939,692 total) — docs/formats/org.md.
    // Four fixed slots +0xb0..+0xbc (pins-reload §11): the loader always stores 4, and the
    // reload's pool relink (004adca0, 004add40) indexes slots. An empty slot is 99999. The loader
    // reads slot k as the k-th ','-part's digits and '-' (00475560): a short list's missing slots
    // read 0, and a long list keeps its first four.
    std::array<int, 4> leaderPool{kNoneId, kNoneId, kNoneId, kNoneId};
    // Stage 40 typed fields for the reload's merge and regeneration (pins-reload §11, §2.1, §5).
    // Offsets are in g_OrgTable records (stride 0xe8). The loader fills them with atoi.
    int f6 = 0;    // field 6  -> +0x6c
    int f7 = 0;    // field 7  -> +0x70
    int f8 = 0;    // field 8  -> +0x74 (regeneration's n == 1 copy writes 99)
    int f9 = 0;    // field 9  -> +0x78
    int f10 = 0;   // field 10 -> +0x7c
    int f11 = 0;   // field 11 -> +0x80 (regeneration caps it at the weapon's Full Supply)
    int men = 0;   // field 13 -> +0x88
    int f14 = 0;   // field 14 -> +0x8c
    int f21 = 0;   // field 21 -> +0xd8
    int f22 = 0;   // field 22 -> +0xdc
    int f23 = 0;   // field 23 -> +0xe0; the loader stores 0 for a value outside 0..40 (case 0x17)
    int f24 = 0;   // field 24 -> +0xe4; the loader stores 0 for a value other than 0/1 (case 0x18)
    // `name` above is mutable in a campaign: the interlude's 640 rename writes it (pins-interlude
    // §2.7), and the army's record carries it to the next battle.
    std::vector<std::string> raw;  // all 25 fields
    bool operator==(const OrgRecord&) const = default;
};

// FUN_00475180/00475250 (battlefield.md "STRENGTH NUMBER -- ANSWERED", Task 13
// pin, instruction-level disassembly re-check, not a decompile read -- which
// just reflects whatever type/label re/types.h currently has applied): the
// battle HUD's strength number (rules/combat.h's
// effectiveStrength()) and the resupply-ladder cost formula (rules/
// orders.cpp's own citation, Stage 6 Task 8.5) both evaluate this SAME
// computation -- round(f(stat7)*f(stat8)*men), f(x)=(x+(100-x)*0.25)*0.01
// (f(100)==1.0, so a "full quality" unit reduces the whole expression to
// plain men), ROUND-TO-NEAREST (x87 FISTP default, not truncate -- the
// naive truncate reading matches only 2 of 5 corpus pairs), floored to 1
// when men>0 but the rounded product lands at/below 0
// (FUN_00475180:21-23) -- men==0 (no unit ever authorized, not merely
// destroyed) is NOT floored and still returns 0.
//
// CORRECTED (Stage 8 Task 5 fix round, comment-only): the multiplicand is
// CURRENT `men` (+0xbc, roster.h's own UnitRecord::men, casualty-adjusted),
// NOT `origMen` (+0xb8, UnitRecord::origMen, static starting TOE strength)
// -- this paragraph previously claimed the reverse (a stale field-identity
// reading), since corrected and confirmed live by battle_hud.cpp's own
// "REVERTED (Stage 6 Task 11 Step 3b)" citation: combat.md's "Dyntrace
// 2026-07-11" section proved the +0xbc read tracks live casualties (Boone's
// Sharpshooters 1->0 across a successful attack), not the static TOE. The
// instruction-level fact itself never changed (a single fixed +0xbc load,
// 004751fe `MOV ECX,[ECX+0xbc]`, and the min-1 floor guard 00475232) --
// only which roster field NAME that offset resolves to did. Every live
// caller passes current men accordingly: combat.cpp's severity/firepower
// math, the HUD's strength number (effectiveStrength), and map_renderer.cpp's
// strength-tier numerator (issue #14, Stage 8 Task 5). The parameter is
// named `men` accordingly (renamed from the stale `origMen` at the T4+T5
// quality review; no call site used a named-argument comment, zero fallout).
//
// Hoisted here (Stage 6 Task 8.5 quality-review fold-in) from
// shell/battle_hud.cpp's former displayedStrength(): both `cwg2_rules` and
// `cwg2_shell` already link `cwg2_gamedata` PUBLIC, and the formula touches
// only three primitives (no BattleUnit/UnitRecord needed) -- a single
// canonical home replaces two duplicated ~40-line citation blocks.
int organizationStrength(int stat7, int stat8, int men);

std::vector<UnitRecord> parseUnits(const uint8_t* data, size_t size, const std::string& name);
std::vector<UnitRecord> loadUnits(const std::filesystem::path& path);
std::vector<LeaderRecord> parseLeaders(const uint8_t* data, size_t size,
                                       const std::string& name);
std::vector<LeaderRecord> loadLeaders(const std::filesystem::path& path);
std::vector<OrgRecord> parseOrgs(const uint8_t* data, size_t size, const std::string& name);
std::vector<OrgRecord> loadOrgs(const std::filesystem::path& path);

}  // namespace cwg2
