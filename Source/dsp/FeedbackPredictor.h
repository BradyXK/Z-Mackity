#pragma once

// Predicts the Feedback setting at which the feedback loop starts to self-oscillate, for the GUI.
//
// For quiet signals the loop is linear: filter(s) and their opamp stage -> Mackity's lowpasses and
// DC blockers -> 30 Hz highpass ->
// one sample of delay -> back to the input, times Feedback x feedbackMaxGain (drive and level
// are normalised out by the processor). It oscillates at a frequency where the loop's phase comes
// back round to zero and its gain there reaches 1. So the onset is 1 / (maxGain x |loop|) at the
// lowest-threshold zero-phase crossing. This matches the measured onset to within a few percent.

#include "ZMorphFilter.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace zm
{
struct LoopFilter
{
    ZCoeffs coeffs;
    double stages = 2.0;
    double gain = 1.0; // level of this filter in the loop (parallel balance), 0 = not in the loop
};

class FeedbackPredictor
{
public:
    // Returns the Feedback amount (0..1 scale; above 1 means it never oscillates) at which the loop
    // starts to ring on its own. mackityOn: 0..1 (Mackity's lowpasses are in the loop when on).
    static double onset (const LoopFilter& f1, const LoopFilter& f2, double mackityOn, double maxGain,
                         double highpassHz, double sampleRate)
    {
        using C = std::complex<double>;
        constexpr double pi = 3.14159265358979323846;

        const double mf = std::min (19160.0 / sampleRate, 0.45);
        const auto mackA = lowpass (mf, 0.431684981684982);
        const auto mackB = lowpass (mf, 1.1582298);
        const double hpA = std::exp (-2.0 * pi * highpassHz / sampleRate);
        const auto opamp = lowpass (std::min (15500.0 / sampleRate, 0.45), 0.935); // in each Z filter
        const double scale = sampleRate / 44100.0;
        const double filterDc = 0.00069 / scale, mackDcA = 0.001860867 / scale, mackDcB = 0.000287496 / scale;

        double best = 1.0e9;
        C prev;
        bool havePrev = false;
        const double top = sampleRate * 0.499;
        for (double hz = 10.0; hz < top; hz *= 1.002)
        {
            const C z1 = std::polar (1.0, -2.0 * pi * hz / sampleRate);
            C h = f1.gain * cascade (f1, z1);
            if (f2.gain > 0.0)
                h += f2.gain * cascade (f2, z1);
            const C op = biquad (opamp, z1);
            h *= dcBlocker (filterDc, z1) * op * op; // both filters share the same opamp stage
            const C mack = biquad (mackA, z1) * biquad (mackB, z1) * dcBlocker (mackDcA, z1) * dcBlocker (mackDcB, z1);
            h *= (1.0 - mackityOn) + mackityOn * mack;
            h *= (1.0 - z1) * ((1.0 + hpA) * 0.5) / (1.0 - hpA * z1); // feedback highpass
            h *= z1;                                                   // one-sample loop delay

            if (havePrev && std::imag (prev) * std::imag (h) <= 0.0 && std::real (h) > 0.0)
            {
                // Interpolate the gain at the zero crossing.
                const double t = std::imag (prev) / (std::imag (prev) - std::imag (h) + 1.0e-300);
                const double mag = std::abs (prev) + t * (std::abs (h) - std::abs (prev));
                if (mag > 1.0e-9)
                    best = std::min (best, 1.0 / (maxGain * mag));
            }
            prev = h;
            havePrev = true;
        }
        return best;
    }

    // Parallel routing sums both filters into the loop, which can double its gain where their
    // passbands overlap. This returns the factor (0.25..1) that brings the sum's peak back down to
    // the larger single filter's peak, so feedback behaves like the other modes. Split bands
    // (e.g. LP + HP) barely overlap and get close to 1.
    static double parallelNormalisation (const LoopFilter& f1, const LoopFilter& f2, double sampleRate)
    {
        constexpr double pi = 3.14159265358979323846;
        const double top = std::min (20000.0, sampleRate * 0.45);
        double peakSum = 0.0, peak1 = 0.0, peak2 = 0.0;
        for (double hz = 20.0; hz < top; hz *= 1.04)
        {
            const auto z1 = std::polar (1.0, -2.0 * pi * hz / sampleRate);
            const auto h1 = f1.gain * cascade (f1, z1);
            const auto h2 = f2.gain * cascade (f2, z1);
            peakSum = std::max (peakSum, std::abs (h1 + h2));
            peak1 = std::max (peak1, std::abs (h1));
            peak2 = std::max (peak2, std::abs (h2));
        }
        if (peakSum <= 1.0e-9)
            return 1.0;
        return std::clamp (std::max (peak1, peak2) / peakSum, 0.25, 1.0);
    }

private:
    struct Biquad
    {
        double a0, a1, a2, b1, b2;
    };

    static Biquad lowpass (double f, double reso)
    {
        const double K = std::tan (3.14159265358979323846 * f);
        const double norm = 1.0 / (1.0 + K / reso + K * K);
        const double a0 = K * K * norm;
        return { a0, 2.0 * a0, a0, 2.0 * (K * K - 1.0) * norm, (1.0 - K / reso + K * K) * norm };
    }

    // Airwindows DC blocker: x - lowpass(x), lowpass y += (x - y) * amount.
    static std::complex<double> dcBlocker (double amount, std::complex<double> z1)
    {
        return 1.0 - amount / (1.0 - (1.0 - amount) * z1);
    }

    static std::complex<double> biquad (const Biquad& b, std::complex<double> z1)
    {
        const auto z2 = z1 * z1;
        return (b.a0 + b.a1 * z1 + b.a2 * z2) / (1.0 + b.b1 * z1 + b.b2 * z2);
    }

    // The Z filter's stage cascade, with fractional stages crossfaded in as in ZMorphFilter.
    static std::complex<double> cascade (const LoopFilter& f, std::complex<double> z1)
    {
        const auto& c = f.coeffs;
        const auto one = biquad ({ c.a0, c.a1, c.a2, c.b1, c.b2 }, z1);
        const double stages = std::clamp (f.stages, 1.0, 4.0);
        auto total = one;
        for (int s = 1; s < 4; ++s)
        {
            const double wet = std::clamp (stages - s, 0.0, 1.0);
            if (wet > 0.0)
                total *= wet * one + (1.0 - wet);
        }
        return total;
    }
};
} // namespace zm
