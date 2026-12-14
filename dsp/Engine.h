// Plays MIDI on the bass: one note per string, key switches, slap/pop split, hammer-ons/pull-offs,
// sustain pedal, pitch bend, then the pickup coil and tone control.
#pragma once
#include "Voice.h"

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

class Engine {
public:
    static constexpr int kVoices = 10; // 2 per string, so a re-plucked string can ring out under the new note

    void prepare(double sampleRate) {
        sr = sampleRate;
        for (auto& v : voices) v.prepare(sr);
        for (int i = 0; i < 128; ++i) { voiceOf[i] = -1; held[i] = sustained[i] = false; }
        lastTone = -1;
        coil.reset();
    }
    void setSettings(const EngineSettings& s) {
        if (s.artic != set.artic) artic = s.artic; // a moved selector wins over the last key switch
        set = s;
    }
    Artic currentArtic() const { return artic; }

    void noteOn(int midi, int velocity) {
        if (midi >= kKeySwitchLo && midi < kKeySwitchLo + 5) { artic = kKeySwitch[midi - kKeySwitchLo]; return; }
        held[midi] = true; sustained[midi] = false;
        const BassModel& m = model(set.bass);
        float v = (set.velLo + (set.velHi - set.velLo) * velocity / 127.0f) / 127.0f;
        Artic a = artic == Artic::Slap && velocity <= 20 ? Artic::Dead : artic; // ghost notes in slap

        if (set.legato && a != Artic::Dead && tryLegato(midi, m)) return;

        uint32_t busy = 0;
        for (auto& vc : voices) if (vc.isActive() && !vc.isReleased()) busy |= 1u << vc.string();
        FretChoice c = chooseFret(midi, m, set.fret, busy);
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
        NoteParams np{a, v, set.noise, ++seed};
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
        if (set.tone != lastTone || set.bass != lastBass) {
            lastTone = set.tone; lastBass = set.bass;
            float t = set.tone;
            coil.set(0, sr, m.coilHz * (0.28f + 0.72f * t * t), 0.7f + (m.coilQ - 0.7f) * t);
        }
        for (int i = 0; i < n; ++i) {
            float s = 0;
            for (auto& v : voices) s += v.process();
            out[i] = coil.process(s) * 0.16f;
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
    Biquad coil;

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
