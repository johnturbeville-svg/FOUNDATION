// Renders demo riffs to WAV for every bass and articulation: render <outdir>
#include "../dsp/Amp.h"
#include "../dsp/Engine.h"
#include <cstdio>
#include <string>
#include <vector>

using namespace fdn;

static void writeWav(const std::string& path, const std::vector<float>& x, int sr) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) { std::perror(path.c_str()); return; }
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    uint32_t bytes = uint32_t(x.size() * 2);
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(1); u32(sr); u32(sr * 2); u16(2); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (float v : x) { int16_t s = int16_t(std::max(-1.0f, std::min(1.0f, v)) * 32767); std::fwrite(&s, 2, 1, f); }
    std::fclose(f);
}

struct Ev { double beat, len; int midi, vel; };

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : ".";
    const int sr = 48000; const double bpm = 96, spb = 60.0 / bpm;
    // Finger/pick/mute riff: root-fifth-octave groove in A, ends on a long open E to show sustain.
    std::vector<Ev> groove = {{0, .45, 33, 105}, {.5, .45, 33, 70}, {1, .45, 40, 95}, {1.5, .45, 45, 90}, {2, .9, 43, 100},
                              {3, .45, 40, 80}, {3.5, .45, 38, 85}, {4, .45, 36, 100}, {4.5, .45, 36, 65}, {5, .45, 43, 95},
                              {5.5, .45, 48, 90}, {6, .9, 47, 100}, {7, .45, 45, 80}, {7.5, .45, 43, 85}, {8, 6, 28, 110}};
    // Slap riff: octaves with ghost notes (velocity <= 20), pops on the high strings.
    std::vector<Ev> slap = {{0, .2, 28, 115}, {.25, .1, 28, 15}, {.5, .2, 40, 110}, {.75, .2, 28, 100}, {1, .1, 28, 15},
                            {1.25, .2, 40, 120}, {1.5, .2, 31, 105}, {1.75, .2, 43, 115}, {2, .2, 33, 115}, {2.25, .1, 33, 15},
                            {2.5, .2, 45, 115}, {2.75, .2, 33, 100}, {3, .2, 35, 105}, {3.25, .2, 47, 120}, {3.5, .2, 36, 110},
                            {3.75, .2, 48, 120}, {4, 3, 28, 120}};
    const char* artName[] = {"finger", "pick", "slap", "mute"};
    Artic arts[] = {Artic::Finger, Artic::Pick, Artic::Slap, Artic::Mute};
    for (int b = 0; b < kNumBasses; ++b)
        for (int a = 0; a < 4; ++a) {
            Engine e; e.prepare(sr); Amp amp; amp.prepare(sr);
            EngineSettings s; s.bass = b; s.artic = arts[a]; s.fret.position = a == 2 ? 0 : 3; e.setSettings(s);
            AmpSettings as; as.comp = 0.35f; amp.set(as);
            auto& riff = a == 2 ? slap : groove;
            double end = (riff.back().beat + riff.back().len) * spb + 1.0;
            std::vector<float> out(size_t(end * sr));
            struct M { size_t t; int midi, vel; bool on; };
            std::vector<M> ms;
            for (auto& ev : riff) { ms.push_back({size_t(ev.beat * spb * sr), ev.midi, ev.vel, true}); ms.push_back({size_t((ev.beat + ev.len) * spb * sr), ev.midi, 0, false}); }
            std::sort(ms.begin(), ms.end(), [](const M& x, const M& y) { return x.t != y.t ? x.t < y.t : !x.on; });
            size_t pos = 0; size_t k = 0;
            while (pos < out.size()) {
                size_t next = k < ms.size() ? std::min(ms[k].t, out.size()) : out.size();
                if (next > pos) { e.render(&out[pos], int(next - pos)); amp.process(&out[pos], int(next - pos)); pos = next; }
                while (k < ms.size() && ms[k].t <= pos) { ms[k].on ? e.noteOn(ms[k].midi, ms[k].vel) : e.noteOff(ms[k].midi); ++k; }
            }
            std::string name = std::string(model(b).name);
            for (auto& c : name) if (c == ' ' || c == '\'') c = '_';
            writeWav(dir + "/" + std::to_string(b + 1) + "_" + name + "_" + artName[a] + ".wav", out, sr);
        }
    return 0;
}
