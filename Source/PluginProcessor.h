/*
  SirenX - Algorithmic Reverb Plugin
  Solar Productions
*/

#pragma once

#include <JuceHeader.h>
#include "ReverbEngine.h"
#include <array>
#include <atomic>

class SirenXAudioProcessor : public juce::AudioProcessor
{
public:
    SirenXAudioProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypass; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;
    juce::AudioProcessorValueTreeState& getAPVTS() { return apvts; }

    enum class ReverbCharacter { Plate = 0, Vintage = 1, Modern = 2 };
    void setCharacter(ReverbCharacter character);
    ReverbCharacter getCharacter() const { return static_cast<ReverbCharacter>(static_cast<int>(character.load())); }

    // The host can save or restore the current preset off the message thread.
    std::atomic<int> selectedPreset { 0 };

    // A/B scratchpad belongs to the message thread and survives editor recreation.
    bool usingB = false;
    std::array<float, 16> alternateState {};
    bool alternateValid = false;
    int alternatePreset = 0;

    float getInputLevel() const { return inputLevel.load(); }
    float getOutputLevel() const { return outputLevel.load(); }
    float getDuckingGain() const { return lastDuckingGain.load(); }
    double getScopeSampleRate() const { return scopeSampleRate.load(); }

    static constexpr int maxFftSize = 16384;

    // Latest full-rate window for the spectrum display. The audio thread never
    // waits for a reader, even when the editor is closed or a host renders offline.
    struct AudioFifo
    {
        void beginBlock(unsigned numSamples) noexcept;
        void push(float inL, float inR, float wetL, float wetR) noexcept;
        void publish() noexcept { written.store(cursor, std::memory_order_release); }
        unsigned position() const noexcept { return written.load(std::memory_order_acquire); }
        bool pull(juce::AudioBuffer<float>& input, juce::AudioBuffer<float>& wet) const;
        void clear() noexcept;

    private:
        struct Frame
        {
            std::atomic<float> inL { 0.0f }, inR { 0.0f }, wetL { 0.0f }, wetR { 0.0f };
        };
        static constexpr unsigned capacity = 2 * maxFftSize;
        const std::unique_ptr<Frame[]> frames = std::make_unique<Frame[]>(capacity);
        unsigned cursor = 0; // audio thread only
        std::atomic<unsigned> reserved { 0 };
        std::atomic<unsigned> written { 0 };
    };

    AudioFifo audioFifo;

private:
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void applyParameters();

    ReverbEngine reverbEngine;
    juce::AudioProcessorValueTreeState apvts;

    // Resolve IDs once. Only the audio thread touches the running engine.
    using Parameter = const std::atomic<float>&;
    Parameter decayTime   = *apvts.getRawParameterValue("decayTime");
    Parameter preDelay    = *apvts.getRawParameterValue("preDelay");
    Parameter size        = *apvts.getRawParameterValue("size");
    Parameter mix         = *apvts.getRawParameterValue("mix");
    Parameter stereoWidth = *apvts.getRawParameterValue("stereoWidth");
    Parameter highCut     = *apvts.getRawParameterValue("highCut");
    Parameter lowCut      = *apvts.getRawParameterValue("lowCut");
    Parameter ducking     = *apvts.getRawParameterValue("ducking");
    Parameter character   = *apvts.getRawParameterValue("character");
    Parameter diffusion   = *apvts.getRawParameterValue("diffusion");
    Parameter modRate     = *apvts.getRawParameterValue("modRate");
    Parameter modDepth    = *apvts.getRawParameterValue("modDepth");
    Parameter damping     = *apvts.getRawParameterValue("damping");
    Parameter earlyLate   = *apvts.getRawParameterValue("earlyLate");
    Parameter bassDecay   = *apvts.getRawParameterValue("bassDecay");
    Parameter bassCrossover = *apvts.getRawParameterValue("bassCrossover");
    juce::AudioProcessorParameter* const bypass = apvts.getParameter("bypass");

    std::atomic<float> inputLevel { 0.0f };
    std::atomic<float> outputLevel { 0.0f };
    std::atomic<float> lastDuckingGain { 1.0f };
    std::atomic<double> scopeSampleRate { 44100.0 };
    float meterDbPerSample = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SirenXAudioProcessor)
};
