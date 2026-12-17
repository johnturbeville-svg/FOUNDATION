#include "Processor.h"
#include "Editor.h"

using namespace juce;
using APF = AudioParameterFloat; using API = AudioParameterInt; using APB = AudioParameterBool; using APC = AudioParameterChoice;

static AudioProcessorValueTreeState::ParameterLayout layout() {
    StringArray basses; for (int b = 0; b < fdn::kNumBasses; ++b) basses.add(fdn::model(b).name);
    StringArray strings{"B", "E", "A", "D", "G"};
    auto db = [](const char* id, const char* name, float lo, float hi, float def) {
        return std::make_unique<APF>(ParameterID{id, 1}, name, NormalisableRange<float>(lo, hi, 0.1f), def,
                                     AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(v, 1) + " dB"; }));
    };
    auto knob = [](const char* id, const char* name, float def) {
        return std::make_unique<APF>(ParameterID{id, 1}, name, NormalisableRange<float>(0, 1), def,
                                     AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(roundToInt(v * 100)) + " %"; }));
    };
    return {
        std::make_unique<APC>(ParameterID{"bass", 1}, "Bass", basses, 0),
        std::make_unique<APC>(ParameterID{"artic", 1}, "Style", StringArray{"Finger", "Pick", "Slap/Pop", "Mute", "Dead"}, 0),
        std::make_unique<APB>(ParameterID{"legato", 1}, "Hammer-ons", true),
        std::make_unique<API>(ParameterID{"position", 1}, "Position", 0, 20, 0),
        std::make_unique<APC>(ParameterID{"lowString", 1}, "Lowest string", strings, 0),
        std::make_unique<APC>(ParameterID{"highString", 1}, "Highest string", strings, 4),
        std::make_unique<APB>(ParameterID{"openStrings", 1}, "Open strings", false),
        std::make_unique<API>(ParameterID{"velLo", 1}, "Velocity low", 1, 127, 1),
        std::make_unique<API>(ParameterID{"velHi", 1}, "Velocity high", 1, 127, 127),
        knob("noise", "Noise", 0.5f), knob("blend", "Pickup blend", 0.5f), knob("tone", "Tone", 0.75f),
        std::make_unique<APF>(ParameterID{"release", 1}, "Release", NormalisableRange<float>(0.03f, 1.0f, 0, 0.5f), 0.12f,
                                    AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(v, 2) + " s"; })),
        std::make_unique<APB>(ParameterID{"ampOn", 1}, "Amp", true),
        std::make_unique<APB>(ParameterID{"modeled", 1}, "Modeled strings", false),
        db("drive", "Drive", 0, 24, 0), db("low", "Bass", -12, 12, 0), db("lowMid", "Low mid", -12, 12, 0),
        db("hiMid", "High mid", -12, 12, 0), db("high", "Treble", -12, 12, 0),
        knob("comp", "Compressor", 0.3f), db("output", "Output", -24, 12, 0),
    };
}

FoundationProcessor::FoundationProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "FOUNDATION", layout()) {
    // The waveguide plays until the recordings are in memory (a second or two), then the hybrid takes over.
    loader = std::thread([this] {
        bank = fdn::sharedSampleBank(&cancelLoad);
        engine.setSampleBank(bank.get());
        sampleState = bank ? Ready : Missing;
    });
}

void FoundationProcessor::prepareToPlay(double sampleRate, int) {
    engine.prepare(sampleRate);
    amp.prepare(sampleRate);
    uiNotes.reset(sampleRate);
}

void FoundationProcessor::pushSettings() {
    fdn::EngineSettings s;
    s.bass = int(p("bass"));
    s.artic = fdn::Artic(int(p("artic"))); // the engine keeps a key switch until this selector moves
    s.legato = p("legato") > 0.5f;
    s.modeled = p("modeled") > 0.5f;
    s.fret.position = int(p("position"));
    s.fret.lowString = int(p("lowString"));
    s.fret.highString = int(p("highString"));
    s.fret.openStrings = p("openStrings") > 0.5f;
    s.velLo = int(p("velLo")); s.velHi = std::max(s.velLo, int(p("velHi")));
    s.noise = p("noise"); s.blend = p("blend"); s.tone = p("tone"); s.releaseSec = p("release");
    engine.setSettings(s);

    fdn::AmpSettings as;
    as.on = p("ampOn") > 0.5f; as.driveDb = p("drive"); as.lowDb = p("low"); as.lowMidDb = p("lowMid");
    as.hiMidDb = p("hiMid"); as.highDb = p("high"); as.comp = p("comp"); as.outDb = p("output");
    amp.set(as);
}

FoundationProcessor::~FoundationProcessor() {
    cancelLoad = true;
    if (loader.joinable()) loader.join();
}

void FoundationProcessor::processBlock(AudioBuffer<float>& buf, MidiBuffer& midi) {
    ScopedNoDenormals noDenormals;
    pushSettings();
    const int n = buf.getNumSamples();
    if (n == 0) return; // some hosts send empty blocks; the MIDI collector can't place events in one
    uiNotes.removeNextBlockOfMessages(midi, n); // the on-screen neck plays like any MIDI input
    if (previewToggle.exchange(false)) {
        if (preview.isPlaying()) { preview.stop(engine); engine.allNotesOff(); }
        else preview.start(engine.currentArtic() == fdn::Artic::Slap ? fdn::slapRiff() : fdn::grooveRiff(), getSampleRate());
    }
    float* out = buf.getWritePointer(0);
    int pos = 0;
    for (const auto meta : midi) {
        const auto m = meta.getMessage();
        int t = jlimit(pos, n, meta.samplePosition);
        if (t > pos) { preview.render(engine, out + pos, t - pos); pos = t; }
        const int ch = m.getChannel();
        if (m.isNoteOn()) engine.noteOn(m.getNoteNumber(), m.getVelocity(), ch >= kStringChannel && ch < kStringChannel + 5 ? ch - kStringChannel : -1);
        else if (m.isNoteOff()) engine.noteOff(m.getNoteNumber());
        else if (m.isSustainPedalOn()) engine.sustainPedal(true);
        else if (m.isSustainPedalOff()) engine.sustainPedal(false);
        else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
        else if (m.isPitchWheel()) engine.pitchBend((m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f);
    }
    if (pos < n) preview.render(engine, out + pos, n - pos);
    previewPlaying = preview.isPlaying();
    amp.process(out, buf.getNumSamples());
    for (int c = 1; c < buf.getNumChannels(); ++c) buf.copyFrom(c, 0, buf, 0, 0, buf.getNumSamples());
    shownArtic = int(engine.currentArtic());
    int frets[5]; engine.heldFrets(frets);
    for (int s = 0; s < 5; ++s) shownFret[s] = frets[s];
}

void FoundationProcessor::getStateInformation(MemoryBlock& dest) {
    if (auto xml = params.copyState().createXml()) copyXmlToBinary(*xml, dest);
}
void FoundationProcessor::setStateInformation(const void* data, int size) {
    if (auto xml = getXmlFromBinary(data, size); xml && xml->hasTagName(params.state.getType()))
        params.replaceState(ValueTree::fromXml(*xml));
}

AudioProcessorEditor* FoundationProcessor::createEditor() { return new FoundationEditor(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FoundationProcessor(); }
