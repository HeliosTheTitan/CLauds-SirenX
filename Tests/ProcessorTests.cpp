// Exercise the host-facing processor without an audio device or editor.
#include "PluginProcessor.h"
#include "DisplayModel.h"
#include "Presets.h"
#include "WetCuts.h"
#include <cmath>
#include <complex>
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

Buffer impulse(Settings settings, int rate = 48000, float right = 0.0f)
{
    SirenXAudioProcessor processor;
    set(processor, {{"mix", 100}, {"preDelay", 0}});
    set(processor, settings);
    prepare(processor, rate);
    Buffer audio(2, rate * 2);
    audio.clear();
    audio.setSample(0, 0, 1.0f);
    audio.setSample(1, 0, right);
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
            Buffer input(2, 2048), wet(2, 2048);
            require(processor.audioFifo.pull(input, wet), "Scope data unavailable");
            require(input.getSample(1, 2047) > 0.74f && input.getMagnitude(0, 0, 2048) < 1.0e-6f
                    && wet.getMagnitude(0, 2048) < 1.0e-6f,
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

// Normalized echo density in a 20 ms window. A Gaussian noise field has
// about 31.73% of its samples more than one standard deviation from the mean.
double echoDensity(const Buffer& audio, int start)
{
    constexpr int count = 960;
    int outside = 0;
    for (int ch = 0; ch < 2; ++ch)
    {
        const auto* p = audio.getReadPointer(ch, start);
        double mean = 0, variance = 0;
        for (int i = 0; i < count; ++i)
            mean += p[i];
        mean /= count;
        for (int i = 0; i < count; ++i)
            variance += (p[i] - mean) * (p[i] - mean);
        const auto sigma = std::sqrt(variance / count);
        for (int i = 0; i < count; ++i)
            if (std::abs(p[i] - mean) > sigma) ++outside;
    }
    return outside / (2 * count * 0.31731);
}

void acoustics()
{
    constexpr int rate = 48000;
    for (float model : { 0.0f, 1.0f, 2.0f })
    {
        const auto centred = impulse({{"character", model}, {"highCut", 20000}}, rate, 1);
        const auto density = echoDensity(centred, 30 * 48);
        require(density > 0.88, "Sparse reflection cluster at 40 ms");

        // A hard-left transient should also excite a balanced tail that
        // survives summing the return to mono.
        auto tail = impulse({{"character", model}, {"earlyLate", 100}, {"modDepth", 60},
                             {"decayTime", 2}, {"damping", 0}, {"highCut", 20000}});
        double left = 0, right = 0, cross = 0;
        for (int i = rate / 10; i < tail.getNumSamples(); ++i)
        {
            const double l = tail.getSample(0, i), r = tail.getSample(1, i);
            left += l * l;
            right += r * r;
            cross += l * r;
        }
        require(std::abs(10 * std::log10(left / right)) < 1.0, "Unbalanced late field");
        require(std::abs(cross / std::sqrt(left * right)) < 0.20, "Correlated late field");

        // With damping off, a two-second tail should drop 30 dB over one
        // second, even above 10 kHz with moving output taps.
        const auto hp = juce::dsp::IIR::Coefficients<float>::makeHighPass(rate, 10000.0f);
        for (int ch = 0; ch < 2; ++ch)
        {
            juce::dsp::IIR::Filter<float> filter(hp);
            for (int pass = 0; pass < 2; ++pass)
            {
                filter.reset();
                auto* samples = tail.getWritePointer(ch);
                for (int i = 0; i < tail.getNumSamples(); ++i)
                    samples[i] = filter.processSample(samples[i]);
            }
        }
        const auto drop = 10 * std::log10(energy(tail, rate / 4) / energy(tail, rate + rate / 4));
        std::cout << "Model " << model << ", echo density " << density << ", treble decay " << drop << " dB/s\n";
        require(std::abs(drop - 30.0) < 2.0, "Modulation changed treble decay");
    }
}

void wetCuts()
{
    // Coherent tones on both sides of each filter and at its cutoff.
    constexpr int section = 14400;
    const auto phase = [](int hz, int i) { return juce::MathConstants<double>::twoPi * hz * i / 48000.0; };
    constexpr int tones[] { 100, 250, 500, 1000, 2500, 5000, 10000 };
    constexpr float cuts[][2] { {20, 20000}, {500, 20000}, {20, 2500}, {2000, 200} };
    Buffer input(2, section * int(std::size(cuts)));
    input.clear();
    for (int i = 0; i < input.getNumSamples(); ++i)
        for (int ch = 0; ch < 2; ++ch)
            for (int hz : tones)
                input.addSample(ch, i, static_cast<float>(0.07 * std::sin(phase(hz, i) + ch)));

    auto render = [&](float mix)
    {
        SirenXAudioProcessor p;
        set(p, {{"mix", mix}, {"decayTime", 0.1f}, {"preDelay", 0}, {"modDepth", 0}});
        prepare(p, 48000);
        Buffer audio(input);
        for (int k = 0; k < int(std::size(cuts)); ++k)
        {
            set(p, {{"lowCut", cuts[k][0]}, {"highCut", cuts[k][1]}});
            Buffer part(audio.getArrayOfWritePointers(), 2, k * section, section);
            process(p, part);
        }
        return audio;
    };
    const auto wet = render(100), dry = render(0), half = render(50);
    for (int ch = 0; ch < 2; ++ch)
    {
        require(std::memcmp(dry.getReadPointer(ch), input.getReadPointer(ch),
                            static_cast<size_t>(input.getNumSamples()) * sizeof(float)) == 0,
                "Automated cuts altered the dry signal");
        for (int i = 0; i < input.getNumSamples(); ++i)
            require(std::abs(half.getSample(ch, i) - 0.5f * (input.getSample(ch, i) + wet.getSample(ch, i))) < 1.0e-6f,
                    "Cuts affected the dry component at partial mix");
    }

    // Measure the final 100 ms of each section after the filter ramps settle.
    auto magnitude = [&](int k, int hz)
    {
        double power = 0;
        for (int ch = 0; ch < 2; ++ch)
        {
            std::complex<double> tone {};
            for (int i = (k + 1) * section - 4800; i < (k + 1) * section; ++i)
                tone += static_cast<double>(wet.getSample(ch, i)) * std::polar(1.0, -phase(hz, i));
            power += std::norm(tone);
        }
        return std::sqrt(power);
    };
    const auto relativeDb = [&](int k, int hz)
    {
        return 20.0 * std::log10(magnitude(k, hz) / magnitude(0, hz));
    };
    require(std::abs(relativeDb(1, 500) + 3.0103) < 0.1 && std::abs(relativeDb(2, 2500) + 3.0103) < 0.1,
            "Butterworth cuts should be down 3 dB at the selected frequency");
    require(std::abs(relativeDb(1, 250) + 18) < 1 && std::abs(relativeDb(2, 5000) + 18) < 1,
            "Wrong attenuation one octave beyond a cutoff");
    require(relativeDb(1, 100) < -35 && relativeDb(2, 10000) < -35, "Wet cuts stopped rolling off");
    require(relativeDb(1, 1000) > -0.2 && relativeDb(2, 1000) > -0.2, "Wet passband lost at 1 kHz");

    // Compensate for the reference filters at 20 Hz and 20 kHz.
    const WetCuts::Tuning reference(cuts[0][0], cuts[0][1], 48000);
    for (int k : { 1, 2, 3 })
    {
        const WetCuts::Tuning display(cuts[k][0], cuts[k][1], 48000);
        for (int hz : tones)
        {
            const auto measured = relativeDb(k, hz) + reference.responseDb(float(hz));
            require(std::abs(measured - display.responseDb(float(hz))) < 0.1, "Scope and wet EQ disagree");
            if (k == 3)
                require(measured < -55, "Crossed cuts should attenuate the entire wet band");
        }
    }
    const WetCuts::Tuning limited(20, 20000, 32000);
    const auto corner = WetCuts::effectiveHz(20000, 32000);
    require(corner < 16000 && std::abs(limited.responseDb(corner) + 3.0103f) < 0.01f,
            "High cut handle must follow the effective corner below Nyquist");
}

void controls()
{
    wetCuts();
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
                            {"mix", 100}, {"stereoWidth", 200}, {"lowCut", 20 + x * 1980},
                            {"highCut", 20000 - x * 19800}});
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

void displayModel()
{
    using namespace DisplayModel;
    // Every legal knob position must keep both handles and the full -72 dB
    // endpoint visible. The drag projection has to invert the time scale.
    for (int ms = 0; ms <= 500; ++ms)
    {
        float previous = 0;
        for (int step = 1; step <= 150; ++step)
        {
            DecayAxis axis { float(ms) * 0.001f, float(step) * 0.1f };
            require(axis.start() >= 0 && axis.start() < axis.handle()
                    && axis.handle() < axis.end() && axis.end() <= 1, "Envelope clipped");
            require(axis.handle() > previous, "Decay handle jumped backwards");
            require(std::abs(axis.decayAt(axis.handle()) - axis.decay) < 0.001f, "Inconsistent drag scale");
            previous = axis.handle();
        }
    }

    SpectrumBands filter;
    for (const float rate : { 32000.0f, 44100.0f, 48000.0f, 96000.0f, 192000.0f })
    {
        filter.prepare(rate);
        Buffer signal(2, filter.size());
        // Include off-bin tones, quiet material and both panned and
        // opposite-polarity stereo. Use the actual FFT and display smoothing.
        struct Tone { float hz, db, left, right; };
        for (const auto tone : { Tone{20, -18, 1, 1}, Tone{100, -6, 1, 0}, Tone{1000, -6, 1, -1},
                                 Tone{4000, -60, 1, 1}, Tone{10000, -6, 0, 1}, Tone{1037, -30, 1, 1},
                                 Tone{20000, 0, 1, 1} })
        {
            if (tone.hz >= rate * 0.5f) continue;
            const auto amplitude = juce::Decibels::decibelsToGain(tone.db);
            for (int i = 0; i < filter.size(); ++i)
            {
                const auto sample = amplitude * float(std::sin(juce::MathConstants<double>::twoPi * tone.hz * i / rate + 0.37));
                signal.setSample(0, i, tone.left * sample);
                signal.setSample(1, i, tone.right * sample);
            }
            SpectrumBands::Levels db;
            db.fill(SpectrumBands::floorDb);
            for (int frame = 0; frame < 7; ++frame)
                filter.measure(&signal, db);
            const auto peak = std::max_element(db.begin(), db.end());
            const auto hz = frequencyAt(float(peak - db.begin()) / float(db.size() - 1));
            std::cout << rate << " Hz: " << tone.hz << " Hz at " << tone.db << " dBFS reads "
                      << *peak << " dBFS at " << hz << " Hz\n";
            require(std::abs(*peak - tone.db) < 0.15f, "Scope level differs from calibrated tone");
            require(std::abs(hz - tone.hz) < tone.hz * 0.05f, "Scope peak shifted");
            if (peak != db.begin() && peak + 1 != db.end())
                require(peak[-1] > *peak - 1.1f && peak[1] > *peak - 1.1f, "Isolated jagged bin");
            const auto initial = *peak;
            filter.measure(nullptr, db);
            require(*peak < initial && *peak > -90, "Missing scope release");
            for (float v : db)
                require(std::isfinite(v) && v >= -90 && v <= 0, "Scope level outside grid");
        }
    }
}

void extended()
{
    const auto early = impulse({{"earlyLate", 0}});
    const auto late = impulse({{"earlyLate", 100}});
    require(energy(early, 24000) < 1.0e-8 && energy(late, 24000) > 1.0e-5, "Early/late isolation failed");

    // Measure an actual long impulse at a low sample rate to keep tests fast.
    SirenXAudioProcessor p;
    set(p, {{"mix", 100}, {"preDelay", 0}, {"decayTime", 15}, {"earlyLate", 100},
            {"damping", 0}, {"modDepth", 0}, {"highCut", 7000}});
    constexpr int rate = 16000;
    prepare(p, rate);
    Buffer audio(2, rate * 8);
    audio.clear();
    audio.setSample(0, 0, 1);
    process(p, audio);
    const auto decayDb = 10 * std::log10(energy(audio, rate) / energy(audio, 6 * rate));
    require(decayDb > 18 && decayDb < 22, "15 s setting did not give a 20 dB drop over 5 s");
    require(p.getTailLengthSeconds() >= 23, "Tail reporting ignores bass extension");

    const auto longBass = impulse({{"bassDecay", 150}, {"bassCrossover", 800}, {"highCut", 250}});
    const auto shortBass = impulse({{"bassDecay", 50}, {"bassCrossover", 800}, {"highCut", 250}});
    const auto narrow = impulse({{"bassDecay", 150}, {"bassCrossover", 80}, {"highCut", 250}});
    require(energy(longBass, 24000) > 4 * energy(shortBass, 24000), "Bass decay ineffective");
    require(energy(longBass, 24000) > energy(narrow, 24000), "Crossover ineffective");
}

void state()
{
    SirenXAudioProcessor source, restored;
    const Settings settings {{"character", 1}, {"decayTime", 14.7f}, {"earlyLate", 77},
                             {"bassDecay", 135}, {"bassCrossover", 335}, {"preDelay", 217},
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
    for (const auto* id : { "diffusion", "damping", "modRate", "modDepth", "bypass",
                            "earlyLate", "bassDecay", "bassCrossover" })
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
        else if (test == "display") displayModel();
        else if (test == "extended") extended();
        else if (test == "acoustics") acoustics();
        else throw std::runtime_error("Unknown test name");
    }
    catch (const std::exception& error)
    {
        std::cerr << test << " failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
