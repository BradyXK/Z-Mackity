#pragma once

// Mackity distortion, ported from Airwindows Mackity by Chris Johnson (MIT license).
// DC blocker -> input trim -> 19.16 kHz lowpass -> clip and x - 0.1768x^5 ->
// 19.16 kHz lowpass (higher Q) -> DC blocker -> output pad.
// The only change is that the lowpass is capped at 0.45 x sample rate, so it
// stays stable below 42.6 kHz.

#include <algorithm>
#include <cmath>

namespace zm
{
class MackityStage
{
public:
    void prepare (double sampleRate)
    {
        const double overallScale = sampleRate / 44100.0;
        iirAmountA = 0.001860867 / overallScale;
        iirAmountB = 0.000287496 / overallScale;

        const double f = std::min (19160.0 / sampleRate, 0.45);
        makeLowpass (filterA, f, 0.431684981684982);
        makeLowpass (filterB, f, 1.1582298);
        reset();
    }

    void reset()
    {
        for (auto& st : stateA)
            st = {};
        for (auto& st : stateB)
            st = {};
        iirA[0] = iirA[1] = iirB[0] = iirB[1] = 0.0;
    }

    // inTrim: linear drive (Airwindows "In Trim" A maps to (10A)^2, so 1.0 = A of 0.1).
    // outPad: linear output level, 0..1.
    void process (double& left, double& right, double inTrim, double outPad)
    {
        left = processChannel (left, 0, inTrim, outPad);
        right = processChannel (right, 1, inTrim, outPad);
    }

private:
    struct Coeffs
    {
        double a0 = 0, a1 = 0, a2 = 0, b1 = 0, b2 = 0;
    };

    struct Df1State
    {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    };

    static void makeLowpass (Coeffs& c, double freq, double reso)
    {
        const double K = std::tan (3.14159265358979323846 * freq);
        const double norm = 1.0 / (1.0 + K / reso + K * K);
        c.a0 = K * K * norm;
        c.a1 = 2.0 * c.a0;
        c.a2 = c.a0;
        c.b1 = 2.0 * (K * K - 1.0) * norm;
        c.b2 = (1.0 - K / reso + K * K) * norm;
    }

    static double df1 (double x, const Coeffs& c, Df1State& s)
    {
        const double y = c.a0 * x + c.a1 * s.x1 + c.a2 * s.x2 - c.b1 * s.y1 - c.b2 * s.y2;
        s.x2 = s.x1;
        s.x1 = x;
        s.y2 = s.y1;
        s.y1 = y;
        return y;
    }

    static void dcBlock (double& x, double& iir, double amount)
    {
        if (std::fabs (iir) < 1.18e-37)
            iir = 0.0;
        iir = iir * (1.0 - amount) + x * amount;
        x -= iir;
    }

    double processChannel (double x, int ch, double inTrim, double outPad)
    {
        dcBlock (x, iirA[ch], iirAmountA);
        x *= inTrim;
        x = df1 (x, filterA, stateA[ch]);
        x = std::clamp (x, -1.0, 1.0);
        x -= x * x * x * x * x * 0.1768;
        x = df1 (x, filterB, stateB[ch]);
        dcBlock (x, iirB[ch], iirAmountB);
        return x * outPad;
    }

    double iirAmountA = 0.001860867, iirAmountB = 0.000287496;
    Coeffs filterA, filterB;
    Df1State stateA[2], stateB[2];
    double iirA[2] = { 0, 0 }, iirB[2] = { 0, 0 };
};

} // namespace zm
