#pragma once

#include "gamedata/gamedata_paths.h"

namespace cwg2 {

// aiprefs.txt (re/notes/ai.md "aiprefs.txt parameters" -- ai_ReadPrefs,
// Cwg2.exe 0043c430): the AI's six designer-exposed tuning knobs. Pure
// gamedata -- no rules::Rng/BattleState dependency; rules/ai_planner.h reads
// the parsed struct, never this file.
struct AiPrefs {
    // "global attack threshold" -> g_AiGlobalAttackThreshold (005de3c4,
    // float). Shipped value 1.0 (gamefiles/WIN95/aiprefs.txt); BSS zero when
    // the file is missing (see loadAiPrefs's own fidelity note below).
    float attackThreshold = 0.0f;
    // "global change chance" -> g_AiGlobalChangeChance (005df2c4). Shipped 50.
    int changeChance = 0;
    // "hq order from global change chance" ->
    // g_AiHqOrderFromGlobalChangeChance (005e01ac). Shipped 50.
    int hqOrderFromGlobalChangeChance = 0;
    // "group order from hq change chance" ->
    // g_AiGroupOrderFromHqChangeChance (005de3c0). Shipped 50.
    int groupOrderFromHqChangeChance = 0;
    // "defensive VP weight" -> g_AiDefensiveVpWeight (004f1a88). STATIC-
    // INITIALIZED to 10 in the original (ai.md: "only
    // g_AiDefensiveVpWeight/g_AiDefensiveMoraleWeight are static-initialized
    // ... the other four are .bss zeros") -- keeps this value even when
    // aiprefs.txt is missing, unlike the four members above. Shipped value
    // also 10.
    int defensiveVpWeight = 10;
    // "defensive morale weight" -> g_AiDefensiveMoraleWeight (004f1a8c).
    // Static-initialized to 15, same fidelity note as defensiveVpWeight.
    // Shipped value also 15.
    int defensiveMoraleWeight = 15;
};

// ai_ReadPrefs (0043c430), ported: fopen's `paths.execDir / "aiprefs.txt"`
// (the original's own bare `fopen("aiprefs.txt", ...)` -- relative to
// Cwg2.exe's process CWD, which `execDir` stands in for, gamedata_paths.h's
// own citation). **Missing file -> returns AiPrefs{} UNCHANGED** (ai.md:
// "ai_ReadPrefs ... returns early on file-not-found WITHOUT setting
// defaults" -- the four BSS-backed members stay at their zero/default-struct
// values, the two static-initialized weights stay at 10/15). This is the
// load-bearing fidelity point Task 13's brief calls out: a byte-exact port
// must NOT bake the shipped values in as this function's own fallback.
//
// File present: reads it line by line (a bare `fgets`-equivalent, tolerant
// of any line length -- longer than the original's own 499-byte cap, a
// strict superset with no observable behavior difference for any real file).
// Each line is tested against all six keys' own `"<key>="` byte prefix
// (ai_ReadPrefs's own strncmp-equivalent scan, corrected key-length reading:
// the compared prefix INCLUDES the trailing '=' -- re-derived from the
// decompile's own literal loop counts, e.g. iVar2==0x18 for "global attack
// threshold=", 24 bytes incl. '=', not 24 for the bare key); on a match, the
// substring immediately after '=' is parsed as a C `atof` would (leading
// numeric prefix, trailing garbage silently ignored, malformed/absent number
// -> 0.0 -- ai_ReadPrefs's own atof/`__ftol` call, never throws, never
// rejects the line). Unrecognized keys, comments, and blank lines are
// silently skipped (ai_ReadPrefs has no "unknown key" error path at all) --
// matches ai_ReadPrefs 0043c430's own tolerance exactly, not a looser port
// convention. No `break`/early-exit per line (the original checks all six
// keys independently per line too -- functionally equivalent since the six
// key prefixes are mutually exclusive, but kept structurally faithful).
AiPrefs loadAiPrefs(const GameDataPaths& paths);

}  // namespace cwg2
