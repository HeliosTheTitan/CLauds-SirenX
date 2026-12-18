#pragma once

#include <JuceHeader.h>

namespace Skin
{
inline const juce::Colour panel (0xff121924), inset (0xff090f19), edge (0xff303e52),
                          button (0xff1d2736), white (0xffedf4ff), grey (0xffa3b4cb),
                          blue (0xff40a0ff), ice (0xff80caff), gold (0xffffc36d);

inline juce::Font font (float height, bool bold = false)
{
    return juce::Font (height, bold ? juce::Font::bold : juce::Font::plain)
        .withExtraKerningFactor (bold ? 0.045f : 0.015f);
}

inline void text (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> bounds,
                  float height, juce::Colour colour, bool bold = false,
                  juce::Justification align = juce::Justification::centred)
{
    g.setColour (colour);
    g.setFont (font (height, bold));
    g.drawText (s, bounds, align, false);
}
}

class SirenXLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    SirenXLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    juce::Font getPopupMenuFont() override { return Skin::font (16); }

private:
    const juce::Image dial;
};
