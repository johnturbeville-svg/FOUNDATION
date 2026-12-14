# FOUNDATION Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A VST3 electric-bass instrument, FOUNDATION, with five physically modelled basses and Pick / Finger / Slap-Pop / Mute articulations.

**Architecture:** A framework-free C++17 DSP library (`dsp/`) holds the string model, exciters, pickups, fretboard logic, voice engine and amp; it is unit-tested offline. A thin JUCE layer (`plugin/`) exposes parameters, presets and the UI. GitHub Actions builds a Windows x64 VST3.

**Tech Stack:** C++17, CMake ≥ 3.22, JUCE 8 (FetchContent, tag `8.0.4`), doctest for tests, GitHub Actions (windows-latest, ubuntu-latest).

**Spec:** `docs/superpowers/specs/2026-12-14-foundation-design.md`

## Global Constraints

- Product name `FOUNDATION`, company `VR.FX`, plugin code `Fndn`, manufacturer code `Vrfx`. Wordmark `VR.FX` with a real period.
- Formats: VST3 + Standalone. Windows x64 is the shipping target; Linux builds for tests.
- Audio thread: no allocation, no locks, no I/O in `process`. All buffers sized in `prepare(sampleRate, maxBlock)`.
- Sample rates 44.1–192 kHz; any block size 1..8192.
- Default key switches: C0 (MIDI 24) Finger, C#0 (25) Pick, D0 (26) Slap/Pop, D#0 (27) Mute. Playable range E1 (28) / B0 (23 on 5-string) up to G4 (67) + fret 24.
- Parameter changes are smoothed (≥ 20 ms) — no zipper noise.
- UI text ≥ 14 px, labels 15–18 px bold, contrast ≥ 4.5:1.

## Review Focus

1. **Same note repeated fast on one string** → no click; old note damps over ~5 ms. Test in Task 6.
2. **Note outside the allowed string range / position** → still sounds (nearest playable string/fret), never silent. Test in Task 5.
3. **Sample-rate change mid-session (44.1 → 96 k)** → same pitch, same decay time. Test in Task 2.
4. **All notes off / transport stop / sustain pedal (CC64)** → notes release; pedal holds them. Test in Task 6.
5. **Save, close, reopen project** → every parameter and selected bass restored. Test in Task 8.

---

### Task 1: Project scaffold and CI

**Files:** Create `CMakeLists.txt`, `dsp/CMakeLists.txt`, `dsp/include/foundation/Common.h`, `tests/CMakeLists.txt`, `tests/test_main.cpp`, `.github/workflows/build.yml`, `.gitignore`, `README.md`.

**Interfaces — Produces:** CMake targets `foundation_dsp` (static lib), `foundation_tests` (doctest exe), `Foundation_VST3`, `Foundation_Standalone`. `Common.h`: `constexpr float kTwoPi`, `inline float dbToGain(float)`, `inline float midiToHz(float)`, `class SmoothedValue { void reset(double sr, double rampSec); void setTarget(float); float next(); }`.

- [ ] Step 1: test `midiToHz(33) ≈ 55.0`, `dbToGain(-6) ≈ 0.501`, SmoothedValue reaches target after ramp.
- [ ] Step 2: configure + build + `ctest` → PASS on Linux.
- [ ] Step 3: workflow builds tests (ubuntu) and VST3 (windows, Release), uploads `FOUNDATION.vst3` artifact.
- [ ] Step 4: commit.

### Task 2: String waveguide

**Files:** Create `dsp/include/foundation/StringModel.h`, `dsp/src/StringModel.cpp`, `tests/test_string.cpp`.

**Interfaces — Produces:** `struct StringParams { float freqHz; float decayLowSec; float decayHighSec; float inharmonicity; float brightness; };` `class StringModel { void prepare(double sr); void setParams(const StringParams&); void excite(const float* shape, int len, float pos); void damp(float seconds); float process(); float velocityAt(float pos) const; }`.

Approach: delay line with Lagrange-3 fractional delay, one-pole loss filter tuned from `decayLowSec`/`decayHighSec`, 2–4 allpass dispersion stages for inharmonicity, allpass tuning correction so total loop delay = sr/f.

- [ ] Test `pitch_accurate`: render 2 s at E1, A1, D2, G2, G3, G4; autocorrelation pitch within ±3 cents.
- [ ] Test `sustain`: decayLowSec = 8 → level at 4 s within -18..-30 dB of peak.
- [ ] Test `samplerate_independent`: same params at 44.1 k and 96 k give pitch ±3 cents and 4 s level ±2 dB.
- [ ] Test `bounded`: 10 s render, no NaN/Inf, |y| < 4.
- [ ] Implement, run, commit.

### Task 3: Exciters (articulations)

**Files:** Create `dsp/include/foundation/Exciter.h`, `dsp/src/Exciter.cpp`, `tests/test_exciter.cpp`.

**Interfaces — Produces:** `enum class Articulation { Finger, Pick, Slap, Pop, Mute };` `struct Excitation { std::array<float,512> shape; int length; float position; float extraDampSec; float noiseGain; };` `Excitation makeExcitation(Articulation, float velocity01, float stringFreq, uint32_t seed);`

Approach: Finger = soft raised-cosine pluck at 0.25 of string length from bridge, wide; Pick = narrow triangle + short click noise at 0.12; Slap = thumb impulse near neck end (0.45), fret-slap buzz noise burst; Pop = steep pull, narrow, 0.15, high-velocity snap; Mute = finger shape with extraDampSec 0.35 and highs cut. Seed adds ±5 % variation (round-robin feel).

- [ ] Test `brightness_order`: spectral centroid of 1 s string render: Mute < Finger < Pick < Pop.
- [ ] Test `mute_short`: Mute is < -40 dB by 0.8 s at A1.
- [ ] Test `velocity_brightens`: Finger centroid at vel 1.0 > vel 0.3.
- [ ] Test `seed_variation`: seeds 1 and 2 differ, both within 1 dB peak.
- [ ] Implement, run, commit.

### Task 4: Pickups and the five basses

**Files:** Create `dsp/include/foundation/Pickup.h`, `dsp/include/foundation/BassModels.h`, `dsp/src/BassModels.cpp`, `tests/test_models.cpp`.

**Interfaces — Produces:** `class Pickup { void prepare(double sr); void configure(float posFromBridge, float resonanceHz, float q, float drive); float process(float displacementAtPos); }` — position comb taken by reading the waveguide at `posFromBridge`; resonant 2-pole low-pass for coil + mild tanh. `enum class BassId { P74, J69, JBridge, FlatP, FiveString };` `struct BassModel { const char* name; int numStrings; float openMidi[5]; StringParams base; float pickupPos[2]; float pickupRes[2]; float defaultBlend; float stringGauge[5]; };` `const BassModel& getBassModel(BassId);`

Values: P74 pickup 0.17 (scale-normalised), res 2.6 kHz; J69 neck 0.17 / bridge 0.08, res 3.2 kHz; JBridge blend 1.0 bridge; FlatP res 2.2 kHz, decayHigh ×0.35; FiveString openMidi {23,28,33,38,43}, J-style.

- [ ] Test `jbridge_brighter`: centroid JBridge > J69 > P74 (Finger, A1).
- [ ] Test `flat_highs_die`: FlatP 2–4 kHz band at 1 s ≥ 6 dB below P74.
- [ ] Test `five_string_low_b`: FiveString plays MIDI 23 within ±3 cents.
- [ ] Implement, run, commit.

### Task 5: Fretboard mapper

**Files:** Create `dsp/include/foundation/Fretboard.h`, `dsp/src/Fretboard.cpp`, `tests/test_fretboard.cpp`.

**Interfaces — Produces:** `struct FretSettings { int position; int lowString; int highString; bool openStrings; };` `struct FretChoice { int string; int fret; };` `FretChoice chooseFret(int midi, const BassModel&, const FretSettings&, uint32_t busyMask);` Strings indexed low→high from 0.

Rule: candidates = allowed strings where 0 ≤ fret ≤ 24; prefer fret in [position, position+4]; if `openStrings` and fret 0 available, prefer it; prefer non-busy strings; tie → lower string at higher position darker (i.e. closest to position). If no allowed candidate, fall back to any string, then clamp to nearest playable.

- [ ] Test: position 0, E–G, MIDI 40 (E2) → string 2 (D) fret 2 (within 0..4). Position 5 → string 1 (A) fret 7. Position 10 → string 0 (E) fret 12.
- [ ] Test `open_strings`: openStrings + position 10, MIDI 28 → string 0 fret 0.
- [ ] Test `busy_avoid`: E2 at position 5 with string 1 busy → string 0 fret 12 or string 2 fret 2 (not string 1).
- [ ] Test `out_of_range_still_plays` (Review Focus 2): MIDI 90 → a valid choice, fret ≤ 24 on highest string or nearest.
- [ ] Implement, run, commit.

### Task 6: Voice engine

**Files:** Create `dsp/include/foundation/Engine.h`, `dsp/src/Engine.cpp`, `dsp/src/Noises.cpp`, `tests/test_engine.cpp`.

**Interfaces — Produces:** `struct EngineSettings { BassId bass; Articulation artic; bool autoSlapPop; FretSettings fret; int velLo, velHi; float noiseAmt; float pickupBlend; float tone; float releaseSec; };` `class Engine { void prepare(double sr, int maxBlock); void setSettings(const EngineSettings&); void noteOn(int midi, int vel); void noteOff(int midi); void sustainPedal(bool); void allNotesOff(); void render(float* left, float* right, int n); }`

One `StringModel` per string (max 5) + 1 spare per string for 5 ms crossfade. Key switches 24–27 change articulation, produce no sound. Velocity remap `v' = velLo + v*(velHi-velLo)/127`. Slap/Pop auto: strings 0–1 slap, 2+ pop, or vel ≥ 110 pop. Noises: finger/pick attack noise, release fret squeak, fret buzz above vel 115 (short filtered noise gated by string amplitude).

- [ ] Test `one_note_per_string`: note on E2 then F2 on same string → only one sounding pitch after 20 ms.
- [ ] Test `retrigger_no_click` (Review Focus 1): 16 retriggers 30 ms apart; max sample-to-sample jump < 0.25.
- [ ] Test `keyswitch_silent`: MIDI 26 produces silence and sets Slap.
- [ ] Test `pedal_holds` (Review Focus 4): with CC64 on, note off → still > -30 dB at 1 s; pedal off → < -60 dB by 1 s after; `allNotesOff` → < -60 dB within 300 ms.
- [ ] Test `block_size_invariance`: blocks of 1 vs 512 give identical output (±1e-5).
- [ ] Implement, run, commit.

### Task 7: Amp stage

**Files:** Create `dsp/include/foundation/Amp.h`, `dsp/src/Amp.cpp`, `tests/test_amp.cpp`.

**Interfaces — Produces:** `struct AmpSettings { bool on; float driveDb; float lowDb, lowMidDb, hiMidDb, highDb; float compAmt; float outDb; };` `class Amp { void prepare(double sr, int maxBlock); void set(const AmpSettings&); void process(float* l, float* r, int n); }` EQ: low shelf 80 Hz, peak 400 Hz, peak 1.6 kHz, high shelf 5 kHz (RBJ biquads); drive = asymmetric tanh with 2× oversampling; comp = feed-forward, 4:1 at compAmt=1, 10 ms / 120 ms.

- [ ] Test `defaults_transparent`: on, all 0 → sine 110 Hz output within ±0.5 dB.
- [ ] Test `eq_low_boost`: lowDb +6 → 60 Hz sine +4.5..+6.5 dB.
- [ ] Test `drive_bounded`: driveDb 24, full-scale input → |y| ≤ 1.5, no NaN.
- [ ] Implement, run, commit.

### Task 8: Plugin layer, presets and UI

**Files:** Create `plugin/CMakeLists.txt`, `plugin/PluginProcessor.h/.cpp`, `plugin/PluginEditor.h/.cpp`, `plugin/Parameters.h/.cpp`, `plugin/Presets.cpp`, `tests/test_state.cpp`; tool `tools/render_demo.cpp` (offline render of demo riffs to WAV per bass × articulation).

**Interfaces — Consumes:** `Engine`, `Amp`, `getBassModel`. **Produces:** parameter IDs `bass, artic, autoSlapPop, position, lowString, highString, openStrings, velLo, velHi, noise, blend, tone, release, ampOn, drive, low, lowMid, hiMid, high, comp, output`.

UI (single window, 900×560): top bar wordmark `FOUNDATION` + `VR.FX`; bass selector (5 large buttons); articulation buttons (Finger / Pick / Slap-Pop / Mute); fretboard strip showing strings and highlighted position window and lit active notes; knobs row Position, Noise, Blend (J only), Tone, Release; string range slider; Open Strings toggle; velocity range slider; amp panel with On, Drive, 4 EQ, Comp, Output.

- [ ] Test `state_roundtrip` (Review Focus 5): set every parameter to a non-default value, `getStateInformation` → fresh processor `setStateInformation` → all equal.
- [ ] Build VST3 + Standalone on Linux; `render_demo` writes WAVs; listen-check notes recorded in `docs/sound-notes.md`.
- [ ] Commit.

### Task 9: Windows build and release notes

- [ ] Push; CI Windows job produces `FOUNDATION.vst3` artifact; README "Install": copy to `C:\Program Files\Common Files\VST3\`.
- [ ] Run pluginval (strictness 5) in CI on Windows; PASS.
- [ ] Commit.
