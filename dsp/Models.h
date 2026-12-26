// The basses and the fretboard: which string and fret plays each note.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace fdn {

constexpr float kPi = 3.14159265358979f;
inline float midiToHz(float m) { return 440.0f * std::pow(2.0f, (m - 69.0f) / 12.0f); }
inline float dbToGain(float db) { return std::pow(10.0f, db / 20.0f); }

enum class Artic { Finger, Pick, Slap, Mute, Dead, Pop }; // Pop is chosen by the engine inside Slap mode

struct BassModel {
    const char* name;
    int numStrings;
    int open[5];         // MIDI note of each open string, low to high
    float puNeck[5];     // neck pickup position per string, fraction of scale from the bridge
    float puBridge;      // bridge pickup position (J types); 0 = none
    bool bridgeOnly;     // J bridge solo
    float coilHz, coilQ; // pickup coil + cable resonance
    float t60;           // open low-E sustain in seconds (fundamental)
    float hfRatio;       // treble sustain relative to t60 (low = flatwound)
    float disp;          // string stiffness (inharmonicity)
    float hbGap = 0;     // humbucker: half the distance between its two coils; 0 = single coil
    float zingDb = 0;    // brand-new steels: attack sparkle, and the string model rings over the recording above 2 kHz
    bool pRecordings = false; // Finger and Slap play the real P-bass recordings
    bool upright = false;     // an acoustic double bass: every style plays its pizzicato recordings
};

// Measured on the upright's recordings: its higher notes die 2-3x faster than the decay law's hfRatio alone gives
// (hfRatio also sets how fast its recorded notes darken, so it stays as voiced).
inline constexpr float kUprightLoss = 2.5f;

enum Bass { P74, J69, JBridge, FlatP, Five, VrfxHH, P74Steel, Upright, kNumBasses };

inline const BassModel& model(int b) {
    // P bass: split coil, E/A half sits nearer the neck than the D/G half.
    static const BassModel m[kNumBasses] = {
        {"'74 P", 4, {28, 33, 38, 43, 0}, {0.192f, 0.192f, 0.168f, 0.168f, 0}, 0, false, 2700, 2.2f, 11.0f, 0.10f, 0.32f, 0, 0, true},
        {"'69 J", 4, {28, 33, 38, 43, 0}, {0.188f, 0.188f, 0.188f, 0.188f, 0}, 0.058f, false, 3900, 1.9f, 10.0f, 0.11f, 0.34f},
        {"J Bridge", 4, {28, 33, 38, 43, 0}, {0.188f, 0.188f, 0.188f, 0.188f, 0}, 0.058f, true, 4100, 1.9f, 10.0f, 0.11f, 0.34f},
        {"Flat P", 4, {28, 33, 38, 43, 0}, {0.192f, 0.192f, 0.168f, 0.168f, 0}, 0, false, 2300, 1.6f, 8.0f, 0.035f, 0.22f, 0, 0, true},
        {"5-String", 5, {23, 28, 33, 38, 43}, {0.19f, 0.19f, 0.19f, 0.19f, 0.19f}, 0.06f, false, 5200, 1.2f, 12.0f, 0.12f, 0.38f},
        // The VR.FX bass: Tele-style quilt-top body, two humbuckers (positions measured from the photo), roundwounds.
        {"VR.FX HH", 4, {28, 33, 38, 43, 0}, {0.19f, 0.19f, 0.19f, 0.19f, 0}, 0.092f, false, 2300, 2.6f, 12.0f, 0.10f, 0.33f, 0.0105f},
        // The '74 P freshly strung with new stainless roundwounds: stiffer, longer-ringing treble, crisp attack.
        {"'74 P Steels", 4, {28, 33, 38, 43, 0}, {0.192f, 0.192f, 0.168f, 0.168f, 0}, 0, false, 3000, 2.4f, 12.0f, 0.35f, 0.36f, 0, 5.0f, true},
        // A 1958 double bass, plucked: no pickup (a mic), steel-core strings that lose their treble fast and ring short.
        {"Upright", 4, {28, 33, 38, 43, 0}, {0.2f, 0.2f, 0.2f, 0.2f, 0}, 0, false, 4000, 0.7f, 6.0f, 0.05f, 0.20f, 0, 0, false, true},
    };
    return m[b < 0 || b >= kNumBasses ? 0 : b];
}

// How each bass colours the recordings (they are a neck-pickup 5-string for finger, a bridge-pickup bass for pick).
// pHighDb, pLpHz: the strings' treble and the tone-knob ceiling for the real P-bass recordings, which need no P-making EQ.
struct Voicing { float lowDb, peakHz, peakDb, peakQ, highDb, lpMul, pHighDb = 0, pLpHz = 9000, pBiteDb = 0; };
constexpr Voicing kVoicing[kNumBasses] = {
    {+1.5f, 750, +2.0f, 0.9f, -3.0f, 1.3f, 0, 9000},     // '74 P: low-mid punch, rolled-off top
    {+0.0f, 1200, +2.0f, 0.8f, +3.0f, 2.6f}, // '69 J: upper-mid growl, airy
    {-4.0f, 1400, +4.0f, 0.9f, +2.0f, 2.4f}, // J Bridge: thin and honky
    {+2.0f, 250, +2.0f, 0.8f, -8.0f, 1.3f, -9, 4000},    // Flat P: thump, no zing
    {+2.5f, 600, -1.5f, 0.7f, +3.0f, 3.0f},  // 5-String: modern, deep and bright
    {+2.0f, 300, +2.0f, 0.8f, -2.0f, 2.0f},  // VR.FX HH: fat humbucker
    {+1.5f, 750, +1.0f, 0.9f, +5.0f, 3.0f, +6, 10000, +3},  // '74 P Steels: same P punch, new-string bite (700 Hz-1 kHz) and sparkle
    {+0.0f, 1000, +0.0f, 0.7f, +0.0f, 4.0f},  // Upright: a mic'd acoustic, left as recorded
};

struct FretSettings {
    int position = 0;   // lowest fret of the 5-fret hand window
    int lowString = 0;  // in 5-string terms: 0=B 1=E 2=A 3=D 4=G
    int highString = 4;
    bool openStrings = false;
};
struct FretChoice { int string; int fret; };

// Index into the model's own strings for a 5-string-terms index (B maps to E on 4-strings).
inline int modelString(const BassModel& m, int s5) {
    int s = m.numStrings == 5 ? s5 : s5 - 1;
    return s < 0 ? 0 : (s >= m.numStrings ? m.numStrings - 1 : s);
}

// Picks the string a bass player would use: inside the hand window, free strings first, open if allowed.
// Notes nobody could reach inside the settings still play on the nearest string.
inline FretChoice chooseFret(int midi, const BassModel& m, const FretSettings& fs, uint32_t busyMask) {
    int lo = modelString(m, fs.lowString), hi = modelString(m, fs.highString);
    if (lo > hi) { int t = lo; lo = hi; hi = t; }
    FretChoice best{-1, 0};
    int bestCost = 1 << 30;
    for (int pass = 0; pass < 2 && best.string < 0; ++pass)
        for (int s = 0; s < m.numStrings; ++s) {
            if (pass == 0 && (s < lo || s > hi)) continue;
            int fret = midi - m.open[s];
            if (fret < 0 || fret > 24) continue;
            int cost = (fret == 0 && (fs.openStrings || fs.position == 0)) ? 0
                     : fret < fs.position ? fs.position - fret
                     : fret > fs.position + 4 ? fret - fs.position - 4 : 0;
            cost = cost * 4 + int((busyMask >> uint32_t(s)) & 1u) * 13 + (fret == 0 && fs.openStrings ? 0 : 1);
            if (cost < bestCost) { bestCost = cost; best = {s, fret}; }
        }
    if (best.string < 0) { // out of the bass's range: lowest or highest string, pitch still right
        int s = midi < m.open[0] ? 0 : m.numStrings - 1;
        best = {s, midi - m.open[s]};
    }
    return best;
}

} // namespace fdn
