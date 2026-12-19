#pragma once

#include "Artwork.h"
#include "DisplayModel.h"
#include "CustomLookAndFeel.h"
#include "PluginProcessor.h"
#include "WetShelves.h"

// The decay view is a schematic of the requested envelope, not an impulse
// measurement. Scope is a live, Hann-windowed spectrum of the two audio taps.
class ResponseDisplay final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ResponseDisplay (SirenXAudioProcessor& p) : processor (p)
    {
        setOpaque (true);
        setTooltip ("Drag the gold pre-delay or blue decay handle. In Scope, drag the gold filter handles to shape the wet return.");
        refresh();
    }

    ~ResponseDisplay() override { endDrag(); }

    void refresh()
    {
        if (scope)
        {
            refreshScope();
            return;
        }

        const DisplayModel::DecayAxis next { read ("preDelay") * 0.001f, read ("decayTime") };
        const std::array<float, 3> nextShape { read ("size"), read ("diffusion"), read ("damping") };
        if (contours.isValid() && nextShape == shape && juce::approximatelyEqual (axis.decay, next.decay)
            && juce::approximatelyEqual (axis.onset, next.onset))
            return;

        axis = next;
        if (nextShape != shape || ! contours.isValid())
        {
            shape = nextShape;
            renderContours();
        }
        repaint (0, 44, getWidth(), getHeight() - 44);
    }

    void paint (juce::Graphics& g) override
    {
        // Cache only fixed artwork at device resolution. Scope FFT frames
        // and pre-delay edits leave the grid and all its labels untouched.
        const auto scale = juce::jlimit (1.0f, 3.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const int w = juce::roundToInt (float (getWidth()) * scale), h = juce::roundToInt (float (getHeight()) * scale);
        if (w <= 0 || h <= 0) return;
        if (grid.getWidth() != w || grid.getHeight() != h || gridScope != scope)
        {
            if (grid.getWidth() != w || grid.getHeight() != h)
                grid = juce::Image (juce::Image::RGB, w, h, false);
            gridScope = scope;
            juce::Graphics background (grid);
            background.addTransform (juce::AffineTransform::scale (scale));
            drawGrid (background);
        }
        g.drawImage (grid, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
        if (scope) drawScope (g);
        else drawDecay (g);
    }

private:
    void drawGrid (juce::Graphics& g)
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
            legend (294, grey, "INPUT");
            legend (389, blue, "WET");
            legend (468, shelfColour, "CUTS  -18 dB");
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
        {
            for (int f : { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 })
                gridLine (g, xFor (DisplayModel::frequencyPosition (float (f))),
                          f < 1000 ? juce::String (f) : juce::String (f / 1000) + "k");
        }
        else
        {
            for (int i = 0; i <= 6; ++i)
                gridLine (g, xFor (float (i) / 6), {});
        }
    }

public:
    void mouseMove (const juce::MouseEvent& e) override
    {
        auto hand = (e.y < 44 && e.x < 220) || (plotContains (e.position) && (! scope || cutAt (e.position.x) >= 0));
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
        if (! plotContains (e.position) || dragging != nullptr)
            return;

        float handleX;
        const char* id;
        if (scope)
        {
            const auto index = cutAt (e.position.x);
            if (index < 0) return;
            id = index == 0 ? "lowCut" : "highCut";
            handleX = cutX (size_t (index));
        }
        else
        {
            preDelayDrag = std::abs (e.position.x - xFor (axis.start())) < 15.0f;
            id = preDelayDrag ? "preDelay" : "decayTime";
            handleX = xFor (preDelayDrag ? axis.start() : axis.handle());
        }
        const float offset = handleX - e.position.x;
        dragOffset = std::abs (offset) < 12.0f ? offset : 0;
        dragging = processor.getAPVTS().getParameter (id);
        dragging->beginChangeGesture();
        mouseDrag (e);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging == nullptr) return;
        const float x = juce::jlimit (0.0f, 1.0f, (e.position.x + dragOffset - left) / width);
        auto value = scope ? DisplayModel::frequencyAt (x)
                           : (preDelayDrag ? x * axis.span() * 1000.0f : axis.decayAt (x));
        const auto& range = dragging->getNormalisableRange();
        value = range.snapToLegalValue (juce::jlimit (range.start, range.end, value));
        dragging->setValueNotifyingHost (dragging->convertTo0to1 (value));
        refresh();
    }

    void mouseUp (const juce::MouseEvent&) override { endDrag(); }

private:
    static constexpr float left = 49, top = 65, width = 528, bottom = top + 174;
    static constexpr int n = SirenXAudioProcessor::fftSize;
    using Bands = DisplayModel::SpectrumBands;
    static_assert (2 * Bands::numBins == n && n == (1 << 11));
    struct Trace
    {
        Trace() { levels.fill (-90); }
        std::vector<float> samples = std::vector<float> (2 * n);
        Bands::Levels levels;
        juce::Path stroke, fill;
    };

    SirenXAudioProcessor& processor;
    juce::dsp::FFT fft { 11 };
    juce::dsp::WindowingFunction<float> window { n, juce::dsp::WindowingFunction<float>::hann };
    Bands bands;
    Trace input, wet;
    unsigned lastFrame = 0;
    float rate = 0;
    int staleFrames = 0;
    std::array<float, 2> cuts {};
    const juce::Colour shelfColour { 0xffffd04d };
    std::array<float, 2> cutY {};
    juce::Path shelfCurve, shelfFill;
    DisplayModel::DecayAxis axis { 0, 2 };
    std::array<float, 3> shape {};
    juce::Image contours, compactContours, grid;
    bool gridScope = false;
    juce::RangedAudioParameter* dragging = nullptr;
    bool scope = false, preDelayDrag = false;
    float dragOffset = 0;

    float read (const char* id) const { return processor.getAPVTS().getRawParameterValue (id)->load(); }
    static float xFor (float fraction) { return left + width * fraction; }
    float cutX (size_t i) const { return xFor (DisplayModel::frequencyPosition (cuts[i])); }

    int cutAt (float x) const
    {
        const auto lo = std::abs (x - cutX (0)), hi = std::abs (x - cutX (1));
        if (juce::jmin (lo, hi) > 12) return -1;
        if (juce::approximatelyEqual (lo, hi)) return x <= cutX (0) ? 0 : 1;
        return lo < hi ? 0 : 1;
    }

    static bool plotContains (juce::Point<float> point)
    {
        return juce::Rectangle<float> (left, top, width, bottom - top).expanded (8).contains (point);
    }

    void endDrag()
    {
        if (dragging != nullptr)
        {
            dragging->endChangeGesture();
            dragging = nullptr;
        }
    }

    static void gridLine (juce::Graphics& g, float x, const juce::String& label)
    {
        g.setColour (Skin::edge.withAlpha (0.7f));
        g.fillRect (juce::roundToInt (x), int (top), 1, int (bottom - top));
        if (label.isNotEmpty()) axisLabel (g, x, label);
    }

    static void axisLabel (juce::Graphics& g, float x, const juce::String& label)
    {
        Skin::text (g, label, { juce::roundToInt (x) - 26, int (bottom) + 5, 52, 22 }, 13, Skin::grey);
    }

    // Keep the fine contours independent of the envelope geometry. Moving
    // either timing control requires just a scaled blit and two straight lines.
    void renderContours()
    {
        using namespace Skin;
        if (! contours.isValid())
            contours = juce::Image (juce::Image::ARGB, int (width), int (bottom - top), true);
        else
            contours.clear (contours.getBounds());
        // A sparse version avoids sub-pixel speckling on very short tails.
        if (! compactContours.isValid())
            compactContours = juce::Image (juce::Image::ARGB, 105, int (bottom - top), true);
        else
            compactContours.clear (compactContours.getBounds());
        juce::Graphics g (contours), compact (compactContours);
        const float diffusion = shape[1] / 100, damping = shape[2] / 100;
        for (int line = 0; line < 22; ++line)
        {
            const float v = float (line) / 22;
            juce::Path contour;
            contour.startNewSubPath (0, bottom - top);
            for (int i = 1; i <= 136; ++i)
            {
                const float u = float (i) / 120;
                const float spread = u * 12 - v * 5 + shape[0] * 0.025f;
                const float wave = std::sin (spread) * std::cos (spread * 2.4f + v * 3)
                                 + 0.52f * std::sin (u * 48 + v * 15);
                const float rise = 1 - std::exp (-u * (18 + diffusion * 32));
                const float h = rise * (1 - v) * (174 - u * 145)
                              * (0.83f + (0.11f - 0.05f * diffusion) * wave)
                              * std::exp (-damping * v * u * 4);
                contour.lineTo (width * u / DisplayModel::DecayAxis::tailScale, bottom - top - h);
            }
            const auto colour = ice.interpolatedWith (blue, v);
            g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.92f - 0.35f * v), width * 0.15f, 0,
                                                     colour.withAlpha (0.0f), width * 0.92f, 0, false));
            g.strokePath (contour, juce::PathStrokeType (1));
            if (line % 3 == 0)
            {
                compact.setColour (colour.withAlpha (0.58f));
                compact.strokePath (contour, juce::PathStrokeType (1), juce::AffineTransform::scale (105 / width, 1));
            }
        }
    }

    static void handle (juce::Graphics& g, float x, float y, juce::Colour colour)
    {
        g.setColour (Skin::inset);
        g.fillEllipse (x - 4, y - 4, 8, 8);
        g.setColour (colour);
        g.drawEllipse (x - 4, y - 4, 8, 8, 2);
    }

    void drawDecay (juce::Graphics& g)
    {
        using namespace Skin;
        for (int i = 0; i <= 6; ++i)
        {
            const auto fraction = float (i) / 6;
            const auto hundredths = juce::roundToInt (100 * axis.span() * fraction);
            axisLabel (g, xFor (fraction), i == 0 ? "0" : juce::String (hundredths * 0.01, hundredths % 10 ? 2 : 1) + " s");
        }
        const float x0 = xFor (axis.start()), x60 = xFor (axis.handle()), end = xFor (axis.end());
        const float y60 = bottom - 29;
        juce::Path fill;
        fill.addTriangle (x0, top, end, bottom, x0, bottom);
        g.setGradientFill (juce::ColourGradient (blue.withAlpha (0.50f), x0, top,
                                                 blue.withAlpha (0.03f), x0, bottom, false));
        g.fillPath (fill);
        const juce::Rectangle<float> field (x0, top, end - x0, bottom - top);
        const float detail = juce::jlimit (0.0f, 1.0f, (field.getWidth() - 125) / 125);
        if (detail > 0)
        {
            g.setOpacity (detail);
            g.drawImage (contours, field, juce::RectanglePlacement::stretchToFit);
        }
        if (detail < 1)
        {
            g.setOpacity (1 - detail);
            g.drawImage (compactContours, field, juce::RectanglePlacement::stretchToFit);
        }
        g.setColour (blue);
        g.drawLine (x0, top, end, bottom, 2);
        g.setColour (gold);
        g.drawVerticalLine (juce::roundToInt (x0), top, bottom);
        handle (g, x0, top, gold);
        handle (g, x60, y60, ice);
        text (g, juce::String (axis.decay, 1) + " s", { juce::roundToInt (x60) - 30, int (y60) - 40, 84, 22 },
              15, ice, true);
    }

    // Only rebuild the response on EQ edits or a sample-rate change.
    // The handles follow the combined gain, including overlapping shelves.
    void updateShelves()
    {
        const WetShelves::Tuning tuning (cuts[0], cuts[1], rate);
        const auto yFor = [&] (float hz) { return top - tuning.responseDb (hz) * (bottom - top) / 90; };
        cutY = { yFor (cuts[0]), yFor (cuts[1]) };
        shelfCurve.clear();
        shelfCurve.startNewSubPath (left, yFor (20));
        for (int i = 1; i <= int (width); ++i)
        {
            const auto x = float (i) / width;
            shelfCurve.lineTo (xFor (x), yFor (DisplayModel::frequencyAt (x)));
        }
        shelfFill.clear();
        shelfFill.addPath (shelfCurve);
        shelfFill.lineTo (left + width, top);
        shelfFill.lineTo (left, top);
        shelfFill.closeSubPath();
    }

    void refreshScope()
    {
        const auto sampleRate = float (processor.getScopeSampleRate());
        const std::array<float, 2> nextCuts { read ("lowCut"), read ("highCut") };
        bool changed = nextCuts != cuts;
        cuts = nextCuts;
        if (! juce::approximatelyEqual (rate, sampleRate))
        {
            rate = sampleRate;
            bands.prepare (rate);
            changed = true;
        }
        if (changed) updateShelves();

        auto& fifo = processor.audioFifo;
        const auto frame = fifo.position();
        const bool fresh = frame != lastFrame;
        if (fresh && fifo.pull (input.samples, wet.samples, n))
        {
            lastFrame = frame;
            staleFrames = 0;
            changed |= transform (input, true);
            changed |= transform (wet, true);
        }
        else if (! fresh && (! input.stroke.isEmpty() || ! wet.stroke.isEmpty()) && ++staleFrames > 2)
        {
            changed |= transform (input, false);
            changed |= transform (wet, false);
        }
        if (changed)
            repaint (int (left) - 6, int (top) - 6, int (width) + 12, int (bottom - top) + 9);
    }

    bool transform (Trace& trace, bool fresh)
    {
        const bool signal = fresh && std::any_of (trace.samples.begin(), trace.samples.begin() + n,
                                              [] (float sample) { return std::abs (sample) > 1.0e-5f; });
        if (! signal && trace.stroke.isEmpty()) return false;

        Bands::Bins power {};
        if (signal)
        {
            window.multiplyWithWindowingTable (trace.samples.data(), n);
            fft.performFrequencyOnlyForwardTransform (trace.samples.data(), true);
            for (size_t i = 0; i < power.size(); ++i)
            {
                const float amplitude = trace.samples[i] * (2.0f / n);
                power[i] = amplitude * amplitude;
            }
        }
        bands.measure (power, trace.levels);
        trace.stroke.clear();
        trace.fill.clear();
        if (*std::max_element (trace.levels.begin(), trace.levels.end()) < -89.75f)
        {
            trace.levels.fill (-90);
            return true;
        }
        // Join adjacent midpoints with quadratic segments. The trace stays
        // within the local extrema, including at narrow resonances.
        const auto point = [&] (size_t i)
        {
            return juce::Point<float> (xFor (float (i) / float (Bands::count - 1)),
                                       top - trace.levels[i] * (bottom - top) / 90);
        };
        trace.stroke.startNewSubPath (point (0));
        for (size_t i = 1; i < Bands::count - 1; ++i)
            trace.stroke.quadraticTo (point (i), (point (i) + point (i + 1)) * 0.5f);
        trace.stroke.lineTo (point (Bands::count - 1));
        trace.fill.addPath (trace.stroke);
        trace.fill.lineTo (left + width, bottom);
        trace.fill.lineTo (left, bottom);
        trace.fill.closeSubPath();
        return true;
    }

    void drawScope (juce::Graphics& g)
    {
        using namespace Skin;
        auto trace = [&] (const Trace& data, juce::Colour colour)
        {
            if (data.stroke.isEmpty()) return;
            g.setColour (colour.withAlpha (0.18f));
            g.fillPath (data.fill);
            g.setColour (colour);
            g.strokePath (data.stroke, juce::PathStrokeType (1.7f));
        };
        trace (input, grey);
        trace (wet, blue);

        g.setGradientFill (juce::ColourGradient (shelfColour.withAlpha (0.07f), left, top,
                                                 shelfColour.withAlpha (0.26f), left, top + (bottom - top) / 5, false));
        g.fillPath (shelfFill);
        g.setColour (shelfColour);
        g.strokePath (shelfCurve, juce::PathStrokeType (1.8f));
        for (size_t i = 0; i < cuts.size(); ++i)
            handle (g, cutX (i), cutY[i], shelfColour);
    }
};
