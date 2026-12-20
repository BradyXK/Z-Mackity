// Offline checks for the Z-Mackity DSP. No JUCE needed.
// Build: cmake target ZMackityDspTest. Exit code is non-zero on any failure.

#include <cstdlib>
#include <string>
#include "../Source/dsp/MackityStage.h"
#include "../Source/dsp/TempoLfo.h"
#include "../Source/dsp/ZMorphFilter.h"

#include <cstdio>
#include <random>
#include <vector>

namespace
{
int failures = 0;

void check (bool ok, const char* what, double value)
{
    std::printf ("  [%s] %-58s %10.2f\n", ok ? " ok " : "FAIL", what, value);
    if (! ok)
    {
        ++failures;
        if (const char* gha = std::getenv ("GITHUB_ACTIONS"); gha != nullptr && std::string (gha) == "true")
            std::printf ("::error title=DSP test::%s (value %g)\n", what, value); // shows on the run page
    }
}

double toDb (double x) { return 20.0 * std::log10 (std::max (x, 1e-12)); }

// Steady-state RMS gain of the filter for a sine, in dB.
double filterGainDb (double sr, double cutoff, double morph, double stages, double sineHz, double amp = 0.1)
{
    zm::ZMorphFilter f;
    f.prepare (sr);
    zm::ZMorphFilter::Params p;
    p.cutoffHz = cutoff;
    p.morph = morph;
    p.stages = stages;

    const int settle = (int) sr; // 1 s: covers the slow opamp DC blocker
    const int measure = (int) (sr * 0.5);
    double inSq = 0, outSq = 0;
    for (int i = 0; i < settle + measure; ++i)
    {
        const double x = amp * std::sin (2.0 * zm::kPi * sineHz * i / sr);
        double l = x, r = x;
        f.process (l, r, p);
        if (i >= settle)
        {
            inSq += x * x;
            outSq += l * l;
        }
    }
    return toDb (std::sqrt (outSq / inSq));
}

double mackityGainDb (double sr, double driveDb, double sineHz, double amp, double* peakOut = nullptr)
{
    zm::MackityStage m;
    m.prepare (sr);
    const double inTrim = std::pow (10.0, driveDb / 20.0);
    const int settle = (int) (sr * 2.0);
    const int measure = (int) (sr * 0.5);
    double inSq = 0, outSq = 0, peak = 0;
    for (int i = 0; i < settle + measure; ++i)
    {
        const double x = amp * std::sin (2.0 * zm::kPi * sineHz * i / sr);
        double l = x, r = x;
        m.process (l, r, inTrim, 1.0);
        if (i >= settle)
        {
            inSq += x * x;
            outSq += l * l;
            peak = std::max (peak, std::fabs (l));
        }
    }
    if (peakOut)
        *peakOut = peak;
    return toDb (std::sqrt (outSq / inSq));
}
} // namespace

int main()
{
    const double sr = 48000.0;

    std::printf ("Lowpass (morph 0%%), cutoff 1 kHz, 2 stages\n");
    check (std::fabs (filterGainDb (sr, 1000, 0.0, 2, 100)) < 1.5, "100 Hz passes near 0 dB", filterGainDb (sr, 1000, 0.0, 2, 100));
    check (filterGainDb (sr, 1000, 0.0, 2, 8000) < -30, "8 kHz attenuated > 30 dB", filterGainDb (sr, 1000, 0.0, 2, 8000));

    std::printf ("Bandpass (morph 50%%), cutoff 1 kHz, 2 stages\n");
    check (std::fabs (filterGainDb (sr, 1000, 0.5, 2, 1000)) < 1.5, "1 kHz passes near 0 dB", filterGainDb (sr, 1000, 0.5, 2, 1000));
    check (filterGainDb (sr, 1000, 0.5, 2, 100) < -15, "100 Hz attenuated > 15 dB", filterGainDb (sr, 1000, 0.5, 2, 100));
    check (filterGainDb (sr, 1000, 0.5, 2, 10000) < -15, "10 kHz attenuated > 15 dB", filterGainDb (sr, 1000, 0.5, 2, 10000));

    std::printf ("Highpass (morph 100%%), cutoff 1 kHz, 2 stages\n");
    check (std::fabs (filterGainDb (sr, 1000, 1.0, 2, 8000)) < 1.5, "8 kHz passes near 0 dB", filterGainDb (sr, 1000, 1.0, 2, 8000));
    check (filterGainDb (sr, 1000, 1.0, 2, 100) < -30, "100 Hz attenuated > 30 dB", filterGainDb (sr, 1000, 1.0, 2, 100));

    std::printf ("Slope: 4 stages steeper than 1 stage (LP 1 kHz, 4 kHz tone)\n");
    {
        const double one = filterGainDb (sr, 1000, 0.0, 1, 4000);
        const double four = filterGainDb (sr, 1000, 0.0, 4, 4000);
        check (four < one - 30, "4 stages at least 30 dB lower than 1 stage", four - one);
    }

    std::printf ("Level stays steady across a cutoff sweep (LP, 50 Hz tone)\n");
    {
        double lo = 1e9, hi = -1e9;
        for (double fc : { 200.0, 1000.0, 5000.0, 15000.0 })
        {
            const double g = filterGainDb (sr, fc, 0.0, 2, 50);
            lo = std::min (lo, g);
            hi = std::max (hi, g);
        }
        check (hi - lo < 3.0, "passband spread across 200 Hz..15 kHz under 3 dB", hi - lo);
    }

    std::printf ("Displayed response matches processed response (BP 2 kHz, 3 stages, 500 Hz)\n");
    {
        const auto c = zm::ZMorphFilter::computeCoeffs (2000, 0.5, sr);
        const double drawn = toDb (zm::ZMorphFilter::magnitude (c, 3, 500, sr));
        const double heard = filterGainDb (sr, 2000, 0.5, 3, 500);
        check (std::fabs (drawn - heard) < 2.0, "display within 2 dB of audio", drawn - heard);
    }

    std::printf ("Stability: noise at extreme settings and sample rates\n");
    {
        bool allFinite = true;
        double worstPeak = 0;
        std::mt19937 rng (1234);
        std::uniform_real_distribution<double> noise (-1.0, 1.0);
        for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (double morph : { 0.0, 0.25, 0.5, 0.75, 1.0 })
                for (double fc : { 20.0, 200.0, 2000.0, 20000.0 })
                    for (double stages : { 1.0, 2.5, 4.0 })
                    {
                        zm::ZMorphFilter f;
                        f.prepare (rate);
                        zm::MackityStage m;
                        m.prepare (rate);
                        zm::ZMorphFilter::Params p { fc, morph, stages, 16.0, 1.0 };
                        for (int i = 0; i < 4096; ++i)
                        {
                            double l = noise (rng) * 2.0, r = noise (rng) * 2.0;
                            f.process (l, r, p);
                            m.process (l, r, 100.0, 1.0);
                            if (! std::isfinite (l) || ! std::isfinite (r))
                                allFinite = false;
                            worstPeak = std::max (worstPeak, std::max (std::fabs (l), std::fabs (r)));
                        }
                    }
        check (allFinite, "no NaN/inf across 240 configurations", 0);
        check (worstPeak < 4.0, "output peak bounded (max drive both stages)", worstPeak);
    }

    std::printf ("Fast morph + cutoff modulation stays finite\n");
    {
        zm::ZMorphFilter f;
        f.prepare (sr);
        bool ok = true;
        for (int i = 0; i < (int) sr; ++i)
        {
            const double t = (double) i / sr;
            zm::ZMorphFilter::Params p;
            p.morph = 0.5 + 0.5 * std::sin (2 * zm::kPi * 20 * t);
            p.cutoffHz = 1000 * std::pow (2.0, 4.0 * std::sin (2 * zm::kPi * 13 * t));
            p.stages = 4;
            double l = 0.5 * std::sin (2 * zm::kPi * 110 * t), r = l;
            f.process (l, r, p);
            ok = ok && std::isfinite (l) && std::fabs (l) < 10.0;
        }
        check (ok, "20 Hz morph LFO + 13 Hz +-4 oct cutoff LFO", 0);
    }

    std::printf ("Mackity\n");
    {
        check (std::fabs (mackityGainDb (sr, 0, 1000, 0.05)) < 0.5, "small signal at 0 dB drive is ~unity", mackityGainDb (sr, 0, 1000, 0.05));
        double peak = 0;
        mackityGainDb (sr, 40, 1000, 0.5, &peak);
        check (peak < 1.5, "+40 dB drive peak bounded (resonant post-LP overshoots)", peak);
        check (mackityGainDb (44100, 0, 15000, 0.05) < 0.0, "rolls off ultrasonics region at 44.1k (15 kHz)", mackityGainDb (44100, 0, 15000, 0.05));
    }

    std::printf ("LFO\n");
    {
        zm::TempoLfo lfo;
        lfo.prepare (sr);
        // 1/4 at 120 BPM = 0.5 s per cycle.
        const double inc = (120.0 / 60.0) / zm::syncDivisions[zm::defaultSyncDivision].quarterNotes / sr;
        int wraps = 0;
        double prev = lfo.getPhase();
        for (int i = 0; i < (int) (sr * 2.0); ++i)
        {
            lfo.tick (zm::LfoShape::Sine, inc);
            if (lfo.getPhase() < prev)
                ++wraps;
            prev = lfo.getPhase();
        }
        check (wraps == 4, "1/4 at 120 BPM: 4 cycles in 2 s", wraps);

        double lo = 1, hi = -1;
        for (int s = 0; s < 6; ++s)
        {
            zm::TempoLfo l2;
            l2.prepare (sr);
            for (int i = 0; i < (int) sr; ++i)
            {
                const double v = l2.tick ((zm::LfoShape) s, 3.0 / sr);
                lo = std::min (lo, v);
                hi = std::max (hi, v);
            }
        }
        check (lo >= -1.0001 && hi <= 1.0001, "all shapes stay within -1..1", hi);
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILURES", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
