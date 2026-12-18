#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>

namespace DisplayModel
{
// The last row is -72 dB, i.e. 1.2 times RT60. Reserving a fixed amount
// of time for pre-delay keeps the slope still when only pre-delay moves.
// Continuous scaling also avoids changing zoom at arbitrary time boundaries.
struct DecayAxis
{
    static constexpr float marginSeconds = 0.9f;
    static constexpr float tailScale = 72.0f / 60.0f;
    float onset, decay;

    float span() const noexcept { return marginSeconds + tailScale * decay; }
    float start() const noexcept { return onset / span(); }
    float handle() const noexcept { return (onset + decay) / span(); }
    float end() const noexcept { return (onset + tailScale * decay) / span(); }

    // Invert the same projection during drags. The playhead must follow the
    // mouse even as the time axis changes under it.
    float decayAt (float fraction) const noexcept
    {
        const auto x = juce::jlimit (DecayAxis { onset, 0.1f }.handle(),
                                     DecayAxis { onset, 15.0f }.handle(), fraction);
        return (marginSeconds * x - onset) / (1.0f - tailScale * x);
    }
};

inline float frequencyPosition (float hz) { return std::log10 (hz / 20.0f) / 3.0f; }
inline float frequencyAt (float x) { return 20.0f * std::pow (1000.0f, x); }

// Both traces use the same bank of overlapping, log-spaced power averages.
// Build the weights only on sample-rate changes. Each band spans at least
// one bin on either side, avoiding stair steps in the lowest octaves.
class SpectrumBands
{
public:
    static constexpr size_t count = 144;
    using Levels = std::array<float, count>;
    static constexpr int numBins = 1024;
    using Bins = std::array<float, numBins>;

    void prepare (float sampleRate)
    {
        weights.clear();
        weights.reserve (4096);
        for (size_t i = 0; i < count; ++i)
        {
            const float hz = frequencyAt (float (i) / float (count - 1));
            const float centre = juce::jmax (1.0f, hz * float (2 * numBins) / sampleRate);
            const float radius = juce::jmax (1.0f, centre * 0.10f);
            const int first = juce::jmax (1, int (std::floor (centre - radius)));
            const int last = juce::jmin (numBins - 1, int (std::ceil (centre + radius)));
            const auto start = weights.size();
            float total = 0;
            if (hz <= sampleRate * 0.5f)
                for (int k = first; k <= last; ++k)
                {
                    float w = juce::jmax (0.0f, 1 - std::abs (float (k) - centre) / radius);
                    total += w;
                    weights.push_back (w);
                }
            for (auto k = start; k < weights.size() && total > 0; ++k)
                weights[k] /= total;
            bands[i] = { size_t (first), start, weights.size() };
        }
    }

    void measure (const Bins& power, Levels& levels) const noexcept
    {
        Levels db;
        for (size_t i = 0; i < count; ++i)
        {
            const auto& band = bands[i];
            float energy = 0;
            size_t bin = band.bin;
            for (auto k = band.begin; k < band.end; ++k)
                energy += power[bin++] * weights[k];
            db[i] = juce::jlimit (-90.0f, 0.0f, 10.0f * std::log10 (juce::jmax (energy, 1.0e-9f)));
        }
        for (size_t i = 0; i < count; ++i)
        {
            const float local = 0.50f * db[i] + 0.25f * (db[i ? i - 1 : 0] + db[juce::jmin (count - 1, i + 1)]);
            auto& level = levels[i];
            level += (local > level ? 0.72f : 0.23f) * (local - level);
        }
    }

private:
    struct Band { size_t bin, begin, end; };
    std::array<Band, count> bands {};
    std::vector<float> weights;
};
}
