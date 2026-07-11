#pragma once
#include <cstdint>
#include <random>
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
private:
    std::mt19937 eng_;
};

class FixedRng final : public Rng {
public:
    explicit FixedRng(int v) : v_(v) {}
    int roll(int, int) override { return v_; }
private:
    int v_;
};

}  // namespace cwg2
