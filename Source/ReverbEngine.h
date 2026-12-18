/*
    SirenX — Solar Productions

    Stereo input diffusion and early reflections feed a 16-line feedback
    delay network. All storage belongs to the audio thread. Set parameters
    on that thread before processing a block, including after a reset.
*/
#pragma once

#include <JuceHeader.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

class ReverbEngine
{
public:
    void prepare (double sampleRate, int /*maximumBlockSize*/)
    {
        rate = static_cast<float> (sampleRate);
        const auto ms = rate * 0.001f;
        for (auto& d : preDelay) d.prepare (500.0f * ms);
        for (auto& d : reflections) d.prepare (85.0f * ms);
        for (auto& line : tank) line.delay.prepare (100.0f * ms);

        // Unequal lengths and alternating polarity avoid coherent L/R echoes.
        constexpr std::array<std::array<float, 5>, 2> lengths {{
            {{ 1.11f, 2.29f, 3.61f, 5.03f, 7.43f }},
            {{ 1.37f, 1.97f, 3.17f, 5.71f, 6.53f }}
        }};
        for (size_t ch = 0; ch < 2; ++ch)
            for (size_t i = 0; i < lengths[ch].size(); ++i)
                diffusers[ch][i].prepare (lengths[ch][i] * ms);

        attack = 1.0f - std::exp (-1.0f / (0.004f * rate));
        release = 1.0f - std::exp (-1.0f / (0.180f * rate));
        reset();
    }

    void reset() noexcept
    {
        for (auto& d : preDelay) d.clear();
        for (auto& d : reflections) d.clear();
        for (auto& channel : diffusers)
            for (auto& ap : channel) ap.delay.clear();

        for (size_t i = 0; i < tank.size(); ++i)
        {
            tank[i].delay.clear();
            tank[i].low = tank[i].bass = 0.0f;
            tank[i].phase = std::fmod (0.61803398875 * static_cast<double> (i), 1.0);
            tank[i].nextLfo = std::sin (juce::MathConstants<float>::twoPi * static_cast<float> (tank[i].phase));
        }
        lfoCountdown = 0;
        highPass = {};
        lowPass = {};
        envelope = 0.0f;
        duckGain = 1.0f;
        lastWet = {};
        initialise = dirty = true;
    }

    void setDecayTime (float s)  { feedbackDirty |= update (decay, s, 0.1f, 15.0f); }
    void setPreDelay (float ms)  { update (preMs, ms, 0.0f, 500.0f); }
    void setSize (float x)       { feedbackDirty |= update (size, x); }
    void setMix (float x)        { update (mix, x); }
    void setStereoWidth (float x) { update (width, x, 0.0f, 2.0f); }
    void setLowCut (float hz)    { update (lowCut, hz, 20.0f, 2000.0f); }
    void setHighCut (float hz)   { update (highCut, hz, 200.0f, 20000.0f); }
    void setDucking (float x)    { update (ducking, x); }
    void setDiffusion (float x)  { update (diffusion, x); }
    void setDamping (float x)    { feedbackDirty |= update (damping, x); }
    void setModRate (float hz)   { update (modRate, hz, 0.05f, 2.0f); }
    void setModDepth (float x)   { update (modDepth, x); }

    void setEarlyLate (float x)       { update (balance, x); }
    void setBassDecay (float ratio)   { feedbackDirty |= update (bassDecay, ratio, 0.5f, 1.5f); }
    void setBassCrossover (float hz)  { update (bassHz, hz, 80.0f, 800.0f); }

    void setCharacter (int index)
    {
        const auto next = std::clamp (index, 0, 2);
        feedbackDirty |= next != character;
        dirty |= next != character;
        character = next;
    }

    void setBypassed (bool bypass)
    {
        dirty |= bypassed != bypass;
        bypassed = bypass;
    }

    float getLastWetL() const noexcept    { return lastWet[0]; }
    float getLastWetR() const noexcept    { return lastWet[1]; }
    float getDuckingGain() const noexcept { return duckGain; }

    void processBlock (juce::AudioBuffer<float>& buffer)
    {
        processBlock (buffer, [] (float, float, float, float) {});
    }

    template <typename Observer>
    void processBlock (juce::AudioBuffer<float>& buffer, Observer&& observe)
    {
        if (rate <= 0.0f || buffer.getNumChannels() < 2 || buffer.getNumSamples() == 0)
            return;

        juce::ScopedNoDenormals noDenormals;
        if (dirty) setTargets();

        auto* left  = buffer.getWritePointer (0);
        auto* right = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const Stereo dry { std::isfinite (left[i]) ? left[i] : 0.0f,
                               std::isfinite (right[i]) ? right[i] : 0.0f };

            preTime.advance();
            room.advance();
            auto wet = reverberate (dry);
            highPass.process (wet, hp.getNextValue(), true);
            lowPass.process (wet, lp.getNextValue(), false);

            // Stereo-linked detector also responds to hard-panned and side-only signals.
            const auto level = std::max (std::abs (dry[0]), std::abs (dry[1]));
            envelope += (level > envelope ? attack : release) * (level - envelope);
            duckGain = 1.0f / (1.0f + 10.0f * amount.getNextValue() * envelope);

            const auto mid = (wet[0] + wet[1]) * 0.5f;
            const auto side = (wet[0] - wet[1]) * 0.5f * spread.getNextValue();
            lastWet = { (mid + side) * duckGain, (mid - side) * duckGain };
            observe (dry[0], dry[1], lastWet[0], lastWet[1]);

            const auto m = blend.getNextValue();
            left[i]  = (1.0f - m) * dry[0] + m * lastWet[0];
            right[i] = (1.0f - m) * dry[1] + m * lastWet[1];
        }
    }

private:
    using Stereo = std::array<float, 2>;
    using Ramp = juce::SmoothedValue<float>;
    static constexpr size_t lines = 16;
    using Frame = std::array<float, lines>;

    // Two stationary read heads avoid large Doppler sweeps. Coalesce rapid
    // automation so neither head moves while it is audible.
    struct Transition
    {
        float from = 0, to = 0, requested = 0, fraction = 1, step = 0;

        void start (float value, float duration)
        {
            from = to = requested = value;
            fraction = 1.0f;
            step = 1.0f / duration;
        }

        void advance()
        {
            if (fraction >= 1.0f && ! juce::approximatelyEqual (to, requested))
            {
                from = to;
                to = requested;
                fraction = 0;
            }
            fraction = std::min (1.0f, fraction + step);
        }
    };

    struct Delay
    {
        std::vector<float> data;
        size_t write = 0, mask = 0;

        void prepare (float maximum)
        {
            size_t length = 8;
            while (length < static_cast<size_t> (maximum) + 5) length <<= 1;
            data.resize (length);
            mask = length - 1;
        }

        void clear()
        {
            std::fill (data.begin(), data.end(), 0.0f);
            write = 0;
        }

        void push (float x)
        {
            data[write] = x;
            write = (write + 1) & mask;
        }

        float read (size_t samples) const { return data[(write - samples) & mask]; }

        // Third-order Lagrange interpolation preserves more high frequencies
        // through repeated trips around the tank than a two-point lerp.
        float cubic (float samples) const
        {
            const auto whole = static_cast<int> (samples);
            const auto n = static_cast<size_t> (whole);
            const auto t = samples - static_cast<float> (whole);
            const auto a = read (n - 1), b = read (n), c = read (n + 1), d = read (n + 2);
            return b + t * ((c - b) + (t - 1.0f) *
                ((a - 2.0f * b + c) * 0.5f + (t + 1.0f) * (d - 3.0f * (c - b) - a) / 6.0f));
        }

        // Whole-sample geometry keeps unmodulated paths free of interpolation
        // loss. After push(), one sample back is the current input.
        float tap (const Transition& time, float scale) const
        {
            const auto target = read (1 + static_cast<size_t> (time.to * scale + 0.5f));
            if (time.fraction >= 1.0f) return target;
            const auto old = read (1 + static_cast<size_t> (time.from * scale + 0.5f));
            return old + (target - old) * time.fraction;
        }

        float modulated (const Transition& time, float scale, float offset) const
        {
            const auto length = static_cast<int> (time.to * scale + 0.5f);
            if (time.fraction >= 1.0f && juce::exactlyEqual (offset, 0.0f))
                return read (static_cast<size_t> (length));
            const auto target = cubic (static_cast<float> (length) + offset);
            if (time.fraction >= 1.0f) return target;
            const auto old = cubic (static_cast<float> (static_cast<int> (time.from * scale + 0.5f)) + offset);
            return old + (target - old) * time.fraction;
        }
    };

    struct AllPass
    {
        Delay delay;
        size_t length = 0;

        void prepare (float samples)
        {
            delay.prepare (samples);
            length = static_cast<size_t> (std::max (1.0f, std::round (samples)));
        }

        float process (float x, float gain)
        {
            const auto y = delay.read (length) - gain * x;
            delay.push (x + gain * y);
            return y;
        }
    };

    // Butterworth filters with trapezoidal integrators. Ramp the prewarped
    // frequency rather than interpolating potentially unstable biquad poles.
    struct CutFilter
    {
        Stereo s1 {}, s2 {};

        void process (Stereo& signal, float g, bool high)
        {
            constexpr auto q = juce::MathConstants<float>::sqrt2;
            const auto scale = 1.0f / (1.0f + g * (g + q));
            for (size_t ch = 0; ch < 2; ++ch)
            {
                const auto h = (signal[ch] - (q + g) * s1[ch] - s2[ch]) * scale;
                const auto b = g * h + s1[ch];
                const auto l = g * b + s2[ch];
                s1[ch] = b + g * h;
                s2[ch] = l + g * b;
                signal[ch] = high ? h : l;
            }
        }
    };

    struct Line
    {
        Delay delay;
        double phase = 0;
        float lfo = 0, lfoStep = 0, nextLfo = 0;
        float low = 0, bass = 0;
    };

    // All feedback gains use the same fade. Interpolating one contiguous
    // bank from two stable endpoints also avoids accumulating rounding error.
    struct Gains
    {
        Frame mid {}, bassOffset {}, treble {}, send {};
    };

    static void interpolate (Frame& out, const Frame& from, const Frame& to, float t)
    {
        for (size_t i = 0; i < lines; ++i)
            out[i] = from[i] + (to[i] - from[i]) * t;
    }

    void advanceGains()
    {
        if (! gainFade.isSmoothing()) return;
        const auto t = gainFade.getNextValue();
        if (! gainFade.isSmoothing())
        {
            gains = nextGains;
            return;
        }
        interpolate (gains.mid, oldGains.mid, nextGains.mid, t);
        interpolate (gains.treble, oldGains.treble, nextGains.treble, t);
        interpolate (gains.bassOffset, oldGains.bassOffset, nextGains.bassOffset, t);
        interpolate (gains.send, oldGains.send, nextGains.send, t);
    }

    struct Voice
    {
        float scale, reflections, diffusionBias, crossover, hfLoss, excursionMs;
    };

    // Plate has tight, bright arrivals. Vintage has darker, moving echoes.
    // Modern leaves more space around the source and preserves transients.
    static constexpr std::array<Voice, 3> voices {{
        { 0.67f, 0.30f,  0.22f, 4600.0f, 3.0f, 0.46f },
        { 0.89f, 0.49f, -0.10f, 2000.0f, 8.0f, 1.32f },
        { 1.00f, 0.40f,  0.00f, 3400.0f, 5.0f, 0.74f }
    }};

    // Prime reference lengths at 48 kHz. Longest possible delay is under
    // 98 ms including modulation. Shortest stays above 2 ms.
    static constexpr Frame lengths48 { 641, 811, 953, 1019, 1213, 1367, 1429, 1553,
                                      1663, 1801, 2011, 2129, 2281, 2467, 2633, 2851 };

    bool update (float& parameter, float value, float minimum = 0, float maximum = 1)
    {
        if (! std::isfinite (value)) return false;
        const auto next = std::clamp (value, minimum, maximum);
        if (juce::approximatelyEqual (next, parameter)) return false;
        parameter = next;
        dirty = true;
        return true;
    }

    void target (Ramp& ramp, float value, double seconds = 0.025) const
    {
        if (initialise)
        {
            ramp.reset (rate, seconds);
            ramp.setCurrentAndTargetValue (value);
        }
        else
            ramp.setTargetValue (value);
    }

    float warp (float hz) const
    {
        return std::tan (juce::MathConstants<float>::pi * std::min (hz / rate, 0.48f));
    }

    void setTargets()
    {
        const auto& voice = voices[static_cast<size_t> (character)];
        const auto scale = (0.4f + 1.2f * size) * voice.scale;
        const auto distance = scale * rate / 48000.0f;
        const auto pre = preMs * rate * 0.001f;
        if (initialise)
        {
            room.start (distance, 0.040f * rate);
            preTime.start (pre, 0.020f * rate);
        }
        room.requested = distance;
        preTime.requested = pre;
        target (blend, bypassed ? 0.0f : mix, 0.012);
        target (spread, width);
        target (amount, ducking);
        target (hp, warp (lowCut));
        target (lp, warp (highCut));
        target (speed, modRate / rate);
        target (depth, modDepth * voice.excursionMs * rate * 0.001f, 0.100);
        // Centre retains the factory voicing. Attenuate only the opposite
        // field on either side, keeping both engines running for automation.
        target (earlyGain, voice.reflections * std::min (1.0f, 2.0f * (1.0f - balance)));
        target (lateGain, std::min (1.0f, 2.0f * balance));
        const auto density = diffusion + voice.diffusionBias * diffusion * (1 - diffusion) * 2;
        const auto angle = density * juce::MathConstants<float>::halfPi;
        target (direct, std::cos (angle));
        target (diffuse, std::sin (angle));

        // The bass shelf and treble damping share one mid-band gain.
        const auto lowSplit = warp (bassHz);
        target (bassSplit, lowSplit / (1.0f + lowSplit));
        const auto split = warp (voice.crossover);
        target (crossover, split / (1.0f + split));
        if (initialise || feedbackDirty)
        {
            updateGains (voice, scale);
            feedbackDirty = false;
        }
        dirty = initialise = false;
    }

    void updateGains (const Voice& voice, float scale)
    {
        // Allocate -60 dB per RT60 in each band using the path length.
        // Absolute gains stay below unity even with extended bass decay.
        for (size_t i = 0; i < lines; ++i)
        {
            const auto seconds = lengths48[i] * scale / 48000.0f;
            const auto logGain = -6.90775528f * seconds / decay;
            const auto gain = std::exp (logGain);
            nextGains.mid[i] = gain;
            nextGains.bassOffset[i] = std::exp (logGain / bassDecay) - gain;
            nextGains.treble[i] = std::exp (logGain * (1 + voice.hfLoss * damping * damping));
            // Compensate for the energy accumulated over repeated returns.
            nextGains.send[i] = std::sqrt (1.0f - gain * gain);
        }
        gainFade.reset (rate, 0.040);
        if (initialise)
            gains = nextGains;
        else
        {
            oldGains = gains;
            gainFade.setCurrentAndTargetValue (0);
            gainFade.setTargetValue (1);
        }
    }

    // Normalised Walsh-Hadamard scattering costs only adds and subtracts
    // plus a single 1/sqrt(16) scale. It preserves the sum of squares.
    static void scatter (Frame& frame)
    {
        for (size_t stride = 1; stride < lines; stride *= 2)
            for (size_t i = 0; i < lines; i += 2 * stride)
                for (size_t j = i; j < i + stride; ++j)
                {
                    const auto a = frame[j], b = frame[j + stride];
                    frame[j] = a + b;
                    frame[j + stride] = a - b;
                }
        for (auto& v : frame) v *= 0.25f;
    }

    Stereo lateField (Stereo input)
    {
        static constexpr Frame rateRatios { 0.73f, 1.12f, 0.88f, 1.31f, 0.57f, 1.03f, 0.93f, 1.21f,
                                           1.43f, 0.64f, 0.97f, 1.17f, 0.81f, 1.39f, 0.69f, 1.07f };
        static constexpr Frame sendSign { 1, -1, -1, 1, -1, 1, 1, 1, 1, -1, 1, -1, -1, -1, -1, 1 };
        static constexpr Frame leftSign { 1, 1, -1, 1, 1, -1, 1, -1, -1, 1, -1, -1, 1, -1, -1, 1 };
        static constexpr Frame rightSign { -1, 1, 1, -1, 1, -1, -1, -1, 1, 1, -1, 1, -1, -1, 1, 1 };

        // The fastest LFO is under 3 Hz. Interpolate short sine segments
        // instead of calling sin once per line per sample. Endpoints use
        // double-precision phase so arbitrarily long tails cannot drift.
        constexpr int period = 16;
        if (lfoCountdown == 0)
        {
            const auto advance = speed.skip (period) * period;
            for (size_t i = 0; i < lines; ++i)
            {
                auto& line = tank[i];
                line.lfo = line.nextLfo;
                line.phase += advance * rateRatios[i];
                if (line.phase >= 1.0) line.phase -= 1.0;
                line.nextLfo = std::sin (juce::MathConstants<float>::twoPi * static_cast<float> (line.phase));
                line.lfoStep = (line.nextLfo - line.lfo) / period;
            }
            lfoCountdown = period;
        }
        --lfoCountdown;
        advanceGains();
        const auto bassCorner = bassSplit.getNextValue();
        const auto excursion = depth.getNextValue();
        const auto split = crossover.getNextValue();
        Frame feedback;
        Stereo output {};
        for (size_t i = 0; i < lines; ++i)
        {
            auto& line = tank[i];
            line.lfo += line.lfoStep;
            const auto sample = line.delay.modulated (room, lengths48[i], excursion * line.lfo);
            output[0] += sample * leftSign[i];
            output[1] += sample * rightSign[i];

            const auto delta = (sample - line.low) * split;
            const auto lowMid = line.low + delta;
            line.low = lowMid + delta;
            const auto bassDelta = (sample - line.bass) * bassCorner;
            const auto bass = line.bass + bassDelta;
            line.bass = bass + bassDelta;
            feedback[i] = gains.mid[i] * lowMid
                        + gains.treble[i] * (sample - lowMid)
                        + gains.bassOffset[i] * bass;
        }
        scatter (feedback);
        for (size_t i = 0; i < lines; ++i)
        {
            // Break symmetric return paths with a fixed row permutation.
            const auto excitation = input[i % 2] * sendSign[i] * gains.send[i];
            tank[i].delay.push (feedback[(5 * i + 3) % lines] + excitation);
        }
        return { output[0] * 0.25f, output[1] * 0.25f };
    }

    Stereo reverberate (Stereo input)
    {
        static constexpr std::array<float, 5> coefficients { 0.71f, -0.68f, 0.62f, -0.59f, 0.54f };
        const auto dryGain = direct.getNextValue();
        const auto diffuseGain = diffuse.getNextValue();
        Stereo feed {};
        for (size_t ch = 0; ch < 2; ++ch)
        {
            preDelay[ch].push (input[ch]);
            const auto dry = preDelay[ch].tap (preTime, 1.0f);
            auto x = dry;
            for (size_t i = 0; i < coefficients.size(); ++i)
            {
                x = diffusers[ch][i].process (x, coefficients[i]);
                if (i == 1) reflections[ch].push (dry * dryGain + x * diffuseGain);
            }
            feed[ch] = dry * dryGain + x * diffuseGain;
        }

        auto output = lateField (feed);
        // Alternating ipsilateral and cross-room paths. Different arrival
        // times maintain a stereo field even for centred sources.
        static constexpr std::array<float, 8> leftTimes  { 103, 311, 493, 769, 937, 1319, 1669, 2161 };
        static constexpr std::array<float, 8> rightTimes { 151, 277, 571, 673, 1091, 1193, 1789, 2347 };
        static constexpr std::array<float, 8> weights { 0.54f, -0.48f, 0.42f, 0.35f, -0.29f, 0.24f, -0.18f, 0.14f };
        Stereo early {};
        for (size_t i = 0; i < weights.size(); ++i)
        {
            early[0] += weights[i] * reflections[i % 2].tap (room, leftTimes[i]);
            early[1] += weights[i] * reflections[1 - i % 2].tap (room, rightTimes[i]);
        }
        const auto e = earlyGain.getNextValue(), l = lateGain.getNextValue();
        return { l * output[0] + e * early[0], l * output[1] + e * early[1] };
    }

    std::array<Delay, 2> preDelay, reflections;
    std::array<std::array<AllPass, 5>, 2> diffusers;
    std::array<Line, lines> tank;
    Transition room, preTime;
    CutFilter highPass, lowPass;
    Ramp hp, lp, spread, blend, amount, speed, depth, crossover, earlyGain, direct, diffuse;

    Gains gains, oldGains, nextGains;
    bool feedbackDirty = true;
    Ramp bassSplit, lateGain, gainFade;
    int lfoCountdown = 0;
    float balance = 0.5f, bassDecay = 1.0f, bassHz = 250.0f;
    float rate = 0, attack = 0, release = 0, envelope = 0, duckGain = 1;
    Stereo lastWet {};

    float decay = 2, preMs = 35, size = 0.5f, mix = 0.5f, width = 1;
    float lowCut = 20, highCut = 12000, ducking = 0;
    float diffusion = 0.75f, damping = 0.45f, modRate = 0.35f, modDepth = 0.25f;
    int character = 2;
    bool bypassed = false, initialise = true, dirty = true;
};
