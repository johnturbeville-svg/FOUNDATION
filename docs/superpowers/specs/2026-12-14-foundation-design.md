# FOUNDATION — electric bass VST3 (design)

Approved by John, 2026-12-14.

## Intent
A VST3 instrument that gives solid, sustaining, realistic electric bass for productions, played from a keyboard.
Sound references: 1974 USA Fender Precision, 1969 USA Fender Jazz. Workflow reference: Waves Bass Fingers.

## Goals
- Five basses: **'74 P** (split-coil, roundwounds), **'69 J** (both pickups), **J Bridge** (bridge pickup solo),
  **Flatwound P** (thumpy, darker, shorter decay of highs), **5-String** (J-style, low B).
- Four articulations: **Pick**, **Finger**, **Slap/Pop** (slap at low/mid velocity on lower strings, pop on higher
  strings or top velocity), **Mute** (palm-muted). Switched by a selector and by key switches (C0..D#0 by default).
- Bass-player logic: Position (fret 0–20), string range (E–G, or B–G on 5-string / unlocked B), Open Strings toggle,
  one note per string (a new note on a busy string cuts the old one), velocity range remap.
- Realism: finger/pick noise, fret buzz at hard hits, release noise, string-to-string variation, round robin via
  random micro-variation.
- Tone: Volume/Tone per bass, pickup blend for J models, an amp stage (drive, 4-band EQ, comp), output gain.
- Windows VST3 (x64), built automatically on GitHub Actions. Also builds on Linux for testing.

## Non-goals
Legato/slides/hammer-ons, chords engine beyond one-note-per-string, built-in reverb/delay, AU/AAX.

## Anti-goals
Plasticky "synth bass" tone; clicks or zipper noise; notes that die early; CPU spikes.

## Approaches
1. **Sampled** — most realistic, but no licensable free electric-bass set with slap/mute exists and John has none.
2. **Physical modeling (chosen)** — digital waveguide string (dispersion, frequency-dependent loss, pluck position,
   pickup position comb filtering, magnetic pickup nonlinearity/resonance), excitation models per articulation.
   Unlimited sustain control, five distinct basses from parameters.
3. Hybrid (model + short recorded attack transients) — later option; engine keeps an "excitation source" seam so
   recorded transients or full samples can replace a voice later.

## How it gets made (my calls)
- C++17 with **JUCE** (VST3 + Standalone), CMake. JUCE is GPLv3/commercial — fine for personal use; a JUCE
  licence or switch to the VST3 SDK directly is needed before selling.
- DSP in a framework-free `dsp/` folder with its own unit tests (offline renders, sustain/decay/pitch checks).
- Not reusing padlab-web code directly: its sampler is sample-based and electric bass samples don't exist there.
  Sample-player concepts (velocity layers, voice handling) inform the future sample seam.
- Plain, readable UI with large text (John's "older eyes" rule from PADLAB).
- Repo: new `foundation` repository; CI builds the Windows VST3 as a downloadable artifact.
