// SirenX • Solar Productions
#include "PluginEditor.h"
#include "Presets.h"
#include "ResponseDisplay.h"

using namespace juce;
using namespace Skin;

namespace
{
constexpr int designWidth = 1080, designHeight = 620;
constexpr int presetCount = int (std::size (Factory::bank));

struct Control
{
    const char* id;
    const char* title;
    const char* units;
    int decimals;
    const char* help;
};

constexpr Control controls[] {
    { "decayTime",   "DECAY",     " s",  1, "Target time for the mid-band tail to drop by 60 dB." },
    { "preDelay",    "PRE-DELAY", " ms", 0, "Time between the dry attack and the start of the reverb." },
    { "size",        "SIZE",      "%",   1, "Adjust reflection spacing and the scale of the space." },
    { "stereoWidth", "WIDTH",     "%",   0, "Stereo width of the wet signal. 0% is mono." },
    { "lowCut",      "LOW CUT",   " Hz", 0, "Gently reduce bass on the wet return by up to 18 dB." },
    { "highCut",     "HIGH CUT",  " Hz", 0, "Gently reduce treble on the wet return by up to 18 dB." },
    { "ducking",     "DUCKING",   "%",   1, "Reduce the wet signal while the input is loud." },
    { "mix",         "MIX",       "%",   1, "Dry/wet balance. Use 100% wet on an auxiliary return." },
    { "diffusion",   "DIFFUSION", "%",   1, "Spread reflections into a smoother, denser tail." },
    { "damping",     "DAMPING",   "%",   1, "Increase absorption to shorten the high-frequency decay." },
    { "modRate",     "MOD RATE",  " Hz", 2, "Speed of the delay network modulation." },
    { "modDepth",    "MOD DEPTH", "%",   1, "Amount of pitch movement in the reverb tail." },
    { "bassDecay", "BASS DECAY", "%", 0, "Bass decay relative to Decay. 100% follows the main tail." },
    { "bassCrossover", "BASS CROSSOVER", " Hz", 0, "Transition frequency for the bass decay adjustment." },
    { "earlyLate", "EARLY / LATE", "%", 1, "0% isolates reflections, 50% gives the model balance, 100% isolates the late field." }
};

using Snapshot = std::array<float, std::size (controls) + 1>;

Snapshot presetValues (int index)
{
    const auto& p = Factory::bank[index];
    return { p.decay, p.preDelay, p.size, p.width, p.lowCut, p.highCut, p.ducking, p.mix,
             p.diffusion, p.damping, p.rate, p.depth, p.bassDecay, p.bassCrossover, p.earlyLate, p.character };
}

void change (RangedAudioParameter& p, float value)
{
    const auto normal = p.convertTo0to1 (value);
    if (std::abs (p.getValue() - normal) < 0.000001f)
        return;
    p.beginChangeGesture();
    p.setValueNotifyingHost (normal);
    p.endChangeGesture();
}

class Key final : public Button
{
public:
    Key() : Button ("") {}
    std::function<void (Graphics&, bool)> draw;

    void paintButton (Graphics& g, bool over, bool down) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced (0.5f);
        if (over || down || getToggleState())
        {
            g.setColour (down ? edge.brighter() : (getToggleState() ? edge : button));
            g.fillRoundedRectangle (bounds, 4);
        }
        if (draw)
            draw (g, over || down);
        if (hasKeyboardFocus (false))
        {
            g.setColour (ice);
            g.drawRoundedRectangle (bounds, 4, 1);
        }
    }
};

void segments (Graphics& g, int x, int y, int count, float amount, bool reduction)
{
    for (int i = 0; i < count; ++i)
    {
        auto fraction = float (i) / float (count);
        const auto lit = reduction ? gold : (fraction > 0.92f ? gold : blue.interpolatedWith (ice, fraction));
        g.setColour (fraction < amount ? lit : Colour (0xff344155));
        auto px = x + 5 * (reduction ? count - 1 - i : i);
        g.fillRect (px, y, 4, 5);
        g.fillRect (px, y + 7, 4, 5);
    }
}

void meter (Graphics& g, int x, const char* name, float level)
{
    const auto db = Decibels::gainToDecibels (level);
    text (g, name, { x, 562, 45, 58 }, 14, grey, true, Justification::centredLeft);
    segments (g, x + 46, 585, 53, (db + 60) / 60, false);
    text (g, db <= -100 ? "-inf dB" : String (db, 1) + " dB", { x + 312, 562, 80, 58 },
          15, db > 0 ? gold : white, false, Justification::centredRight);
}
}

class SirenXAudioProcessorEditor::Panel final : public Component, private Timer
{
public:
    explicit Panel (SirenXAudioProcessor& p) : processor (p), state (p.getAPVTS()), display (p)
    {
        setOpaque (true);
        setSize (designWidth, designHeight);
        setLookAndFeel (&skin);
        addAndMakeVisible (display);
        display.setBounds (0, 70, 604, 270);

        for (size_t i = 0; i < sliders.size(); ++i)
        {
            auto& s = sliders[i];
            const auto& c = controls[i];
            parameters[i] = state.getParameter (c.id);
            addAndMakeVisible (s);
            s.setName (c.title);
            s.setTooltip (String (c.help) + " Double-click to reset.");
            if (i < 8)
            {
                s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
                s.setRotaryParameters (MathConstants<float>::pi * 1.23f, MathConstants<float>::pi * 2.77f, true);
                s.setTextBoxStyle (Slider::TextBoxBelow, false, 110, 26);
                s.setBounds (int (i) * 132 + 19, 421, 118, 130);
            }
            else
            {
                s.setSliderStyle (Slider::LinearHorizontal);
                s.setTextBoxStyle (Slider::TextBoxRight, false, 76, 26);
                if (i == 14)
                    s.setBounds (746, 174, 316, 32);
                else
                    s.setBounds (622 + int (i % 2) * 230, 234 + int ((i - 8) / 2) * 55, 210, 30);
            }
            attachments[i] = std::make_unique<SliderParameterAttachment> (*parameters[i], s);
            s.textFromValueFunction = [digits = c.decimals] (double v) { return String (v, digits); };
            s.setTextValueSuffix (c.units);
            s.updateText();
        }
        parameters.back() = state.getParameter ("character");
        setupHeader();
        setupModels();
        refreshPanel();
        startTimerHz (30);
    }

    ~Panel() override
    {
        stopTimer();
        setLookAndFeel (nullptr);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (Skin::panel);
        if (g.clipRegionIntersects ({ 0, 341, 604, 47 }))
        {
            g.setColour (inset);
            g.fillRect (0, 341, 604, 47);
            text (g, "DUCKING", { 20, 341, 92, 47 }, 14, white, true, Justification::centredLeft);
            const float gain = Decibels::gainToDecibels (processor.getDuckingGain());
            segments (g, 119, 359, 75, -gain / 24, true);
            text (g, String (gain, 1) + " dB", { 501, 341, 79, 47 }, 15, grey, true, Justification::centredRight);
        }
        if (g.clipRegionIntersects ({ 0, 563, designWidth, 57 }))
        {
            meter (g, 28, "IN", processor.getInputLevel());
            meter (g, 652, "OUT", processor.getOutputLevel());
            g.setColour (grey);
            Artwork::solar (g, 456, 591);
            text (g, "SOLAR PRODUCTIONS", { 477, 562, 168, 58 }, 13, grey, true, Justification::centredLeft);
        }
        if (! g.clipRegionIntersects ({ 0, 0, designWidth, 70 })
            && ! g.clipRegionIntersects ({ 604, 70, 476, 318 })
            && ! g.clipRegionIntersects ({ 0, 388, designWidth, 175 })
            && ! g.clipRegionIntersects ({ 0, 340, 604, 1 }))
            return;
        g.setColour (inset);
        g.fillRect (0, 70, 604, 270);
        g.setColour (Colour (0xff0e141e));
        g.fillRect (605, 70, 475, 318);
        g.setGradientFill (ColourGradient (Colour (0xff202b3c), 0, 388,
                                           Colour (0xff151d29), 0, 562, false));
        g.fillRect (0, 388, designWidth, 174);

        g.setColour (edge);
        for (auto y : { 69, 388, 562 })
            g.fillRect (0, y, designWidth, 1);
        g.fillRect (604, 70, 1, 318);
        g.fillRect (0, 340, 604, 1);
        g.fillRect (628, 207, 428, 1);
        g.fillRect (1001, 18, 1, 34);
        for (auto x : { 540, 936 })
            g.fillRect (x, 410, 1, 130);

        Artwork::drawNorthStar (g, 41, 35, 18);
        Artwork::wordmark (g, 80, 23, blue);
        g.setColour (inset);
        g.fillRoundedRectangle (363, 15, 354, 40, 5);
        g.setColour (edge);
        g.drawRoundedRectangle (363.5f, 15.5f, 353, 39, 5, 1);
        for (int x : { 404, 675 }) g.fillRect (x, 21, 1, 28);

        text (g, "REVERB MODEL", { 628, 76, 200, 28 }, 15, white, true, Justification::centredLeft);
        text (g, "0" + String (1 + int (processor.getCharacter())) + "   /   03",
              { 935, 76, 121, 28 }, 15, grey, true, Justification::centredRight);
        for (size_t i = 0; i < sliders.size(); ++i)
        {
            auto bounds = i == 14 ? Rectangle<int> (622, 179, 132, 22)
                                  : sliders[i].getBounds().withHeight (22).translated (0, i < 8 ? -22 : -19);
            text (g, controls[i].title, bounds.reduced (6, 0), 15, white, true,
                  i < 8 ? Justification::centred : Justification::centredLeft);
        }

    }

private:
    SirenXAudioProcessor& processor;
    AudioProcessorValueTreeState& state;
    SirenXLookAndFeel skin;
    ResponseDisplay display;
    std::array<Slider, std::size (controls)> sliders;
    std::array<RangedAudioParameter*, std::tuple_size_v<Snapshot>> parameters {};
    std::array<std::unique_ptr<SliderParameterAttachment>, std::size (controls)> attachments;
    Key previous, next, browse, slotA, slotB, copy, power;
    std::array<Key, 3> models;
    TooltipWindow tips { this, 700 };
    int lastCharacter = -1, shownPreset = -1;
    std::array<int, 3> meterValues {};
    bool edited = false;
    bool bypassed = false;

    void setupKey (Key& key, const String& name, Rectangle<int> bounds, std::function<void()> click)
    {
        key.setName (name);
        key.setTooltip (name);
        key.onClick = std::move (click);
        key.setMouseCursor (MouseCursor::PointingHandCursor);
        key.setBounds (bounds);
        addAndMakeVisible (key);
    }

    void setupHeader()
    {
        auto arrow = [&] (Key& k, int x, int direction)
        {
            setupKey (k, direction < 0 ? "Previous preset" : "Next preset", { x, 17, 37, 36 },
                      [this, direction] { load ((processor.selectedPreset + direction + presetCount) % presetCount); });
            k.draw = [direction] (Graphics& g, bool over)
            {
                g.setColour (over ? white : grey);
                float d = float (direction) * 3;
                g.drawLine (18 - d, 12, 18 + d, 18, 1.7f);
                g.drawLine (18 + d, 18, 18 - d, 24, 1.7f);
            };
        };
        arrow (previous, 365, -1);
        arrow (next, 678, 1);
        setupKey (browse, "Browse presets", { 406, 17, 268, 36 }, [this] { showPresets(); });
        browse.draw = [this] (Graphics& g, bool over)
        {
            text (g, String (Factory::bank[processor.selectedPreset].name) + (edited ? " *" : ""),
                  { 28, 0, 212, 36 }, 17, white, true);
            g.setColour (over ? white : grey);
            for (int i = 0; i < 3; ++i)
                g.fillRect (14, 12 + 5 * i, 16 - i * 3, 2);
            g.drawLine (243, 16, 248, 21, 1.6f);
            g.drawLine (248, 21, 253, 16, 1.6f);
        };
        for (auto* key : { &slotA, &slotB })
        {
            const bool b = key == &slotB;
            setupKey (*key, b ? "Compare B" : "Compare A", { b ? 945 : 871, 18, 34, 34 },
                      [this, b] { compare (b); });
            key->draw = [this, b] (Graphics& g, bool over)
            {
                text (g, b ? "B" : "A", { 0, 0, 34, 34 }, 15, over || b == processor.usingB ? white : grey, true);
            };
        }
        setupKey (copy, "Copy current settings to the other slot", { 908, 18, 34, 34 }, [this] { saveOther(); });
        copy.draw = [this] (Graphics& g, bool over)
        {
            g.setColour (over ? blue : grey);
            float d = processor.usingB ? -1.0f : 1.0f;
            g.drawLine (9, 17, 25, 17, 1.7f);
            g.drawLine (17 + d, 10, 17 + d * 8, 17, 1.7f);
            g.drawLine (17 + d, 24, 17 + d * 8, 17, 1.7f);
        };
        setupKey (power, "Bypass reverb", { 1021, 15, 40, 40 }, [this]
        {
            auto& p = *state.getParameter ("bypass");
            change (p, p.getValue() > 0.5f ? 0.0f : 1.0f);
            refreshPanel();
        });
        power.draw = [this] (Graphics& g, bool over)
        {
            g.setColour (bypassed ? grey : (over ? ice : blue));
            Artwork::stroke (g, Artwork::power, 20, 20, 1, 2.4f);
        };
    }

    void setupModels()
    {
        const char* names[] { "Plate", "Vintage", "Modern" };
        const char* help[] { "Bright, dense reflections", "Warm, modulated decay", "Open, balanced space" };
        const Path* icons[] { &Artwork::plate, &Artwork::vintage, &Artwork::modern };
        for (size_t i = 0; i < models.size(); ++i)
        {
            auto& key = models[i];
            setupKey (key, names[i], { 628 + int (i) * 145, 108, 138, 60 }, [this, i]
            {
                processor.setCharacter (static_cast<SirenXAudioProcessor::ReverbCharacter> (i));
                refreshPanel();
            });
            key.setTooltip (help[i]);
            key.draw = [this, i, icon = icons[i], name = names[i]] (Graphics& g, bool over)
            {
                const bool active = int (i) == lastCharacter;
                g.setColour (active ? blue : (over ? edge : button));
                g.fillRoundedRectangle (0, 0, 138, 60, 4);
                g.setColour (active ? ice : edge.brighter (0.1f));
                g.drawRoundedRectangle (0.5f, 0.5f, 137, 59, 4, 1);
                g.setColour (active ? inset : grey);
                Artwork::stroke (g, *icon, 69, 19, 0.94f, 1.65f);
                text (g, name, { 0, 32, 138, 23 }, 15, active ? inset : white, true);
            };
        }
    }

    void showPresets()
    {
        PopupMenu menu;
        menu.addItem (1, Factory::bank[0].name, true, processor.selectedPreset == 0);
        menu.addSeparator();
        for (int i = 1; i < presetCount;)
        {
            PopupMenu group;
            const String name (Factory::bank[i].group);
            while (i < presetCount && name == Factory::bank[i].group)
            {
                group.addItem (i + 1, Factory::bank[i].name, true, processor.selectedPreset == i);
                ++i;
            }
            menu.addSubMenu (name, group);
        }
        menu.setLookAndFeel (&skin);
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&browse).withMinimumWidth (225)
                            .withStandardItemHeight (29).withParentComponent (this).withDeletionCheck (*this),
                            [safe = SafePointer<Panel> (this)] (int item)
                            {
                                if (safe != nullptr && item > 0) safe->load (item - 1);
                            });
    }

    Snapshot snapshot() const
    {
        Snapshot values;
        for (size_t i = 0; i < parameters.size(); ++i)
            values[i] = parameters[i]->convertFrom0to1 (parameters[i]->getValue());
        return values;
    }

    void apply (const Snapshot& values, int preset)
    {
        processor.selectedPreset = preset;
        for (size_t i = 0; i < parameters.size(); ++i)
            change (*parameters[i], values[i]);
        browse.repaint();
        refreshPanel();
    }

    void load (int preset) { apply (presetValues (preset), preset); }

    void saveOther()
    {
        processor.alternateState = snapshot();
        processor.alternatePreset = processor.selectedPreset;
        processor.alternateValid = true;
    }

    void compare (bool b)
    {
        if (processor.usingB == b)
            return;
        if (! processor.alternateValid)
            saveOther();
        const auto other = processor.alternateState;
        const auto preset = processor.alternatePreset;
        saveOther();
        processor.usingB = b;
        copy.repaint();
        apply (other, preset);
    }

    void timerCallback() override
    {
        if (isShowing())
            refreshPanel();
    }

    void refreshPanel()
    {
        slotA.setToggleState (! processor.usingB, dontSendNotification);
        slotB.setToggleState (processor.usingB, dontSendNotification);
        if (lastCharacter != int (processor.getCharacter()))
        {
            lastCharacter = int (processor.getCharacter());
            repaint (605, 70, 475, 132);
        }
        const bool off = processor.getBypassParameter()->getValue() >= 0.5f;
        if (off != bypassed)
        {
            bypassed = off;
            power.setTooltip (off ? "Enable reverb" : "Bypass reverb");
            power.repaint();
        }

        const int preset = processor.selectedPreset.load();
        const auto current = snapshot(), factory = presetValues (preset);
        const bool modified = ! std::equal (current.begin(), current.end(), factory.begin(),
                                            [] (float a, float b) { return std::abs (a - b) < 0.005f; });
        if (edited != modified || preset != shownPreset)
        {
            edited = modified;
            shownPreset = preset;
            browse.setTooltip (Factory::bank[preset].description);
            browse.repaint();
        }
        display.refresh();
        // Only invalidate visible meter changes. Silence or a stopped host
        // must not repaint the editor continuously.
        const auto tenths = [] (float v) { return roundToInt (10 * Decibels::gainToDecibels (v)); };
        const std::array<int, 3> levels { tenths (processor.getDuckingGain()),
                                        tenths (processor.getInputLevel()), tenths (processor.getOutputLevel()) };
        if (levels[0] != meterValues[0]) repaint (116, 352, 465, 26);
        if (levels[1] != meterValues[1]) repaint (73, 578, 349, 26);
        if (levels[2] != meterValues[2]) repaint (697, 578, 349, 26);
        meterValues = levels;
    }
};

SirenXAudioProcessorEditor::SirenXAudioProcessorEditor (SirenXAudioProcessor& p)
    : AudioProcessorEditor (p), panel (std::make_unique<Panel> (p))
{
    addAndMakeVisible (*panel);
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio (double (designWidth) / designHeight);
    setResizeLimits (810, 465, 2160, 1240);
    setSize (designWidth, designHeight);
}

SirenXAudioProcessorEditor::~SirenXAudioProcessorEditor() = default;

void SirenXAudioProcessorEditor::resized()
{
    panel->setTransform (AffineTransform::scale (float (getWidth()) / designWidth, float (getHeight()) / designHeight));
}
