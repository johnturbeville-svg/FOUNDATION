"""Measure a plucked-string note partial by partial, so the model can be fitted to real recordings.

    python tools/partials.py <midi> <a.wav|flac> [<b.wav|flac>]

For each file: the stiffness B (partial k sits at k*f0*sqrt(1+B*k^2)), and per partial its
level at the attack (dB re partial 1) and its decay (dB/s). With two files, prints them side by side.
"""
import subprocess, sys
import numpy as np


def load(path, sr=48000):
    raw = subprocess.run(['ffmpeg', '-v', 'quiet', '-i', path, '-f', 'f32le', '-ac', '1', '-ar', str(sr), '-'],
                         capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.float32).astype(np.float64), sr


def analyse(x, sr, midi, K=30):
    f0n = 440 * 2 ** ((midi - 69) / 12)
    on = int(np.argmax(np.abs(x) > 0.1 * np.abs(x).max()))
    x = x[on:]
    # stiffness and exact partial frequencies from a long, zero-padded spectrum of the early sustain
    seg = x[int(0.05 * sr):int(0.65 * sr)]
    N = 1 << 20
    S = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), N))
    hz = sr / N
    def peak(f, tol):
        lo, hi = int((f - tol) / hz), int((f + tol) / hz) + 1
        if hi >= len(S) or lo < 1: return None
        i = lo + int(np.argmax(S[lo:hi]))
        a, b, c = np.log(S[i - 1:i + 2] + 1e-20)  # parabolic refinement
        return (i + 0.5 * (a - c) / (a - 2 * b + c)) * hz, S[i]
    f0, B = f0n, 0.0
    for _ in range(3):  # refine f0 and B together: (f_k/k)^2 = f0^2 + f0^2*B*k^2
        ks, fs = [], []
        for k in range(1, K + 1):
            p = peak(k * f0 * np.sqrt(1 + B * k * k), 0.25 * f0)
            if p and p[1] > S.max() * 1e-4: ks.append(k); fs.append(p[0])
        ks, fs = np.array(ks), np.array(fs)
        A = np.vstack([np.ones_like(ks), ks ** 2]).T
        c = np.linalg.lstsq(A, (fs / ks) ** 2, rcond=None)[0]
        f0, B = np.sqrt(c[0]), max(c[1] / c[0], 0.0)
    # per-partial envelope: STFT, 10 ms hop
    W, hop = 8192, int(0.01 * sr)
    win = np.hanning(W)
    frames = [np.abs(np.fft.rfft(x[i:i + W] * win)) for i in range(0, len(x) - W, hop)]
    F = np.array(frames)
    bins = np.fft.rfftfreq(W, 1 / sr)
    t = (np.arange(len(F)) * hop + W / 2) / sr
    floor = np.median(F[-20:], axis=0) if len(F) > 40 else F.min(axis=0)
    rows = []
    for k in range(1, K + 1):
        fk = k * f0 * np.sqrt(1 + B * k * k)
        if fk > sr * 0.45: break
        j = int(round(fk / (sr / W)))
        env = F[:, max(j - 2, 0):j + 3].max(axis=1)
        db = 20 * np.log10(env + 1e-12)
        nf = 20 * np.log10(floor[max(j - 2, 0):j + 3].max() + 1e-12)
        a0 = db[min(4, len(db) - 1)]  # ~ 90 ms after the onset (window centre)
        ok = (t > 0.15) & (db > nf + 8)
        idx = np.where(ok)[0]
        if len(idx) >= 5 and idx[-1] - idx[0] < len(idx) * 1.5:
            slope = np.polyfit(t[idx], db[idx], 1)[0]
        elif len(idx) >= 5:
            run = idx[:np.argmax(np.diff(idx) > 3)] if np.any(np.diff(idx) > 3) else idx
            slope = np.polyfit(t[run], db[run], 1)[0] if len(run) >= 5 else np.nan
        else:
            slope = np.nan
        rows.append((k, fk / (k * f0), a0, slope))
    a1 = rows[0][2]
    return f0, B, [(k, r, a - a1, s) for k, r, a, s in rows]


def main():
    midi = int(sys.argv[1])
    res = [analyse(*load(p), midi) for p in sys.argv[2:]]
    for p, (f0, B, _) in zip(sys.argv[2:], res):
        print(f'{p.split("/")[-1]:32s} f0 {f0:7.2f} Hz  B {B:.2e}')
    print(' k   ' + ''.join(f'| level dB  decay dB/s ' for _ in res))
    for i in range(max(len(r[2]) for r in res)):
        line = f'{i + 1:2d}   '
        for _, _, rows in res:
            line += f'| {rows[i][2]:+7.1f}  {rows[i][3]:9.1f}   ' if i < len(rows) else '|' + ' ' * 22
        print(line)


if __name__ == '__main__':
    main()
