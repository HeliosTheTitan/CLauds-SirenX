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

// The two traces share FFT scratch space on the message thread. Keep
// roughly 85 ms of audio at common host rates for consistent bass resolution.
class SpectrumBands
{
public:
    static constexpr size_t count = 180;
    static constexpr float floorDb = -90.0f;
    static constexpr int maxOrder = 14;
    using Levels = std::array<float, count>;

    void prepare (float sampleRate)
    {
        int order = 12;
        while (order < maxOrder && sampleRate > 12.0f * float (1 << order)) ++order;
        n = 1 << order;
        fft = std::make_unique<juce::dsp::FFT> (order);
        window.resize (size_t (n));
        scratch.resize (size_t (2 * n));
        using Window = juce::dsp::WindowingFunction<float>;
        Window::fillWindowingTables (window.data(), window.size(), Window::hann, true);
        double sumSquares = 0;
        for (const auto w : window) sumSquares += double (w) * w;
        // One-sided peak amplitude squared, corrected for the window's
        // noise bandwidth. A full-scale sine reads 0 dBFS.
        powerScale = float (4.0 / (n * sumSquares));
        binHz = sampleRate / float (n);
        firstBin = std::max (1, juce::roundToInt (20.0f / binHz));
        lastBin = std::min (n / 2 - 1, juce::roundToInt (20000.0f / binHz));
        columns.resize (size_t (lastBin + 1));
        for (int k = firstBin; k <= lastBin; ++k)
            columns[size_t (k)] = column (float (k));
    }

    int size() const { return n; }

    void measure (const juce::AudioBuffer<float>* audio, Levels& levels)
    {
        Levels peaks {};
        if (audio != nullptr)
        {
            jassert (audio->getNumSamples() == n);
            for (int ch = 0; ch < audio->getNumChannels(); ++ch)
                analyse (audio->getReadPointer (ch), peaks);
        }

        // Fill gaps where log-spaced display points outnumber bass FFT
        // bins. A measured zero is different from an unsampled column.
        Levels db;
        db.fill (floorDb);
        size_t previous = 0;
        for (size_t i = 0; i < count; ++i)
        {
            if (peaks[i] <= 0) continue;
            db[i] = juce::jlimit (floorDb, 0.0f, 10.0f * std::log10 (peaks[i]));
            if (previous == 0 && peaks[0] <= 0) db[0] = db[i];
            for (auto j = previous + 1; j < i; ++j)
                db[j] = db[previous] + (db[i] - db[previous]) * float (j - previous) / float (i - previous);
            previous = i;
        }
        // Draw a narrow Gaussian envelope around tones on the log axis.
        // The maximum, rather than an average of neighbouring magnitudes,
        // keeps a lone tone at its calibrated level even at the top octave.
        Levels envelope = db;
        for (size_t distance = 1; distance <= 9; ++distance)
        {
            const auto drop = float (distance * distance);
            for (size_t i = distance; i < count; ++i)
            {
                envelope[i] = std::max (envelope[i], db[i - distance] - drop);
                envelope[i - distance] = std::max (envelope[i - distance], db[i] - drop);
            }
        }
        for (size_t i = 0; i < count; ++i)
        {
            const auto a = envelope[i == 0 ? i : i - 1], b = envelope[std::min (count - 1, i + 1)];
            const auto target = i > columns.back() ? floorDb
                                                   : std::max (envelope[i], 0.25f * (a + 2 * envelope[i] + b));
            levels[i] += (target > levels[i] ? 0.82f : 0.23f) * (target - levels[i]);
        }
    }

private:
    size_t column (float bin) const
    {
        const auto fraction = juce::jlimit (0.0f, 1.0f, frequencyPosition (bin * binHz));
        return size_t (juce::roundToInt (fraction * float (count - 1)));
    }

    void analyse (const float* samples, Levels& peaks)
    {
        if (juce::FloatVectorOperations::findMinAndMax (samples, n).getLength() < 1.0e-6f) return;
        auto* bins = scratch.data();
        juce::FloatVectorOperations::multiply (bins, samples, window.data(), n);
        fft->performFrequencyOnlyForwardTransform (bins, true);

        for (int k = firstBin; k <= lastBin; ++k)
        {
            const auto a = bins[k - 1], b = bins[k], c = bins[k + 1];
            auto i = columns[size_t (k)];
            auto power = b * b;
            if (b > 0 && b >= a && b > c)
            {
                // Collect the main lobe, including off-bin tones. DC and
                // Nyquist each have just one copy in a real FFT.
                for (int j = std::max (0, k - 2); j <= std::min (n / 2, k + 2); ++j)
                    if (j != k)
                        power += bins[j] * bins[j] * (j == 0 || j == n / 2 ? 0.5f : 1.0f);
                // Hann three-bin interpolation locates low notes between bins.
                if (k < 64)
                    i = column (float (k) + 2 * (c - a) / (a + 2 * b + c));
            }
            // Keep the stronger channel at each frequency. Summing the
            // waveforms here would cancel wide or opposite-polarity audio.
            peaks[i] = std::max (peaks[i], std::max (power * powerScale, 1.0e-9f));
        }
    }

    int n = 0, firstBin = 1, lastBin = 0;
    float powerScale = 0, binHz = 0;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, scratch;
    std::vector<size_t> columns;
};
}
