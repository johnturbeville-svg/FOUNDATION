// Offline checks of the bass engine. Run: build/foundation_tests
#include "../dsp/Amp.h"
#include "../dsp/Engine.h"
#include "../plugin/SampleLoader.h"
#include <cstdio>
#include <vector>

using namespace fdn;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::vector<float> render(Engine& e, double sr, double sec) {
    std::vector<float> y(size_t(sr * sec));
    for (size_t i = 0; i < y.size(); i += 256) e.render(y.data() + i, int(std::min<size_t>(256, y.size() - i)));
    return y;
}
static const SampleBank* gBank = nullptr; // set for the hybrid checks
static std::vector<float> note(int bass, Artic a, int midi, int vel, double sr = 48000, double sec = 2, FretSettings fs = {}, bool modeled = false) {
    Engine e; e.prepare(sr); e.setSampleBank(gBank);
    EngineSettings s; s.bass = bass; s.artic = a; s.fret = fs; s.noise = 0; s.modeled = modeled; e.setSettings(s);
    e.noteOn(midi, vel);
    return render(e, sr, sec);
}
static float rms(const std::vector<float>& y, double sr, double t0, double t1) {
    double s = 0; size_t a = size_t(t0 * sr), b = std::min(y.size(), size_t(t1 * sr));
    for (size_t i = a; i < b; ++i) s += y[i] * y[i];
    return float(std::sqrt(s / std::max<size_t>(1, b - a)));
}
static float db(float x) { return 20 * std::log10(std::max(x, 1e-12f)); }
// Pitch by normalised autocorrelation around the expected period, parabolic refined.
static float pitchHz(const std::vector<float>& y, double sr, float expectHz, double t0 = 0.5) {
    size_t a = size_t(t0 * sr), N = size_t(0.5 * sr);
    int lo = int(sr / (expectHz * 1.06)), hi = int(sr / (expectHz / 1.06));
    std::vector<double> r(hi + 2);
    for (int L = lo - 1; L <= hi + 1; ++L) { double s = 0, e1 = 0, e2 = 0; for (size_t i = a; i < a + N; ++i) { s += y[i] * y[i + L]; e1 += y[i] * y[i]; e2 += y[i + L] * y[i + L]; } r[L] = s / std::sqrt(e1 * e2 + 1e-30); }
    int best = lo; for (int L = lo; L <= hi; ++L) if (r[L] > r[best]) best = L;
    double d = r[best - 1] - 2 * r[best] + r[best + 1], off = d != 0 ? 0.5 * (r[best - 1] - r[best + 1]) / d : 0;
    return float(sr / (best + off));
}
// Spectral centroid of a window (Hann, direct DFT up to 8 kHz).
static float centroid(const std::vector<float>& y, double sr, double t0, double len = 0.25) {
    size_t a = size_t(t0 * sr), N = size_t(len * sr); double num = 0, den = 0;
    for (double f = 40; f < 8000; f += 20) {
        double re = 0, im = 0, w = 2 * 3.14159265358979 * f / sr;
        for (size_t i = 0; i < N; ++i) { double h = 0.5 - 0.5 * std::cos(2 * 3.14159265358979 * i / N); re += h * y[a + i] * std::cos(w * i); im += h * y[a + i] * std::sin(w * i); }
        double m = std::sqrt(re * re + im * im); num += f * m; den += m;
    }
    return float(num / den);
}
static float band(const std::vector<float>& y, double sr, double t0, double f1, double f2) {
    Biquad b[4]; for (auto& q : b) q.set(1, sr, std::sqrt(f1 * f2), std::sqrt(f1 * f2) / (f2 - f1)); // steep skirts: lows must not leak in
    std::vector<float> z(y.size()); for (size_t i = 0; i < y.size(); ++i) { float v = y[i]; for (auto& q : b) v = q.process(v); z[i] = v; }
    return rms(z, sr, t0, t0 + 0.2);
}
static float cents(float a, float b) { return 1200 * std::log2(a / b); }
// Level of one frequency over a window (Hann-weighted Goertzel), for partials and sympathetic strings.
static float tone(const std::vector<float>& y, double sr, double t0, double len, double f) {
    size_t a = size_t(t0 * sr), N = size_t(len * sr); double c = 2 * std::cos(2 * 3.14159265358979 * f / sr), s1 = 0, s2 = 0;
    for (size_t i = 0; i < N; ++i) { double h = 0.5 - 0.5 * std::cos(2 * 3.14159265358979 * i / N), s0 = h * y[a + i] + c * s1 - s2; s2 = s1; s1 = s0; }
    return float(std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) / N);
}

int main(int argc, char** argv) {
    // Fretboard: the hand window decides the string, as a bass player would.
    {
        const BassModel& m = model(P74);
        FretSettings fs; FretChoice c;
        c = chooseFret(40, m, fs, 0); CHECK(c.string == 2 && c.fret == 2, "pos0 E2 -> D2 got %d/%d", c.string, c.fret);
        fs.position = 5; c = chooseFret(40, m, fs, 0); CHECK(c.string == 1 && c.fret == 7, "pos5 E2 -> A7 got %d/%d", c.string, c.fret);
        fs.position = 10; c = chooseFret(40, m, fs, 0); CHECK(c.string == 0 && c.fret == 12, "pos10 E2 -> E12 got %d/%d", c.string, c.fret);
        fs.position = 5; c = chooseFret(38, m, fs, 0); CHECK(c.string == 1 && c.fret == 5, "pos5 D2 -> A5 got %d/%d", c.string, c.fret);
        fs.openStrings = true; c = chooseFret(38, m, fs, 0); CHECK(c.string == 2 && c.fret == 0, "open D2 -> D0 got %d/%d", c.string, c.fret);
        fs.openStrings = false; c = chooseFret(40, m, fs, 1u << 1); CHECK(c.string != 1, "busy A avoided got %d", c.string);
        fs.lowString = 3; fs.highString = 4; fs.position = 0; c = chooseFret(28, m, fs, 0); CHECK(c.string == 0 && c.fret == 0, "E1 outside D-G still plays on E");
        c = chooseFret(90, m, fs, 0); CHECK(c.string == 3 && c.fret == 90 - 43, "above range still plays");
        FretSettings f5; c = chooseFret(23, model(Five), f5, 0); CHECK(c.string == 0 && c.fret == 0, "5-string low B");
    }
    // Pitch: in tune across the neck, articulations and sample rates.
    for (int midi : {23, 28, 33, 40, 45, 55, 67}) {
        int b = midi < 28 ? Five : P74;
        auto y = note(b, Artic::Finger, midi, 100);
        float hz = pitchHz(y, 48000, midiToHz(float(midi)));
        CHECK(std::fabs(cents(hz, midiToHz(float(midi)))) < 3, "pitch midi %d off by %.1f cents", midi, cents(hz, midiToHz(float(midi))));
    }
    for (Artic a : {Artic::Pick, Artic::Slap, Artic::Mute}) {
        auto y = note(J69, a, 33, 100, 48000, 1.2);
        float hz = pitchHz(y, 48000, 55, 0.4);
        CHECK(std::fabs(cents(hz, 55)) < 4, "artic %d pitch off %.1f", int(a), cents(hz, 55));
    }
    {
        auto a = note(P74, Artic::Finger, 33, 100, 44100, 4.5), b = note(P74, Artic::Finger, 33, 100, 96000, 4.5);
        CHECK(std::fabs(cents(pitchHz(a, 44100, 55), pitchHz(b, 96000, 55))) < 3, "sample rate changes pitch");
        float da = db(rms(a, 44100, 4, 4.3)) - db(rms(a, 44100, 0.05, 0.3)), dbb = db(rms(b, 96000, 4, 4.3)) - db(rms(b, 96000, 0.05, 0.3));
        CHECK(std::fabs(da - dbb) < 2, "sample rate changes sustain %.1f vs %.1f", da, dbb);
    }
    // Sustain: an open E on the '74 P still rings clearly after 4 s.
    {
        auto y = note(P74, Artic::Finger, 28, 100, 48000, 5);
        float d = db(rms(y, 48000, 4, 4.3)) - db(rms(y, 48000, 0.05, 0.3));
        CHECK(d > -30 && d < -12, "open E sustain at 4 s = %.1f dB", d);
        float peak = 0; for (float v : y) peak = std::max(peak, std::fabs(v));
        CHECK(peak > 0.05f && peak < 1.0f, "level %.3f", peak);
    }
    // Articulations: mute is short; brightness order mute < finger < pick < pop.
    {
        auto mu = note(P74, Artic::Mute, 33, 100), fi = note(P74, Artic::Finger, 33, 100), pk = note(P74, Artic::Pick, 33, 100);
        auto po = note(P74, Artic::Slap, 50, 100), fi50 = note(P74, Artic::Finger, 50, 100);
        CHECK(db(rms(mu, 48000, 0.8, 0.9)) - db(rms(mu, 48000, 0.02, 0.12)) < -30, "mute too long");
        float cm = centroid(mu, 48000, 0.02), cf = centroid(fi, 48000, 0.02), cp = centroid(pk, 48000, 0.02);
        CHECK(cm < cf && cf < cp, "brightness mute %.0f finger %.0f pick %.0f", cm, cf, cp);
        CHECK(centroid(po, 48000, 0.02) > centroid(fi50, 48000, 0.02), "pop not brighter than finger");
        auto soft = note(P74, Artic::Finger, 33, 40);
        CHECK(centroid(fi, 48000, 0.02) > centroid(soft, 48000, 0.02), "velocity does not brighten");
    }
    // The five basses sound different: bridge pickup brightest, flats lose treble fastest.
    {
        float cj = centroid(note(J69, Artic::Finger, 33, 100), 48000, 0.05), cb = centroid(note(JBridge, Artic::Finger, 33, 100), 48000, 0.05);
        float cpz = centroid(note(P74, Artic::Finger, 33, 100), 48000, 0.05);
        CHECK(cb > cj && cj > cpz, "centroid JBridge %.0f J %.0f P %.0f", cb, cj, cpz);
        auto hb = note(VrfxHH, Artic::Finger, 33, 100), js = note(J69, Artic::Finger, 33, 100);
        float th = db(band(hb, 48000, 0.05, 3000, 6000)) - db(rms(hb, 48000, 0.05, 0.25)), tj = db(band(js, 48000, 0.05, 3000, 6000)) - db(rms(js, 48000, 0.05, 0.25));
        CHECK(th < tj - 3, "humbuckers should roll off the top: HH %.1f J %.1f dB", th, tj);
        auto hh = note(VrfxHH, Artic::Finger, 40, 100);
        CHECK(std::fabs(cents(pitchHz(hh, 48000, midiToHz(40)), midiToHz(40))) < 3, "HH pitch");
        auto p = note(P74, Artic::Finger, 33, 100), f = note(FlatP, Artic::Finger, 33, 100);
        float rp = db(band(p, 48000, 1.0, 2000, 4000)) - db(rms(p, 48000, 1.0, 1.2)), rf = db(band(f, 48000, 1.0, 2000, 4000)) - db(rms(f, 48000, 1.0, 1.2));
        CHECK(rf < rp - 6, "flats treble at 1 s %.1f vs rounds %.1f", rf, rp);
    }
    // Engine behaviour.
    {
        double sr = 48000;
        Engine e; e.prepare(sr); EngineSettings s; s.legato = false; e.setSettings(s);
        // Fast repeats on one string: no clicks.
        std::vector<float> y; std::vector<float> blk(int(sr * 0.03));
        for (int k = 0; k < 16; ++k) { e.noteOn(33, 110); e.render(blk.data(), int(blk.size())); y.insert(y.end(), blk.begin(), blk.end()); e.noteOff(33); }
        float jump = 0; for (size_t i = 1; i < y.size(); ++i) jump = std::max(jump, std::fabs(y[i] - y[i - 1]));
        float pk = 0; for (float v : y) pk = std::max(pk, std::fabs(v));
        CHECK(jump < 0.35f * pk, "retrigger click: jump %.3f peak %.3f", jump, pk);
        // Key switch makes no sound and changes articulation.
        Engine k; k.prepare(sr); k.setSettings(s); k.noteOn(kKeySwitchLo + 2, 100);
        CHECK(rms(render(k, sr, 0.2), sr, 0, 0.2) == 0 && k.currentArtic() == Artic::Slap, "key switch");
        // Sustain pedal holds; release and all-notes-off stop.
        Engine p; p.prepare(sr); p.setSettings(s);
        p.sustainPedal(true); p.noteOn(40, 100); render(p, sr, 0.1); p.noteOff(40);
        auto held = render(p, sr, 1.0); CHECK(db(rms(held, sr, 0.8, 1.0)) > -40, "pedal did not hold");
        p.sustainPedal(false); auto gone = render(p, sr, 1.0); CHECK(db(rms(gone, sr, 0.8, 1.0)) < -70, "pedal up did not release");
        p.noteOn(40, 100); render(p, sr, 0.2); p.allNotesOff(); auto off = render(p, sr, 0.5); CHECK(db(rms(off, sr, 0.3, 0.5)) < -70, "all notes off");
        // One note per string: with only the A string allowed, F2 after E2 cuts E2.
        Engine o; o.prepare(sr); EngineSettings s5 = s; s5.fret.position = 5; s5.fret.lowString = s5.fret.highString = 2; o.setSettings(s5);
        o.noteOn(40, 100); render(o, sr, 0.2); o.noteOn(41, 100); auto two = render(o, sr, 1.0);
        float hz = pitchHz(two, sr, midiToHz(41), 0.3); CHECK(std::fabs(cents(hz, midiToHz(41))) < 5, "one note per string: %.1f Hz", hz);
        // Hammer-on: legato changes pitch without a new pluck.
        Engine h; h.prepare(sr); EngineSettings sl = s; sl.legato = true; h.setSettings(sl);
        h.noteOn(33, 100); render(h, sr, 0.3); h.noteOn(35, 100); auto ham = render(h, sr, 1.0);
        CHECK(std::fabs(cents(pitchHz(ham, sr, midiToHz(35), 0.2), midiToHz(35))) < 5, "hammer-on pitch");
        h.noteOff(35); auto pull = render(h, sr, 1.0);
        CHECK(std::fabs(cents(pitchHz(pull, sr, 55, 0.2), 55)) < 5, "pull-off pitch");
        // Same output for any block size.
        Engine a1, a2; a1.prepare(sr); a2.prepare(sr); a1.setSettings(s); a2.setSettings(s);
        a1.noteOn(45, 100); a2.noteOn(45, 100);
        std::vector<float> o1(4800), o2(4800);
        for (int i = 0; i < 4800; ++i) a1.render(&o1[i], 1);
        a2.render(o2.data(), 4800);
        float md = 0; for (int i = 0; i < 4800; ++i) md = std::max(md, std::fabs(o1[i] - o2[i])); CHECK(md < 1e-6f, "block size changes output");
        // Long, loud, everything at once: finite and bounded.
        Engine z; z.prepare(96000); EngineSettings sz = s; sz.artic = Artic::Slap; z.setSettings(sz);
        for (int m2 : {28, 33, 38, 43, 50}) z.noteOn(m2, 127);
        auto big = render(z, 96000, 3); bool fin = true; float zp = 0;
        for (float v : big) { fin &= std::isfinite(v); zp = std::max(zp, std::fabs(v)); }
        CHECK(fin && zp < 4, "unbounded or NaN: peak %.2f", zp);
    }
    // Amp: transparent at defaults, EQ boosts, drive stays bounded.
    {
        double sr = 48000; auto sine = [&](float hz, float a) { std::vector<float> v(48000); for (int i = 0; i < 48000; ++i) v[i] = a * std::sin(2 * kPi * hz * i / float(sr)); return v; };
        Amp amp; amp.prepare(sr); AmpSettings st; st.comp = 0; amp.set(st);
        auto v = sine(110, 0.3f); amp.process(v.data(), 48000);
        CHECK(std::fabs(db(rms(v, sr, 0.5, 1)) - db(0.3f / std::sqrt(2.0f))) < 0.5, "amp not transparent");
        Amp a2; a2.prepare(sr); st.lowDb = 6; a2.set(st); auto l = sine(60, 0.1f); a2.process(l.data(), 48000);
        float g = db(rms(l, sr, 0.5, 1)) - db(0.1f / std::sqrt(2.0f)); CHECK(g > 4.5 && g < 6.5, "low shelf %.1f", g);
        Amp a3; a3.prepare(sr); AmpSettings sd; sd.driveDb = 24; sd.comp = 1; a3.set(sd); auto d = sine(55, 1); a3.process(d.data(), 48000);
        float p = 0; bool fin = true; for (float x : d) { p = std::max(p, std::fabs(x)); fin &= std::isfinite(x); }
        CHECK(fin && p < 2.0f, "drive peak %.2f", p);
    }
    { // on-screen neck: a forced string plays that exact string and pitch
        const double sr = 48000;
        Engine e; e.prepare(sr); EngineSettings s; s.noise = 0; e.setSettings(s);
        e.noteOn(40, 100, 0); // E string, 12th fret (the chooser alone would pick the open D... or A 7th)
        auto y = render(e, sr, 1.2);
        float c = cents(pitchHz(y, sr, midiToHz(40)), midiToHz(40));
        CHECK(std::fabs(c) < 3, "forced string pitch off %.1f cents", c);
        int hf[5]; e.heldFrets(hf);
        CHECK(hf[0] == 12 && hf[1] == -1, "neck shows E string fret 12, got %d", hf[0]);
        e.noteOff(40); e.heldFrets(hf);
        CHECK(hf[0] == -1, "released note still shown");
    }
    // String physics fitted to the recordings (dsp/StringMath.h).
    for (double srT : {44100.0, 96000.0})
        for (double f0 : {41.2, 110.0, 330.0}) { // loss filter: every partial decays at the measured rate
            LossFilter L; L.design(f0, srT, 0.21, 0.0035);
            float worst = 0, top = -1e9f;
            for (double f = f0; f < 8000; f *= 1.07) {
                double want = 0.21 + 0.0035 * std::pow(f, 0.9), got = -std::log(std::abs(L.response(2 * 3.14159265358979 * f / srT))) * f0;
                worst = std::max(worst, float(std::fabs(got / want - 1)));
            }
            for (int n = 0; n <= 100; ++n) top = std::max(top, db(float(std::abs(L.response(3.14159265358979 * n / 100)))));
            CHECK(worst < 0.2f && top <= 0, "loss filter f0 %.0f sr %.0f: worst decay error %.0f%%, max gain %.4f dB", f0, srT, 100 * worst, top);
        }
    for (double f0 : {55.0, 110.0, 220.0}) { // stiffness: partials stretched as measured, B = 3.9e-9 f0^2
        const double srT = 48000, B = 3.9e-9 * f0 * f0, kPiD = 3.14159265358979;
        StringPlane pl; pl.tune(f0, srT, 0.21, 0.0035, dispersionCoef(f0, srT, 1.0));
        auto phase = [&](double w) { // round-trip phase lag of the loop
            std::complex<double> z1 = std::polar(1.0, -w), ap = (double(pl.apC) + z1) / (1.0 + double(pl.apC) * z1);
            return w * pl.delay - std::arg(pl.loss.response(w)) - 4 * std::arg(ap);
        };
        float worst = 0;
        for (int k = 1; k * f0 < 2500; ++k) {
            double lo = 0.5 * k * 2 * kPiD * f0 / srT, hi = 1.5 * k * 2 * kPiD * f0 / srT;
            for (int it = 0; it < 60; ++it) { double m = 0.5 * (lo + hi); (phase(m) < 2 * kPiD * k ? lo : hi) = m; }
            worst = std::max(worst, std::fabs(cents(float(lo * srT / (2 * kPiD)), float(k * f0 * std::sqrt(1 + B * k * k)))));
        }
        CHECK(worst < 5, "stiffness f0 %.0f: a partial is %.1f cents off the measured stretch", f0, worst);
    }
    { // commuted synthesis: a pluck through a known string comes back out of the extraction
        const double srT = 44100, f0 = 82.4;
        StringPlane pl; pl.alloc(); pl.tune(f0, srT, 0.21, 0.0035, dispersionCoef(f0, srT, 1.0));
        std::vector<float> x(200), r(static_cast<size_t>(srT));
        for (size_t i = 0; i < x.size(); ++i) x[i] = 0.4f * std::sin(3.14159265f * float(i) / float(x.size()));
        std::vector<int16_t> pcm(r.size());
        for (size_t i = 0; i < r.size(); ++i) {
            float v = pl.read(int(i), 1.0f) + (i < x.size() ? x[i] : 0.0f);
            pl.buf[i & (StringPlane::kLen - 1)] = v; pcm[i] = int16_t(std::lround(v * 32768));
        }
        auto e = extractExcitation(pcm.data(), pcm.size(), srT, f0, 0.0035);
        double err = 0, sig = 0, tail = 0;
        for (size_t i = 0; i < e.size(); ++i) { float want = i < x.size() ? x[i] : 0.0f; (i < x.size() ? err : tail) += (e[i] - want) * (e[i] - want); sig += want * want; }
        CHECK(db(float(std::sqrt(err / sig))) < -50 && db(float(std::sqrt(tail / sig))) < -50, "excitation round trip: %.1f dB error, %.1f dB tail",
              db(float(std::sqrt(err / sig))), db(float(std::sqrt(tail / sig))));
    }

    // Hybrid engine: real recordings, looped and repitched. Needs the sample pack: foundation_tests <samples dir>
    std::unique_ptr<SampleBank> bank;
    if (argc > 1) {
        auto t0 = juce::Time::getMillisecondCounterHiRes();
        bank = loadSampleBank(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
        size_t bytes = 0; if (bank) for (auto& v : bank->set) for (auto& x : v) bytes += x.pcm.size() * sizeof(int16_t);
        std::printf("samples: loaded in %.0f ms, %.0f MB\n", juce::Time::getMillisecondCounterHiRes() - t0, bytes / 1048576.0);
    }
    if (!bank) std::printf("hybrid checks skipped (no samples)\n");
    else {
        gBank = bank.get();
        const double sr = 48000;
        { // layers and round robins
            auto* a = bank->find(SampleSet::Finger, 40, 20, 0); auto* b = bank->find(SampleSet::Finger, 40, 120, 0);
            auto* c = bank->find(SampleSet::Finger, 40, 120, 1);
            CHECK(a && b && c && a->root == 40 && a->vhi <= 40 && b->vlo >= 106 && b != c, "velocity layers / round robin");
        }
        for (int midi = 23; midi <= 60; midi += 3)
            for (Artic a : {Artic::Finger, Artic::Pick}) {
                auto y = note(P74, a, midi, 100, sr, 1.2);
                float c = cents(pitchHz(y, sr, midiToHz(float(midi))), midiToHz(float(midi)));
                CHECK(std::fabs(c) < 12, "sampled pitch midi %d art %d off %.1f cents", midi, int(a), c);
            }
        { // sustain continues past the 2.6 s recording, decaying, with no loop clicks
            auto y = note(J69, Artic::Finger, 28, 100, sr, 7);
            float a = rms(y, sr, 0.1, 0.4), l1 = rms(y, sr, 3.0, 3.5), l2 = rms(y, sr, 6.0, 6.5);
            CHECK(db(l1 / a) > -24 && db(l2 / a) > -45 && l2 < l1, "long sustain: %.1f dB at 3 s, %.1f dB at 6 s", db(l1 / a), db(l2 / a));
            int bad = 0; float worst = 0;
            const size_t W = size_t(0.005 * sr);
            std::vector<float> e;
            for (size_t i = size_t(1.0 * sr); i + W < y.size(); i += W) { double s = 0; for (size_t k = i; k < i + W; ++k) { float d = y[k] - 2 * y[k - 1] + y[k - 2]; s += d * d; } e.push_back(float(s)); }
            for (size_t i = 2; i + 2 < e.size(); ++i) { float r = e[i] / (0.25f * (e[i - 2] + e[i - 1] + e[i + 1] + e[i + 2]) + 1e-20f); worst = std::max(worst, r); if (r > 6) ++bad; } // raw recordings reach ~3.3x; a seam click was 16000x
            CHECK(bad == 0, "loop clicks: %d windows, worst %.1fx", bad, worst);
        }
        { // hammer-on on a recording: repitched in tune
            Engine e; e.prepare(sr); e.setSampleBank(gBank); EngineSettings s; s.noise = 0; e.setSettings(s);
            e.noteOn(33, 100); render(e, sr, 0.3); e.noteOn(35, 100);
            auto y = render(e, sr, 1.2);
            float c = cents(pitchHz(y, sr, midiToHz(35), 0.3), midiToHz(35));
            CHECK(std::fabs(c) < 12, "sampled hammer-on off %.1f cents", c);
        }
        { // release: silent soon after note off
            Engine e; e.prepare(sr); e.setSampleBank(gBank); EngineSettings s; e.setSettings(s);
            e.noteOn(40, 100); auto a = render(e, sr, 0.5); e.noteOff(40); auto y = render(e, sr, 3);
            CHECK(db(rms(y, sr, 2.5, 3) / rms(a, sr, 0.1, 0.4)) < -70, "sampled release not silent");
        }
        { // the six basses still sound different on the recordings
            float cP = centroid(note(P74, Artic::Finger, 33, 100, sr, 1), sr, 0.05), cJ = centroid(note(J69, Artic::Finger, 33, 100, sr, 1), sr, 0.05);
            float cB = centroid(note(JBridge, Artic::Finger, 33, 100, sr, 1), sr, 0.05), cF = centroid(note(FlatP, Artic::Finger, 33, 100, sr, 1), sr, 0.05);
            CHECK(cB > cJ && cJ > cP && cF < cP, "sampled centroids P %.0f J %.0f JB %.0f Flat %.0f", cP, cJ, cB, cF);
            std::printf("sampled centroids: P %.0f J %.0f JBridge %.0f Flat %.0f\n", cP, cJ, cB, cF);
            // new steel strings: brighter attack, and the treble is still there after 1.5 s
            auto p = note(P74, Artic::Finger, 33, 100, sr, 2), st = note(P74Steel, Artic::Finger, 33, 100, sr, 2);
            float atk = db(band(st, sr, 0.02, 3000, 6000) / band(p, sr, 0.02, 3000, 6000)), late = db(band(st, sr, 1.5, 3000, 6000) / band(p, sr, 1.5, 3000, 6000));
            CHECK(atk > 12 && late > 10, "steels vs P, 3-6 kHz: attack %+.1f dB, at 1.5 s %+.1f dB", atk, late);
            // the zing is the string's overtones, not a synthetic click: almost nothing added above 8 kHz at the attack
            float fizz = db(band(st, sr, 0.0, 8000, 16000) / band(st, sr, 0.0, 60, 1000)); // the old synthetic layer: about -10 dB
            CHECK(fizz < -30, "steels attack fizz above 8 kHz %+.1f dB re the body of the note", fizz);
            std::printf("steels vs '74 P, 3-6 kHz: attack %+.1f dB, at 1.5 s %+.1f dB; fizz above 8 kHz %+.1f dB re the note\n", atk, late, fizz);
            float sl = centroid(note(P74, Artic::Slap, 33, 110, sr, 1), sr, 0.0, 0.1), fi = centroid(note(P74, Artic::Finger, 33, 110, sr, 1), sr, 0.0, 0.1);
            CHECK(sl > fi * 1.3f, "slap brighter than finger: %.0f vs %.0f", sl, fi);
            // the slap's clank is the string hitting the frets: a hard slap is far brighter at the strike than a soft one, and it dies away
            auto hard = note(P74, Artic::Slap, 28, 120, sr, 1), soft = note(P74, Artic::Slap, 28, 60, sr, 1);
            auto clank = [&](const std::vector<float>& y, double t) { return db(band(y, sr, t, 3000, 8000) / band(y, sr, t, 60, 1000)); };
            float h0 = clank(hard, 0), s0 = clank(soft, 0), h1 = clank(hard, 0.4);
            CHECK(h0 - s0 > 6 && h0 - h1 > 10, "slap clank: hard %+.1f dB, soft %+.1f dB, hard at 0.4 s %+.1f dB", h0, s0, h1);
            std::printf("slap clank (3-8 kHz re body): hard %+.1f dB, soft %+.1f dB, hard at 0.4 s %+.1f dB\n", h0, s0, h1);
        }
        { // the '74 P plays the real P bass with its treble intact (raw recording vs engine, same note)
            const Sample* raw = bank->find(SampleSet::PFinger, 40, 127, 0);
            CHECK(raw != nullptr, "P-bass recordings missing");
            if (raw) {
                std::vector<float> r(size_t(0.5 * raw->rate)); for (size_t i = 0; i < r.size(); ++i) r[i] = raw->at(int(i));
                auto y = note(P74, Artic::Finger, 40, 127, raw->rate, 0.6);
                float tr = db(band(r, raw->rate, 0.02, 3000, 6000) / band(r, raw->rate, 0.02, 60, 300));
                float te = db(band(y, raw->rate, 0.02, 3000, 6000) / band(y, raw->rate, 0.02, 60, 300));
                std::printf("'74 P treble vs raw P bass: %+.1f dB\n", te - tr);
                CHECK(std::fabs(te - tr) < 6, "'74 P treble %.1f dB off the raw P bass", te - tr);
            }
        }
        { // modeled strings: real plucks into the fitted string
            for (int b : {P74, J69}) {
                auto m = note(b, Artic::Finger, 40, 110, sr, 4.5, {}, true), r = note(b, Artic::Finger, 40, 110, sr, 1.5);
                float d = db(rms(m, sr, 0.05, 1.0) / rms(r, sr, 0.05, 1.0)), sus = db(rms(m, sr, 4.0, 4.5) / rms(m, sr, 0.05, 0.3));
                CHECK(std::fabs(d) < 3, "modeled level vs recording %+.1f dB (bass %d)", d, b);
                CHECK(sus > -45 && sus < -10, "modeled sustain at 4 s %.1f dB (bass %d)", sus, b);
            }
            for (int midi = 28; midi <= 60; midi += 4) {
                float c = cents(pitchHz(note(P74, Artic::Finger, midi, 100, sr, 1.2, {}, true), sr, midiToHz(float(midi))), midiToHz(float(midi)));
                CHECK(std::fabs(c) < 5, "modeled pitch midi %d off %.1f cents", midi, c);
            }
            auto fi = note(P74, Artic::Finger, 40, 110, sr, 1, {}, true), mu = note(P74, Artic::Mute, 40, 110, sr, 1, {}, true);
            CHECK(db(rms(mu, sr, 0.4, 0.5) / rms(fi, sr, 0.4, 0.5)) < -20, "palm mute does not damp: %.1f dB", db(rms(mu, sr, 0.4, 0.5) / rms(fi, sr, 0.4, 0.5)));
            // open strings ring along: E2 fretted on the D string wakes the open low E (its 2nd partial), which rings on just after
            // the note is let go until the hands mute it; and a sympathetic string never swamps the note it rides on
            float sy;
            {
                Engine e; e.prepare(sr); e.setSampleBank(gBank); EngineSettings s; s.noise = 0; s.modeled = true; e.setSettings(s);
                e.noteOn(40, 110); auto on = render(e, sr, 1.0); e.noteOff(40); auto off = render(e, sr, 3.0);
                sy = db(tone(off, sr, 0.05, 0.15, 82.4) / tone(on, sr, 0.3, 0.6, 82.4));
                CHECK(db(rms(off, sr, 2.5, 3.0) / rms(on, sr, 0.1, 0.4)) < -70, "the hands do not mute the open strings after the note");
            }
            auto d3 = note(P74, Artic::Finger, 50, 110, sr, 3, {}, true);
            float hold = db(rms(d3, sr, 2.5, 3.0) / rms(d3, sr, 0.05, 0.3));
            CHECK(sy > -65 && sy < -15, "open E rings just after E2 is let go: %.1f dB", sy);
            CHECK(hold < -8, "sympathetic strings hold the note up: %.1f dB at 2.5 s", hold);
            auto st = note(P74Steel, Artic::Finger, 40, 110, sr, 1, {}, true), p = note(P74, Artic::Finger, 40, 110, sr, 1, {}, true);
            float zing = db(band(st, sr, 0.5, 3000, 6000) / band(p, sr, 0.5, 3000, 6000));
            CHECK(zing > 10, "modeled steels zing %.1f dB over the '74 P at 0.5 s", zing);
            std::printf("modeled: open E rings on %.1f dB after E2 is let go, steels %+.1f dB at 3-6 kHz\n", sy, zing);
        }
        { // peak level sane
            float pk = 0; for (Artic a : {Artic::Finger, Artic::Pick, Artic::Slap, Artic::Pop, Artic::Mute, Artic::Dead}) for (bool md : {false, true}) for (float v : note(P74, a, 28, 127, sr, 0.5, {}, md)) pk = std::max(pk, std::fabs(v));
            CHECK(pk > 0.1f && pk < 1.0f, "sampled peak %.2f", pk);
        }
    }
    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
