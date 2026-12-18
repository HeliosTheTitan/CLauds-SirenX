#pragma once

#include "Artwork.h"
#include "CustomLookAndFeel.h"
#include "PluginProcessor.h"

// The decay view is a schematic of the requested envelope, not an impulse
// measurement. Scope is a live, Hann-windowed spectrum of the two audio taps.
class ResponseDisplay final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ResponseDisplay (SirenXAudioProcessor& p) : processor (p)
    {
        setTooltip ("Drag the gold pre-delay or blue decay handle. Switch to Scope to see input and wet audio.");
        refresh();
    }

    ~ResponseDisplay() override { endDrag(); }

    void refresh()
    {
        if (scope)
        {
            if (processor.audioFifo.pull (input.samples, wet.samples, n))
            {
                transform (input);
                transform (wet);
            }
            repaint();
            return;
        }

        const auto read = [this] (const char* id) { return processor.getAPVTS().getRawParameterValue (id)->load(); };
        const std::array<float, 5> next { read ("preDelay") * 0.001f, read ("decayTime"),
                                          read ("size"), read ("diffusion"), read ("damping") };
        if (next == settings)
            return;
        settings = next;
        if (dragging == nullptr)
            fitTimeAxis();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        using namespace Skin;
        g.fillAll (inset);
        g.setColour (edge);
        g.fillRect (0, 43, getWidth(), 1);

        const auto tab = [&] (int x, int w, const juce::Path& icon, const char* name, bool active)
        {
            auto colour = active ? ice : grey;
            g.setColour (colour);
            Artwork::stroke (g, icon, float (x + 13), 22, 0.69f, 1.65f);
            text (g, name, { x + 30, 0, w - 30, 44 }, 14, colour, true, juce::Justification::centredLeft);
            if (active)
                g.fillRect (x, 42, w, 2);
        };
        tab (18, 90, Artwork::envelope, "DECAY", ! scope);
        tab (125, 89, Artwork::scope, "SCOPE", scope);

        auto legend = [&] (int x, juce::Colour colour, const char* s)
        {
            g.setColour (colour);
            g.fillRoundedRectangle (float (x), 21, 16, 2.5f, 1.25f);
            text (g, s, { x + 23, 0, 100, 44 }, 13, colour, true, juce::Justification::centredLeft);
        };
        if (scope)
        {
            legend (332, grey, "INPUT");
            legend (427, blue, "WET");
            legend (506, gold, "CUTS");
        }
        else
        {
            legend (362, gold, "PRE-DELAY");
            legend (497, blue, "RT60");
        }

        for (int i = 0; i <= 6; ++i)
        {
            auto y = int (top) + i * 29;
            g.setColour (edge.withAlpha (0.72f));
            g.fillRect (int (left), y, int (width), 1);
            text (g, juce::String (-i * (scope ? 15 : 12)), { 0, y - 10, 39, 20 },
                  13, grey, false, juce::Justification::centredRight);
        }
        if (scope)
            drawScope (g);
        else
            drawDecay (g);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        auto hand = (e.y < 44 && e.x < 220) || (! scope && plotContains (e.position));
        setMouseCursor (hand ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.y < 44 && e.x < 220)
        {
            scope = e.x >= 116;
            refresh();
            repaint();
            return;
        }
        if (scope || ! plotContains (e.position))
            return;

        preDelayDrag = std::abs (e.position.x - onsetX()) < 15.0f;
        dragging = processor.getAPVTS().getParameter (preDelayDrag ? "preDelay" : "decayTime");
        dragging->beginChangeGesture();
        mouseDrag (e);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging == nullptr)
            return;
        float time = (e.position.x - left) * span / width;
        const auto& range = dragging->getNormalisableRange();
        const float value = preDelayDrag ? time * 1000.0f : time - settings[0];
        dragging->setValueNotifyingHost (dragging->convertTo0to1 (range.snapToLegalValue (value)));
        refresh();
    }

    void mouseUp (const juce::MouseEvent&) override { endDrag(); }

private:
    static constexpr float left = 49, top = 65, width = 528, bottom = top + 174;
    static constexpr int n = SirenXAudioProcessor::fftSize;
    struct Trace
    {
        std::vector<float> samples = std::vector<float> (2 * n);
        std::array<float, n / 2> magnitude {};
    };
    SirenXAudioProcessor& processor;
    juce::dsp::FFT fft { 11 };
    juce::dsp::WindowingFunction<float> window { n, juce::dsp::WindowingFunction<float>::hann };
    Trace input, wet;
    std::array<float, 5> settings {};
    juce::RangedAudioParameter* dragging = nullptr;
    bool scope = false, preDelayDrag = false;
    float span = 2.5f;

    static bool plotContains (juce::Point<float> point)
    {
        return juce::Rectangle<float> (left, top, width, bottom - top).expanded (8).contains (point);
    }

    float onsetX() const { return left + width * settings[0] / span; }

    void fitTimeAxis()
    {
        const auto end = settings[0] + settings[1];
        const auto step = end < 1 ? 0.25f : (end < 3 ? 0.5f : (end < 6 ? 1.0f : 2.0f));
        span = step * std::ceil (end * 1.07f / step);
    }

    void endDrag()
    {
        if (dragging != nullptr)
        {
            dragging->endChangeGesture();
            dragging = nullptr;
            fitTimeAxis();
            repaint();
        }
    }

    static void gridLine (juce::Graphics& g, float x, const juce::String& label)
    {
        g.setColour (Skin::edge.withAlpha (0.7f));
        g.fillRect (juce::roundToInt (x), int (top), 1, int (bottom - top));
        Skin::text (g, label, { juce::roundToInt (x) - 26, int (bottom) + 5, 52, 22 }, 13, Skin::grey);
    }

    void drawDecay (juce::Graphics& g)
    {
        using namespace Skin;
        for (int i = 0; i <= 5; ++i)
        {
            auto time = span * float (i) / 5;
            gridLine (g, left + width * float (i) / 5, i == 0 ? "0" : juce::String (time, span < 1 ? 2 : 1) + " s");
        }
        const float x0 = onsetX();
        const float length = settings[1] / span * width;
        const float x60 = x0 + length;
        const float y60 = bottom - 29;
        const float diffusion = settings[3] / 100;
        const float damping = settings[4] / 100;

        // Contours under the nominal -60 dB slope illustrate the spreading
        // and high-frequency absorption of the tail. No synthetic audio data.
        {
            juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (int (left), int (top), int (width), int (bottom - top));
            juce::Path fill;
            fill.addTriangle (x0, top, x0 + length * 1.2f, bottom, x0, bottom);
            g.setGradientFill (juce::ColourGradient (blue.withAlpha (0.50f), x0, top,
                                                     blue.withAlpha (0.03f), x0, bottom, false));
            g.fillPath (fill);

            for (int line = 0; line < 28; ++line)
            {
                const float v = float (line) / 28;
                juce::Path contour;
                contour.startNewSubPath (x0, bottom);
                for (int i = 0; i <= 220; ++i)
                {
                    float u = float (i) / 190;
                    float spread = u * 12 - v * 5 + settings[2] * 0.025f;
                    float wave = std::sin (spread) * std::cos (spread * 2.4f + v * 3)
                               + 0.52f * std::sin (u * 48 + v * 15);
                    float rise = 1 - std::exp (-u * (18 + diffusion * 32));
                    float height = rise * (1 - v) * (174 - u * 145)
                                 * (0.83f + (0.11f - 0.05f * diffusion) * wave)
                                 * std::exp (-damping * v * u * 4);
                    contour.lineTo (x0 + length * u, bottom - height);
                }
                const auto colour = ice.interpolatedWith (blue, v);
                g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.92f - 0.35f * v),
                                                         x0 + 0.18f * length, top, colour.withAlpha (0.0f),
                                                         x0 + 1.10f * length, top, false));
                g.strokePath (contour, juce::PathStrokeType (1));
            }
            g.setColour (blue);
            g.drawLine (x0, top, x0 + length * 1.2f, bottom, 2);
            g.setColour (gold);
            g.drawVerticalLine (juce::roundToInt (x0), top, bottom);
        }

        auto handle = [&] (float x, float y, juce::Colour colour)
        {
            g.setColour (inset);
            g.fillEllipse (x - 4, y - 4, 8, 8);
            g.setColour (colour);
            g.drawEllipse (x - 4, y - 4, 8, 8, 2);
        };
        handle (x0, top, gold);
        handle (x60, y60, ice);
        const int xLabel = juce::jmin (juce::roundToInt (x60) - 42, 490);
        text (g, juce::String (settings[1], 1) + " s", { xLabel, int (y60) - 40, 84, 22 }, 15, ice, true);
    }

    void transform (Trace& trace)
    {
        window.multiplyWithWindowingTable (trace.samples.data(), n);
        fft.performFrequencyOnlyForwardTransform (trace.samples.data(), true);
        for (size_t i = 0; i < trace.magnitude.size(); ++i)
            trace.magnitude[i] = juce::jmax (trace.magnitude[i] * 0.83f, trace.samples[i] * (2.0f / n));
    }

    void drawScope (juce::Graphics& g)
    {
        using namespace Skin;
        const auto xFor = [] (float hz) { return left + width * std::log10 (hz / 20) / 3; };
        for (int f : { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 })
            gridLine (g, xFor (float (f)), f < 1000 ? juce::String (f) : juce::String (f / 1000) + "k");

        auto sampleRate = float (processor.getSampleRate());
        if (sampleRate <= 0)
            sampleRate = 44100;
        auto trace = [&] (const Trace& data, juce::Colour colour)
        {
            juce::Path path;
            path.startNewSubPath (left, bottom);
            for (size_t i = 1; i < data.magnitude.size(); ++i)
            {
                const float hz = float (i) * sampleRate / n;
                if (hz > 20000) break;
                const auto db = juce::Decibels::gainToDecibels (data.magnitude[i], -90.0f);
                path.lineTo (juce::jmax (left, xFor (hz)), top - juce::jmin (0.0f, db) * (bottom - top) / 90);
            }
            g.setColour (colour);
            g.strokePath (path, juce::PathStrokeType (1.5f));
            path.lineTo (path.getCurrentPosition().x, bottom);
            path.closeSubPath();
            g.setColour (colour.withAlpha (0.18f));
            g.fillPath (path);
        };
        trace (input, grey);
        trace (wet, blue);
        g.setColour (gold);
        for (const auto* id : { "lowCut", "highCut" })
        {
            auto x = xFor (processor.getAPVTS().getRawParameterValue (id)->load());
            g.drawVerticalLine (juce::roundToInt (x), top, bottom);
            g.fillEllipse (x - 3.5f, top - 3.5f, 7, 7);
        }
    }
};
