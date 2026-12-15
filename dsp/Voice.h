// One vibrating string: a digital waveguide (delay line + loss + stiffness filters) plucked by an
// articulation-shaped pulse and read by magnetic pickup position(s).
#pragma once
#include "Models.h"
#include <algorithm>
#include <complex>
#include <cstring>

namespace fdn {

struct Rng { // tiny deterministic noise, no allocation
    uint32_t s = 22222;
    float next() { s = s * 1664525u + 1013904223u; return (int32_t)s * (1.0f / 2147483648.0f); }
};

struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set(int type, double sr, double hz, double q, double db = 0) { // RBJ cookbook: 0 LP 1 BP 2 peak 3 lowshelf 4 highshelf
        double w = 2 * 3.14159265358979 * std::fmin(hz, sr * 0.45) / sr, c = std::cos(w), s = std::sin(w), al = s / (2 * q);
        double A = std::pow(10.0, db / 40), B0, B1, B2, A0, A1, A2;
        if (type == 0) { B0 = (1 - c) / 2; B1 = 1 - c; B2 = B0; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; }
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
};

class Voice {
public:
    static constexpr int kLen = 8192; // > one period of B0 at 192 kHz with 2 semitones of bend

    void prepare(double sampleRate) { sr = sampleRate; reset(); }
    void reset() {
        std::memset(loop, 0, sizeof loop); std::memset(hist, 0, sizeof hist); std::memset(ap, 0, sizeof ap);
        w = hw = excPos = excLen = 0; lossZ = integ = env = 0; active = released = false; age = 0;
        burst.reset(); burstEnv = 0;
    }

    // Start a note. string/fret come from chooseFret; m is the bass.
    void pluck(const BassModel& m, int string, int fretNum, int midi, float bendSemis, const NoteParams& np) {
        reset();
        bass = &m; str = string; fret = fretNum; note = midi; artic = np.artic; vel = np.vel;
        rng.s = np.seed * 2654435761u + 1;
        active = true;
        float var = 1 + 0.06f * rng.next(); // round-robin: every pluck a little different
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
    }

    // Hammer-on / pull-off: same string, new fret, no new pluck (just a small tap).
    void legato(int newFret, int midi, float bendSemis) {
        fret = newFret; note = midi; released = false; bend = bendSemis;
        setSustain(false);
        retune(bendSemis);
        glideCents = 0;
        startBurst(1500, 0.8, 0.05f * noiseAmt, 0.008f);
    }

    void release(float releaseSec) {
        if (released) return;
        released = true;
        relT60 = releaseSec;
        setSustain(true);
        retune(bend);
        if (fret > 0 && artic != Artic::Dead) startBurst(2600, 2.0, 0.025f * noiseAmt, 0.04f); // finger leaving the string
    }
    void choke() { relT60 = 0.012f; released = true; setSustain(true); retune(bend); } // another note takes this string

    void setBend(float semis) { bend = semis; if (active) retune(semis); }

    bool isActive() const { return active; }
    bool isReleased() const { return released; }
    int string() const { return str; }
    int midi() const { return note; }
    int fretNo() const { return fret; }
    uint32_t ageSamples() const { return age; }

    float process() {
        if (!active) return 0;
        ++age;
        // Read the loop with 3rd-order Lagrange interpolation; the attack pitch glide is tension modulation.
        float D = delay * std::exp2(-glideCents * (1.0f / 1200.0f));
        glideCents *= glideDecay;
        float fl = std::floor(D);
        float f = D - fl + 1; int i = int(fl) - 1;
        float h0 = -(f - 1) * (f - 2) * (f - 3) / 6, h1 = f * (f - 2) * (f - 3) / 2, h2 = -f * (f - 1) * (f - 3) / 2, h3 = f * (f - 1) * (f - 2) / 6;
        auto at = [&](int d) { return loop[(w - d) & (kLen - 1)]; };
        float y = h0 * at(i) + h1 * at(i + 1) + h2 * at(i + 2) + h3 * at(i + 3);
        // Loss: one-pole lowpass (frequency-dependent decay), then stiffness allpasses.
        lossZ = lossB * y + lossA * lossZ; y = lossZ;
        for (int k = 0; k < kAp; ++k) { float o = apC * y + ap[k][0] - apC * ap[k][1]; ap[k][0] = y; ap[k][1] = o; y = o; }
        if (y > buzz) y = buzz + (y - buzz) * 0.3f; // string touching the frets
        float in = excPos < excLen ? exc[excPos++] : 0.0f;
        loop[w] = y + in;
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
        if (age > uint32_t(sr * 0.05) && (released ? env < 1e-5f : env < 1e-6f)) active = false;
        return out;
    }

    float pickupBlend = 0.5f; // 0 = neck, 1 = bridge (J basses)

private:
    static constexpr int kExc = 4096, kAp = 4;
    double sr = 48000;
    const BassModel* bass = nullptr;
    int str = 0, fret = 0, note = 0;
    Artic artic = Artic::Finger;
    float vel = 0.8f, noiseAmt = 0.5f;
    float loop[kLen], hist[kLen], exc[kExc];
    float ap[kAp][2];
    int w = 0, hw = 0, excPos = 0, excLen = 0;
    float delay = 100, f0 = 100, lossA = 0, lossB = 1, lossZ = 0, apC = 0, buzz = 1e9f;
    float integ = 0, integPole = 0.999f, integGain = 0.01f, env = 0;
    float puN = 10, puB = 4, hbG = 0, blendN = 1, blendB = 0;
    float glideCents = 0, glideDecay = 0.999f, relT60 = 0.12f;
    float bend = 0, t60Lo = 5, t60Hi = 0.5f;
    Biquad burst; float burstEnv = 0, burstDecay = 0.99f;
    Rng rng;
    bool active = false, released = false;
    uint32_t age = 0;

    float lenFrac() const { return std::pow(2.0f, -std::max(fret, 0) / 12.0f); } // vibrating length / scale
    float period() const { return float(sr) / f0; }

    void startBurst(double hz, double q, float level, float decaySec) {
        burst.set(1, sr, hz, q); burstEnv = level; burstDecay = std::exp(-1.0f / float(decaySec * sr));
    }

    void setSustain(bool rel) {
        const BassModel& m = *bass;
        float f = midiToHz(float(note));
        float t = m.t60 * std::pow(41.2f / f, 0.55f) * (fret > 0 ? 0.85f : 1.0f);
        float hi = t * m.hfRatio * (str == 0 ? 0.8f : 1.0f); // thickest string loses treble fastest
        if (artic == Artic::Mute) { t = 0.55f; hi = 0.05f; }
        if (artic == Artic::Dead) { t = 0.05f; hi = 0.012f; }
        if (rel) { t = std::min(t, relT60); hi = std::min(hi, relT60 * 0.3f); }
        t60Lo = t; t60Hi = hi;
    }

    // Loop length = period minus the filters' phase delay at f0, so every note is in tune.
    void retune(float bendSemis) {
        const BassModel& m = *bass;
        f0 = midiToHz(note + bendSemis);
        double P = sr / f0;
        double gLo = std::pow(10.0, -3.0 / (f0 * t60Lo)), gHi = std::pow(10.0, -3.0 / (f0 * t60Hi));
        double wH = 2 * 3.14159265358979 * std::min(2000.0, 0.4 * sr) / sr, c = std::cos(wH);
        double r = std::min((gHi / gLo) * (gHi / gLo), 0.999999), a = 0;
        if (r < 0.999999) { double b = 1 - r * c; a = (b - std::sqrt(std::max(0.0, b * b - (1 - r) * (1 - r)))) / (1 - r); }
        lossA = float(a); lossB = float(gLo * (1 - a));
        float stiff = m.disp * (1 + 0.04f * std::max(fret, 0)) * (str == 0 ? 1.2f : 1.0f);
        apC = -std::min(stiff, 0.6f);
        double w0 = 2 * 3.14159265358979 * f0 / sr;
        std::complex<double> z1 = std::polar(1.0, -w0);
        std::complex<double> H = (1 - a) / (1.0 - a * z1) * std::pow((double(apC) + z1) / (1.0 + double(apC) * z1), kAp);
        double tau = -std::arg(H) / w0;
        delay = float(std::clamp(P - tau, 2.0, kLen - 8.0));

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
