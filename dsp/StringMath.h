// String physics fitted to the recorded basses (tools/partials.py measures them).
//  - Stiffness: partial k sits at k*f0*sqrt(1+B*k^2), with B = 3.9e-9 * f0^2 (fretting shortens the string).
//  - Decay depends on the partial's frequency, hardly on the note: sigma(f) = base + a * f^0.9 (1/s, amplitude);
//    pooled over the recorded notes a = 0.0035 (t60 ~31 s at 100 Hz, 6 s at 600 Hz, 1.4 s at 3 kHz), within ~20% per band.
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>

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

} // namespace fdn
