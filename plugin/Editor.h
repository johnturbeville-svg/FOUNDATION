#pragma once
#include "Processor.h"
#include "VrfxLook.h"

// Neck view: the hand window (Position), the strings in use, and open strings.
class Fretboard : public juce::Component {
public:
    explicit Fretboard(FoundationProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;
private:
    FoundationProcessor& proc;
};

class FoundationEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit FoundationEditor(FoundationProcessor&);
    ~FoundationEditor() override { setLookAndFeel(nullptr); }
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using CA = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    struct Knob { juce::Slider s; juce::Label l; std::unique_ptr<SA> a; };

    FoundationProcessor& proc;
    VrfxLookAndFeel look;
    LogoBar logo{"FOUNDATION"};
    juce::TooltipWindow tips{this};
    juce::TextButton bass[fdn::kNumBasses], artic[5];
    juce::ToggleButton legato{"Hammer-ons"}, open{"Open strings"}, ampOn{"Amp on"};
    juce::Slider position;
    juce::Label positionLabel, lowLabel, highLabel;
    juce::ComboBox lowString, highString;
    Fretboard fretboard{proc};
    Knob knobs[13];
    std::unique_ptr<BA> legatoA, openA, ampA;
    std::unique_ptr<SA> positionA;
    std::unique_ptr<CA> lowA, highA;
    juce::Rectangle<int> sections[4], photoArea;
    juce::Image photo;
    int shownBass = -1;

    void timerCallback() override;
    void setChoice(const char* id, int index);
};
