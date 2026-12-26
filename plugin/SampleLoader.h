// Loads samples/manifest.txt + FLAC files into a SampleBank (JUCE decodes the FLAC).
#pragma once
#include "../dsp/Models.h"
#include "../dsp/Samples.h"
#include "../dsp/StringMath.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <mutex>

namespace fdn {

// Where the pack lives: inside the VST3 bundle (Contents/Resources/samples), next to the
// Standalone exe, or in a samples folder above the executable (dev builds).
inline juce::File findSampleDir() {
    auto exe = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    for (auto d = exe.getParentDirectory(); d.exists() && !d.isRoot(); d = d.getParentDirectory()) {
        for (auto c : {d.getChildFile("Resources/samples"), d.getChildFile("samples")})
            if (c.getChildFile("manifest.txt").existsAsFile()) return c;
    }
    return {};
}

inline std::unique_ptr<SampleBank> loadSampleBank(const juce::File& dir, const std::atomic<bool>* cancel = nullptr) {
    auto bank = std::make_unique<SampleBank>();
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    juce::StringArray lines;
    dir.getChildFile("manifest.txt").readLines(lines);
    for (auto& l : lines) {
        if (cancel && cancel->load()) return nullptr;
        SampleSet s; Sample x; std::string file;
        if (!SampleBank::parseLine(l.toStdString(), s, x, file)) continue;
        std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(dir.getChildFile(file)));
        if (!r || r->lengthInSamples <= 0) continue;
        juce::AudioBuffer<float> buf(1, int(r->lengthInSamples));
        r->read(&buf, 0, buf.getNumSamples(), 0, true, false);
        x.rate = r->sampleRate;
        x.pcm.resize(size_t(buf.getNumSamples()));
        auto* p = buf.getReadPointer(0);
        for (size_t i = 0; i < x.pcm.size(); ++i) x.pcm[i] = int16_t(juce::jlimit(-32767, 32767, juce::roundToInt(p[i] * 32768.0f)));
        if (s != SampleSet::Rel && s != SampleSet::UClack) // noises, no string in them
            x.exc = extractExcitation(x.pcm.data(), x.pcm.size(), x.rate, 440.0 * std::pow(2.0, (x.root + x.tuneCents * 0.01 - 69) / 12),
                                       s == SampleSet::PFinger ? 0.0035 : s == SampleSet::Upright ? 0.0045 * (0.10 / model(Upright).hfRatio) * kUprightLoss : 0.0045); // each set's measured string
        bank->set[int(s)].push_back(std::move(x));
    }
    return bank->empty() ? nullptr : std::move(bank);
}

// One copy of the recordings (~120 MB) shared by every FOUNDATION instance in the session.
inline std::shared_ptr<const SampleBank> sharedSampleBank(const std::atomic<bool>* cancel) {
    static std::mutex m;
    static std::weak_ptr<const SampleBank> cache;
    std::lock_guard<std::mutex> lock(m);
    if (auto b = cache.lock()) return b;
    auto dir = findSampleDir();
    if (!dir.exists()) return nullptr;
    std::shared_ptr<const SampleBank> b = loadSampleBank(dir, cancel);
    cache = b;
    return b;
}

} // namespace fdn
