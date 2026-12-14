#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** The VR.FX house style (spec §6.5 Look): mirror chrome, satin and shiny black glass, large bold text. */
namespace vrfx
{
const juce::Colour textOnChrome (0xff101214), textOnGlass (0xfff2f4f7), focus (0xff4fc3f7), ledOn (0xff5fd38d), ledRec (0xffff4a3d);

void fillChrome (juce::Graphics&, juce::Rectangle<float>, float corner);
void fillGlass (juce::Graphics&, juce::Rectangle<float>, float corner);
void fillSatin (juce::Graphics&, juce::Rectangle<int>);
void drawFocus (juce::Graphics&, juce::Rectangle<float>, float corner);
juce::FontOptions bold (float size);
} // namespace vrfx

/** John's portrait for the logo lockup (invalid if the asset is missing). */
juce::Image vrfxPortrait();

/** The "tile bar" lockup: chrome bar, the portrait tile on the left, "VR.FX" on black glass on the right. */
class LogoBar : public juce::Component
{
public:
    explicit LogoBar (juce::String productName);
    void setPortrait (juce::Image img) { portrait = std::move (img); repaint(); }
    void paint (juce::Graphics&) override;

private:
    juce::Image portrait;
    juce::String productName;
};

class VrfxLookAndFeel : public juce::LookAndFeel_V4
{
public:
    VrfxLookAndFeel();

    juce::Font getTextButtonFont (juce::TextButton&, int) override { return vrfx::bold (17.0f); }
    juce::Font getLabelFont (juce::Label&) override { return vrfx::bold (17.0f); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return vrfx::bold (17.0f); }
    juce::Font getPopupMenuFont() override { return vrfx::bold (17.0f); }

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float min, float max,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int w, int h) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
};
