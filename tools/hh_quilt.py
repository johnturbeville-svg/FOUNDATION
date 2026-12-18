"""The VR.FX HH's own quilt, stitched into a bigger seamless sheet (image quilting with min-cut seams).

Patches come only from clean parts of the HH photo's top: outside its reflection band, and away from the
pickups, strings, knobs, scratches and worn spots. Same pixel scale as the photo.
"""
import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter

CLEAN = [(86, 550, 119, 634), (82, 690, 124, 800), (206, 606, 236, 638)]  # x0, y0, x1, y1 in the 330x960 photo


def _flaw(crop):
    """Scratches and bare wood: pale or warm pixels, with a margin."""
    c = crop.astype(float)
    bad = (c[..., 0] > 0.55 * c[..., 2] + 10) | ((c.max(-1) - c.min(-1)) < 70) & (c.max(-1) > 110)
    return gaussian_filter(bad.astype(float), 1.5) > 0.05


def _cut(err, axis):
    """Min-error path through an overlap; returns a mask, True = take the new block."""
    e = err if axis == 0 else err.T          # path runs down the rows
    h, w = e.shape
    acc = e.copy()
    for i in range(1, h):
        p = np.pad(acc[i - 1], 1, constant_values=np.inf)
        acc[i] += np.minimum(np.minimum(p[:-2], p[1:-1]), p[2:])
    m = np.zeros_like(e, bool)
    j = int(np.argmin(acc[-1]))
    for i in range(h - 1, -1, -1):
        m[i, j:] = True
        if i:
            lo, hi = max(0, j - 1), min(w, j + 2)
            j = lo + int(np.argmin(acc[i - 1, lo:hi]))
    return m if axis == 0 else m.T


def quilt_sheet(photo_path, w, h, block=20, overlap=5, seed=3):
    src = np.asarray(Image.open(photo_path).convert('RGB'))
    rng = np.random.default_rng(seed)
    patches = []
    for x0, y0, x1, y1 in CLEAN:
        f = src[y0:y1, x0:x1].astype(float)
        bad = _flaw(src[y0:y1, x0:x1])
        for y in range(0, f.shape[0] - block + 1, 2):
            for x in range(0, f.shape[1] - block + 1, 2):
                if not bad[y:y + block, x:x + block].any():
                    patches.append(f[y:y + block, x:x + block])
    patches = np.array(patches)
    print('quilt patches:', len(patches))
    step = block - overlap
    ny, nx = (h - overlap) // step + 1, (w - overlap) // step + 1
    out = np.zeros((ny * step + overlap, nx * step + overlap, 3))
    for by in range(ny):
        for bx in range(nx):
            y, x = by * step, bx * step
            if by == 0 and bx == 0:
                out[:block, :block] = patches[rng.integers(len(patches))]
                continue
            err = np.zeros(len(patches))
            if bx:
                err += ((patches[:, :, :overlap] - out[y:y + block, x:x + overlap]) ** 2).sum((1, 2, 3))
            if by:
                err += ((patches[:, :overlap, :] - out[y:y + overlap, x:x + block]) ** 2).sum((1, 2, 3))
            best = np.argsort(err)[:6]
            p = patches[rng.choice(best)]
            mask = np.ones((block, block), bool)
            if bx:
                e = ((p[:, :overlap] - out[y:y + block, x:x + overlap]) ** 2).sum(-1)
                mask[:, :overlap] &= _cut(e, 0)
            if by:
                e = ((p[:overlap] - out[y:y + overlap, x:x + block]) ** 2).sum(-1)
                mask[:overlap] &= _cut(e, 1)
            region = out[y:y + block, x:x + block]
            region[mask] = p[mask]
    return np.clip(out[:h, :w], 0, 255)


if __name__ == '__main__':
    import sys
    Image.fromarray(quilt_sheet(sys.argv[1], 330, 560).astype(np.uint8)).save(sys.argv[2])
