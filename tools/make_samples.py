"""Builds FOUNDATION's sample pack from Karoryfer's Black And Blue Basses (CC0).

  python tools/make_samples.py <black-and-blue-basses checkout> samples/ [<PBF checkout> [<meatbass checkout>]]

PBF (chickenpickin/PBF, CC0) is a real P bass played fingerstyle; when given it becomes the 'pfinger' set
that the P-bass models use for Finger.

For every kept recording: trim the pre-roll, cut to a few seconds, find a seamless loop slice near the end
(a whole number of periods, crossfaded, flattened so the loop does not pulse), measure the natural decay
rate, and write 16-bit FLAC plus one line in samples/manifest.txt. The engine continues the decay and
darkens the tone while it loops, so notes sustain past the recording.
Needs numpy and ffmpeg.
"""
import os, re, subprocess, sys
import numpy as np

SR = 44100
NOTE = {'c': 0, 'c#': 1, 'db': 1, 'd': 2, 'd#': 3, 'eb': 3, 'e': 4, 'f': 5, 'f#': 6, 'gb': 6, 'g': 7, 'g#': 8, 'ab': 8, 'a': 9, 'a#': 10, 'bb': 10, 'b': 11}
# articulation: (folder, file prefix, {dynamic: (vlo, vhi)}, round robins kept, loop?)
SETS = {
    'finger': ('darkblack/reg', 'darkblack', {'p': (1, 40), 'mp': (41, 75), 'mf': (76, 105), 'f': (106, 127)}, 2, True),
    'pick':   ('babyblue/reg', 'babyblue', {'f': (1, 95), 'ff': (96, 127)}, 2, True),
    'mute':   ('darkblack/stac', 'darkblack', {None: (1, 127)}, 2, False),
    'dead':   ('darkblack/ghost', 'darkblack', {'p': (1, 60), 'f': (61, 127)}, 2, False),
    'rel':    ('darkblack/rel', 'darkblack', {None: (1, 127)}, 2, False),
}
NAME = re.compile(r'^[a-z]+_([a-g](?:#|b|s)?)(-?\d)(?:_(?:stac|ghost|rel))?(?:_(pp|p|mp|mf|ff|f))?_rr(\d+)\.wav$')


def midi_of(name, octave):
    return 12 * int(octave) + NOTE[name]  # Karoryfer names sound an octave lower than written (b1 = low B = MIDI 23)


def read(path):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', path, '-f', 'f32le', '-ac', '1', '-ar', str(SR), '-'],
                         check=True, capture_output=True).stdout
    return np.frombuffer(raw, np.float32).astype(np.float64)


def write_flac(path, x):
    pcm = (np.clip(x, -1, 1) * 32767).astype('<i2').tobytes()
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 's16le', '-ar', str(SR), '-ac', '1', '-i', '-',
                    '-compression_level', '8', path], input=pcm, check=True)


def rms_db(x):
    return 20 * np.log10(np.sqrt(np.mean(x * x)) + 1e-12)


def tune_cents(x, f0):
    """Measured pitch of the recording vs its note, in cents (autocorrelation, 0.3-0.8 s)."""
    seg = x[int(0.3 * SR):int(0.8 * SR)]
    if len(seg) < SR // 4:
        return 0.0
    P = SR / f0
    lo, hi = int(P / 1.04), int(P * 1.04) + 2
    N = len(seg) - hi - 2
    r = np.array([np.dot(seg[:N], seg[L:L + N]) for L in range(lo - 1, hi + 2)])
    k = int(np.argmax(r[1:-1])) + 1
    d = r[k - 1] - 2 * r[k] + r[k + 1]
    off = 0.5 * (r[k - 1] - r[k + 1]) / d if d != 0 else 0
    L = lo - 1 + k + off
    c = float(1200 * np.log2((SR / L) / f0))
    return c if abs(c) < 70 else fft_cents(x, f0)  # a bad fit (the tail is mostly body rumble): read the fundamental early on


def fft_cents(x, f0):
    """The fundamental's frequency, 0.08-0.4 s, from the spectrum peak near f0, in cents."""
    seg = x[int(0.08 * SR):int(0.4 * SR)]
    X = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), 1 << 18))
    fr = np.fft.rfftfreq(1 << 18, 1 / SR)
    i = int(np.argmax(X * ((fr > f0 * 0.92) & (fr < f0 * 1.08))))
    y = np.log(X[i - 1:i + 2] + 1e-12)
    o = 0.5 * (y[0] - y[2]) / (y[0] - 2 * y[1] + y[2])
    return float(1200 * np.log2((fr[i] + o * (fr[1] - fr[0])) / f0))


def make_loop(x, f0):
    """Returns (x, loopStart, loopEnd, decayDbPerSec) with a crossfaded, level-flattened loop at the end."""
    P = SR / f0
    end = len(x) - int(2 * P)
    n = max(2, int(np.ceil(0.09 * SR / P)))             # at least 90 ms of whole periods
    L = int(round(n * P))
    w = int(2 * P)
    ref = x[end - w:end]
    best, bs = -2, end - L
    for s in range(end - L - int(P), end - L + int(P)):  # start whose lead-in best matches the loop end
        c = x[s - w:s]
        r = np.dot(ref, c) / (np.linalg.norm(ref) * np.linalg.norm(c) + 1e-12)
        if r > best:
            best, bs = r, s
    # natural decay over the last second
    seg = max(int(P), 1024)
    t, lv = [], []
    for k in range(len(x) - SR, len(x) - seg, seg):
        t.append(k / SR); lv.append(rms_db(x[k:k + seg]))
    rate = float(np.polyfit(t, lv, 1)[0]) if len(t) > 3 else -6.0
    rate = min(rate, -0.5)
    # flatten the loop region so it does not step down every pass (the engine applies the decay instead)
    xf = min(int(0.03 * SR), bs - w)
    y = x.copy()
    idx = np.arange(bs - xf, end)
    y[idx] *= 10 ** (-rate * (idx - bs) / SR / 20)
    # crossfade the loop end into the material just before the loop start
    a = np.linspace(0, 1, xf)
    y[end - xf:end] = y[end - xf:end] * (1 - a) + y[bs - xf:bs] * a
    return y[:end], bs, end, rate, best


def process(x, midi, gain=1.0, keep=None):
    """Trim, level, loop. Returns (x, loopStart, loopEnd, decayDbPerSec, tuneCents, loopQuality)."""
    x = x * gain
    on = int(np.argmax(np.abs(x) > 0.05 * np.abs(x).max()))
    x = x[max(0, on - int(0.004 * SR)):]
    x[:88] *= np.linspace(0, 1, 88)
    f0 = 440 * 2 ** ((midi - 69) / 12)
    tc = tune_cents(x, f0)
    keep = keep or (2.6 if midi < 40 else 2.0 if midi < 52 else 1.5)
    y, ls, le, rate, q = make_loop(x[:int(keep * SR)], f0)
    return y, ls, le, rate, tc, q


def pbf(src, out, lines):
    """The PBF P bass: one velocity layer, one take per note; key and level from its SFZ."""
    d = os.path.join(src, 'PBF')
    regions = re.findall(r'sample=(\S+)\s+key=(\d+)(?:\s+volume=(-?[\d.]+))?', open(os.path.join(d, 'PBF.sfz')).read())
    keys = sorted(int(k) for _, k, _ in regions)
    for fn, k, vol in regions:
        midi = int(k)
        gain = 10 ** ((float(vol or 10) - 10) / 20)  # the SFZ's per-note level trims (its default is volume=10)
        x, ls, le, rate, tc, q = process(read(os.path.join(d, fn)), midi, gain)
        name = f'pfinger_{midi}_x_1.flac'
        write_flac(os.path.join(out, name), x)
        lo = 0 if midi == keys[0] else midi
        hi = 127 if midi == keys[-1] else midi
        lines.append(f'pfinger {lo} {hi} {midi} 1 127 1 {ls} {le} {rate:.3f} {tc:.1f} {name}')
        if abs(tc) > 30 or q < 0.9:
            print(f'  note: {name} tune {tc:.1f} cents, loop match {q:.2f}')
    print('pfinger', len(regions), 'notes')


def upright(src, out, lines):
    """Meatbass, a 1958 double bass, pizzicato: 4 dynamics, every 3 semitones, standard octave names (a0 = MIDI 21)."""
    d = os.path.join(src, 'Samples', 'pizz')
    vel = {1: (1, 32), 2: (33, 64), 3: (65, 96), 4: (97, 127)}
    roots = {}
    for fn in sorted(os.listdir(d)):
        m = re.match(r'^([a-g](?:b|#)?)(\d)_vl(\d)_rr(\d)\.wav$', fn)
        if m and int(m.group(4)) <= 2:
            roots.setdefault(12 * (int(m.group(2)) + 1) + NOTE[m.group(1)], []).append((int(m.group(3)), int(m.group(4)), fn))
    keys = sorted(roots)
    takes = {}
    for midi in keys:
        for vl, rr, fn in roots[midi]:
            takes[(midi, vl, rr)] = process(read(os.path.join(d, fn)), midi, keep=2.6)  # loop deep in the tail: the upright dies fast
    # The recordings were not level-matched (neighbouring notes differ by up to 8 dB in a layer): pull each note onto
    # a straight-line loudness curve across the range, per layer, as far as its headroom allows.
    gain = {}
    for vl in vel:
        lev = {m_: np.mean([rms_db(takes[(m_, vl, rr)][0][:int(0.3 * SR)]) for rr in (1, 2)]) for m_ in keys}
        fit = np.polyval(np.polyfit(keys, [lev[m_] for m_ in keys], 1), keys)
        for m_, f in zip(keys, fit):
            for rr in (1, 2):
                room = -20 * np.log10(np.abs(takes[(m_, vl, rr)][0]).max()) - 0.3
                gain[(m_, vl, rr)] = 10 ** (min(f - lev[m_], room) / 20)
    for i, midi in enumerate(keys):
        lo = 0 if i == 0 else midi
        hi = 127 if i == len(keys) - 1 else midi
        for vl, rr, fn in roots[midi]:
            x, ls, le, rate, tc, q = takes[(midi, vl, rr)]
            x = x * gain[(midi, vl, rr)]
            if q < 0.7:  # the tail is room noise, which would loop as a hiss: play it once and fade out
                ls = le = 0
                x[-int(0.3 * SR):] *= np.linspace(1, 0, int(0.3 * SR))
            name = f'upright_{midi}_{vl}_{rr}.flac'
            write_flac(os.path.join(out, name), x)
            lines.append(f'upright {lo} {hi} {midi} {vel[vl][0]} {vel[vl][1]} {rr} {ls} {le} {rate:.3f} {tc:.1f} {name}')
            if abs(tc) > 30 or q < 0.7:
                print(f'  note: {name} tune {tc:.1f} cents, loop match {q:.2f}')
    print('upright', len(keys), 'notes')
    # the string slapped onto the fingerboard: perc8 = slap (thump and crack), perc7 = pop (bright snap),
    # perc5 = a light click for dead and ghost notes. The 'root' is the kind, not a pitch.
    for kind, perc in enumerate((8, 7, 5)):
        for rr in range(1, 5):
            x = read(os.path.join(d, f'perc{perc}_rr{rr}.wav'))
            on = int(np.argmax(np.abs(x) > 0.1 * np.abs(x).max()))
            x = x[max(0, on - int(0.0005 * SR)):][:int(0.4 * SR)]
            x[-int(0.1 * SR):] *= np.linspace(1, 0, int(0.1 * SR))
            name = f'uclack_{kind}_{rr}.flac'
            write_flac(os.path.join(out, name), x)
            lines.append(f'uclack {kind} {kind} {kind} 1 127 {rr} 0 0 0 0 {name}')


def main(src, out, pbf_src=None, meat_src=None):
    os.makedirs(out, exist_ok=True)
    lines = ['# art lokey hikey root vlo vhi rr loopStart loopEnd decayDbPerSec tuneCents file']
    for art, (folder, prefix, dyns, rrs, loop) in SETS.items():
        d = os.path.join(src, 'Samples', folder)
        roots = {}
        for fn in sorted(os.listdir(d)):
            m = NAME.match(fn)
            if not m or not fn.startswith(prefix):
                continue
            midi, dyn, rr = midi_of(m.group(1), m.group(2)), m.group(3), int(m.group(4))
            if dyn not in dyns or rr > rrs:
                continue
            roots.setdefault(midi, []).append((dyn, rr, fn))
        keys = sorted(roots)
        for i, midi in enumerate(keys):
            lo = 0 if i == 0 else midi
            hi = 127 if i == len(keys) - 1 else midi
            for dyn, rr, fn in roots[midi]:
                x = read(os.path.join(d, fn))
                if art != 'rel':  # trim the pre-roll: start 4 ms before the attack
                    on = int(np.argmax(np.abs(x) > 0.05 * np.abs(x).max()))
                    x = x[max(0, on - int(0.004 * SR)):]
                    x[:88] *= np.linspace(0, 1, 88)
                f0 = 440 * 2 ** ((midi - 69) / 12)
                tc = tune_cents(x, f0) if art in ('finger', 'pick') else 0.0
                ls = le = 0; rate = 0.0; q = 1
                if loop:
                    keep = 2.6 if midi < 40 else 2.0 if midi < 52 else 1.5
                    x, ls, le, rate, q = make_loop(x[:int(keep * SR)], f0)
                else:
                    x = x[:int(2.0 * SR)]
                    loud = np.nonzero(np.abs(x) > np.abs(x).max() * 10 ** (-60 / 20))[0]  # drop the silent tail
                    x = x[:min(len(x), int(loud[-1]) + int(0.02 * SR))] if len(loud) else x
                    x[-441:] *= np.linspace(1, 0, min(441, len(x)))
                name = f'{art}_{midi}_{dyn or "x"}_{rr}.flac'
                write_flac(os.path.join(out, name), x)
                vlo, vhi = dyns[dyn]
                lines.append(f'{art} {lo} {hi} {midi} {vlo} {vhi} {rr} {ls} {le} {rate:.3f} {tc:.1f} {name}')
                if loop and q < 0.9:
                    print(f'  note: weak loop match {q:.2f} in {name}')
        print(art, len(keys), 'notes')
    if pbf_src:
        pbf(pbf_src, out, lines)
    if meat_src:
        upright(meat_src, out, lines)
    with open(os.path.join(out, 'manifest.txt'), 'w') as f:
        f.write('\n'.join(lines) + '\n')
    with open(os.path.join(out, 'CREDITS.txt'), 'w') as f:
        f.write('Samples: Black And Blue Basses by Karoryfer Samples (Drogomir Smolken), CC0 1.0.\n'
                'https://github.com/sfzinstruments/karoryfer.black-and-blue-basses\n'
                'pfinger_*: PBF by chickenpickin, CC0 1.0. https://github.com/chickenpickin/PBF\n'
                'upright_*: Meatbass by Karoryfer Samples, CC0 1.0. https://github.com/sfzinstruments/karoryfer.meatbass\n'
                'Trimmed, looped and converted by tools/make_samples.py.\n')


if __name__ == '__main__':
    main(*sys.argv[1:5])
