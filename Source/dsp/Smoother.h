#pragma once

#include <cmath>

namespace zm
{
// One-pole parameter smoother.
class Smoother
{
public:
    void prepare (double sampleRate, double timeSeconds)
    {
        coeff = std::exp (-1.0 / (timeSeconds * sampleRate));
    }

    void reset (double value) { current = target = value; }
    void setTarget (double value) { target = value; }
    double next() { return current = target + coeff * (current - target); }
    double getCurrent() const { return current; }

private:
    double coeff = 0.0;
    double current = 0.0;
    double target = 0.0;
};

} // namespace zm
