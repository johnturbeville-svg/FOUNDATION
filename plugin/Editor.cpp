#include "Editor.h"
#include "BinaryData.h"

using namespace juce;

namespace col { // neck colours; everything else is the VR.FX house style
const Colour maple{0xffdcab62}, mapleDark{0xffc08a45}, nut{0xfff3ecdc}, fret{0xff8c9298}, steel{0xff2b3036}, dot{0xff17130f}, window{0xff1f8a4c},
             ebony{0xff4a3d35}, ebonyDark{0xff2a221d};
}

static float fretX(Rectangle<float> r, float f) { // real fret spacing
    return r.getX() + r.getWidth() * (1 - std::pow(2.0f, -f / 12)) / (1 - std::pow(2.0f, -24.5f / 12));
}

// The fingerboard: maple, or ebony on the upright.
static void fillBoard(Graphics& g, Rectangle<float> neck, float radius, bool upright) {
    g.setGradientFill(ColourGradient(upright ? col::ebony : col::maple, 0, neck.getY(), upright ? col::ebonyDark : col::mapleDark, 0, neck.getBottom(), false));
    g.fillRoundedRectangle(neck, radius);
}

// Fret wires and black inlay dots on maple, frets 0 (nut) to 24. The upright is fretless: the nut alone.
static void drawFrets(Graphics& g, Rectangle<float> neck, float dotSize, bool upright) {
    for (int f = 0; f <= (upright ? 0 : 24); ++f) {
        float x = fretX(neck, float(f)), w = f == 0 ? dotSize * 0.65f : dotSize * 0.25f;
        g.setColour(f == 0 ? col::nut : col::fret);
        g.fillRect(x - w / 2, neck.getY(), w, neck.getHeight());
        if (f == 3 || f == 5 || f == 7 || f == 9 || f == 12 || f == 15 || f == 17 || f == 19 || f == 21 || f == 24) {
            float cx = (fretX(neck, f - 1.0f) + x) / 2, cy = neck.getCentreY(), d = dotSize;
            g.setColour(col::dot); // black dots, as on a maple board
            if (f % 12 == 0) { g.fillEllipse(cx - d / 2, cy - neck.getHeight() * 0.25f - d / 2, d, d); g.fillEllipse(cx - d / 2, cy + neck.getHeight() * 0.25f - d / 2, d, d); }
            else g.fillEllipse(cx - d / 2, cy - d / 2, d, d);
        }
    }
}

// ---------------- playable neck ----------------
static const char* kStringNames[] = {"B", "E", "A", "D", "G"};
static const char* kStyleNames[] = {"Finger", "Pick", "Slap / Pop", "Mute", "Dead"};

PlayNeck::PlayNeck(FoundationProcessor& p) : proc(p) {
    back.onClick = [this] { if (onBack) onBack(); };
    back.setTooltip("Back to the controls");
    addAndMakeVisible(back);
    for (int i = 0; i < 5; ++i) {
        style[i].setButtonText(kStyleNames[i]);
        style[i].onClick = [this, i] { if (onStyle) onStyle(i); };
        addAndMakeVisible(style[i]);
    }
}
void PlayNeck::setStyle(int a) { for (int i = 0; i < 5; ++i) style[i].setToggleState(i == (a == int(fdn::Artic::Pop) ? 2 : a), dontSendNotification); }

void PlayNeck::resized() {
    auto r = getLocalBounds().reduced(16);
    auto top = r.removeFromTop(44);
    back.setBounds(top.removeFromLeft(120));
    for (int i = 4; i >= 0; --i) { style[i].setBounds(top.removeFromRight(130).reduced(4, 0)); }
    r.removeFromTop(50);                 // caption
    r.removeFromBottom(40);              // fret numbers
    r.removeFromLeft(44);                // string names
    r = r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), 70 * 5)); // bass-neck proportions
    neck = r.toFloat().withTrimmedLeft(80); // left of the nut: the open strings
}

float PlayNeck::stringY(int row, int n) const { return neck.getY() + neck.getHeight() * (row + 0.5f) / n; }

PlayNeck::Hit PlayNeck::hitAt(Point<float> p) const {
    const auto& m = fdn::model(proc.bassIndex());
    int n = m.numStrings;
    int row = jlimit(0, n - 1, int((p.y - neck.getY()) / neck.getHeight() * n));
    float half = neck.getHeight() / n * 0.5f, dy = std::abs(p.y - stringY(row, n));
    int fret = 0;
    if (p.x >= neck.getX()) { fret = 24; for (int f = 1; f <= 24; ++f) if (p.x < fretX(neck, float(f))) { fret = f; break; } }
    int vel = jlimit(30, 127, int(127 - 90 * std::min(1.0f, dy / half))); // right on the string = hardest
    return {n - 1 - row, fret, vel};
}

void PlayNeck::send(const MidiMessage& msg) {
    MidiMessage m(msg);
    m.setTimeStamp(Time::getMillisecondCounterHiRes() * 0.001);
    proc.uiNotes.addMessageToQueue(m);
}

void PlayNeck::mouseDown(const MouseEvent& e) {
    auto h = hitAt(e.position);
    const auto& m = fdn::model(proc.bassIndex());
    if (e.position.x < neck.getX() - 80 || e.position.y < neck.getY() - 10 || e.position.y > neck.getBottom() + 10) return; // off the neck
    curString = h.string; curFret = h.fret; curMidi = m.open[h.string] + h.fret;
    send(MidiMessage::noteOn(FoundationProcessor::kStringChannel + curString, curMidi, uint8(h.vel)));
    repaint();
}
void PlayNeck::mouseDrag(const MouseEvent& e) {
    if (curMidi < 0) return;
    auto h = hitAt(e.position);
    if (h.string == curString && h.fret == curFret) return;
    const auto& m = fdn::model(proc.bassIndex());
    int midi = m.open[h.string] + h.fret, old = curMidi;
    // new note first, so moving along a string becomes a slide/hammer-on rather than a new pluck
    send(MidiMessage::noteOn(FoundationProcessor::kStringChannel + h.string, midi, uint8(std::max(h.vel, 70))));
    if (old != midi) send(MidiMessage::noteOff(FoundationProcessor::kStringChannel + curString, old));
    curString = h.string; curFret = h.fret; curMidi = midi;
    repaint();
}
void PlayNeck::mouseUp(const MouseEvent&) {
    if (curMidi >= 0) send(MidiMessage::noteOff(FoundationProcessor::kStringChannel + curString, curMidi));
    curMidi = curString = curFret = -1;
    repaint();
}

void PlayNeck::paint(Graphics& g) {
    vrfx::fillSatin(g, getLocalBounds());
    const auto& m = fdn::model(proc.bassIndex());
    const int n = m.numStrings;
    g.setColour(vrfx::textOnGlass); g.setFont(vrfx::bold(18.0f));
    g.drawText(String(m.name) + "  -  click a string to play, drag to slide. Closer to the string = harder",
               getLocalBounds().reduced(16).withTrimmedTop(56).removeFromTop(26), Justification::centred);
    auto openZone = neck.withX(neck.getX() - 80).withWidth(80);
    vrfx::fillGlass(g, openZone.expanded(0, 6), 6);
    fillBoard(g, neck.expanded(0, 6), 6, m.upright);
    drawFrets(g, neck.expanded(0, 6), 16, m.upright);
    g.setFont(vrfx::bold(15.0f));
    for (int f = 0; f <= 24; ++f) {
        float x = f == 0 ? openZone.getCentreX() : (fretX(neck, f - 1.0f) + fretX(neck, float(f))) / 2;
        g.setColour(f == 0 || f == 12 ? vrfx::textOnGlass : vrfx::textOnGlass.withAlpha(0.6f));
        g.drawText(f == 0 ? String("open") : String(f), Rectangle<float>(x - 20, neck.getBottom() + 12, 40, 20), Justification::centred);
    }
    for (int row = 0; row < n; ++row) {
        int s = n - 1 - row;
        float y = stringY(row, n), th = 1.5f + 0.9f * float(n - 1 - s); // thicker = lower string
        g.setColour(Colour(0xff9aa1a8)); g.fillRect(openZone.getX(), y - th / 2, neck.getRight() - openZone.getX(), th);
        g.setColour(Colours::white.withAlpha(0.35f)); g.fillRect(openZone.getX(), y - th / 2, neck.getRight() - openZone.getX(), 1.0f);
        g.setColour(vrfx::textOnGlass); g.setFont(vrfx::bold(18.0f));
        g.drawText(kStringNames[n == 5 ? s : s + 1], Rectangle<float>(openZone.getX() - 44, y - 12, 40, 24), Justification::centred);
    }
    // a lit finger on every string that is sounding, whether played here, from a keyboard or from the DAW
    for (int s = 0; s < n; ++s) {
        int f = proc.shownFret[s].load();
        if (s == curString) f = curFret; // the click shows at once, before the audio thread catches up
        if (f < 0) continue;
        float x = f == 0 ? openZone.getCentreX() : (fretX(neck, f - 1.0f) + fretX(neck, float(f))) / 2;
        float y = stringY(n - 1 - s, n), d = std::min(34.0f, neck.getHeight() / n * 0.8f);
        g.setColour(vrfx::ledOn.withAlpha(0.35f)); g.fillEllipse(x - d, y - d, 2 * d, 2 * d);
        g.setColour(vrfx::ledOn); g.fillEllipse(x - d / 2, y - d / 2, d, d);
        static const char* pc[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        g.setColour(Colours::black); g.setFont(vrfx::bold(d * 0.45f));
        g.drawText(pc[(m.open[s] + f) % 12], Rectangle<float>(x - d / 2, y - d / 2, d, d), Justification::centred);
    }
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
    fillBoard(g, neck, 4, m.upright);
    // hand window
    float x0 = pos == 0 ? neck.getX() : fretX(neck, pos - 1.0f), x1 = fretX(neck, pos + 4.0f);
    g.setColour(vrfx::ledOn.withAlpha(0.30f)); g.fillRect(x0, neck.getY(), x1 - x0, neck.getHeight());
    g.setColour(col::window); g.drawRect(x0, neck.getY(), x1 - x0, neck.getHeight(), 2.0f);
    drawFrets(g, neck, 8, m.upright);
    // strings, highest on top as in tab
    const char* nm[] = {"B", "E", "A", "D", "G"};
    for (int s = 0; s < m.numStrings; ++s) {
        int row = m.numStrings - 1 - s;
        float y = neck.getY() + neck.getHeight() * (row + 0.5f) / m.numStrings;
        bool use = s >= lo && s <= hi;
        auto sc = m.upright ? Colour(0xffc9ced4) : col::steel; // silver strings show on ebony
        g.setColour(use ? sc : sc.withAlpha(0.25f));
        g.fillRect(neck.getX(), y - (1.0f + 0.4f * (m.numStrings - row)) / 2, neck.getWidth(), 1.0f + 0.4f * (m.numStrings - row));
        g.setColour(use ? vrfx::textOnGlass : vrfx::textOnGlass.withAlpha(0.45f));
        g.setFont(FontOptions(16.0f, Font::bold));
        g.drawText(nm[m.numStrings == 5 ? s : s + 1], names.withY(y - 10).withHeight(20), Justification::centred);
        if (use && fs.openStrings) { g.setColour(col::window); g.drawEllipse(neck.getX() + 5, y - 6, 12, 12, 2.5f); }
        int f = proc.shownFret[s].load(); // the sounding note on this string, from any MIDI source
        if (f >= 0) {
            float x = f == 0 ? neck.getX() + 11 : (fretX(neck, f - 1.0f) + fretX(neck, float(f))) / 2;
            g.setColour(vrfx::ledOn.withAlpha(0.35f)); g.fillEllipse(x - 10, y - 10, 20, 20);
            g.setColour(vrfx::ledOn); g.fillEllipse(x - 6, y - 6, 12, 12);
        }
    }
}

FoundationEditor::FoundationEditor(FoundationProcessor& p) : AudioProcessorEditor(p), proc(p) {
    setLookAndFeel(&look);
    addAndMakeVisible(logo);
    photo = ImageCache::getFromMemory(BinaryData::vrfxhhbass_jpg, BinaryData::vrfxhhbass_jpgSize);
    uprightPhoto = ImageCache::getFromMemory(BinaryData::vrfxupright_jpg, BinaryData::vrfxupright_jpgSize);
    auto& ps = proc.params;
    const char* bassTips[fdn::kNumBasses] = {"Split-coil P bass, roundwound strings: deep, punchy, long sustain",
                              "J bass, both pickups: tighter lows, growly mids",
                              "J bass, bridge pickup alone: focused, nasal, cuts through",
                              "P bass with flatwound strings: round, thumpy, vintage",
                              "5-string with low B: modern, wide, extended range",
                              "The VR.FX bass: two humbuckers, punchy mids, smooth top. Blend picks neck or bridge",
                              "The '74 P with a brand-new set of stainless steel roundwounds: crisp, zingy, ringing treble",
                              "An acoustic double bass, plucked: woody, round, short warm decay"};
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
    modeled.setTooltip("Each recorded pluck drives a string model fitted to the recordings: real attack, endless natural sustain, beating, true palm mutes");
    modeled.setColour(ToggleButton::textColourId, vrfx::textOnChrome);
    for (auto* b : {&legato, &open, &ampOn, &modeled}) addAndMakeVisible(*b);
    modeledA = std::make_unique<BA>(ps, "modeled", modeled);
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
    preview.setClickingTogglesState(false);
    preview.setTooltip("Hear the selected bass and style play a riff. Click again to stop");
    preview.onClick = [this] { proc.previewToggle = true; };
    sampleStatus.setJustificationType(Justification::centredRight);
    sampleStatus.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(sampleStatus); addAndMakeVisible(preview);
    playNeck.onBack = [this] { showNeck(false); };
    playNeck.onStyle = [this](int i) { setChoice("artic", i); };
    addChildComponent(playNeck);
    setSize(1340, 864);
    startTimerHz(30); // fast enough that played notes light up on the neck in time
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
    playNeck.setStyle(a);
    if (playNeck.isVisible()) playNeck.repaint();
    bool playing = proc.previewPlaying.load();
    preview.setButtonText(playing ? "STOP" : "PREVIEW");
    preview.setToggleState(playing, dontSendNotification);
    int st = proc.sampleState.load();
    sampleStatus.setText(st == FoundationProcessor::Ready ? "Recorded bass samples" : st == FoundationProcessor::Loading ? "Loading samples..." : "Samples not found: synth only",
                         dontSendNotification);
    sampleStatus.setColour(Label::textColourId, st == FoundationProcessor::Missing ? Colour(0xffe0a040) : vrfx::textOnChrome);
    if (b != shownBass) { shownBass = b; repaint(photoArea); }
}

void FoundationEditor::paint(Graphics& g) {
    vrfx::fillSatin(g, getLocalBounds());
    const char* titles[] = {"BASS", "STYLE", "NECK", "PLAYING, TONE AND AMP"};
    vrfx::fillGlass(g, photoArea.toFloat(), 8);
    auto pic = photoArea.reduced(10).withTrimmedBottom(34);
    g.setImageResamplingQuality(Graphics::highResamplingQuality);
    g.drawImage(fdn::model(shownBass).upright ? uprightPhoto : photo, pic.toFloat(), RectanglePlacement::centred); // the upright in the VR.FX finish
    g.setColour(vrfx::textOnGlass); g.setFont(vrfx::bold(17.0f));
    g.drawText("Click the bass to play its neck", photoArea.reduced(10).removeFromBottom(28), Justification::centred);
    for (int i = 0; i < 4; ++i) {
        vrfx::fillGlass(g, sections[i].toFloat(), 8);
        g.setColour(vrfx::textOnGlass); g.setFont(vrfx::bold(16.0f));
        g.drawText(titles[i], sections[i].reduced(16, 10).removeFromTop(20), Justification::topLeft);
    }
}

void FoundationEditor::resized() {
    auto r = getLocalBounds().reduced(16);
    auto head = r.removeFromTop(kHeader);
    logo.setBounds(head);
    auto hr = head.reduced(18, 38);
    preview.setBounds(hr.removeFromRight(150));
    hr.removeFromRight(14);
    sampleStatus.setBounds(hr.removeFromRight(260));
    hr.removeFromRight(10);
    modeled.setBounds(hr.removeFromRight(180));
    r.removeFromTop(12);
    playNeck.setBounds(r);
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
    if (photoArea.contains(e.getPosition())) { if (!fdn::model(shownBass).upright) setChoice("bass", fdn::VrfxHH); showNeck(true); } // the photo is the VR.FX HH, or the upright
}

// Zoom from the photo into the playable neck, and back.
void FoundationEditor::showNeck(bool show) {
    auto& anim = Desktop::getInstance().getAnimator();
    auto full = getLocalBounds().reduced(16).withTrimmedTop(kHeader + 12);
    if (show) {
        playNeck.setBounds(photoArea);
        playNeck.setAlpha(0.0f);
        playNeck.setVisible(true);
        playNeck.toFront(false);
        anim.animateComponent(&playNeck, full, 1.0f, 280, false, 0.2, 0.0);
    } else {
        anim.animateComponent(&playNeck, photoArea, 0.0f, 220, true, 0.0, 0.2); // a proxy shrinks back into the photo
        playNeck.setVisible(false);
    }
}
