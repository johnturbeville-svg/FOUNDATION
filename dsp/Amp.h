// Bass amp: drive (anti-aliased), 4-band EQ, compressor, output level. Mono.
#pragma once
#include "Voice.h"

namespace fdn {

struct AmpSettings {
    bool on = true;
    float driveDb = 0, lowDb = 0, lowMidDb = 0, hiMidDb = 0, highDb = 0, comp = 0.3f, outDb = 0;
};

class Amp {
public:
    void prepare(double sampleRate) { sr = sampleRate; x1 = 0; F1 = logcosh(kBias); env = 0; changed = true; for (auto& b : eq) b.reset(); }
    void set(const AmpSettings& s) {
        changed = changed || s.lowDb != st.lowDb || s.lowMidDb != st.lowMidDb || s.hiMidDb != st.hiMidDb || s.highDb != st.highDb;
        st = s;
    }
    void process(float* x, int n) {
        if (changed) {
            changed = false;
            eq[0].set(3, sr, 80, 0.707, st.lowDb);
            eq[1].set(2, sr, 400, 0.9, st.lowMidDb);
            eq[2].set(2, sr, 1600, 0.9, st.hiMidDb);
            eq[3].set(4, sr, 5000, 0.707, st.highDb);
        }
        float outG = dbToGain(st.outDb);
        if (!st.on) { for (int i = 0; i < n; ++i) x[i] *= outG; return; }
        float drive = dbToGain(st.driveDb), makeup = 1.0f / std::tanh(drive) * std::tanh(1.0f);
        float atk = std::exp(-1.0f / float(0.003 * sr)), rel = std::exp(-1.0f / float(0.120 * sr));
        float thr = dbToGain(-6.0f - 24.0f * st.comp), ratio = 1 + 5 * st.comp, cmake = std::pow(1 / thr, (1 - 1 / ratio) * 0.35f);
        for (int i = 0; i < n; ++i) {
            float y = x[i];
            if (st.driveDb > 0.01f) y = adaaTanh(y * drive) * makeup;
            for (auto& b : eq) y = b.process(y);
            if (st.comp > 0.001f) {
                float a = std::fabs(y);
                env = a > env ? atk * env + (1 - atk) * a : rel * env + (1 - rel) * a;
                float g = env > thr ? std::pow(env / thr, 1 / ratio - 1) : 1.0f;
                y *= g * cmake;
            }
            x[i] = y * outG;
        }
    }

private:
    static constexpr float kBias = 0.2f; // asymmetry: even harmonics like a tube preamp
    double sr = 48000;
    AmpSettings st;
    Biquad eq[4];
    bool changed = true;
    float x1 = 0, F1 = 0, env = 0;
    static float logcosh(float v) { float a = std::fabs(v); return a + std::log1p(std::exp(-2 * a)) - 0.69314718f; }
    // First-order antiderivative anti-aliasing of tanh(x + bias) - tanh(bias).
    float adaaTanh(float x) {
        float F = logcosh(x + kBias), d = x - x1, y;
        y = std::fabs(d) > 1e-4f ? (F - F1) / d : std::tanh(0.5f * (x + x1) + kBias);
        x1 = x; F1 = F;
        return y - std::tanh(kBias);
    }
};

} // namespace fdn
