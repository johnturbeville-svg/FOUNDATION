// One vibrating string: a digital waveguide (two planes, each a delay line + measured loss + measured stiffness) plucked by an
// articulation-shaped pulse and read by magnetic pickup position(s).
#pragma once
#include "Models.h"
#include "Samples.h"
#include "StringMath.h"
#include <algorithm>
#include <complex>
#include <cstring>
#include <vector>

namespace fdn {

struct Rng { // tiny deterministic noise, no allocation
    uint32_t s = 22222;
    float next() { s = s * 1664525u + 1013904223u; return (int32_t)s * (1.0f / 2147483648.0f); }
};

struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set(int type, double sr, double hz, double q, double db = 0) { // RBJ cookbook: 0 LP 1 BP 2 peak 3 lowshelf 4 highshelf 5 HP
        double w = 2 * 3.14159265358979 * std::fmin(hz, sr * 0.45) / sr, c = std::cos(w), s = std::sin(w), al = s / (2 * q);
        double A = std::pow(10.0, db / 40), B0, B1, B2, A0, A1, A2;
        if (type == 0) { B0 = (1 - c) / 2; B1 = 1 - c; B2 = B0; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; }
        else if (type == 5) { B0 = (1 + c) / 2; B1 = -(1 + c); B2 = B0; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; }
        else if (type == 1) { B0 = al; B1 = 0; B2 = -al; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; }
        else if (type == 2) { B0 = 1 + al * A; B1 = -2 * c; B2 = 1 - al * A; A0 = 1 + al / A; A1 = -2 * c; A2 = 1 - al / A; }
        else {
            double sq = 2 * std::sqrt(A) * al, sg = type == 3 ? -1 : 1;
            B0 = A * ((A + 1) + sg * (A - 1) * c + sq); B1 = -2 * sg * A * ((A - 1) + sg * (A + 1) * c); B2 = A * ((A + 1) + sg * (A - 1) * c - sq);
            A0 = (A + 1) - sg * (A - 1) * c + sq; A1 = 2 * sg * ((A - 1) - sg * (A + 1) * c); A2 = (A + 1) - sg * (A - 1) * c - sq;
        }
        b0 = float(B0 / A0); b1 = float(B1 / A0); b2 = float(B2 / A0); a1 = float(A1 / A0); a2 = float(A2 / A0);
    }
    float process(float x) { float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void reset() { z1 = z2 = 0; }
};

struct NoteParams {
    Artic artic = Artic::Finger;
    float vel = 0.8f;      // 0..1 after the velocity range
    float noise = 0.5f;    // finger/fret noise amount 0..1
    uint32_t seed = 1;     // per-note variation (round robin feel)
    const SampleBank* bank = nullptr; // recordings to play; null = pure waveguide
    bool modeled = false;  // pluck the fitted string model with each recording's own pluck instead of playing the recording
};

class Voice {
public:
    static constexpr int kLen = StringPlane::kLen;

    void prepare(double sampleRate) { // the delay lines live on the heap: an engine is small enough for any stack
        sr = sampleRate;
        for (auto& p : pl) p.buf.assign(kLen, 0.0f);
        hist.assign(kLen, 0.0f); exc.assign(kExc, 0.0f);
        reset();
    }
    void reset() {
        for (auto& p : pl) p.reset(); std::fill(hist.begin(), hist.end(), 0.0f);
        w = hw = excPos = excLen = 0; integ = env = 0; active = released = false; age = 0;
        burst.reset(); burstEnv = 0;
    }

    // Start a note. string/fret come from chooseFret; m is the bass.
    void pluck(const BassModel& m, int string, int fretNum, int midi, float bendSemis, const NoteParams& np) {
        reset();
        bass = &m; str = string; fret = fretNum; note = midi; artic = np.artic; vel = np.vel;
        rng.s = np.seed * 2654435761u + 1;
        active = true;
        float var = 1 + 0.06f * rng.next(); // round-robin: every pluck a little different
        // How much of the pluck goes towards the pickups, and how far apart the planes are tuned (measured: ~1 dB, ~1 Hz beats).
        float th = (artic == Artic::Slap || artic == Artic::Pop ? 0.35f : artic == Artic::Pick ? 0.28f : 0.24f) * (1 + 0.4f * rng.next());
        exW[0] = std::cos(th); exW[1] = std::sin(th);
        planeHz = 0.09f + 0.05f * (1 + rng.next());
        setSustain(false);
        bend = bendSemis;
        retune(bendSemis);
        glideCents = (artic == Artic::Slap || artic == Artic::Pop ? 16.0f : 7.0f) * vel * vel;
        glideDecay = std::exp(-1.0f / float(0.07 * sr));

        // Pulse width sets the brightness of the attack: soft finger = wide, pick/pop = narrow.
        float ms; float pos;
        switch (artic) {
            case Artic::Pick: ms = 0.42f - 0.30f * vel; pos = 0.10f; break;
            case Artic::Slap: ms = 0.55f - 0.30f * vel; pos = 0.30f; break;
            case Artic::Pop:  ms = 0.22f - 0.12f * vel; pos = 0.27f; break;
            case Artic::Mute: ms = 2.6f - 1.2f * vel; pos = 0.14f; break;
            case Artic::Dead: ms = 1.6f; pos = 0.30f; break;
            case Artic::Finger: default: ms = 1.9f - 1.25f * vel; pos = 0.21f + 0.02f * rng.next(); break;
        }
        int W = std::max(2, int(ms * var * 0.001 * sr));
        int P = std::max(1, int(pos / lenFrac() * period())); // pluck point, measured on the fretted length
        if (P >= int(period())) P = int(period()) - 1;
        excLen = std::min(W + P, kExc);
        float amp = std::pow(vel, 1.4f) * (artic == Artic::Dead ? 0.35f : artic == Artic::Slap ? 0.6f : 1.0f) * period() / W; // same fundamental at any width; narrow = brighter
        // Plucks set the string's shape (hann); slaps and picks also strike it (doublet = velocity kick, flat top end).
        float strike = artic == Artic::Slap ? 1.3f : artic == Artic::Pop ? 0.6f : artic == Artic::Pick ? 0.35f : artic == Artic::Finger ? 0.12f : 0.0f;
        // The moment the string slips off the finger/pick is sharp: a short pulse at the end of contact gives roundwound zing.
        float slip = (artic == Artic::Finger ? 0.10f : artic == Artic::Pick ? 0.22f : artic == Artic::Slap ? 0.15f
                    : artic == Artic::Pop ? 0.30f : artic == Artic::Mute ? 0.03f : 0.0f) * (0.4f + 0.6f * vel) * var;
        int Wn = std::max(2, int(0.00009 * sr)), Sn = std::max(0, W - Wn);
        for (int n = 0; n < excLen; ++n) {
            auto hann = [&](int k) { return k >= 0 && k < W ? 0.5f - 0.5f * std::cos(2 * kPi * (k + 0.5f) / W) : 0.0f; };
            auto kick = [&](int k) { return k >= 0 && k < W ? kPi * std::sin(2 * kPi * (k + 0.5f) / W) : 0.0f; };
            auto snap = [&](int k) { k -= Sn; return k >= 0 && k < Wn ? (0.5f - 0.5f * std::cos(2 * kPi * (k + 0.5f) / Wn)) * float(W) / Wn : 0.0f; };
            exc[n] = amp * (hann(n) - hann(n - P) + strike * (kick(n) - kick(n - P)) + slip * (snap(n) - snap(n - P)));
        }
        // Fret buzz threshold: hard hits make the string slap the frets.
        buzz = amp * (artic == Artic::Slap ? 0.45f : artic == Artic::Pop ? 0.4f : vel > 0.88f ? 0.7f : 1e9f);

        // Mechanical noise: pick click, fret clank on slap/pop, thud for dead notes.
        float nz = np.noise;
        if (artic == Artic::Slap)      startBurst(2400, 0.9, 0.35f * nz * vel, 0.018f);
        else if (artic == Artic::Pop)  startBurst(3600, 1.2, 0.45f * nz * vel, 0.012f);
        else if (artic == Artic::Pick) startBurst(4200, 0.8, 0.10f * nz * vel, 0.006f);
        else if (artic == Artic::Dead) startBurst(900, 0.7, 0.25f * nz * vel, 0.03f);
        else                           startBurst(1800, 0.8, 0.04f * nz * vel, 0.010f);
        noiseAmt = nz;
        startSample(np);
    }

    // Hammer-on / pull-off: same string, new fret, no new pluck (just a small tap).
    void legato(int newFret, int midi, float bendSemis) {
        fret = newFret; note = midi; released = false; bend = bendSemis;
        setSustain(false);
        retune(bendSemis);
        glideCents = 0;
        startBurst(1500, 0.8, 0.05f * noiseAmt, 0.008f);
        if (smp) { tgtSemi = float(midi) + bendSemis - smp->root - smp->tuneCents * 0.01f; setFretTone(); }
    }

    void release(float releaseSec) {
        if (released) return;
        released = true;
        relT60 = releaseSec;
        if (!smp) setSustain(true); // with a recording (modeled too) smpEnv fades the note: switching the loop's loss clicks, even glided
        retune(bend);
        if (smp) {
            smpRel = t60Mul(releaseSec);
            // The real string-release noise: not every note, and never the same level twice (Noise knob sets the amount).
            if (relSmp && !clack && artic != Artic::Dead && u01() < 0.45f) { rpos = 0; relGain = noiseAmt * (0.3f + 0.7f * u01()) * (pBus ? 1.0f : 0.35f); relFade = 1; } // as quiet on every bass as on the (lower-mixed) P bus
            return;
        }
        if (fret > 0 && artic != Artic::Dead) startBurst(2600, 2.0, 0.025f * noiseAmt, 0.04f); // finger leaving the string
    }
    void choke() { relT60 = 0.012f; released = true; if (!smp) { setSustain(true); retune(bend); } smpRel = t60Mul(0.02f); relFade = t60Mul(0.03f); } // another note takes this string

    void setBend(float semis) { bend = semis; if (active) retune(semis); if (smp) tgtSemi = float(note) + semis - smp->root - smp->tuneCents * 0.01f; }

    bool isActive() const { return active; }
    bool isReleased() const { return released; }
    int string() const { return str; }
    int midi() const { return note; }
    int fretNo() const { return fret; }
    uint32_t ageSamples() const { return age; }

    // synth: waveguide bus (goes through the model's pickup coil); smpOut: recording bus.
    void process(float& synth, float& smpOut, float& pOut) {
        if (!active) return;
        ++age;
        if (smp) {
            float x = sampleTick();
            if (steelG > 0 && !modeled) { // new steels: the recorded pluck rung on a low-loss steel string; only its 2-8 kHz overtones are added
                float t = modeledTick();
                for (auto& f : steelBand) t = f.process(t);
                x += steelG * kSteelRec * t * smpEnv; // fades out with the recording's release
            }
            (pBus ? pOut : smpOut) += x;
            if (burstEnv > 1e-5f) { synth += burst.process(rng.next()) * burstEnv; burstEnv *= burstDecay; } // mute/dead thump, hammer-on tap
            float lev = modeled ? env * smpEnv : smpEnv * loopLev;
            if (age > uint32_t(sr * 0.02) && lev < 1e-5f && rpos < 0) active = false;
            return;
        }
        synth += waveguide();
        if (age > uint32_t(sr * 0.05) && (released ? env < 1e-5f : env < 1e-6f)) active = false;
    }
    float process() { float a = 0, b = 0, c = 0; process(a, b, c); return a + b + c; }

private:
    float waveguide() {
        // Two planes of vibration, each a loop read with 3rd-order Lagrange interpolation. They sit a fraction of a hertz
        // apart, so every partial beats and decays in two stages, as on a real string. The glide is tension modulation.
        float gl = std::exp2(-glideCents * (1.0f / 1200.0f));
        glideCents *= glideDecay;
        float in = excPos < excLen ? exc[excPos++] : 0.0f, y = 0;
        for (int p = 0; p < 2; ++p) {
            float yp = pl[p].read(w, gl);
            if (yp > buzz) yp = buzz + (yp - buzz) * 0.3f; // string touching the frets
            pl[p].buf[w] = yp + in * exW[p];
            y += yp;
        }
        w = (w + 1) & (kLen - 1);

        // Plucked-string spectrum falls ~1/k: integrate (leaky), level-normalised per pitch.
        integ = integ * integPole + y * integGain;
        hist[hw] = integ;
        auto past = [&](float d) { return hist[(hw - int(d)) & (kLen - 1)]; };
        // Each pickup hears the string at its own point; a humbucker hears two points close together and averages them.
        auto pickup = [&](float d) { return hbG > 0 ? integ - 0.5f * (past(d - hbG) + past(d + hbG)) : integ - past(d); };
        float out = blendN * pickup(puN) + blendB * pickup(puB);
        hw = (hw + 1) & (kLen - 1);

        if (burstEnv > 1e-5f) { out += burst.process(rng.next()) * burstEnv; burstEnv *= burstDecay; }
        float a = std::fabs(out); env = a > env ? a : env * 0.9995f;
        return out;
    }

public:
    float pickupBlend = 0.5f; // 0 = neck, 1 = bridge (J basses)

private:
    // ---- recording playback (hybrid mode) ----
    const Sample* smp = nullptr; const Sample* relSmp = nullptr; bool clack = false; // clack: relSmp is the upright's slap, played with the note
    double spos = 0, rpos = -1, step = 1;
    float curSemi = 0, tgtSemi = 0, smpGain = 1, smpEnv = 1, smpRel = 1, loopLev = 1, loopMul = 1, relGain = 0, relFade = 1;
    float atkMix = 0, atkDecay = 0, atkPunch = 0, glide = 0, glideMul = 0;
    Biquad atkEq; // attack-only tone: brightens a slap/pop strike, tames a pick click
    float u01() { return 0.5f + 0.5f * rng.next(); }
    float lpZ = 0, lpC = 1, fretC = 1, darkT = 0, darkHz = 7000, darkTau = 1.2f; int ctl = 0;
    Biquad sEq[3]; int nEq = 0;
    Biquad steelHp[2], steelBand[3], steelLp; float steelG = 0;
    static constexpr float kSteelHz = 2000, kSteelGain = 0.5f, kSteelModeled = 1.5f, kSteelRecLift = 12.0f, kSteelRec = 0.02f; // calibrated in tests ("steels")
    static constexpr float kUprightClack[3] = {0.9f, 0.6f, 0.5f}; // slap, pop, dead: clack peak a little under the note's, as recorded
    bool pBus = false; // plays a real P bass: goes to the engine's P bus, which needs no P-making EQ
    float velC = 1; // velocity brightness for single-layer recordings
    bool modeled = false; double epos = 0, estep = 1;

    float t60Mul(float sec) const { return std::pow(10.0f, -3.0f / (std::max(sec, 0.003f) * float(sr))); }
    static float hermite(const Sample& s, double pos) {
        int i = int(pos); float f = float(pos - i);
        float xm = s.at(i - 1), x0 = s.at(i), x1 = s.at(i + 1), x2 = s.at(i + 2);
        float c = 0.5f * (x1 - xm), v = x0 - x1, w = c + v, a = w + v + 0.5f * (x2 - x0), b = w + a;
        return ((a * f - b) * f + c) * f + x0;
    }
    void setFretTone() { // higher up the neck = shorter string = rounder tone
        float hz = std::max(2500.0f, 16000.0f * std::exp2(-std::max(fret, 0) / 10.0f));
        fretC = 1 - std::exp(-2 * kPi * hz / float(sr));
    }

    void startSample(const NoteParams& np) {
        smp = relSmp = nullptr; rpos = -1; nEq = 0; pBus = false; clack = false;
        if (!np.bank || np.bank->empty()) return;
        int v127 = std::clamp(int(np.vel * 127 + 0.5f), 1, 127);
        SampleSet set = SampleSet::Finger; int pickVel = v127;
        switch (artic) {
            case Artic::Pick: set = SampleSet::Pick; break;
            case Artic::Mute: set = SampleSet::Mute; break;
            case Artic::Dead: set = SampleSet::Dead; break;
            case Artic::Slap: pickVel = 127; break;                        // thumb: the hardest finger hit, slammed into the frets
            case Artic::Pop: set = SampleSet::Pick; pickVel = 127; break; // pop: the hardest bridge-pickup pluck, snapped into the frets
            default: break;
        }
        // The P basses play a real P bass for fingers and slaps.
        modeled = np.modeled;
        if (modeled && artic == Artic::Mute) set = SampleSet::Finger; // a true palm mute: a real pluck on a damped string
        bool pRec = bass->pRecordings && (artic == Artic::Finger || artic == Artic::Slap || (modeled && artic == Artic::Mute))
                 && !np.bank->set[int(SampleSet::PFinger)].empty();
        if (pRec) set = SampleSet::PFinger;
        bool up = bass->upright && !np.bank->set[int(SampleSet::Upright)].empty();
        if (up) set = SampleSet::Upright; // the double bass plays every style from its own pizzicato
        smp = np.bank->find(set, note, pickVel, np.seed);
        if (!smp) return;
        if (!up) relSmp = np.bank->find(SampleSet::Rel, note, 64, np.seed); // the electric release noises are fret buzz
        spos = 0; curSemi = tgtSemi = float(note) + bend - smp->root - smp->tuneCents * 0.01f;
        step = std::exp2(curSemi / 12.0) * smp->rate / sr;
        float layer = float(v127) / float(std::max(smp->vhi, 1));
        smpGain = std::pow(std::min(layer, 1.0f), 0.8f);
        velC = 1; pBus = pRec;
        steelG = 0;
        if (bass->zingDb > 0 && artic != Artic::Mute && artic != Artic::Dead) {
            for (auto& f : steelHp) { f.set(5, sr, kSteelHz, 0.7); f.reset(); }
            steelBand[0].set(5, sr, kSteelHz, 0.7); steelBand[1].set(5, sr, kSteelHz, 0.7); steelBand[2].set(0, sr, 6000, 0.7); // no fizz or shimmer above 6 kHz
            for (auto& f : steelBand) f.reset();
            steelLp.set(0, sr, 6000, 0.7); steelLp.reset();
            epos = 0; estep = step;
            float a = artic == Artic::Finger ? 4.0f : artic == Artic::Pick ? 0.5f : 0.3f; // the model's pick, slap and pop strikes are far hotter than its finger pluck
            steelG = kSteelGain * a * (pBus ? 1.0f : 0.4f) * std::pow(10.0f, bass->zingDb / 20.0f); // the P bus is mixed 8 dB lower
        }
        if (pRec) {
            // One take per note: velocity shapes level and brightness, and each pluck varies a little.
            smpGain = std::pow(std::max(vel, 0.05f), 1.1f) * (0.9f + 0.2f * u01());
            if (artic == Artic::Slap) smpGain = 1;
            velC = 1 - std::exp(-2 * kPi * (600.0f + 15000.0f * std::pow(vel, 2.5f)) / float(sr)); // soft = round, hard = bright
            spos = 0.0006 * smp->rate * u01();
            curSemi = tgtSemi = curSemi + 0.03f * rng.next(); // +-3 cents
            step = std::exp2(curSemi / 12.0) * smp->rate / sr;
        }
        smpEnv = 1; smpRel = 1; loopLev = 1;
        loopMul = std::pow(10.0f, smp->decayDbPerSec * float(step / smp->rate) / 20.0f);
        lpZ = 0; darkT = 0; ctl = 0; lpC = 1;
        // how fast the treble dies while the note rings on: new steels stay crisp, flats go dull (P bass = 1)
        float hf = bass->hfRatio / 0.10f;
        darkHz = 7000.0f * std::sqrt(hf); darkTau = 1.2f * hf;
        setFretTone();
        atkMix = 0; atkPunch = 0; glide = 0; atkEq.reset();
        if (artic == Artic::Pick) {
            // The pick click is in every recording: cut it by a different amount each note, now and then let one through.
            float db = u01() < 0.2f ? -1.5f : -(4 + 7 * u01());
            atkEq.set(4, sr, 3000, 0.7, db * (1.4f - 0.8f * noiseAmt) + bass->zingDb);
            atkMix = 1; atkDecay = std::exp(-1.0f / float(0.015 * sr));
        }
        if (artic == Artic::Finger && bass->zingDb > 0) { // new strings: the attack sparkles for a moment
            atkEq.set(4, sr, 3200, 0.7, bass->zingDb * (0.5f + 0.5f * vel));
            atkMix = 1; atkDecay = std::exp(-1.0f / float(0.15 * sr));
        }
        if (up && (artic == Artic::Slap || artic == Artic::Pop || artic == Artic::Dead)) {
            // Rockabilly: the string pulled hard and slapped back onto the fingerboard - the real clack, with the note.
            int kind = artic == Artic::Slap ? 0 : artic == Artic::Pop ? 1 : 2;
            if ((relSmp = np.bank->find(SampleSet::UClack, kind, 64, np.seed))) {
                clack = true; rpos = 0; relFade = 1;
                relGain = kUprightClack[kind] * (0.4f + 0.6f * vel) * (0.85f + 0.3f * u01());
            }
            if (artic != Artic::Dead) { glide = (artic == Artic::Pop ? 0.2f : 0.1f) * vel; glideMul = std::exp(-1.0f / float(0.03 * sr)); }
        }
        if ((artic == Artic::Slap || artic == Artic::Pop) && !up) {
            // Everything comes from the real string: the strike brings out its own top end for a few tens of ms
            // (no distortion), a hard hit goes sharp for a moment, and the slap "smile" EQ scoops the mids.
            bool pop = artic == Artic::Pop;
            atkEq.set(4, sr, pop ? 2500 : 1800, 0.7, (pop ? 12 : 10) * (0.6f + 0.4f * vel) * (0.9f + 0.2f * u01()) + bass->zingDb * 0.5f);
            atkMix = 1; atkPunch = pop ? 0.3f : 0.5f; atkDecay = std::exp(-1.0f / float((pop ? 0.035 : 0.06) * sr));
            glide = (pop ? 0.25f : 0.12f) * vel; glideMul = std::exp(-1.0f / float(0.03 * sr));
            sEq[0].set(3, sr, 90, 0.7, pop ? 1 : 3);
            sEq[1].set(2, sr, 500, 0.8, pop ? -5 : -6);
            sEq[2].set(4, sr, 2000, 0.7, pop ? 7 : 9); nEq = 3;
            smpGain *= pop ? 0.72f + 0.3f * vel : 0.62f + 0.25f * vel;
            burstEnv = 0; // no synthesized noise
        } else if (artic == Artic::Mute || (up && artic == Artic::Dead)) { // the upright's dead note: its pluck, choked at once
            bool dead = artic == Artic::Dead;
            if (modeled) smpGain *= dead ? 0.6f : 1.3f; // the damped string does the muting; the pluck's click stays
            else { sEq[0].set(0, sr, dead ? 700 : 1100, 0.7); nEq = 1; smpRel = t60Mul(dead ? 0.08f : 0.7f); smpGain *= dead ? 0.6f : 1.3f; }
        } else {
            burstEnv = 0; // the recording already has the finger/pick noise
            if (artic == Artic::Dead && !modeled) smpRel = t60Mul(0.3f); // a few dead takes were not fully muted and ring on
        }
        for (int k = 0; k < nEq; ++k) sEq[k].reset();
        if (modeled) { epos = 0; estep = step; glide = 0; std::fill(hist.begin(), hist.end(), 0.0f); }
        if (modeled && up && artic != Artic::Mute) smpGain *= 0.7f; // measured: the modeled upright rang ~3 dB over its recordings
    }

    // Commuted synthesis: the recording's own pluck (pickup and amp included) into the fitted two-plane string.
    float modeledTick() {
        float in = 0;
        const auto& e = smp->exc;
        if (epos + 1 < double(e.size())) { size_t i = size_t(epos); float f = float(epos - double(i)); in = e[i] + (e[i + 1] - e[i]) * f; epos += estep; }
        // new steels: a fresh string's brighter pluck; the low-loss steel string keeps that treble ringing
        float lift = 0; // the recorded pluck's own top, lifted, kept under 8 kHz; it feeds the string only, so it comes out as ringing overtones
        if (steelG > 0) lift = steelG * (modeled ? kSteelModeled : kSteelRecLift) * steelLp.process(steelHp[1].process(steelHp[0].process(in)));
        float gl = std::exp2(-glideCents * (1.0f / 1200.0f));
        glideCents *= glideDecay;
        float out = 0;
        for (int p = 0; p < 2; ++p) { // each plane gets its share of the pluck; the pickup hears both
            float yp = pl[p].read(w, gl);
            if (yp > buzz) yp = buzz + (yp - buzz) * 0.3f;
            pl[p].buf[size_t(w)] = yp + (in + lift) * exW[p];
            out += (yp + in * exW[p]) * exW[p];
        }
        w = (w + 1) & (kLen - 1);
        float a = std::fabs(out); env = a > env ? a : env * 0.9995f;
        return out;
    }

    float sampleTick() {
        float out = 0;
        if (smpEnv > 1e-6f && smp) {
            float x;
            if (modeled) x = modeledTick() * smpGain;
            else {
                bool moved = glide > 1e-4f; // hard hits start sharp and settle (string tension)
                if (moved) glide *= glideMul;
                if (curSemi != tgtSemi) { // legato / bend: glide over ~4 ms
                    curSemi += (tgtSemi - curSemi) * (1 - std::exp(-1.0f / float(0.004 * sr)));
                    if (std::fabs(tgtSemi - curSemi) < 1e-4f) curSemi = tgtSemi;
                    moved = true;
                }
                if (moved) step = std::exp2((curSemi + glide) / 12.0) * smp->rate / sr;
                double len = double(smp->pcm.size());
                if (smp->loopEnd > smp->loopStart) {
                    if (spos >= smp->loopEnd) spos -= smp->loopEnd - smp->loopStart;
                    if (spos >= smp->loopStart) {
                        loopLev *= loopMul; // keep the measured decay going past the recording
                        if ((++ctl & 31) == 0) { darkT += 32.0f / float(sr); lpC = 1 - std::exp(-2 * kPi * std::max(350.0f, darkHz * std::exp(-darkT / darkTau)) / float(sr)); }
                    }
                } else if (spos >= len) { smpEnv = 0; }
                x = hermite(*smp, spos) * smpGain;
                spos += step;
            }
            if (atkMix > 1e-3f) {
                x = (x + atkMix * (atkEq.process(x) - x)) * (1 + atkPunch * atkMix);
                atkMix *= atkDecay;
            }
            for (int k = 0; k < nEq; ++k) x = sEq[k].process(x);
            lpZ += std::min(std::min(lpC, fretC), velC) * (x - lpZ);
            out = lpZ * smpEnv * loopLev;
            if (released) smpEnv *= smpRel;
            else if (artic == Artic::Mute || artic == Artic::Dead) smpEnv *= smpRel; // smpRel stays 1 on the electric dead notes
        }
        if (rpos >= 0 && relSmp) {
            float fadeIn = clack ? 1.0f : std::min(1.0f, float(rpos / (0.003 * relSmp->rate))); // the release recordings start mid-waveform
            out += hermite(*relSmp, rpos) * relGain * fadeIn;
            relGain *= relFade;
            rpos += relSmp->rate / sr;
            if (rpos >= relSmp->pcm.size() || relGain < 1e-6f) rpos = -1;
        }
        return out;
    }

    static constexpr int kExc = 4096;
    double sr = 48000;
    const BassModel* bass = nullptr;
    int str = 0, fret = 0, note = 0;
    Artic artic = Artic::Finger;
    float vel = 0.8f, noiseAmt = 0.5f;
    // [0] parallel to the body; [1] towards the pickups: it works the bridge harder, so it dies sooner.
    StringPlane pl[2];
    float exW[2] = {1, 0}, planeHz = 0.15f;
    std::vector<float> hist, exc;
    int w = 0, hw = 0, excPos = 0, excLen = 0;
    float f0 = 100, buzz = 1e9f;
    float integ = 0, integPole = 0.999f, integGain = 0.01f, env = 0;
    float puN = 10, puB = 4, hbG = 0, blendN = 1, blendB = 0;
    float glideCents = 0, glideDecay = 0.999f, relT60 = 0.12f;
    float bend = 0, sigBase = 0.1f, sigA = 0.0072f;
    Biquad burst; float burstEnv = 0, burstDecay = 0.99f;
    Rng rng;
    bool active = false, released = false;
    uint32_t age = 0;

    float lenFrac() const { return std::pow(2.0f, -std::max(fret, 0) / 12.0f); } // vibrating length / scale
    float period() const { return float(sr) / f0; }

    void startBurst(double hz, double q, float level, float decaySec) {
        burst.set(1, sr, hz, q); burstEnv = level; burstDecay = std::exp(-1.0f / float(decaySec * sr));
    }

    // Decay law (StringMath.h): sigma(f) = sigBase + sigA * f^0.9. P bass (hfRatio 0.10) = the recorded 0.0035.
    void setSustain(bool rel) {
        const BassModel& m = *bass;
        auto law = [&](float t60Low, float t60At2k) { // pass through the low E's t60 and the t60 at 2 kHz
            float s0 = 6.9078f / t60Low, s2 = 6.9078f / t60At2k, k = std::pow(2000.0f, 0.9f) - std::pow(41.2f, 0.9f);
            sigA = std::max(0.0f, (s2 - s0) / k); sigBase = s0 - sigA * std::pow(41.2f, 0.9f);
        };
        // measured: 0.0035 on the real P bass, 0.0045 on the Black And Blue basses the other models are voiced from
        sigA = (m.pRecordings ? 0.0035f : 0.0045f) * (0.10f / m.hfRatio) * (str == 0 ? 1.25f : 1.0f); // thickest string loses treble fastest
        sigBase = 6.9078f / (3.0f * m.t60);                                  // the air-and-bridge floor under the low notes
        if (m.upright) sigA *= kUprightLoss;
        if (artic == Artic::Mute) law(0.55f, 0.05f);
        if (artic == Artic::Dead) law(0.05f, 0.012f);
        if (rel) law(relT60, relT60 * 0.3f);
    }

    // Loop length = period minus the filters' phase delay at f0, so every note is in tune.
    void retune(float bendSemis) {
        const BassModel& m = *bass;
        f0 = midiToHz(note + bendSemis);
        double P = sr / f0;
        float c = dispersionCoef(f0, sr, m.disp / 0.34f); // disp: stiffness relative to the measured roundwounds (0.34 = 1x)
        pl[0].tune(f0, sr, sigBase, sigA, c);
        pl[1].tune(f0 + planeHz, sr, sigBase * 1.8, sigA * 1.3, c);
        double w0 = 2 * 3.14159265358979 * f0 / sr;

        integPole = float(std::exp(-2 * 3.14159265358979 * 12.0 / sr));
        integGain = float(w0);
        float L = lenFrac();
        float pn = std::min(m.puNeck[std::min(str, 4)] / L, 0.5f), pb = std::min(m.puBridge / L, 0.5f);
        puN = pn * float(P); puB = pb * float(P);
        hbG = m.hbGap / L * float(P);
        if (m.puBridge <= 0) { blendN = 1; blendB = 0; }
        else if (m.bridgeOnly) { blendN = 0; blendB = 1.15f; }
        else { blendN = 1 - pickupBlend; blendB = pickupBlend * 1.15f; } // bridge pickup is quieter
    }
};

} // namespace fdn
