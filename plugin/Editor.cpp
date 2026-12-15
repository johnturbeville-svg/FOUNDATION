#include "Editor.h"
#include "BinaryData.h"

using namespace juce;

namespace col { // neck colours; everything else is the VR.FX house style
const Colour maple{0xffdcab62}, mapleDark{0xffc08a45}, nut{0xfff3ecdc}, fret{0xff8c9298}, steel{0xff2b3036}, dot{0xff17130f}, window{0xff1f8a4c};
}

static float fretX(Rectangle<float> r, float f) { // real fret spacing
    return r.getX() + r.getWidth() * (1 - std::pow(2.0f, -f / 12)) / (1 - std::pow(2.0f, -24.5f / 12));
}

void Fretboard::paint(Graphics& g) {
    auto& ps = proc.params;
    const auto& m = fdn::model(int(ps.getRawParameterValue("bass")->load()));
    int pos = int(ps.getRawParameterValue("position")->load());
    fdn::FretSettings fs{pos, int(ps.getRawParameterValue("lowString")->load()), int(ps.getRawParameterValue("highString")->load()),
                         ps.getRawParameterValue("openStrings")->load() > 0.5f};
    int lo = fdn::modelString(m, fs.lowString), hi = fdn::modelString(m, fs.highString);
    if (lo > hi) std::swap(lo, hi);

    auto all = getLocalBounds().toFloat();
    auto names = all.removeFromLeft(34);
    auto neck = all.reduced(0, 4);
    g.setGradientFill(ColourGradient(col::maple, 0, neck.getY(), col::mapleDark, 0, neck.getBottom(), false)); // roasted maple, darker at the edges
    g.fillRoundedRectangle(neck, 4);
    // hand window
    float x0 = pos == 0 ? neck.getX() : fretX(neck, pos - 1.0f), x1 = fretX(neck, pos + 4.0f);
    g.setColour(vrfx::ledOn.withAlpha(0.30f)); g.fillRect(x0, neck.getY(), x1 - x0, neck.getHeight());
    g.setColour(col::window); g.drawRect(x0, neck.getY(), x1 - x0, neck.getHeight(), 2.0f);
    // frets and inlays
    for (int f = 0; f <= 24; ++f) {
        float x = fretX(neck, float(f));
        g.setColour(f == 0 ? col::nut : col::fret);
        g.fillRect(x - (f == 0 ? 2.5f : 1.0f), neck.getY(), f == 0 ? 5.0f : 2.0f, neck.getHeight());
        if (f == 3 || f == 5 || f == 7 || f == 9 || f == 12 || f == 15 || f == 17 || f == 19 || f == 21 || f == 24) {
            float cx = (fretX(neck, f - 1.0f) + x) / 2, cy = neck.getCentreY();
            g.setColour(col::dot); // black dots, as on a maple board
            if (f % 12 == 0) { g.fillEllipse(cx - 4, cy - neck.getHeight() * 0.25f - 4, 8, 8); g.fillEllipse(cx - 4, cy + neck.getHeight() * 0.25f - 4, 8, 8); }
            else g.fillEllipse(cx - 4, cy - 4, 8, 8);
        }
    }
    // strings, highest on top as in tab
    const char* nm[] = {"B", "E", "A", "D", "G"};
    for (int s = 0; s < m.numStrings; ++s) {
        int row = m.numStrings - 1 - s;
        float y = neck.getY() + neck.getHeight() * (row + 0.5f) / m.numStrings;
        bool use = s >= lo && s <= hi;
        g.setColour(use ? col::steel : col::steel.withAlpha(0.25f));
        g.fillRect(neck.getX(), y - (1.0f + 0.4f * (m.numStrings - row)) / 2, neck.getWidth(), 1.0f + 0.4f * (m.numStrings - row));
        g.setColour(use ? vrfx::textOnGlass : vrfx::textOnGlass.withAlpha(0.45f));
        g.setFont(FontOptions(16.0f, Font::bold));
        g.drawText(nm[m.numStrings == 5 ? s : s + 1], names.withY(y - 10).withHeight(20), Justification::centred);
        if (use && fs.openStrings) { g.setColour(col::window); g.drawEllipse(neck.getX() + 5, y - 6, 12, 12, 2.5f); }
    }
}

FoundationEditor::FoundationEditor(FoundationProcessor& p) : AudioProcessorEditor(p), proc(p) {
    setLookAndFeel(&look);
    addAndMakeVisible(logo);
    photo = ImageCache::getFromMemory(BinaryData::vrfxhhbass_jpg, BinaryData::vrfxhhbass_jpgSize);
    auto& ps = proc.params;
    const char* bassTips[] = {"Split-coil P bass, roundwound strings: deep, punchy, long sustain",
                              "J bass, both pickups: tighter lows, growly mids",
                              "J bass, bridge pickup alone: focused, nasal, cuts through",
                              "P bass with flatwound strings: round, thumpy, vintage",
                              "5-string with low B: modern, wide, extended range",
                              "The VR.FX bass: two humbuckers, punchy mids, smooth top. Blend picks neck or bridge"};
    for (int i = 0; i < fdn::kNumBasses; ++i) {
        bass[i].setButtonText(fdn::model(i).name); bass[i].setTooltip(bassTips[i]);
        bass[i].onClick = [this, i] { setChoice("bass", i); };
        addAndMakeVisible(bass[i]);
    }
    const char* artNames[] = {"Finger", "Pick", "Slap / Pop", "Mute", "Dead"};
    const char* artTips[] = {"Fingerstyle. Key switch C-1", "Played with a pick. Key switch C#-1",
                             "Thumb slap on low strings, pop on high strings; velocity 20 or less plays a ghost note. Key switch D-1",
                             "Palm-muted. Key switch D#-1", "Dead notes: muted percussive hits. Key switch E-1"};
    for (int i = 0; i < 5; ++i) {
        artic[i].setButtonText(artNames[i]); artic[i].setTooltip(artTips[i]);
        artic[i].onClick = [this, i] { setChoice("artic", i); };
        addAndMakeVisible(artic[i]);
    }
    legato.setTooltip("Overlapping notes up to 4 semitones apart become hammer-ons and pull-offs");
    open.setTooltip("Always use an open string when the note has one");
    for (auto* b : {&legato, &open, &ampOn}) addAndMakeVisible(*b);
    legatoA = std::make_unique<BA>(ps, "legato", legato);
    openA = std::make_unique<BA>(ps, "openStrings", open);
    ampA = std::make_unique<BA>(ps, "ampOn", ampOn);

    position.setSliderStyle(Slider::LinearHorizontal);
    position.setTextBoxStyle(Slider::TextBoxRight, false, 48, 26);
    position.setTooltip("Where the hand sits on the neck. Higher positions play the same notes on thicker strings: darker, rounder");
    positionA = std::make_unique<SA>(ps, "position", position);
    positionLabel.setText("Position", dontSendNotification);
    lowLabel.setText("Lowest", dontSendNotification);
    highLabel.setText("Highest", dontSendNotification);
    for (auto* cb : {&lowString, &highString}) cb->addItemList({"B", "E", "A", "D", "G"}, 1);
    lowA = std::make_unique<CA>(ps, "lowString", lowString);
    highA = std::make_unique<CA>(ps, "highString", highString);
    for (Component* c : std::initializer_list<Component*>{&position, &positionLabel, &lowLabel, &highLabel, &lowString, &highString, &fretboard})
        addAndMakeVisible(*c);

    const char* ids[] = {"velLo", "velHi", "noise", "release", "tone", "blend", "drive", "low", "lowMid", "hiMid", "high", "comp", "output"};
    const char* names[] = {"Vel low", "Vel high", "Noise", "Release", "Tone", "Blend", "Drive", "Bass", "Low mid", "High mid", "Treble", "Comp", "Output"};
    const char* knobTips[] = {"Softest velocity the bass plays: raise it for a harder, more aggressive attack",
                          "Hardest velocity the bass plays", "Finger, fret and slap noise", "How fast notes stop when you let go",
                          "Tone knob on the bass", "J basses: neck (left) to bridge (right) pickup",
                          "Amp drive", "Amp bass, 80 Hz", "Amp low mid, 400 Hz", "Amp high mid, 1.6 kHz", "Amp treble, 5 kHz",
                          "Amp compressor", "Output level"};
    for (int i = 0; i < 13; ++i) {
        auto& k = knobs[i];
        k.s.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
        k.s.setTextBoxStyle(Slider::TextBoxBelow, false, 88, 26);
        k.s.setTooltip(knobTips[i]);
        k.a = std::make_unique<SA>(ps, ids[i], k.s);
        k.l.setText(names[i], dontSendNotification);
        k.l.setJustificationType(Justification::centred);
        addAndMakeVisible(k.s); addAndMakeVisible(k.l);
    }
    setSize(1340, 800);
    startTimerHz(15);
    timerCallback();
}

void FoundationEditor::setChoice(const char* id, int index) {
    auto* prm = proc.params.getParameter(id);
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(float(index)));
    prm->endChangeGesture();
}

void FoundationEditor::timerCallback() {
    int b = int(proc.params.getRawParameterValue("bass")->load()), a = proc.shownArtic.load();
    for (int i = 0; i < fdn::kNumBasses; ++i) bass[i].setToggleState(i == b, dontSendNotification);
    for (int i = 0; i < 5; ++i) artic[i].setToggleState(i == (a == int(fdn::Artic::Pop) ? 2 : a), dontSendNotification);
    knobs[5].s.setEnabled(fdn::model(b).puBridge > 0 && !fdn::model(b).bridgeOnly);
    fretboard.repaint();
    if (b != shownBass) { shownBass = b; repaint(photoArea); }
}

void FoundationEditor::paint(Graphics& g) {
    vrfx::fillSatin(g, getLocalBounds());
    const char* titles[] = {"BASS", "STYLE", "NECK", "PLAYING, TONE AND AMP"};
    vrfx::fillGlass(g, photoArea.toFloat(), 8);
    auto pic = photoArea.reduced(10).withTrimmedBottom(34);
    g.setImageResamplingQuality(Graphics::highResamplingQuality);
    g.drawImage(photo, pic.toFloat(), RectanglePlacement::centred);
    bool hh = int(proc.params.getRawParameterValue("bass")->load()) == fdn::VrfxHH;
    g.setColour(hh ? vrfx::ledOn : vrfx::textOnGlass); g.setFont(vrfx::bold(17.0f));
    g.drawText(hh ? "VR.FX HH  PLAYING" : "VR.FX HH  (click to play)", photoArea.reduced(10).removeFromBottom(28), Justification::centred);
    for (int i = 0; i < 4; ++i) {
        vrfx::fillGlass(g, sections[i].toFloat(), 8);
        g.setColour(vrfx::textOnGlass); g.setFont(vrfx::bold(16.0f));
        g.drawText(titles[i], sections[i].reduced(16, 10).removeFromTop(20), Justification::topLeft);
    }
}

void FoundationEditor::resized() {
    auto r = getLocalBounds().reduced(16);
    logo.setBounds(r.removeFromTop(56));
    r.removeFromTop(12);
    photoArea = r.removeFromLeft(270);
    r.removeFromLeft(12);
    sections[0] = r.removeFromTop(84); r.removeFromTop(10);
    sections[1] = r.removeFromTop(84); r.removeFromTop(10);
    sections[2] = r.removeFromTop(180); r.removeFromTop(10);
    sections[3] = r;

    auto row = [](Rectangle<int> s) { auto a = s.reduced(16, 10); a.removeFromTop(24); return a; };
    auto b = row(sections[0]);
    int bw = b.getWidth() / fdn::kNumBasses;
    for (auto& x : bass) x.setBounds(b.removeFromLeft(bw).reduced(4, 0));
    auto s = row(sections[1]);
    legato.setBounds(s.removeFromRight(170));
    int aw = s.getWidth() / 5;
    for (auto& x : artic) x.setBounds(s.removeFromLeft(aw).reduced(4, 0));

    auto n = row(sections[2]);
    fretboard.setBounds(n.removeFromTop(96));
    n.removeFromTop(10);
    positionLabel.setBounds(n.removeFromLeft(76));
    position.setBounds(n.removeFromLeft(340));
    n.removeFromLeft(24);
    lowLabel.setBounds(n.removeFromLeft(62)); lowString.setBounds(n.removeFromLeft(70).reduced(0, 2));
    n.removeFromLeft(12);
    highLabel.setBounds(n.removeFromLeft(66)); highString.setBounds(n.removeFromLeft(70).reduced(0, 2));
    n.removeFromLeft(24);
    open.setBounds(n.removeFromLeft(160));

    auto k = row(sections[3]);
    auto line1 = k.removeFromTop(k.getHeight() / 2), line2 = k;
    int kw = 98;
    for (int i = 0; i < 6; ++i) {
        if (i == 4) line1.removeFromLeft(40); // gap between playing and tone
        auto c = line1.removeFromLeft(kw);
        knobs[i].l.setBounds(c.removeFromTop(22)); knobs[i].s.setBounds(c.reduced(4, 2));
    }
    line2.removeFromTop(8);
    ampOn.setBounds(line2.removeFromLeft(120).withSizeKeepingCentre(120, 36));
    for (int i = 6; i < 13; ++i) {
        auto c = line2.removeFromLeft(kw);
        knobs[i].l.setBounds(c.removeFromTop(22)); knobs[i].s.setBounds(c.reduced(4, 2));
    }
}

void FoundationEditor::mouseUp(const MouseEvent& e) {
    if (photoArea.contains(e.getPosition())) setChoice("bass", fdn::VrfxHH);
}
