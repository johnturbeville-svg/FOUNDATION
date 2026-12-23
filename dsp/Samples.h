// Recorded bass notes (CC0, Karoryfer Black And Blue Basses) for the hybrid engine.
// Plain data, no JUCE: the plugin and the tools fill a SampleBank, the voices read it.
#pragma once
#include "Models.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace fdn {

enum class SampleSet { Finger, Pick, Mute, Dead, Rel, PFinger, Upright, UClack, kCount }; // PFinger: a real P bass, fingers; Upright: a double bass, pizzicato; UClack: its string slapped on the fingerboard

struct Sample {
    std::vector<int16_t> pcm;  // mono, 44.1 kHz
    double rate = 44100;
    int root = 40, vlo = 1, vhi = 127, rr = 1;
    int loopStart = 0, loopEnd = 0; // loopEnd == 0: one-shot
    float decayDbPerSec = -6;
    float tuneCents = 0;            // how far the recording is from its root (real intonation); playback corrects it
    std::vector<float> exc;         // its pluck with the string taken out (StringMath.h), for the modeled strings
    float at(int i) const {
        if (loopEnd > loopStart && i >= loopEnd) i -= loopEnd - loopStart; // read across the loop seam
        return i >= 0 && i < int(pcm.size()) ? pcm[size_t(i)] * (1.0f / 32768) : 0.0f;
    }
};

struct SampleBank {
    std::vector<Sample> set[int(SampleSet::kCount)];

    bool empty() const { return set[0].empty(); }

    // Nearest recorded pitch, then the velocity layer (vel 1..127), then round robin.
    const Sample* find(SampleSet s, int midi, int vel, uint32_t rr) const {
        auto& v = set[int(s)];
        if (v.empty()) return nullptr;
        int best = 1 << 30;
        for (auto& x : v) best = std::min(best, std::abs(x.root - midi));
        const Sample* hit[8]; int n = 0;
        const Sample* nearestLayer = nullptr; int nd = 1 << 30;
        for (auto& x : v) {
            if (std::abs(x.root - midi) != best) continue;
            if (vel >= x.vlo && vel <= x.vhi) { if (n < 8) hit[n++] = &x; }
            int d = vel < x.vlo ? x.vlo - vel : vel - x.vhi;
            if (d < nd) { nd = d; nearestLayer = &x; }
        }
        return n ? hit[rr % uint32_t(n)] : nearestLayer;
    }

    // One manifest line: art lokey hikey root vlo vhi rr loopStart loopEnd decayDbPerSec tuneCents file
    static bool parseLine(const std::string& line, SampleSet& s, Sample& x, std::string& file) {
        if (line.empty() || line[0] == '#') return false;
        char art[16], fn[128]; int lo, hi;
        if (std::sscanf(line.c_str(), "%15s %d %d %d %d %d %d %d %d %f %f %127s", art, &lo, &hi, &x.root, &x.vlo, &x.vhi, &x.rr,
                        &x.loopStart, &x.loopEnd, &x.decayDbPerSec, &x.tuneCents, fn) != 12) return false;
        const std::string a = art;
        s = a == "finger" ? SampleSet::Finger : a == "pick" ? SampleSet::Pick : a == "mute" ? SampleSet::Mute
          : a == "dead" ? SampleSet::Dead : a == "rel" ? SampleSet::Rel : a == "pfinger" ? SampleSet::PFinger
          : a == "upright" ? SampleSet::Upright : a == "uclack" ? SampleSet::UClack : SampleSet::kCount;
        file = fn;
        return s != SampleSet::kCount;
    }
};

} // namespace fdn
