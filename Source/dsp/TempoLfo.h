#pragma once

// Tempo-syncable LFO. Bipolar output (-1..1).
// When synced and the host is playing, the processor sets the phase from the
// host's beat position at the start of each block, so the LFO stays locked to
// the bar. Otherwise it free-runs, or restarts from phase 0 on each retrigger.

#include <array>
#include <cmath>
#include <cstdint>

namespace zm
{
enum class LfoShape
{
    Sine = 0,
    Triangle,
    SawUp,
    SawDown,
    Square,
    SampleHold
};

inline constexpr std::array<const char*, 6> lfoShapeNames { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "S&H" };

struct SyncDivision
{
    const char* name;
    double quarterNotes; // length of one LFO cycle
};

// Slowest to fastest.
inline constexpr std::array<SyncDivision, 20> syncDivisions { {
    { "4 bars", 16.0 },
    { "2 bars", 8.0 },
    { "1/1 D", 6.0 },
    { "1 bar", 4.0 },
    { "1/2 D", 3.0 },
    { "1/1 T", 8.0 / 3.0 },
    { "1/2", 2.0 },
    { "1/4 D", 1.5 },
    { "1/2 T", 4.0 / 3.0 },
    { "1/4", 1.0 },
    { "1/8 D", 0.75 },
    { "1/4 T", 2.0 / 3.0 },
    { "1/8", 0.5 },
    { "1/16 D", 0.375 },
    { "1/8 T", 1.0 / 3.0 },
    { "1/16", 0.25 },
    { "1/32 D", 0.1875 },
    { "1/16 T", 1.0 / 6.0 },
    { "1/32", 0.125 },
    { "1/32 T", 1.0 / 12.0 },
} };

inline constexpr int defaultSyncDivision = 9; // 1/4

class TempoLfo
{
public:
    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        // ~1.5 ms slew so square, saw and S&H steps don't click when modulating drive.
        slewCoeff = std::exp (-1.0 / (0.0015 * sampleRate));
        reset();
    }

    void reset()
    {
        phase = 0.0;
        held = nextRandom();
        smoothed = 0.0;
        primed = false;
    }

    // Jump to a phase (0..1), e.g. from the host's beat position.
    void setPhase (double newPhase)
    {
        newPhase -= std::floor (newPhase);
        if (newPhase < phase && phase - newPhase > 0.5)
            held = nextRandom(); // crossed a cycle boundary
        phase = newPhase;
    }

    double getPhase() const { return phase; }

    // Restart the cycle (and pick a new S&H value). The output slew smooths the jump.
    void retrigger()
    {
        phase = 0.0;
        held = nextRandom();
    }

    static double shapeValue (LfoShape shape, double p, double heldValue)
    {
        switch (shape)
        {
            case LfoShape::Sine:
                return std::sin (2.0 * 3.14159265358979323846 * p);
            case LfoShape::Triangle:
                if (p < 0.25)
                    return 4.0 * p;
                if (p < 0.75)
                    return 2.0 - 4.0 * p;
                return 4.0 * p - 4.0;
            case LfoShape::SawUp:
                return 2.0 * p - 1.0;
            case LfoShape::SawDown:
                return 1.0 - 2.0 * p;
            case LfoShape::Square:
                return p < 0.5 ? 1.0 : -1.0;
            case LfoShape::SampleHold:
                return heldValue;
        }
        return 0.0;
    }

    // Returns the value at the current phase, then advances by `increment` cycles.
    double tick (LfoShape shape, double increment)
    {
        const double raw = shapeValue (shape, phase, held);
        if (! primed)
        {
            smoothed = raw;
            primed = true;
        }
        smoothed = raw + slewCoeff * (smoothed - raw);

        phase += increment;
        if (phase >= 1.0)
        {
            phase -= std::floor (phase);
            held = nextRandom();
        }
        return smoothed;
    }

    double getHeld() const { return held; }

private:
    double nextRandom()
    {
        // xorshift32, mapped to -1..1
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return (double) rng / 2147483647.5 - 1.0;
    }

    double sampleRate = 44100.0;
    double slewCoeff = 0.0;
    double phase = 0.0;
    double held = 0.0;
    double smoothed = 0.0;
    bool primed = false;
    uint32_t rng = 0x9E3779B9u;
};

} // namespace zm
