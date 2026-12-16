#pragma once
#include "../dsp/Amp.h"
#include "../dsp/Riffs.h"
#include "SampleLoader.h"
#include <thread>
#include <juce_audio_utils/juce_audio_utils.h>

class FoundationProcessor : public juce::AudioProcessor {
public:
    FoundationProcessor();
    ~FoundationProcessor() override;
    void prepareToPlay(double sampleRate, int maxBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        auto out = l.getMainOutputChannelSet();
        return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
    }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "FOUNDATION"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 1.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState params;
    std::atomic<int> shownArtic{0}; // articulation in use, including key switches, for the UI
    std::atomic<int> shownFret[5] = {-1, -1, -1, -1, -1}; // fret held on each string, from any MIDI source
    enum SampleState { Loading, Ready, Missing };
    std::atomic<int> sampleState{Loading};
    std::atomic<bool> previewToggle{false}, previewPlaying{false}; // UI sets toggle; audio thread starts/stops the riff
    // Notes from the on-screen neck. Channel 11 + n plays string n (the model's own string index).
    juce::MidiMessageCollector uiNotes;
    static constexpr int kStringChannel = 11;
    int bassIndex() const { return int(p("bass")); }

private:
    fdn::Engine engine;
    fdn::Amp amp;
    fdn::RiffPlayer preview;
    std::shared_ptr<const fdn::SampleBank> bank;
    std::atomic<bool> cancelLoad{false};
    std::thread loader;
    void pushSettings();
    float p(const char* id) const { return params.getRawParameterValue(id)->load(); }
};
