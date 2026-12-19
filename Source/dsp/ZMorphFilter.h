#pragma once

// Z-plane morphing filter.
//
// Ported from Airwindows ZLowpass2 / ZBandpass2 / ZHighpass2 by Chris Johnson
// (MIT license). The three originals share one topology: input clip, up to four
// cascaded clipping biquads (transposed direct form II), then an "opamp" stage
// (DC blocker, 15.5 kHz lowpass, x - 0.1768x^5 soft clip, 15.5 kHz lowpass).
// They differ only in their numerator, Q and clip factor, so this class morphs
// LP -> BP -> HP by blending the numerators over a shared denominator. That is
// the same as crossfading the outputs of one filter, so there is no phase
// cancellation in the middle of the sweep.
//
// Differences from the originals:
//  - Cutoff is given in Hz and shared by all three types (the originals each map
//    their knob differently). The per-type clip factor is derived from the knob
//    position the original would need for that cutoff, so the voicing is kept.
//  - Output is level-compensated for the cutoff-dependent input trim and the
//    clip-factor gain, so sweeping the cutoff doesn't change loudness by ~25 dB.
//  - "Poles" is 1..4 stages directly; below one stage the originals blended in
//    the dry signal, which the plugin's Mix control already covers.

#include <algorithm>
#include <cmath>
#include <complex>

namespace zm
{
constexpr double kPi = 3.14159265358979323846;

struct MorphWeights
{
    double lp, bp, hp;
};

// 0 = lowpass, 0.5 = bandpass, 1 = highpass, linear crossfade in between.
inline MorphWeights morphWeights (double morph)
{
    morph = std::clamp (morph, 0.0, 1.0);
    if (morph < 0.5)
        return { 1.0 - 2.0 * morph, 2.0 * morph, 0.0 };
    return { 0.0, 2.0 - 2.0 * morph, 2.0 * morph - 1.0 };
}

struct ZCoeffs
{
    double a0 = 0, a1 = 0, a2 = 0, b1 = 0, b2 = 0;
    double clipFactor = 1.0; // input to each stage is divided by this (Airwindows voicing)
    double trim = 1.0;       // cutoff-dependent pre-filter trim (Airwindows voicing)
};

class ZMorphFilter
{
public:
    struct Params
    {
        double cutoffHz = 1000.0;
        double morph = 0.0;      // 0..1
        double stages = 2.0;     // 1..4, fractional values crossfade the next stage in
        double inputGain = 1.0;  // linear, drives the input clip and the stage clips
        double outputGain = 1.0; // linear
    };

    // sampleRate: the rate the filter runs at (higher when oversampling).
    // voicingRate: the rate the Airwindows trim and clip factor are worked out at. Passing the
    // host rate here keeps the sound the same at any oversampling factor. Defaults to sampleRate.
    static ZCoeffs computeCoeffs (double cutoffHz, double morph, double sampleRate, double voicingRate = 0.0)
    {
        if (voicingRate <= 0.0)
            voicingRate = sampleRate;
        const auto w = morphWeights (morph);
        ZCoeffs c;

        const double fn = std::clamp (cutoffHz / sampleRate, 5.0 / sampleRate, 0.45);
        const double voicedFn = std::clamp (cutoffHz / voicingRate, 5.0 / voicingRate, 0.45);
        const double reso = w.lp * 0.7071 + w.bp * 0.314 + w.hp * 1.0;
        const double K = std::tan (kPi * fn);
        const double norm = 1.0 / (1.0 + K / reso + K * K);

        const double lp = K * K * norm;
        const double bp = K / reso * norm;
        const double hp = norm;

        c.a0 = w.lp * lp + w.bp * bp + w.hp * hp;
        c.a1 = w.lp * 2.0 * lp - w.hp * 2.0 * hp;
        c.a2 = w.lp * lp - w.bp * bp + w.hp * hp;
        c.b1 = 2.0 * (K * K - 1.0) * norm;
        c.b2 = (1.0 - K / reso + K * K) * norm;

        // Knob position each original would need for this cutoff, then its clip factor.
        const double knobLp = std::min (1.0, std::cbrt (std::max (0.0, (voicedFn - 0.00162) * voicingRate / 18930.0)));
        const double knobBp = std::min (1.0, std::pow (std::max (0.0, (voicedFn - 0.00079) * voicingRate / 14300.0), 0.25));
        const double clipLp = 1.212 - (1.0 - knobLp) * 0.496;
        const double clipBp = 1.0 - (1.0 - knobBp) * 0.304;
        c.clipFactor = w.lp * clipLp + w.bp * clipBp + w.hp * 1.0; // ZHighpass2 doesn't use one

        c.trim = 0.1 + 3.712 * voicedFn;
        return c;
    }

    // Linear-region gain of the clip-factor divisions and stage crossfades.
    static double stageGain (double clipFactor, double stages)
    {
        stages = std::clamp (stages, 1.0, 4.0);
        double g = 1.0 / clipFactor; // before stage A
        for (int s = 1; s < 4; ++s)
        {
            const double wet = std::clamp (stages - s, 0.0, 1.0);
            if (wet > 0.0)
                g *= wet / clipFactor + (1.0 - wet);
        }
        return g / clipFactor; // after the last stage
    }

    // Magnitude of the whole cascade, compensated as in process(). For drawing.
    static double magnitude (const ZCoeffs& c, double stages, double hz, double sampleRate)
    {
        const double w = 2.0 * kPi * std::clamp (hz / sampleRate, 0.0, 0.5);
        const std::complex<double> z1 = std::polar (1.0, -w);
        const std::complex<double> z2 = z1 * z1;
        const auto h = (c.a0 + c.a1 * z1 + c.a2 * z2) / (1.0 + c.b1 * z1 + c.b2 * z2);
        const double m = std::abs (h);

        stages = std::clamp (stages, 1.0, 4.0);
        double total = m;
        for (int s = 1; s < 4; ++s)
        {
            const double wet = std::clamp (stages - s, 0.0, 1.0);
            if (wet > 0.0)
                total *= wet * m + (1.0 - wet); // ignores phase: close enough for a display
        }
        return total;
    }

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        iirAmount = 0.00069 / (sampleRate / 44100.0);

        // Fixed opamp-stage lowpass: 15.5 kHz, Q 0.935.
        const double f = std::min (15500.0 / sampleRate, 0.45);
        const double K = std::tan (kPi * f);
        const double reso = 0.935;
        const double norm = 1.0 / (1.0 + K / reso + K * K);
        opamp.a0 = K * K * norm;
        opamp.a1 = 2.0 * opamp.a0;
        opamp.a2 = opamp.a0;
        opamp.b1 = 2.0 * (K * K - 1.0) * norm;
        opamp.b2 = (1.0 - K / reso + K * K) * norm;

        reset();
    }

    void reset()
    {
        for (auto& s : stage)
            s = {};
        fixA = fixB = {};
        iirL = iirR = 0.0;
    }

    void process (double& left, double& right, const Params& p)
    {
        process (left, right, p, computeCoeffs (p.cutoffHz, p.morph, sampleRate));
    }

    // With coefficients worked out by the caller (p.cutoffHz and p.morph are ignored), so
    // they can be reused across several oversampled samples.
    void process (double& left, double& right, const Params& p, const ZCoeffs& c)
    {
        const double stages = std::clamp (p.stages, 1.0, 4.0);
        const double makeup = p.outputGain / (c.trim * stageGain (c.clipFactor, stages));

        left = processChannel (left, c, stages, p.inputGain, makeup, 0, iirL);
        right = processChannel (right, c, stages, p.inputGain, makeup, 1, iirR);
    }

private:
    struct State
    {
        double s1[2] = { 0, 0 };
        double s2[2] = { 0, 0 };
    };

    // Airwindows biquad: transposed direct form II with the output clipped at +-1
    // before it is fed back. The clip is a large part of the Z filters' sound.
    static double tickClipped (double x, const ZCoeffs& c, State& st, int ch)
    {
        double y = x * c.a0 + st.s1[ch];
        y = std::clamp (y, -1.0, 1.0);
        st.s1[ch] = x * c.a1 - y * c.b1 + st.s2[ch];
        st.s2[ch] = x * c.a2 - y * c.b2;
        return y;
    }

    static double tick (double x, const ZCoeffs& c, State& st, int ch)
    {
        const double y = x * c.a0 + st.s1[ch];
        st.s1[ch] = x * c.a1 - y * c.b1 + st.s2[ch];
        st.s2[ch] = x * c.a2 - y * c.b2;
        return y;
    }

    double processChannel (double x, const ZCoeffs& c, double stages, double inputGain,
                           double makeup, int ch, double& iir)
    {
        x *= inputGain;
        x = std::clamp (x, -1.0, 1.0);
        x *= c.trim;

        x /= c.clipFactor;
        x = tickClipped (x, c, stage[0], ch);
        double dry = x;

        for (int s = 1; s < 4; ++s)
        {
            const double wet = std::clamp (stages - s, 0.0, 1.0);
            if (wet <= 0.0)
            {
                stage[s].s1[ch] = stage[s].s2[ch] = 0.0; // start clean when it comes back in
                continue;
            }
            x /= c.clipFactor;
            const double y = tickClipped (x, c, stage[s], ch);
            x = dry = y * wet + dry * (1.0 - wet);
        }

        x /= c.clipFactor;

        // Opamp stage.
        if (std::fabs (iir) < 1.18e-37)
            iir = 0.0;
        iir = iir * (1.0 - iirAmount) + x * iirAmount;
        x -= iir;

        x = tick (x, opamp, fixA, ch);
        x = std::clamp (x, -1.0, 1.0);
        x -= x * x * x * x * x * 0.1768;
        x = tick (x, opamp, fixB, ch);

        return x * makeup;
    }

    double sampleRate = 44100.0;
    double iirAmount = 0.00069;
    ZCoeffs opamp;
    State stage[4];
    State fixA, fixB;
    double iirL = 0.0, iirR = 0.0;
};

} // namespace zm
