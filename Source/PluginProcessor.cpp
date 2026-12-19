/*
  SirenX - Algorithmic Reverb Plugin
  Solar Productions
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"
#include <iterator>

SirenXAudioProcessor::SirenXAudioProcessor()
    : AudioProcessor(BusesProperties()
                     .withInput("Input", juce::AudioChannelSet::stereo(), true)
                     .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMETERS", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout SirenXAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto addFloat = [&layout](juce::ParameterID id, const char* name, const char* unit,
                              juce::NormalisableRange<float> range, float initial)
    {
        layout.add(std::make_unique<juce::AudioParameterFloat>(
            id, name, range, initial, juce::AudioParameterFloatAttributes().withLabel(unit)));
    };

    // APVTS saves decay in seconds. Extending its upper limit preserves saved
    // values, though host automation stored as normalised values will rescale.
    addFloat({ "decayTime", 1 },   "Decay",     "s",  { 0.1f, 15.0f, 0.1f, 0.4f },       2.0f);
    addFloat({ "preDelay", 1 },    "Pre-Delay", "ms", { 0.0f, 500.0f, 1.0f, 0.5f },      35.0f);
    addFloat({ "size", 1 },        "Size",      "%",  { 0.0f, 100.0f, 0.1f },            50.0f);
    addFloat({ "mix", 1 },         "Mix",       "%",  { 0.0f, 100.0f, 0.1f },            50.0f);
    addFloat({ "stereoWidth", 1 }, "Width",     "%",  { 0.0f, 200.0f, 1.0f },           100.0f);
    addFloat({ "highCut", 1 },     "High Cut",  "Hz", { 200.0f, 20000.0f, 1.0f, 0.3f }, 12000.0f);
    addFloat({ "lowCut", 1 },      "Low Cut",   "Hz", { 20.0f, 2000.0f, 1.0f, 0.3f },    20.0f);
    addFloat({ "ducking", 1 },     "Ducking",   "%",  { 0.0f, 100.0f, 0.1f },             0.0f);

    layout.add(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "character", 1 }, "Character",
        juce::StringArray{ "Plate", "Vintage", "Modern" }, 2));

    // A newer version hint keeps new Audio Unit parameters after the originals.
    addFloat({ "diffusion", 2 }, "Diffusion", "%",  { 0.0f, 100.0f, 0.1f },        75.0f);
    addFloat({ "modRate", 2 },   "Mod Rate",  "Hz", { 0.05f, 2.0f, 0.01f, 0.5f },   0.35f);
    addFloat({ "modDepth", 2 },  "Mod Depth", "%",  { 0.0f, 100.0f, 0.1f },        25.0f);
    addFloat({ "damping", 2 },   "Damping",   "%",  { 0.0f, 100.0f, 0.1f },        45.0f);

    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "bypass", 2 }, "Bypass", false));

    addFloat({ "earlyLate", 3 },     "Early/Late",     "%",  { 0.0f, 100.0f, 0.1f },        50.0f);
    addFloat({ "bassDecay", 3 },     "Bass Decay",     "%",  { 50.0f, 150.0f, 1.0f },      100.0f);
    addFloat({ "bassCrossover", 3 }, "Bass Crossover", "Hz", { 80.0f, 800.0f, 1.0f, 0.5f }, 250.0f);

    return layout;
}

void SirenXAudioProcessor::applyParameters()
{
    reverbEngine.setDecayTime(decayTime.load());
    reverbEngine.setPreDelay(preDelay.load());
    reverbEngine.setSize(size.load() * 0.01f);
    reverbEngine.setMix(mix.load() * 0.01f);
    reverbEngine.setStereoWidth(stereoWidth.load() * 0.01f);
    reverbEngine.setHighCut(highCut.load());
    reverbEngine.setLowCut(lowCut.load());
    reverbEngine.setDucking(ducking.load() * 0.01f);
    reverbEngine.setCharacter(static_cast<int>(character.load()));
    reverbEngine.setDiffusion(diffusion.load() * 0.01f);
    reverbEngine.setModRate(modRate.load());
    reverbEngine.setModDepth(modDepth.load() * 0.01f);
    reverbEngine.setDamping(damping.load() * 0.01f);
    reverbEngine.setEarlyLate(earlyLate.load() * 0.01f);
    reverbEngine.setBassDecay(bassDecay.load() * 0.01f);
    reverbEngine.setBassCrossover(bassCrossover.load());
    reverbEngine.setBypassed(bypass->getValue() >= 0.5f);
}

void SirenXAudioProcessor::setCharacter(ReverbCharacter newCharacter)
{
    auto* param = apvts.getParameter("character");
    param->beginChangeGesture();
    param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(newCharacter)));
    param->endChangeGesture();
}

const juce::String SirenXAudioProcessor::getName() const { return JucePlugin_Name; }
bool SirenXAudioProcessor::acceptsMidi() const { return false; }
bool SirenXAudioProcessor::producesMidi() const { return false; }
bool SirenXAudioProcessor::isMidiEffect() const { return false; }

// Hosts can cache this. Allow the longest bass RT60 (15 s x 1.5) to reach -90 dB, plus
// pre-delay and the onset of the diffuse tail.
double SirenXAudioProcessor::getTailLengthSeconds() const { return 35.0; }

int SirenXAudioProcessor::getNumPrograms() { return 1; }
int SirenXAudioProcessor::getCurrentProgram() { return 0; }
void SirenXAudioProcessor::setCurrentProgram(int) {}
const juce::String SirenXAudioProcessor::getProgramName(int) { return {}; }
void SirenXAudioProcessor::changeProgramName(int, const juce::String&) {}

void SirenXAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    if (!(sampleRate > 0.0))
        sampleRate = 44100.0;
    scopeSampleRate.store(sampleRate);
    reverbEngine.prepare(sampleRate, samplesPerBlock);
    meterDbPerSample = -24.0f / static_cast<float>(sampleRate);
    applyParameters();
    reset();
}

void SirenXAudioProcessor::releaseResources()
{
    reset();
}

void SirenXAudioProcessor::reset()
{
    reverbEngine.reset();
    inputLevel.store(0.0f);
    outputLevel.store(0.0f);
    lastDuckingGain.store(1.0f);
    audioFifo.clear();
}

bool SirenXAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet() == layouts.getMainOutputChannelSet();
}

void SirenXAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int count = buffer.getNumSamples();
    if (count == 0 || buffer.getNumChannels() < 2)
        return;

    applyParameters();
    const float release = juce::Decibels::decibelsToGain(meterDbPerSample * static_cast<float>(count));
    float peakIn = inputLevel.load() * release;

    // Tap the actual reverb return before the dry/wet mix. A sample observer
    // needs no scratch allocation, including for unexpectedly large host blocks.
    audioFifo.beginBlock(static_cast<unsigned>(count));
    reverbEngine.processBlock(buffer, [this, &peakIn](float dryL, float dryR, float wetL, float wetR) noexcept
    {
        peakIn = juce::jmax(peakIn, std::abs(dryL), std::abs(dryR));
        audioFifo.push(dryL, dryR, wetL, wetR);
    });
    audioFifo.publish();

    inputLevel.store(peakIn);
    outputLevel.store(juce::jmax(buffer.getMagnitude(0, count), outputLevel.load() * release));
    lastDuckingGain.store(reverbEngine.getDuckingGain());
}

void SirenXAudioProcessor::AudioFifo::beginBlock(unsigned numSamples) noexcept
{
    // Announce the entire write range first. Even blocks larger than the ring
    // can only overwrite samples after the reader can detect the overlap.
    reserved.store(cursor + numSamples, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
}

void SirenXAudioProcessor::AudioFifo::push(float inL, float inR, float wetL, float wetR) noexcept
{
    auto& frame = frames[cursor++ % capacity];
    frame.inL.store(inL, std::memory_order_relaxed);
    frame.inR.store(inR, std::memory_order_relaxed);
    frame.wetL.store(wetL, std::memory_order_relaxed);
    frame.wetR.store(wetR, std::memory_order_relaxed);
}

bool SirenXAudioProcessor::AudioFifo::pull(juce::AudioBuffer<float>& input, juce::AudioBuffer<float>& wet) const
{
    const auto count = static_cast<unsigned>(input.getNumSamples());
    if (count > maxFftSize || input.getNumSamples() != wet.getNumSamples()
        || input.getNumChannels() != 2 || wet.getNumChannels() != 2)
        return false;

    // Unsigned wrap is intentional, including for zero-padded startup windows.
    const auto end = position();
    auto* const* in = input.getArrayOfWritePointers();
    auto* const* out = wet.getArrayOfWritePointers();
    for (unsigned i = 0; i < count; ++i)
    {
        const auto& frame = frames[(end - count + i) % capacity];
        in[0][i] = frame.inL.load(std::memory_order_relaxed);
        in[1][i] = frame.inR.load(std::memory_order_relaxed);
        out[0][i] = frame.wetL.load(std::memory_order_relaxed);
        out[1][i] = frame.wetR.load(std::memory_order_relaxed);
    }

    // Pair with beginBlock so a reader that saw a newer frame must also see
    // the corresponding reservation, even before the writer publishes it.
    std::atomic_thread_fence(std::memory_order_acquire);
    return reserved.load(std::memory_order_relaxed) - end <= capacity - count;
}

void SirenXAudioProcessor::AudioFifo::clear() noexcept
{
    cursor = 0;
    beginBlock(0);
    for (unsigned i = 0; i < capacity; ++i)
        push(0, 0, 0, 0);
    cursor = 0;
    publish();
}

bool SirenXAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* SirenXAudioProcessor::createEditor()
{
    return new SirenXAudioProcessorEditor(*this);
}

void SirenXAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("selectedPreset", selectedPreset.load(), nullptr);
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void SirenXAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName(apvts.state.getType()))
    {
        // Restore the name independently of the user's edits to the preset.
        constexpr int lastPreset = static_cast<int>(std::size(Factory::bank)) - 1;
        selectedPreset.store(juce::jlimit(0, lastPreset, xmlState->getIntAttribute("selectedPreset", 0)));
        apvts.replaceState(juce::ValueTree::fromXml(*xmlState));
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SirenXAudioProcessor();
}
