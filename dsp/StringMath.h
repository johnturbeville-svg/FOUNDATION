// String physics fitted to the recorded basses (tools/partials.py measures them).
//  - Stiffness: partial k sits at k*f0*sqrt(1+B*k^2), with B = 3.9e-9 * f0^2 (fretting shortens the string).
//  - Decay depends on the partial's frequency, hardly on the note: sigma(f) = base + a * f^0.9 (1/s, amplitude);
//    pooled over the recorded notes a = 0.0035 on the real P bass (t60 ~31 s at 100 Hz, 6 s at 600 Hz, 1.4 s at 3 kHz),
//    0.0045 on the Black And Blue basses; within ~20% per band.
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <vector>

namespace fdn {

// Coefficient of the 4 identical first-order allpasses that give the measured stiffness (m scales B).
// Closed-form fit of the per-note least-squares design (partials to 2.5 kHz, weighted 1/k): within 1.7 cents rms,
// valid for f0 41-280 Hz, 44.1-192 kHz, m 0.5-2.
inline float dispersionCoef(double f0, double sr, double m) {
    double x = std::clamp(std::log2(f0 / 41.2), -0.5, 3.6), y = std::log2(sr / 48000.0), z = std::log2(std::clamp(m, 0.3, 3.0));
    double u = -2.09164 + 0.20989 * x - 0.68463 * y - 0.27013 * z + 0.01225 * x * x - 0.00349 * y * y - 0.00611 * z * z
             + 0.00295 * x * y + 0.00951 * x * z - 0.00305 * y * z;
    return float(std::tanh(u / 2));
}

// Loop loss: a gain and three first-order high shelves, solved by linear least squares so that every partial
// up to 8 kHz decays at the measured rate (a one-pole lowpass misses by up to 86%; this stays within ~10%).
struct LossFilter {
    struct Shelf { float b0 = 1, b1 = 0, a1 = 0, z = 0; };
    float g = 1;
    Shelf s[3];
    float process(float x) {
        x *= g;
        for (auto& f : s) { float y = f.b0 * x + f.z; f.z = f.b1 * x - f.a1 * y; x = y; }
        return x;
    }
    void reset() { for (auto& f : s) f.z = 0; }

    static void shelf(Shelf& f, double fc, double sr, double gainDb) { // bilinear first-order high shelf, DC gain 1
        double K = std::tan(3.14159265358979 * std::min(fc, 0.45 * sr) / sr), A = std::pow(10.0, gainDb / 20);
        f.b0 = float((A + K) / (1 + K)); f.b1 = float((K - A) / (1 + K)); f.a1 = float((K - 1) / (1 + K));
    }
    static std::complex<double> resp(const Shelf& f, double w) {
        std::complex<double> z1 = std::polar(1.0, -w);
        return (double(f.b0) + double(f.b1) * z1) / (1.0 + double(f.a1) * z1);
    }
    std::complex<double> response(double w) const { return double(g) * resp(s[0], w) * resp(s[1], w) * resp(s[2], w); }

    // Partials decay at sigma(f) = base + a * f^p (amplitude, 1/s).
    void design(double f0, double sr, double base, double a, double p = 0.9) {
        constexpr int N = 16; constexpr double kPiD = 3.14159265358979;
        const double fTop = std::min(8000.0, 0.45 * sr);
        double fc[3], fr[N], tgt[N], wt[N], S[3][N];
        for (int i = 0; i < 3; ++i) fc[i] = f0 * std::pow(fTop / f0, (i + 0.5) / 3);
        for (int n = 0; n < N; ++n) {
            fr[n] = f0 * std::pow(fTop / f0, double(n) / (N - 1));
            tgt[n] = -8.6859 * (base + a * std::pow(fr[n], p)) / f0; // dB per trip round the loop
            wt[n] = n == 0 ? 4.0 : 1.0 / std::sqrt(fr[n] / f0); // the fundamental's decay matters most
        }
        for (int i = 0; i < 3; ++i) { // shape of a -1 dB shelf, per unit gain
            Shelf t; shelf(t, fc[i], sr, -1);
            for (int n = 0; n < N; ++n) S[i][n] = -20 * std::log10(std::abs(resp(t, 2 * kPiD * fr[n] / sr)));
        }
        double x[4] = {tgt[0], 0, 0, 0}; // gain dB, shelf dBs
        for (int it = 0; it < 3; ++it) { // Gauss-Newton: the shelves are nearly linear in dB at these small gains
            g = float(std::pow(10.0, x[0] / 20));
            for (int i = 0; i < 3; ++i) shelf(s[i], fc[i], sr, x[i + 1]);
            double M[4][5] = {};
            for (int n = 0; n < N; ++n) {
                double r = tgt[n] - 20 * std::log10(std::abs(response(2 * kPiD * fr[n] / sr)));
                double J[4] = {1, S[0][n], S[1][n], S[2][n]};
                for (int a = 0; a < 4; ++a) { for (int b = 0; b < 4; ++b) M[a][b] += wt[n] * J[a] * J[b]; M[a][4] += wt[n] * J[a] * r; }
            }
            for (int a = 0; a < 4; ++a) M[a][a] += 1e-9;
            for (int c = 0; c < 4; ++c) // Gauss-Jordan, 4x4
                for (int r = 0; r < 4; ++r) if (r != c) { double q = M[r][c] / M[c][c]; for (int k = c; k < 5; ++k) M[r][k] -= q * M[c][k]; }
            for (int a = 0; a < 4; ++a) x[a] += M[a][4] / M[a][a];
        }
        for (int i = 0; i < 3; ++i) shelf(s[i], fc[i], sr, x[i + 1]);
        double top = -1e9; // never gain round the loop, at any frequency
        for (int n = 0; n <= 64; ++n) top = std::max(top, 20 * std::log10(std::abs(double(std::pow(10.0, x[0] / 20)) * resp(s[0], kPiD * n / 64) * resp(s[1], kPiD * n / 64) * resp(s[2], kPiD * n / 64))));
        g = float(std::pow(10.0, (x[0] - std::max(0.0, top + 1e-4)) / 20));
    }
};

// One plane of a vibrating string: delay line, the measured loss, the measured stiffness.
struct StringPlane {
    static constexpr int kLen = 8192, kAp = 4; // > one period of B0 at 192 kHz with 2 semitones of bend
    std::vector<float> buf; float ap[kAp][2] = {};
    LossFilter loss;
    float delay = 100, apC = 0;
    void alloc() { buf.assign(kLen, 0.0f); }
    void reset() { std::fill(buf.begin(), buf.end(), 0.0f); std::memset(ap, 0, sizeof ap); loss.reset(); }
    float read(int w, float glide) { // the string's return, read with 3rd-order Lagrange interpolation
        float D = delay * glide, fl = std::floor(D), f = D - fl + 1; int i = int(fl) - 1;
        float h0 = -(f - 1) * (f - 2) * (f - 3) / 6, h1 = f * (f - 2) * (f - 3) / 2, h2 = -f * (f - 1) * (f - 3) / 2, h3 = f * (f - 1) * (f - 2) / 6;
        auto at = [&](int d) { return buf[size_t((w - d) & (kLen - 1))]; };
        float y = loss.process(h0 * at(i) + h1 * at(i + 1) + h2 * at(i + 2) + h3 * at(i + 3));
        for (auto& a : ap) { float o = apC * y + a[0] - apC * a[1]; a[0] = y; a[1] = o; y = o; }
        return y;
    }
    void tune(double f, double sr, double base, double sigA, float c) { // loop length = period minus the filters' phase delay
        loss.design(f, sr, base, sigA); apC = c;
        double w0 = 2 * 3.14159265358979 * f / sr;
        std::complex<double> z1 = std::polar(1.0, -w0);
        std::complex<double> H = loss.response(w0) * std::pow((double(c) + z1) / (1.0 + double(c) * z1), kAp);
        delay = float(std::clamp(sr / f + std::arg(H) / w0, 2.0, kLen - 8.0));
    }
};

// Commuted synthesis: run a recorded note through the inverse of its own (fitted) string loop, x = (1 - F z^-D) r.
// What is left is the pluck itself, already coloured by that bass's pickup and electronics. Played into the loop it
// gives back the recording's attack exactly; after that the fitted physics carries the note. Kept for 3 periods
// (at least 45 ms), then faded.
inline std::vector<float> extractExcitation(const int16_t* pcm, size_t n, double rate, double f0, double sigA) {
    StringPlane pl; pl.alloc();
    pl.tune(f0, rate, 0.21, sigA, dispersionCoef(f0, rate, 1.0)); // the recordings' own measured string
    size_t len = std::min(n, size_t(std::max(0.045, 3.0 / f0) * rate));
    std::vector<float> x(len);
    for (size_t i = 0; i < len; ++i) {
        float r = pcm[i] * (1.0f / 32768), y = pl.read(int(i), 1.0f);
        pl.buf[i & (StringPlane::kLen - 1)] = r;
        x[i] = r - y;
    }
    size_t fade = len * 3 / 10;
    for (size_t i = 0; i < fade; ++i) x[len - 1 - i] *= 0.5f - 0.5f * std::cos(3.14159265f * float(i) / float(fade));
    return x;
}

// How far the string swings once the pluck has let go, as a displacement (seconds): the level of the 0.15 s after the
// excitation (extractExcitation's length) over 2 pi f0, i.e. what a pure fundamental that loud would swing. Signed by the
// side the string goes furthest to (its signal DC-blocked and integrated, as the voice does): slaps and pops send it
// furthest into the frets (Voice).
inline float stringSwing(const int16_t* pcm, size_t n, double rate, double f0) {
    size_t a = size_t(std::max(0.045, 3.0 / f0) * rate), b = std::min(n, a + size_t(0.15 * rate));
    double v = 0, leak = std::exp(-2 * 3.14159265358979 * 12.0 / rate), hi = 0, lo = 0, e = 0, hp = 0, x0 = 0;
    for (size_t i = 0; i < b; ++i) {
        double x = pcm[i] * (1.0 / 32768); hp = leak * (hp + x - x0); x0 = x;
        v = v * leak + hp / rate;
        if (i >= a) { e += x * x; hi = std::max(hi, v); lo = std::min(lo, v); }
    }
    double swing = std::sqrt(e / double(std::max<size_t>(1, b - a))) / (2 * 3.14159265358979 * f0);
    return float(-lo > hi ? -swing : swing);
}

} // namespace fdn
