#pragma once

#include <JuceHeader.h>
#include <algorithm>
#include <array>
#include <cmath>

// Third-order Butterworth high-pass and low-pass filters on the wet return.
// Prewarp each cutoff independently, including when the handles cross.
namespace WetCuts
{
inline float effectiveHz (float hz, float sampleRate) noexcept
{
    return std::min (hz, 0.48f * sampleRate);
}

struct Tuning
{
    Tuning (float lowHz, float highHz, float sampleRate) : rate (sampleRate)
    {
        const auto warp = [&] (float hz)
        {
            return std::tan (juce::MathConstants<float>::pi * (effectiveHz (hz, rate) / rate));
        };
        lowPole = warp (lowHz);
        highPole = warp (highHz);
    }

    // Exact settled magnitude of the cascaded filters for the scope.
    float responseDb (float hz) const noexcept
    {
        if (hz <= 0 || hz >= rate * 0.5f) return -180.0f;
        const auto sixth = [] (double x) { const auto cube = x * x * x; return cube * cube; };
        const auto w = sixth (std::tan (juce::MathConstants<double>::pi * hz / rate));
        const auto lo = sixth (lowPole), hi = sixth (highPole);
        const auto power = (w / (w + lo)) * (hi / (w + hi));
        return static_cast<float> (10.0 * std::log10 (std::max (1.0e-18, power)));
    }

    float rate, lowPole, highPole;
};

// The normalized Butterworth denominator factors into (s + 1)(s² + s + 1).
// Cascade a one-pole and a Q=1 state-variable section. Both trapezoidal
// sections follow the same smoothed frequency during cutoff automation.
struct Filter
{
    using Stereo = std::array<float, 2>;
    Stereo first {}, s1 {}, s2 {};

    void process (Stereo& signal, float g, bool highPass) noexcept
    {
        const auto onePole = 1.0f / (1.0f + g);
        const auto twoPole = 1.0f / (1.0f + g * (g + 1.0f));
        for (size_t ch = 0; ch < 2; ++ch)
        {
            const auto high = (signal[ch] - first[ch]) * onePole;
            const auto low = first[ch] + g * high;
            first[ch] = low + g * high;

            const auto input = highPass ? high : low;
            const auto h = (input - (1.0f + g) * s1[ch] - s2[ch]) * twoPole;
            const auto b = g * h + s1[ch];
            const auto l = g * b + s2[ch];
            s1[ch] = b + g * h;
            s2[ch] = l + g * b;
            signal[ch] = highPass ? h : l;
        }
    }
};
}
