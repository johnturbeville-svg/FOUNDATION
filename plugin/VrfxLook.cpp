#include "VrfxLook.h"
#include "BinaryData.h"

namespace vrfx
{
juce::FontOptions bold (float size) { return juce::FontOptions (size, juce::Font::bold); }

void fillChrome (juce::Graphics& g, juce::Rectangle<float> r, float corner)
{
    // Mirror chrome: bright sky, a dark horizon just below the middle, a lighter ground reflection.
    juce::ColourGradient cg (juce::Colour (0xfff4f6f8), 0, r.getY(), juce::Colour (0xff9aa3ac), 0, r.getBottom(), false);
    cg.addColour (0.42, juce::Colour (0xffd9dee3));
    cg.addColour (0.52, juce::Colour (0xff7d868f));
    cg.addColour (0.80, juce::Colour (0xffc9d0d6));
    g.setGradientFill (cg);
    g.fillRoundedRectangle (r, corner);
    g.setColour (juce::Colours::white.withAlpha (0.8f));
    g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + corner, r.getRight() - corner);
    g.setColour (juce::Colour (0xff3a4048));
    g.drawRoundedRectangle (r.reduced (0.5f), corner, 1.0f);
}

void fillGlass (juce::Graphics& g, juce::Rectangle<float> r, float corner)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2b3139), 0, r.getY(), juce::Colour (0xff040506), 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, corner);
    // The shine: bright at the top edge, gone by the middle (or 40 px down on big panels).
    const auto shine = r.withHeight (juce::jmin (r.getHeight() * 0.5f, 40.0f)).reduced (1.5f, 1.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.12f), 0, shine.getY(),
                                             juce::Colours::white.withAlpha (0.0f), 0, shine.getBottom(), false));
    g.fillRoundedRectangle (shine, corner);
    g.setColour (juce::Colour (0xff68727c));
    g.drawRoundedRectangle (r.reduced (0.5f), corner, 1.0f);
}

void fillSatin (juce::Graphics& g, juce::Rectangle<int> r)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff262a30), 0, (float) r.getY(), juce::Colour (0xff111316), 0, (float) r.getBottom(), false));
    g.fillRect (r);
    g.setColour (juce::Colours::white.withAlpha (0.018f)); // brushed grain
    for (int y = r.getY(); y < r.getBottom(); y += 3) g.drawHorizontalLine (y, (float) r.getX(), (float) r.getRight());
}

void drawFocus (juce::Graphics& g, juce::Rectangle<float> r, float corner)
{
    g.setColour (focus);
    g.drawRoundedRectangle (r.reduced (1.25f), corner, 2.5f);
}
} // namespace vrfx

juce::Image vrfxPortrait()
{
    return juce::ImageCache::getFromMemory (BinaryData::vrfxportrait_png, BinaryData::vrfxportrait_pngSize);
}

LogoBar::LogoBar (juce::String name) : portrait (vrfxPortrait()), productName (std::move (name))
{
    setComponentID ("logoBar");
    setTitle ("VR.FX " + productName);
    setInterceptsMouseClicks (false, false);
}

void LogoBar::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    vrfx::fillChrome (g, r, 6.0f);

    // Left: the portrait tile.
    auto tile = r.removeFromLeft (r.getHeight()).reduced (5.0f);
    if (portrait.isValid())
    {
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (portrait, tile, juce::RectanglePlacement::centred);
    }
    else
        vrfx::fillGlass (g, tile, 6.0f);

    // Product name, embossed into the chrome.
    auto name = r.withTrimmedLeft (10.0f).withWidth (r.getWidth() * 0.5f);
    g.setFont (vrfx::bold (getHeight() * 0.5f));
    g.setColour (juce::Colours::white.withAlpha (0.7f));
    g.drawText (productName, name.translated (0.0f, 1.0f), juce::Justification::centredLeft);
    g.setColour (vrfx::textOnChrome);
    g.drawText (productName, name, juce::Justification::centredLeft);

    // Right: "VR.FX" in chrome lettering on black glass.
    auto glass = getLocalBounds().toFloat().withTrimmedLeft (getWidth() * 0.66f).reduced (6.0f);
    vrfx::fillGlass (g, glass, 6.0f);
    juce::ColourGradient letters (juce::Colours::white, 0, glass.getY() + 6, juce::Colour (0xff8d969f), 0, glass.getBottom() - 6, false);
    letters.addColour (0.55, juce::Colour (0xffb9c1c9));
    g.setGradientFill (letters);
    g.setFont (vrfx::bold (glass.getHeight() * 0.8f));
    g.drawText ("VR.FX", glass, juce::Justification::centred);
}

VrfxLookAndFeel::VrfxLookAndFeel()
{
    using namespace vrfx;
    setColour (juce::ResizableWindow::backgroundColourId, juce::Colour (0xff1a1d21));
    setColour (juce::Label::textColourId, textOnGlass);
    setColour (juce::TextButton::textColourOffId, textOnChrome);
    setColour (juce::TextButton::textColourOnId, textOnChrome);
    setColour (juce::ToggleButton::textColourId, textOnGlass);
    setColour (juce::ToggleButton::tickColourId, ledOn);
    setColour (juce::TextButton::buttonOnColourId, ledOn); // the lit band on a latched button
    setColour (juce::ComboBox::textColourId, textOnGlass);
    setColour (juce::ComboBox::arrowColourId, juce::Colour (0xffc9d1d9));
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff15181c));
    setColour (juce::PopupMenu::textColourId, textOnGlass);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff3a4652));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::Slider::textBoxTextColourId, textOnGlass);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff0b0d10));
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff4a525b));
    setColour (juce::TooltipWindow::textColourId, textOnGlass);
}

void VrfxLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    if (! b.isEnabled()) // nothing to do yet: flat glass with light text, still easy to read
    {
        vrfx::fillGlass (g, r, 5.0f);
        return;
    }
    vrfx::fillChrome (g, r, 5.0f);
    if (b.getToggleState()) // latched on (Preview playing): a lit band along the bottom
    {
        g.setColour (b.findColour (juce::TextButton::buttonOnColourId).withAlpha (0.85f));
        g.fillRoundedRectangle (r.removeFromBottom (5.0f).reduced (6.0f, 1.0f), 2.0f);
    }
    if (down) { g.setColour (juce::Colours::black.withAlpha (0.25f)); g.fillRoundedRectangle (b.getLocalBounds().toFloat().reduced (1.0f), 5.0f); }
    else if (over) { g.setColour (juce::Colours::white.withAlpha (0.18f)); g.fillRoundedRectangle (b.getLocalBounds().toFloat().reduced (1.0f), 5.0f); }
    if (b.hasKeyboardFocus (false)) vrfx::drawFocus (g, b.getLocalBounds().toFloat(), 6.0f);
}

void VrfxLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (b.isEnabled() ? b.findColour (juce::TextButton::textColourOffId) : vrfx::textOnGlass.withAlpha (0.6f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 2), juce::Justification::centred, 1);
}

void VrfxLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    auto r = b.getLocalBounds().toFloat();
    // A chrome bezel with an LED, then the label.
    auto bezel = r.removeFromLeft (r.getHeight()).reduced (r.getHeight() * 0.2f);
    vrfx::fillChrome (g, bezel, 4.0f);
    auto led = bezel.reduced (bezel.getHeight() * 0.22f);
    const auto lit = b.findColour (juce::ToggleButton::tickColourId);
    if (b.getToggleState())
    {
        g.setColour (lit.withAlpha (0.35f));
        g.fillEllipse (led.expanded (3.0f));
        g.setColour (lit);
    }
    else
        g.setColour (juce::Colour (0xff20252b));
    g.fillEllipse (led);
    g.setColour (juce::Colours::white.withAlpha (0.35f));
    g.fillEllipse (led.withHeight (led.getHeight() * 0.45f).reduced (led.getWidth() * 0.2f, 0.0f));

    g.setFont (vrfx::bold (17.0f));
    g.setColour (b.findColour (juce::ToggleButton::textColourId).withMultipliedAlpha (b.isEnabled() ? (over ? 1.0f : 0.95f) : 0.5f));
    g.drawFittedText (b.getButtonText(), r.toNearestInt().withTrimmedLeft (4), juce::Justification::centredLeft, 1);
    if (b.hasKeyboardFocus (false)) vrfx::drawFocus (g, b.getLocalBounds().toFloat(), 6.0f);
}

void VrfxLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (1.0f);
    vrfx::fillGlass (g, r, 5.0f);
    auto arrow = r.removeFromRight (h * 0.9f).reduced (h * 0.32f);
    juce::Path p;
    p.addTriangle (arrow.getX(), arrow.getY(), arrow.getRight(), arrow.getY(), arrow.getCentreX(), arrow.getBottom());
    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.4f));
    g.fillPath (p);
    if (! box.isEnabled()) { g.setColour (juce::Colour (0xff1a1d21).withAlpha (0.45f)); g.fillRoundedRectangle (r, 5.0f); }
    if (box.hasKeyboardFocus (true)) vrfx::drawFocus (g, juce::Rectangle<float> (0, 0, (float) w, (float) h), 6.0f);
}

void VrfxLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (8, 1, box.getWidth() - (int) (box.getHeight() * 0.9f) - 8, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

void VrfxLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 2.0f;
    const auto c = bounds.getCentre();
    const float angle = start + pos * (end - start);

    // Black glass ring with the value arc, a chrome knob in the middle.
    juce::Path track, value;
    track.addCentredArc (c.x, c.y, radius - 3, radius - 3, 0, start, end, true);
    value.addCentredArc (c.x, c.y, radius - 3, radius - 3, 0, start, angle, true);
    g.setColour (juce::Colour (0xff050607));
    g.strokePath (track, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (vrfx::focus.withMultipliedAlpha (s.isEnabled() ? 1.0f : 0.4f));
    g.strokePath (value, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float knobR = radius - 10;
    auto knob = juce::Rectangle<float> (knobR * 2, knobR * 2).withCentre (c);
    vrfx::fillChrome (g, knob, knobR);
    juce::Point<float> tip (c.x + (knobR - 4) * std::sin (angle), c.y - (knobR - 4) * std::cos (angle));
    g.setColour (vrfx::textOnChrome);
    g.drawLine ({ c.getPointOnCircumference (knobR * 0.25f, angle), tip }, 3.0f);
    if (s.hasKeyboardFocus (true)) vrfx::drawFocus (g, juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h), 8.0f);
}

void VrfxLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                        juce::Slider::SliderStyle style, juce::Slider& s)
{
    if (style != juce::Slider::LinearHorizontal) { LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s); return; }
    const float cy = (float) y + (float) h * 0.5f;
    auto track = juce::Rectangle<float> ((float) x, cy - 4.0f, (float) w, 8.0f);
    vrfx::fillGlass (g, track, 4.0f);
    g.setColour (vrfx::focus.withMultipliedAlpha (s.isEnabled() ? 0.9f : 0.35f));
    g.fillRoundedRectangle (track.withRight (pos).reduced (1.5f), 3.0f);
    const float r = juce::jmin (10.0f, (float) h * 0.45f);
    vrfx::fillChrome (g, juce::Rectangle<float> (r * 2, r * 2).withCentre ({ pos, cy }), r);
    if (s.hasKeyboardFocus (true)) vrfx::drawFocus (g, s.getLocalBounds().toFloat(), 6.0f);
}

void VrfxLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    vrfx::fillGlass (g, juce::Rectangle<float> ((float) w, (float) h), 5.0f);
    g.setColour (vrfx::textOnGlass);
    g.setFont (vrfx::bold (16.0f));
    g.drawFittedText (text, juce::Rectangle<int> (w, h).reduced (10, 6), juce::Justification::centredLeft, 4);
}

juce::Rectangle<int> VrfxLookAndFeel::getTooltipBounds (const juce::String& text, juce::Point<int> pos, juce::Rectangle<int> parent)
{
    const int w = juce::jmin (420, juce::GlyphArrangement::getStringWidthInt (juce::Font (vrfx::bold (16.0f)), text) + 24);
    const int lines = juce::jmax (1, (juce::GlyphArrangement::getStringWidthInt (juce::Font (vrfx::bold (16.0f)), text) + 23) / 400 + 1);
    const int h = 14 + lines * 21;
    return juce::Rectangle<int> (pos.x > parent.getCentreX() ? pos.x - (w + 12) : pos.x + 24,
                                 pos.y > parent.getCentreY() ? pos.y - (h + 6) : pos.y + 6, w, h).constrainedWithin (parent);
}
