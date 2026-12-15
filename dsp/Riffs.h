// Demo riffs: used by the Preview button and the demo renderer.
#pragma once
#include "Engine.h"
#include <vector>

namespace fdn {

struct RiffNote { double beat, len; int midi, vel; };

// Finger/pick/mute: root-fifth-octave groove in A, ends on a long open E to show sustain.
inline const std::vector<RiffNote>& grooveRiff() {
    static const std::vector<RiffNote> r = {{0, .45, 33, 105}, {.5, .45, 33, 70}, {1, .45, 40, 95}, {1.5, .45, 45, 90}, {2, .9, 43, 100},
        {3, .45, 40, 80}, {3.5, .45, 38, 85}, {4, .45, 36, 100}, {4.5, .45, 36, 65}, {5, .45, 43, 95},
        {5.5, .45, 48, 90}, {6, .9, 47, 100}, {7, .45, 45, 80}, {7.5, .45, 43, 85}, {8, 6, 28, 110}};
    return r;
}
// Slap: octaves with ghost notes (velocity <= 20), pops on the high strings.
inline const std::vector<RiffNote>& slapRiff() {
    static const std::vector<RiffNote> r = {{0, .2, 28, 115}, {.25, .1, 28, 15}, {.5, .2, 40, 110}, {.75, .2, 28, 100}, {1, .1, 28, 15},
        {1.25, .2, 40, 120}, {1.5, .2, 31, 105}, {1.75, .2, 43, 115}, {2, .2, 33, 115}, {2.25, .1, 33, 15},
        {2.5, .2, 45, 115}, {2.75, .2, 33, 100}, {3, .2, 35, 105}, {3.25, .2, 47, 120}, {3.5, .2, 36, 110},
        {3.75, .2, 48, 120}, {4, 3, 28, 120}};
    return r;
}

// Plays a riff into an engine, sample-accurately, once. Audio thread only.
class RiffPlayer {
public:
    RiffPlayer() { ev.reserve(256); } // no allocation on the audio thread
    void start(const std::vector<RiffNote>& r, double sampleRate, double bpm = 96) {
        ev.clear();
        double spb = 60.0 / bpm * sampleRate;
        for (auto& n : r) { ev.push_back({uint64_t(n.beat * spb), n.midi, n.vel}); ev.push_back({uint64_t((n.beat + n.len) * spb), n.midi, 0}); }
        std::stable_sort(ev.begin(), ev.end(), [](const E& a, const E& b) { return a.t != b.t ? a.t < b.t : a.vel == 0 && b.vel != 0; });
        t = 0; k = 0; playing = true;
    }
    void stop(Engine& e) { if (playing) for (size_t i = 0; i < ev.size(); ++i) if (ev[i].vel == 0) e.noteOff(ev[i].midi); playing = false; }
    bool isPlaying() const { return playing; }
    double lengthSec(double sampleRate) const { return ev.empty() ? 0 : ev.back().t / sampleRate; }

    // Renders n samples of the engine, firing riff events on time.
    void render(Engine& e, float* out, int n) {
        int pos = 0;
        while (pos < n) {
            int run = n - pos;
            if (playing && k < ev.size()) run = int(std::min<uint64_t>(uint64_t(run), ev[k].t - t));
            if (run > 0) { e.render(out + pos, run); pos += run; t += uint64_t(run); }
            while (playing && k < ev.size() && ev[k].t <= t) { ev[k].vel ? e.noteOn(ev[k].midi, ev[k].vel) : e.noteOff(ev[k].midi); ++k; }
            if (playing && k >= ev.size()) playing = false;
        }
    }

private:
    struct E { uint64_t t; int midi, vel; };
    std::vector<E> ev;
    uint64_t t = 0; size_t k = 0;
    bool playing = false;
};

} // namespace fdn
