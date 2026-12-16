// Plays MIDI on the bass: one note per string, key switches, slap/pop split, hammer-ons/pull-offs,
// sustain pedal, pitch bend, then the pickup coil and tone control.
#pragma once
#include "Voice.h"
#include <atomic>

namespace fdn {

struct EngineSettings {
    int bass = P74;
    Artic artic = Artic::Finger;
    FretSettings fret;
    int velLo = 1, velHi = 127;
    float noise = 0.5f, blend = 0.5f, tone = 0.75f, releaseSec = 0.12f;
    bool legato = true;
};

constexpr int kKeySwitchLo = 12; // C-1..E-1 (MIDI 12..16): Finger, Pick, Slap/Pop, Mute, Dead
constexpr Artic kKeySwitch[5] = {Artic::Finger, Artic::Pick, Artic::Slap, Artic::Mute, Artic::Dead};

// How each bass colours the recordings (they are a neck-pickup 5-string for finger, a bridge-pickup bass for pick).
struct Voicing { float lowDb, peakHz, peakDb, peakQ, highDb, lpMul; };
constexpr Voicing kVoicing[kNumBasses] = {
    {+1.5f, 750, +2.0f, 0.9f, -3.0f, 1.3f},  // '74 P: low-mid punch, rolled-off top
    {+0.0f, 1200, +2.0f, 0.8f, +3.0f, 2.6f}, // '69 J: upper-mid growl, airy
    {-4.0f, 1400, +4.0f, 0.9f, +2.0f, 2.4f}, // J Bridge: thin and honky
    {+2.0f, 250, +2.0f, 0.8f, -8.0f, 1.3f},  // Flat P: thump, no zing
    {+2.5f, 600, -1.5f, 0.7f, +3.0f, 3.0f},  // 5-String: modern, deep and bright
    {+2.0f, 300, +2.0f, 0.8f, -2.0f, 2.0f},  // VR.FX HH: fat humbucker
    {+1.5f, 750, +1.0f, 0.9f, +5.0f, 3.0f},  // '74 P Steels: same P punch, new-string sparkle on top
};

class Engine {
public:
    static constexpr int kVoices = 10; // 2 per string, so a re-plucked string can ring out under the new note

    void prepare(double sampleRate) {
        sr = sampleRate;
        for (auto& v : voices) v.prepare(sr);
        for (int i = 0; i < 128; ++i) { voiceOf[i] = -1; held[i] = sustained[i] = false; }
        lastTone = -1;
        coil.reset(); for (auto& f : eq) f.reset();
    }
    void setSettings(const EngineSettings& s) {
        if (s.artic != set.artic) artic = s.artic; // a moved selector wins over the last key switch
        set = s;
    }
    Artic currentArtic() const { return artic; }
    // Recordings to play (hybrid mode). Null = pure waveguide. The bank must outlive the engine.
    void setSampleBank(const SampleBank* b) { bank.store(b); }
    bool hasSamples() const { return bank.load() != nullptr; }

    // forceString >= 0 plays that exact string (the on-screen neck); otherwise the fretboard chooser decides.
    void noteOn(int midi, int velocity, int forceString = -1) {
        if (midi >= kKeySwitchLo && midi < kKeySwitchLo + 5) { artic = kKeySwitch[midi - kKeySwitchLo]; return; }
        held[midi] = true; sustained[midi] = false;
        const BassModel& m = model(set.bass);
        float v = (set.velLo + (set.velHi - set.velLo) * velocity / 127.0f) / 127.0f;
        Artic a = artic == Artic::Slap && velocity <= 20 ? Artic::Dead : artic; // ghost notes in slap

        if (forceString < 0 && set.legato && a != Artic::Dead && tryLegato(midi, m)) return;

        uint32_t busy = 0;
        for (auto& vc : voices) if (vc.isActive() && !vc.isReleased()) busy |= 1u << vc.string();
        FretChoice c = chooseFret(midi, m, set.fret, busy);
        if (forceString >= 0 && forceString < m.numStrings && midi >= m.open[forceString] && midi <= m.open[forceString] + 24)
            c = {forceString, midi - m.open[forceString]};
        if (a == Artic::Slap && c.string >= m.numStrings - 2) a = Artic::Pop; // thumb on low strings, pop the high ones

        int slot = -1;
        for (int i = 0; i < kVoices; ++i) {
            Voice& vc = voices[i];
            if (!vc.isActive()) { if (slot < 0) slot = i; continue; }
            if (vc.string() == c.string || vc.midi() == midi) vc.choke(); // one note per string, one string per pitch
        }
        if (slot < 0) { // all busy: steal the oldest
            uint32_t best = 0;
            for (int i = 0; i < kVoices; ++i) if (voices[i].ageSamples() >= best) { best = voices[i].ageSamples(); slot = i; }
        }
        NoteParams np{a, v, set.noise, ++seed, bank.load()};
        voices[slot].pickupBlend = set.blend;
        voices[slot].pluck(m, c.string, c.fret, midi, bend, np);
        voiceOf[midi] = slot; prevNote[slot] = -1;
    }

    void noteOff(int midi) {
        if (midi < 0 || midi > 127 || !held[midi]) return;
        held[midi] = false;
        if (pedal) sustained[midi] = true; else releaseNote(midi);
    }
    void sustainPedal(bool down) {
        pedal = down;
        if (!down) for (int i = 0; i < 128; ++i) if (sustained[i]) { sustained[i] = false; releaseNote(i); }
    }
    void allNotesOff() {
        for (auto& v : voices) if (v.isActive()) v.release(0.05f);
        for (int i = 0; i < 128; ++i) { held[i] = sustained[i] = false; voiceOf[i] = -1; }
        pedal = false;
    }
    void pitchBend(float semis) { bend = semis; for (auto& v : voices) v.setBend(semis); }

    // Mono out. Adds into nothing: writes n samples.
    void render(float* out, int n) {
        const BassModel& m = model(set.bass);
        bool slapping = artic == Artic::Slap; // slap players open the tone up: keep the clank
        if (set.tone != lastTone || set.bass != lastBass || set.blend != lastBlend || slapping != lastSlap) {
            lastSlap = slapping;
            lastTone = set.tone; lastBass = set.bass; lastBlend = set.blend;
            float t = set.tone;
            coil.set(0, sr, m.coilHz * (0.3f + 0.7f * t), 0.7f + (m.coilQ - 0.7f) * t);
            const Voicing& vo = kVoicing[set.bass];
            bool blendable = m.puBridge > 0 && !m.bridgeOnly; // J-style: more bridge = less low end, more bite
            float bl = blendable ? set.blend - 0.5f : 0.0f;
            eq[0].set(3, sr, 120, 0.7, vo.lowDb - 6 * bl);
            eq[1].set(2, sr, blendable ? vo.peakHz * (1 + bl) : vo.peakHz, vo.peakQ, vo.peakDb + 4 * bl);
            eq[2].set(4, sr, 2500, 0.7, vo.highDb + 3 * bl);
            eq[3].set(0, sr, m.coilHz * vo.lpMul * (0.25f + 0.75f * t) * (slapping ? 2.2f : 1.0f), 0.6f + 0.3f * t * (m.coilQ - 0.7f));
        }
        for (int i = 0; i < n; ++i) {
            float s = 0, r = 0;
            for (auto& v : voices) v.process(s, r);
            for (auto& f : eq) r = f.process(r);
            out[i] = coil.process(s) * 0.16f + r * kSampleGain;
        }
    }

private:
    double sr = 48000;
    EngineSettings set;
    Artic artic = Artic::Finger;
    Voice voices[kVoices];
    int voiceOf[128], prevNote[kVoices] = {};
    bool held[128], sustained[128], pedal = false;
    float bend = 0, lastTone = -1;
    int lastBass = -1;
    uint32_t seed = 0;
    Biquad coil, eq[4];
    float lastBlend = -1;
    bool lastSlap = false;
    std::atomic<const SampleBank*> bank{nullptr};
    static constexpr float kSampleGain = 0.5f;

    // A new note 1-4 semitones from a note already ringing on a string becomes a hammer-on / pull-off.
    // Chords (notes within 40 ms of each other) still get their own strings.
    bool tryLegato(int midi, const BassModel& m) {
        for (int i = 0; i < kVoices; ++i) {
            Voice& vc = voices[i];
            int d = midi - vc.midi();
            if (!vc.isActive() || vc.isReleased() || d == 0 || d < -4 || d > 4 || vc.ageSamples() < sr * 0.04) continue;
            int fret = midi - m.open[vc.string()];
            if (fret < 0 || fret > 24) continue;
            prevNote[i] = vc.midi();
            vc.legato(fret, midi, bend);
            voiceOf[midi] = i;
            return true;
        }
        return false;
    }

    void releaseNote(int midi) {
        int i = voiceOf[midi];
        voiceOf[midi] = -1;
        if (i < 0 || voices[i].midi() != midi) return; // that string has moved on
        Voice& vc = voices[i];
        int p = prevNote[i];
        prevNote[i] = -1;
        if (p >= 0 && held[p] && voiceOf[p] == i) { // pull-off back to the lower finger
            vc.legato(p - model(set.bass).open[vc.string()], p, bend);
            return;
        }
        vc.release(set.releaseSec);
    }
};

} // namespace fdn
