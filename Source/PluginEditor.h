#pragma once

#include "PluginProcessor.h"

class SirenXAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit SirenXAudioProcessorEditor (SirenXAudioProcessor&);
    ~SirenXAudioProcessorEditor() override;
    void resized() override;

private:
    class Panel;
    std::unique_ptr<Panel> panel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SirenXAudioProcessorEditor)
};
