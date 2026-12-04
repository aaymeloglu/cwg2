#pragma once
#include <cstdint>
#include <random>
#include <sstream>
#include <string>
namespace cwg2 {

// Injected RNG seam. The original calls its own _rand (00486aa0, game/combat
// stream — rng.md) at every pinned roll site; the port keeps the SITES and
// SEMANTICS faithful but uses its own generator (spec §Decisions 4, the one
// deliberate math deviation). FixedRng ports the g_fixed_random (004fdc2c)
// force-a-roll override as the deterministic-test hook.
class Rng {
public:
    virtual ~Rng() = default;
    virtual int roll(int lo, int hi) = 0;    // inclusive
};

class StdRng final : public Rng {
public:
    explicit StdRng(uint32_t seed) : eng_(seed) {}
    int roll(int lo, int hi) override {
        return std::uniform_int_distribution<int>(lo, hi)(eng_);
    }

    // Stage 9 save/load (spec Decision 5): serializes the ENGINE'S STREAM
    // STATE, not its seed. A save must let a resumed battle continue with
    // exactly the same future roll sequence a same-seed session played
    // straight through would have produced from that point on -- re-seeding
    // from the original seed on load would replay the stream from the
    // beginning instead of resuming it, silently diverging the very next
    // roll (that divergence is exactly what the load path's continuation-
    // equality invariant, save_file_test/corpus_battle_test, exists to
    // catch). mt19937's own operator<< emits its full internal state (624
    // 32-bit words + position) as whitespace-separated decimal text, one
    // line -- std::ostringstream's default formatting is already that
    // encoding, so no custom serialization is written here.
    std::string serializeState() const {
        std::ostringstream out;
        out << eng_;
        return out.str();
    }

    // Restores `eng_` from `serializeState()`'s own text. Reads into a
    // SCRATCH engine first and only commits on success -- mt19937::
    // operator>> can partially consume a malformed/truncated stream before
    // setting failbit, so parsing directly into `eng_` could leave it in an
    // undefined partial state on a corrupt save; a scratch engine keeps a
    // failed parse from touching `eng_` at all. Returns false (engine
    // UNCHANGED) on any parse failure -- the caller's job to treat that as
    // "load failed", never a silent partial restore.
    bool deserializeState(const std::string& text) {
        std::istringstream in(text);
        std::mt19937 candidate;
        in >> candidate;
        if (!in) return false;
        in >> std::ws;
        if (!in.eof()) return false;
        eng_ = candidate;
        return true;
    }

private:
    std::mt19937 eng_;
};

// 004df000 (rng_RandCrt): the MSVC CRT LCG step and its 15-bit result (4df005..4df026). `seed` is
// the CRT state srand sets.
inline int crtRand(uint32_t& seed) {
    seed = seed * 0x343fdu + 0x269ec3u;
    return int((seed >> 16) & 0x7fffu);
}

// The original's CRT stream: roll(lo, hi) is lo + rand() % (hi - lo + 1), so `rand() % k` is
// roll(0, k - 1) and the symmetric `base + rand() % (2s + 1) - s` is roll(base - s, base + s).
// Stage 40: only tests seed it, to compare the reload's draws with reload_corpus.py --vector
// (re/export/stage40-evidence/pins-reload.md §10, §12). hi < lo is the original's rand() % 0.
class CrtRng final : public Rng {
public:
    explicit CrtRng(uint32_t seed) : seed_(seed) {}  // srand(seed)
    int roll(int lo, int hi) override {
        ++draws_;
        return lo + crtRand(seed_) % (hi - lo + 1);
    }
    int draws() const { return draws_; }

private:
    uint32_t seed_;
    int draws_ = 0;
};

class FixedRng final : public Rng {
public:
    explicit FixedRng(int v) : v_(v) {}
    int roll(int, int) override { return v_; }
private:
    int v_;
};

}  // namespace cwg2
