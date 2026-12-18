#include "CustomLookAndFeel.h"

using namespace juce;

namespace
{
// Bake a stationary, oversampled dial once per editor. Only the pointer and
// arc move, so the knurling and the reflection of the top light stay still.
Image renderDial()
{
    constexpr int size = 320;
    Image image (Image::ARGB, size, size, true);
    Image::BitmapData pixels (image, Image::BitmapData::writeOnly);
    Random grain (0x535852);
    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            const float u = (float (x) + 0.5f) / 160.0f - 1.0f;
            const float v = (float (y) + 0.5f) / 160.0f - 1.0f;
            const float r = std::sqrt (u*u + v*v);
            if (r > 1.0f)
                continue;

            const float a = std::atan2 (u, -v);
            const float light = 0.5f + 0.5f * std::cos (a + 0.40f);
            const float noise = grain.nextFloat() - 0.5f;
            float tone;
            if (r > 0.977f)      tone = 9 + 12 * light;
            else if (r > 0.93f)  tone = 4 + 5 * light;
            else if (r > 0.90f)  tone = 14 + 51 * light;
            else if (r > 0.795f) tone = 12 + (17 + 22 * std::cos (a * 94)) * light + 6 * noise;
            else if (r > 0.77f)  tone = 8 + 10 * light;
            else if (r > 0.741f) tone = 17 + 52 * light;
            else                 tone = 41 - 17 * v - 5 * u - 9 * r * r + 21 * noise;

            pixels.setPixelColour (x, y, Colour::fromFloatRGBA (tone / 255, (tone + 4) / 255,
                                                                 (tone + 10) / 255, 1));
        }
    }
    return image;
}
}

SirenXLookAndFeel::SirenXLookAndFeel() : dial (renderDial())
{
    using namespace Skin;
    setColour (PopupMenu::backgroundColourId, panel);
    setColour (PopupMenu::textColourId, white);
    setColour (PopupMenu::highlightedBackgroundColourId, blue);
    setColour (PopupMenu::highlightedTextColourId, inset);
    setColour (Slider::textBoxTextColourId, white);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour (TextEditor::backgroundColourId, inset);
    setColour (TextEditor::focusedOutlineColourId, blue);
    setColour (TooltipWindow::backgroundColourId, button);
    setColour (TooltipWindow::textColourId, white);
    setColour (TooltipWindow::outlineColourId, edge);
}

Label* SirenXLookAndFeel::createSliderTextBox (Slider& slider)
{
    auto* box = LookAndFeel_V4::createSliderTextBox (slider);
    box->setFont (Skin::font (slider.isRotary() ? 16.0f : 15.0f));
    if (! slider.isRotary())
        box->setJustificationType (Justification::centredRight);
    return box;
}

void SirenXLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                                         float start, float end, Slider& slider)
{
    const auto c = Rectangle<int> (x, y, w, h).toFloat().getCentre();
    const float cx = c.x, cy = c.y;
    const float angle = start + (end - start) * pos;
    const auto point = [c] (float a, float r) { return c.getPointOnCircumference (r, a); };
    g.setColour (Colour (0x76000000));
    g.fillEllipse (cx - 41, cy - 37, 82, 82);
    g.setImageResamplingQuality (Graphics::highResamplingQuality);
    g.drawImage (dial, Rectangle<float> (82, 82).withCentre (c));

    for (int i = 0; i <= 20; ++i)
    {
        auto p = point (start + float (i) * (end - start) / 20, 48.0f);
        const bool major = i % 5 == 0;
        g.setColour (major ? Skin::grey : Colour (0xff52637b));
        g.fillEllipse (Rectangle<float> (major ? 3.0f : 1.6f, major ? 3.0f : 1.6f).withCentre (p));
    }

    auto arc = [&] (float to, Colour colour, float weight)
    {
        Path path;
        path.addCentredArc (cx, cy, 42, 42, 0, start, to, true);
        g.setColour (colour);
        g.strokePath (path, PathStrokeType (weight, PathStrokeType::curved, PathStrokeType::rounded));
    };
    arc (end, Colour (0xff0a1019), 3);
    if (pos > 0)
    {
        arc (angle, Skin::blue.withAlpha (0.14f), 6);
        arc (angle, slider.isMouseOverOrDragging() ? Skin::ice : Skin::blue, 3);
    }
    g.setColour (Skin::white);
    g.drawLine ({ point (angle, 20), point (angle, 29) }, 2.4f);
}

void SirenXLookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos,
                                         float, float, Slider::SliderStyle, Slider& slider)
{
    const float cy = float (y + h / 2);
    g.setColour (Colour (0xff344257));
    g.fillRoundedRectangle (float (x), cy - 1.5f, float (w), 3, 1.5f);
    g.setColour (slider.isMouseOverOrDragging() ? Skin::ice : Skin::blue);
    g.fillRoundedRectangle (float (x), cy - 1.5f, pos - float (x), 3, 1.5f);
    g.fillEllipse (pos - 4.5f, cy - 4.5f, 9, 9);
}
