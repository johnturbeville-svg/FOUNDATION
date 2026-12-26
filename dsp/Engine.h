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
    bool modeled = false; // modeled strings: real plucks into the fitted string model (see Voice::modeledTick)
};

constexpr int kKeySwitchLo = 12; // C-1..E-1 (MIDI 12..16): Finger, Pick, Slap/Pop, Mute, Dead
constexpr Artic kKeySwitch[5] = {Artic::Finger, Artic::Pick, Artic::Slap, Artic::Mute, Artic::Dead};

class Engine {
public:
    static constexpr int kVoices = 10; // 2 per string, so a re-plucked string can ring out under the new note

    void prepare(double sampleRate) {
        sr = sampleRate;
        for (auto& v : voices) v.prepare(sr);
        for (auto& o : openStr) o.alloc();
        for (int i = 0; i < 128; ++i) { voiceOf[i] = -1; held[i] = sustained[i] = false; }
        lastTone = -1;
        coil.reset(); for (auto& f : eq) f.reset(); for (auto& f : peq) f.reset();
    }
    void setSettings(const EngineSettings& s) {
        if (s.artic != set.artic) artic = s.artic; // a moved selector wins over the last key switch
        set = s;
    }
    Artic currentArtic() const { return artic; }
    // The fret held on each string (-1 = none), for the on-screen neck.
    void heldFrets(int out[5]) const {
        for (int s = 0; s < 5; ++s) out[s] = -1;
        for (auto& v : voices) if (v.isActive() && !v.isReleased()) out[v.string()] = v.fretNo();
    }
    // Recordings to play (hybrid mode). Null = pure waveguide. The bank must outlive the engine.
    void setSampleBank(const SampleBank* b) { bank.store(b); }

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
        NoteParams np{a, v, set.noise, ++seed, bank.load(), set.modeled};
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
            // the real P bass: only the strings' treble change and the tone knob
            peq[0].set(4, sr, 2500, 0.7, vo.pHighDb);
            peq[2].set(2, sr, 850, 1.0, vo.pBiteDb); // new strings bite at 700 Hz-1 kHz
            peq[1].set(0, sr, vo.pLpHz * (0.25f + 0.75f * t) * (slapping ? 1.6f : 1.0f), 0.7);
            for (int k = 0; k < m.numStrings; ++k) { // the open strings, with the same measured physics as the played ones
                float f = midiToHz(float(m.open[k]));
                openStr[k].tune(f, sr, 6.9078 / (3.0 * m.t60), (m.pRecordings ? 0.0035 : 0.0045) * (0.10 / m.hfRatio) * (k == 0 ? 1.25 : 1.0) * (m.upright ? kUprightLoss : 1.0f), dispersionCoef(f, sr, m.disp / 0.34));
            }
        }
        // Modeled strings: the strings nobody is playing ring along through the bridge (the recordings already have this).
        bool symp = set.modeled;
        int busy[5]; heldFrets(busy);
        if (symp) for (int k = 0; k < m.numStrings; ++k) if (busy[k] >= 0 && !openBusy[k]) openStr[k].reset();
        bool anyHeld = false;
        for (int k = 0; k < 5; ++k) { openBusy[k] = busy[k] >= 0; anyHeld |= openBusy[k]; }
        const float handMul = anyHeld ? 1.0f : std::pow(10.0f, -3.0f / (0.6f * float(sr))); // nothing held: the hands mute the strings (t60 0.6 s)
        if (anyHeld) sympEnv = 1;
        if (symp && sympEnv < 1e-4f) { for (int k = 0; k < m.numStrings; ++k) openStr[k].reset(); sympEnv = 0; }
        for (int i = 0; i < n; ++i) {
            float s = 0, r = 0, p = 0;
            for (auto& v : voices) v.process(s, r, p);
            if (symp) {
                float in = (r + p) * kSympIn, y = 0;
                for (int k = 0; k < m.numStrings; ++k) {
                    if (openBusy[k]) continue;
                    float o = openStr[k].read(ow, 1.0f);
                    openStr[k].buf[size_t(ow)] = o + (k == 0 ? in : in * 0.1f); // the hands rest on the higher strings
                    y += o;
                }
                ow = (ow + 1) & (StringPlane::kLen - 1);
                (m.pRecordings ? p : r) += y * kSympOut * sympEnv;
                sympEnv *= handMul;
            }
            for (auto& f : eq) r = f.process(r);
            for (auto& f : peq) p = f.process(p);
            out[i] = coil.process(s) * 0.16f + (r + p * 0.4f) * kSampleGain; // the P recordings are ~8 dB hotter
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
    Biquad coil, eq[4], peq[3];
    StringPlane openStr[5]; bool openBusy[5] = {}; int ow = 0; float sympEnv = 1;
    // Coupling: an open string whose partial coincides with the played note builds up to ~25 dB under it (an open E at the
    // played partial's frequency has a loop gain of ~f0/sigma ~ +39 dB, so the input is -64 dB); the rest stays faint.
    static constexpr float kSympIn = 0.00064f, kSympOut = 1.0f;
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
