// Exercise the host-facing processor without an audio device or editor.
#include "PluginProcessor.h"
#include "Presets.h"
#include <cmath>
#include <cstring>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace
{
using Buffer = juce::AudioBuffer<float>;
using Settings = std::initializer_list<std::pair<const char*, float>>;

void require(bool ok, const std::string& message)
{
    if (!ok)
        throw std::runtime_error(message);
}

void set(SirenXAudioProcessor& processor, Settings settings)
{
    for (auto [id, value] : settings)
    {
        auto* parameter = processor.getAPVTS().getParameter(id);
        require(parameter != nullptr, std::string("Missing parameter ") + id);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    }
}

void prepare(SirenXAudioProcessor& processor, int rate)
{
    processor.setPlayConfigDetails(2, 2, rate, 256);
    processor.prepareToPlay(rate, 256);
}

void process(SirenXAudioProcessor& processor, Buffer& audio)
{
    juce::MidiBuffer midi;
    for (int i = 0; i < audio.getNumSamples(); i += 256)
    {
        Buffer block(audio.getArrayOfWritePointers(), 2, i, std::min(256, audio.getNumSamples() - i));
        processor.processBlock(block, midi);
    }
}

double energy(const Buffer& audio, int start = 0)
{
    double total = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = start; i < audio.getNumSamples(); ++i)
        {
            const double sample = audio.getSample(ch, i);
            total += sample * sample;
        }
    require(std::isfinite(total), "Non-finite output");
    return total;
}

Buffer impulse(Settings settings, int rate = 48000)
{
    SirenXAudioProcessor processor;
    set(processor, {{"mix", 100}, {"preDelay", 0}});
    set(processor, settings);
    prepare(processor, rate);
    Buffer audio(2, rate * 2);
    audio.clear();
    audio.setSample(0, 0, 1.0f);
    process(processor, audio);
    require(energy(audio) > 1.0e-5, "Wet output is silent");
    return audio;
}

void routing()
{
    SirenXAudioProcessor processor;
    for (const bool bypass : { false, true })
    {
        set(processor, {{"mix", bypass ? 100.0f : 0.0f}, {"bypass", bypass ? 1.0f : 0.0f}});
        prepare(processor, 48000);
        Buffer audio(2, 2048);
        audio.clear();
        audio.setSample(1, 2047, 0.75f);
        process(processor, audio);
        require(processor.getInputLevel() > 0.7f && processor.getOutputLevel() > 0.7f,
                "Meters missed right channel");
        if (!bypass)
        {
            std::vector<float> input(2048), wet(2048);
            require(processor.audioFifo.pull(input, wet, 2048), "Scope data unavailable");
            require(input.back() > 0.3f && std::abs(wet.back()) < 1.0e-6f,
                    "Scope shows mixed output instead of isolated wet signal");
        }
        // Include enough non-silent material to catch leakage from the tail.
        Buffer reference(2, 24000);
        juce::Random random(1);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < reference.getNumSamples(); ++i)
                reference.setSample(ch, i, random.nextFloat() - 0.5f);
        audio.makeCopyOf(reference);
        process(processor, audio);
        for (int ch = 0; ch < 2; ++ch)
            require(std::memcmp(audio.getReadPointer(ch), reference.getReadPointer(ch),
                                sizeof(float) * static_cast<size_t>(audio.getNumSamples())) == 0,
                    "Dry or bypass output differs from input");
        processor.releaseResources();
    }
}

void checkImpulse()
{
    for (const int rate : { 44100, 48000, 96000 })
    {
        // Disable frequency-dependent losses when measuring nominal RT60.
        const auto audio = impulse({{"decayTime", 1.5f}, {"preDelay", 100},
                                    {"damping", 0}, {"modDepth", 0}}, rate);
        require(audio.getMagnitude(0, rate / 10 - 1) < 1.0e-6f, "Wet signal precedes pre-delay");
        for (int ch = 0; ch < 2; ++ch)
            require(audio.getMagnitude(ch, rate / 10, rate / 10) > 1.0e-4f,
                    "Missing early response on channel " + std::to_string(ch));

        // Estimate RT60 from a 20 dB drop in integrated late energy. Start
        // after the early reflections to avoid measuring the direct cluster.
        const int start = rate / 4;
        const double initial = energy(audio, start);
        require(initial > 1.0e-7, "Missing late field");
        double remaining = initial;
        int i = start;
        while (i < audio.getNumSamples() && remaining > initial * 0.01)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                const double sample = audio.getSample(ch, i);
                remaining -= sample * sample;
            }
            ++i;
        }
        const double rt60 = 3.0 * (i - start) / rate;
        std::cout << rate << " Hz, estimated late RT60 " << rt60 << " s\n";
        require(std::abs(rt60 - 1.5) < 0.20, "Tail time inconsistent with 1.5 s setting");
        require(energy(audio, rate * 3 / 2) < initial * 0.001, "Tail fails to decay");
    }
}

void controls()
{
    const auto mono = impulse({{"stereoWidth", 0}});
    const auto stereo = impulse({{"stereoWidth", 100}});
    auto sideEnergy = [](const Buffer& audio)
    {
        double sum = 0.0;
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const double side = audio.getSample(0, i) - audio.getSample(1, i);
            sum += side * side;
        }
        return sum;
    };
    require(sideEnergy(mono) < 1.0e-10 && sideEnergy(stereo) > 0.1 * energy(stereo),
            "Width control fails to collapse or spread the wet field");
    require(energy(impulse({{"decayTime", 3}}), 24000)
                > 100.0 * energy(impulse({{"decayTime", 0.4f}}), 24000),
            "Decay control fails to extend the tail");
    require(energy(impulse({{"highCut", 300}})) < 0.5 * energy(stereo),
            "Wet high cut fails to attenuate a broadband impulse");

    // Check the audio, not just the parameter values, when changing voicing.
    for (const auto& setting : Settings{{"character", 0}, {"character", 1}, {"diffusion", 10},
                                        {"damping", 100}, {"modDepth", 0}, {"modRate", 2}})
    {
        auto difference = impulse({setting});
        for (int ch = 0; ch < 2; ++ch)
            difference.addFrom(ch, 0, stereo, ch, 0, stereo.getNumSamples(), -1.0f);
        require(energy(difference) > 1.0e-6 * energy(stereo),
                std::string("Unchanged wet output for ") + setting.first);
    }
}

void dynamics()
{
    auto render = [](float ducking)
    {
        SirenXAudioProcessor processor;
        set(processor, {{"mix", 100}, {"ducking", ducking}});
        prepare(processor, 48000);
        Buffer audio(2, 48000);
        juce::Random random(77);
        for (int i = 0; i < audio.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                audio.setSample(ch, i, random.nextFloat() - 0.5f);
        process(processor, audio);
        const double wet = energy(audio, 24000);
        const float gain = processor.getDuckingGain();
        audio.clear();
        process(processor, audio);
        if (ducking > 0.0f)
            require(gain < 0.8f && processor.getDuckingGain() > gain, "Ducking fails to engage or release");
        return wet;
    };
    require(render(100) < 0.7 * render(0), "Ducking meter reduction missing in wet output");
}

void automation()
{
    SirenXAudioProcessor processor;
    juce::MidiBuffer midi;
    juce::Random random(1234);
    for (const int rate : { 44100, 192000 })
    {
        prepare(processor, rate);
        double total = 0;
        for (int n = 0; n < 96; ++n)
        {
            const float x = n % 2 == 0 ? 1.0f : 0.0f;
            set(processor, {{"size", x * 100}, {"decayTime", 10}, {"preDelay", x * 500},
                            {"diffusion", x * 100}, {"damping", (1 - x) * 100}, {"modRate", 2},
                            {"modDepth", 100}, {"character", static_cast<float>(n % 3)},
                            {"mix", 100}, {"stereoWidth", 200}});
            for (int length : { 0, 1, 63, 256, 1259 })
            {
                Buffer block(2, length);
                for (int i = 0; i < length; ++i)
                    for (int ch = 0; ch < 2; ++ch)
                        block.setSample(ch, i, (random.nextFloat() - 0.5f) * 0.4f);
                processor.processBlock(block, midi);
                total += energy(block);
                if (length > 0)
                    require(block.getMagnitude(0, length) < 4.0f, "Runaway during automation");
            }
        }
        require(total > 0.01, "Silent during automation");
        processor.reset();
        Buffer silence(2, rate);
        silence.clear();
        process(processor, silence);
        require(energy(silence) < 1.0e-12, "Stale delay data audible after reset");
        processor.releaseResources();
    }
}

void state()
{
    SirenXAudioProcessor source, restored;
    const Settings settings {{"character", 1}, {"decayTime", 3.4f}, {"preDelay", 217},
                             {"diffusion", 46}, {"damping", 80}, {"modRate", 1.5f},
                             {"modDepth", 85}, {"bypass", 1}};
    set(source, settings);
    source.selectedPreset = 2;
    juce::MemoryBlock data;
    source.getStateInformation(data);
    restored.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
    require(restored.selectedPreset.load() == 2, "Edited preset lost its factory selection");
    for (auto [id, value] : settings)
        require(std::abs(restored.getAPVTS().getRawParameterValue(id)->load() - value) < 0.001f,
                std::string("State mismatch for ") + id);

    // A pre-upgrade project must not inherit modulation or bypass from the
    // previously loaded project.
    const Settings legacy {{"decayTime", 4.2f}, {"preDelay", 24}, {"size", 35}, {"mix", 76},
                           {"stereoWidth", 124}, {"highCut", 5500}, {"lowCut", 235},
                           {"ducking", 32}, {"character", 0}};
    juce::XmlElement xml("PARAMETERS");
    for (auto [id, value] : legacy)
    {
        auto* child = xml.createNewChildElement("PARAM");
        child->setAttribute("id", id);
        child->setAttribute("value", value);
    }
    juce::AudioProcessor::copyXmlToBinary(xml, data);
    restored.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
    require(restored.selectedPreset.load() == 0, "Legacy state retained a stale preset selection");
    for (auto [id, value] : legacy)
    {
        auto* parameter = restored.getAPVTS().getRawParameterValue(id);
        require(parameter && std::abs(parameter->load() - value) < 0.001f,
                std::string("Legacy state mismatch for ") + id);
    }
    for (const auto* id : { "diffusion", "damping", "modRate", "modDepth", "bypass" })
    {
        auto* parameter = restored.getAPVTS().getParameter(id);
        require(std::abs(parameter->getValue() - parameter->getDefaultValue()) < 0.001f,
                std::string("Legacy state retained a stale value for ") + id);
    }

    constexpr int lastPreset = static_cast<int>(std::size(Factory::bank)) - 1;
    for (int index : { lastPreset + 1, -1 })
    {
        xml.setAttribute("selectedPreset", index);
        juce::AudioProcessor::copyXmlToBinary(xml, data);
        restored.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        require(restored.selectedPreset.load() == (index < 0 ? 0 : lastPreset),
                "Out-of-range preset selection was not clamped");
    }
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const std::string test = argc > 1 ? argv[1] : "";
    try
    {
        if (test == "routing") routing();
        else if (test == "impulse") checkImpulse();
        else if (test == "controls") controls();
        else if (test == "dynamics") dynamics();
        else if (test == "automation") automation();
        else if (test == "state") state();
        else throw std::runtime_error("Unknown test name");
    }
    catch (const std::exception& error)
    {
        std::cerr << test << " failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
