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

// The zoomed-in neck: click a string at a fret to play it. Closer to the string = harder hit; drag to slide.
class PlayNeck : public juce::Component {
public:
    explicit PlayNeck(FoundationProcessor& p);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    std::function<void()> onBack;
    std::function<void(int)> onStyle;
    void setStyle(int a);
private:
    FoundationProcessor& proc;
    juce::TextButton back{"< Back"}, style[5];
    juce::Rectangle<float> neck;
    int curString = -1, curFret = -1, curMidi = -1;
    struct Hit { int string, fret, vel; };
    Hit hitAt(juce::Point<float>) const;
    float stringY(int s, int numStrings) const;
    void send(const juce::MidiMessage&);
};

class FoundationEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit FoundationEditor(FoundationProcessor&);
    ~FoundationEditor() override { setLookAndFeel(nullptr); }
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    void showNeck(bool);
    static constexpr int kHeader = 120;
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using CA = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    struct Knob { juce::Slider s; juce::Label l; std::unique_ptr<SA> a; };

    FoundationProcessor& proc;
    VrfxLookAndFeel look;
    LogoBar logo{"FOUNDATION"};
    juce::TooltipWindow tips{this};
    juce::TextButton bass[fdn::kNumBasses], artic[5];
    juce::ToggleButton legato{"Hammer-ons"}, open{"Open strings"}, ampOn{"Amp on"}, modeled{"Modeled strings"};
    juce::Slider position;
    juce::Label positionLabel, lowLabel, highLabel;
    juce::ComboBox lowString, highString;
    Fretboard fretboard{proc};
    Knob knobs[13];
    std::unique_ptr<BA> legatoA, openA, ampA, modeledA;
    std::unique_ptr<SA> positionA;
    std::unique_ptr<CA> lowA, highA;
    juce::Rectangle<int> sections[4], photoArea;
    juce::Image photo, uprightPhoto;
    juce::TextButton preview{"PREVIEW"};
    juce::Label sampleStatus;
    PlayNeck playNeck{proc};
    int shownBass = -1;

    void timerCallback() override;
    void setChoice(const char* id, int index);
};
