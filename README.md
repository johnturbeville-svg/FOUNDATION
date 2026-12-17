# FOUNDATION by VR.FX

Electric bass instrument (VST3 + standalone) for Windows. A hybrid: every note starts from a real recorded bass
(velocity layers, round robins, release noises); when the recording runs out, a seamless slice of it keeps the note
ringing with its natural decay. Synthesis does what recordings can't: slap strikes, hammer-ons, slides and bends,
and the pickup and tone character of each of the six basses. Until the samples load (or if they are missing) a
physically modelled string plays instead.

**Basses:** '74 P (split coil, roundwounds) · '69 J (both pickups) · J Bridge (bridge pickup solo) · Flat P (flatwounds) · 5-String (low B) · VR.FX HH (the VR.FX bass: two humbuckers; click its photo to play it) · '74 P Steels (the '74 P with a brand-new set of stainless roundwounds: crisp, zingy)

**Styles:** Finger · Pick · Slap / Pop (thumb on the low strings, pop on the high ones; velocity 20 or less = ghost note) · Mute · Dead

## Playing it

| Control | What it does |
|---|---|
| Modeled strings | Each recorded pluck drives a string model fitted to the recordings: the real attack, then measured physics for the sustain (natural decay, two-plane beating, bends, hammer-ons, true palm mutes, open strings ringing along). Off = the recordings with looped sustain |
| Preview | Plays a riff with the current bass and style (a slap riff for Slap / Pop). Click again to stop |
| Click the bass photo | Zooms into a playable neck: click a string at a fret to play it, closer to the string = harder, drag to slide |
| Key switches | C-1 Finger, C#-1 Pick, D-1 Slap/Pop, D#-1 Mute, E-1 Dead (MIDI notes 12–16; DAWs with middle C = C3) |
| Position | Where the hand sits on the neck (fret 0–20). Higher = the same notes on thicker strings: darker, rounder |
| Lowest / Highest string | Which strings may be used. A note no allowed string can reach still plays on the nearest one |
| Open strings | Always use an open string when the note has one |
| Hammer-ons | Overlapping notes up to 4 semitones apart slur (hammer-on / pull-off) instead of re-plucking |
| Vel low / Vel high | Squeezes your playing into a velocity range: raise Vel low for a harder, more aggressive attack |
| Noise | Finger, fret and slap noise |
| Tone, Blend | The bass's tone knob; J pickup blend (neck to bridge) |
| Amp | Drive, Bass 80 Hz, Low mid 400 Hz, High mid 1.6 kHz, Treble 5 kHz, Comp, Output |

Sustain pedal, pitch bend (±2 semitones) and all-notes-off work. One note per string, as on a real bass.

### The string model

`tools/partials.py` measures recordings partial by partial. Across the recorded basses: stiffness follows
B = 3.9e-9·f0² (partial k at k·f0·√(1+Bk²)), decay follows σ = base + 0.0035·f^0.9 (real P bass; 0.0045 on the
Black And Blue basses), and each partial beats about 1 dB at about 1 Hz (two planes of vibration).
`dsp/StringMath.h` turns that into filters: a closed-form stiffness allpass design (within 1.7 cents, 44.1–192 kHz)
and a least-squares loss filter (within ~10% of the measured decay; a one-pole filter misses by up to 86%).
Modeled strings inverse-filter each recording through its own fitted string to get the real pluck (commuted synthesis).
Against the recordings (1/3-octave levels over 2 s, energy weighted) the '74 P is 2.2 dB off on average
(old synth 8.7 dB), the '69 J 3.3 dB (old 9.5 dB).

## Install (Windows)

1. GitHub > **Actions** > latest **Windows build** run > **Artifacts** > download **FOUNDATION-VST3-Windows**.
2. Unzip and copy the whole `FOUNDATION.vst3` folder to `C:\Program Files\Common Files\VST3\`
   (the recorded samples live inside it, in `Contents\Resources\samples`).
3. Rescan plugins in your DAW. **FOUNDATION-demos** has WAV riffs of every bass and style.

## Building

Same setup as Voice2Lead: Visual Studio with C++ (includes CMake) and Git. Open the folder in Visual Studio,
or `cmake -S . -B build -A x64` then `cmake --build build --config Release`. JUCE 9.0.6 downloads on first configure.
The build copies `samples\` into the VST3 bundle and next to the Standalone exe.
Tests: `ctest --test-dir build -C Release`. Demo WAVs: `build\foundation_render_artefacts\Release\foundation_render.exe <folder> samples`.

## Samples

`samples/` is built by `tools/make_samples.py` from **Black And Blue Basses** by Karoryfer Samples, released as
CC0 (public domain): https://github.com/sfzinstruments/karoryfer.black-and-blue-basses. See `samples/CREDITS.txt`.

JUCE is used under its free licence; selling FOUNDATION needs a commercial JUCE licence.
