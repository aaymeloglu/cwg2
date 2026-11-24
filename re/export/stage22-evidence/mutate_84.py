"""Mutation check for the #84 sweep skip gate (orders.cpp). Each mutant must fail a #84 test."""
import pathlib, subprocess, sys
root = pathlib.Path(__file__).resolve().parents[3]
src = root / "engine/src/rules/orders.cpp"
orig = src.read_text()
MUTANTS = {
    "no-skip": ("skipRoster = nextRosterRecordAfter(state, state.units[i].rosterIndex);", "(void)0;"),
    "state-order-walk": ("std::sort(order.begin(), order.end(),", "if (false) std::sort(order.begin(), order.end(),"),
    "removed-counts-as-record": ("if (!idx || !state.removedFromRoster(state.units[size_t(*idx)])) return next;", "return next;"),
    "pending-not-a-record": ("if (!idx || !state.removedFromRoster(state.units[size_t(*idx)])) return next;",
                             "if (idx && !state.removedFromRoster(state.units[size_t(*idx)])) return next; if (next > 64) return -1;"),
    "one-skip-per-sweep": ("skipRoster = nextRosterRecordAfter(state, state.units[i].rosterIndex);",
                           "{ static int once = 0; if (once++ == 0) skipRoster = nextRosterRecordAfter(state, state.units[i].rosterIndex); }"),
    "skip-two": ("if (skipped) continue;", "if (skipped) { skipRoster = state.units[i].rosterIndex + 1; continue; }"),
}
results = {}
try:
    for name, (old, new) in MUTANTS.items():
        assert orig.count(old) == 1, name
        src.write_text(orig.replace(old, new))
        b = subprocess.run(["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"], capture_output=True)
        if b.returncode != 0:
            results[name] = "BUILD FAIL"; continue
        t = subprocess.run([str(root / "build/cwg2_tests"), "*#84*"], capture_output=True)
        results[name] = "killed" if t.returncode != 0 else "SURVIVED"
finally:
    src.write_text(orig)
    subprocess.run(["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"], capture_output=True)
for k, v in results.items(): print(f"{k}: {v}")
sys.exit(0 if all(v == "killed" for v in results.values()) else 1)
