// Renders demo riffs to WAV for every bass and articulation: render <outdir> [samples dir]
// With a samples dir the hybrid (recorded) engine plays; without it, the pure waveguide.
// One dry note, for measuring the model against a recording: render note <bass> <artic> <midi> <vel 1-127> <sec> <out.wav> [samples [modeled]]
// A third argument "modeled" renders the riffs with the modeled strings.
// A chromatic scale, dry, for auditing: render scale <bass> <artic> <vel> <lo> <hi> <sec per note> <out.wav> samples
#include "../dsp/Amp.h"
#include "../dsp/Riffs.h"
#include "../plugin/SampleLoader.h"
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

static int renderNote(int argc, char** argv) {
    if (argc < 8) { std::printf("render note <bass> <artic> <midi> <vel> <sec> <out.wav> [samples [modeled]]\n"); return 1; }
    std::unique_ptr<SampleBank> bank;
    if (argc > 8) bank = loadSampleBank(juce::File::getCurrentWorkingDirectory().getChildFile(argv[8]));
    const int sr = 48000;
    Engine e; e.prepare(sr); e.setSampleBank(bank.get());
    EngineSettings s; s.bass = std::atoi(argv[2]); s.artic = Artic(std::atoi(argv[3])); s.modeled = argc > 9; e.setSettings(s);
    std::vector<float> out(size_t(std::atof(argv[6]) * sr));
    e.noteOn(std::atoi(argv[4]), std::atoi(argv[5]));
    for (size_t pos = 0; pos < out.size(); pos += 256) e.render(&out[pos], int(std::min<size_t>(256, out.size() - pos)));
    writeWav(argv[7], out, sr);
    return 0;
}

static int renderScale(int argc, char** argv) {
    if (argc < 10) { std::printf("render scale <bass> <artic> <vel> <lo> <hi> <sec> <out.wav> samples [modeled]\n"); return 1; }
    auto bank = loadSampleBank(juce::File::getCurrentWorkingDirectory().getChildFile(argv[9]));
    const int sr = 48000, lo = std::atoi(argv[5]), hi = std::atoi(argv[6]);
    const size_t len = size_t(std::atof(argv[7]) * sr);
    Engine e; e.prepare(sr); e.setSampleBank(bank.get());
    EngineSettings s; s.bass = std::atoi(argv[2]); s.artic = Artic(std::atoi(argv[3])); s.modeled = argc > 10; e.setSettings(s);
    std::vector<float> out(len * size_t(hi - lo + 1));
    for (int n = lo; n <= hi; ++n) {
        float* o = &out[len * size_t(n - lo)];
        e.noteOn(n, std::atoi(argv[4]));
        for (size_t pos = 0; pos < len; pos += 256) {
            if (pos <= len * 3 / 4 && pos + 256 > len * 3 / 4) e.noteOff(n); // held for 3/4 of its slot, then released
            e.render(o + pos, int(std::min<size_t>(256, len - pos)));
        }
    }
    writeWav(argv[8], out, sr);
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "scale") return renderScale(argc, argv);
    if (argc > 1 && std::string(argv[1]) == "note") return renderNote(argc, argv);
    std::string dir = argc > 1 ? argv[1] : ".";
    std::unique_ptr<SampleBank> bank;
    if (argc > 2) {
        bank = loadSampleBank(juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]));
        std::printf(bank ? "hybrid: samples loaded\n" : "samples not found: waveguide only\n");
    }
    const int sr = 48000;
    const char* artName[] = {"finger", "pick", "slap", "mute"};
    Artic arts[] = {Artic::Finger, Artic::Pick, Artic::Slap, Artic::Mute};
    for (int b = 0; b < kNumBasses; ++b)
        for (int a = 0; a < 4; ++a) {
            Engine e; e.prepare(sr); e.setSampleBank(bank.get()); Amp amp; amp.prepare(sr);
            EngineSettings s; s.bass = b; s.artic = arts[a]; s.fret.position = a == 2 ? 0 : 3; s.modeled = argc > 3; e.setSettings(s);
            AmpSettings as; as.comp = 0.35f; amp.set(as);
            RiffPlayer p; p.start(a == 2 ? slapRiff() : grooveRiff(), sr);
            std::vector<float> out(size_t((p.lengthSec(sr) + 1.0) * sr));
            for (size_t pos = 0; pos < out.size(); pos += 256) {
                int n = int(std::min<size_t>(256, out.size() - pos));
                p.render(e, &out[pos], n); amp.process(&out[pos], n);
            }
            std::string name = std::string(model(b).name);
            for (auto& c : name) if (c == ' ' || c == '\'') c = '_';
            writeWav(dir + "/" + std::to_string(b + 1) + "_" + name + "_" + artName[a] + ".wav", out, sr);
        }
    return 0;
}
