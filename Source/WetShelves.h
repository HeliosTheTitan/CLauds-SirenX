#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>

// Matched second-order shelving EQ for the wet return. The pole and zero
// frequencies straddle each knob symmetrically in the prewarped domain.
namespace WetShelves
{
constexpr float poleScale = 0.595662144f; // 10^(-18/80)
constexpr float midGain = poleScale * poleScale; // -9 dB at the knob
constexpr float gain = midGain * midGain;        // -18 dB at the shelf

struct Tuning
{
    Tuning (float lowHz, float highHz, float sampleRate) : rate (sampleRate)
    {
        const auto warp = [&] (float hz)
        {
            return std::tan (juce::MathConstants<float>::pi * std::min (hz / rate, 0.48f));
        };
        // At equal frequencies the two responses cancel down to a flat
        // -18 dB. Hold that limit if the handles cross, without moving them.
        lowPole = warp (lowHz) / poleScale;
        highPole = warp (std::max (lowHz, highHz)) * poleScale;
    }

    // Exact settled magnitude of the cascaded filters for the scope.
    float responseDb (float hz) const noexcept
    {
        if (hz >= rate * 0.5f) return -18.0f;
        const auto fourth = [] (double x) { return x * x * x * x; };
        const auto w = fourth (std::tan (juce::MathConstants<double>::pi * hz / rate));
        const auto lo = fourth (lowPole), hi = fourth (highPole);
        const auto lowPower = (w + gain * gain * lo) / (w + lo);
        const auto highPower = (gain * gain * w + hi) / (w + hi);
        return static_cast<float> (10.0 * std::log10 (lowPower * highPower));
    }

    float rate, lowPole, highPole;
};

// Trapezoidal state-variable sections. Mixing the three outputs places
// the zeros while preserving the existing smoothed pole sweeps.
struct Filter
{
    using Stereo = std::array<float, 2>;
    Stereo s1 {}, s2 {};

    void process (Stereo& signal, float g, bool lowShelf) noexcept
    {
        constexpr auto k = juce::MathConstants<float>::sqrt2;
        const auto scale = 1.0f / (1.0f + g * (g + k));
        for (size_t ch = 0; ch < 2; ++ch)
        {
            const auto h = (signal[ch] - (k + g) * s1[ch] - s2[ch]) * scale;
            const auto b = g * h + s1[ch];
            const auto l = g * b + s2[ch];
            s1[ch] = b + g * h;
            s2[ch] = l + g * b;
            signal[ch] = (lowShelf ? h + gain * l : gain * h + l) + k * midGain * b;
        }
    }
};
}
