"""Draws assets/vrfx-upright.jpg: a double bass in the VR.FX finish (blue quilt top, cream binding, worn
edges), on the same dark studio backdrop and at the same size as the VR.FX HH photo.

  python tools/make_upright_art.py assets/vrfx-upright.jpg

Needs numpy, scipy and Pillow. Fixed random seed: the same picture every run.
"""
import sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
from scipy.interpolate import PchipInterpolator
from scipy.ndimage import gaussian_filter, distance_transform_edt
from scipy.spatial import cKDTree

S = 2                      # drawn at 2x, then scaled down
W, H = 330 * S, 960 * S
rng = np.random.default_rng(7)
yy, xx = np.mgrid[0:H, 0:W].astype(np.float64)
cx = W / 2


def lerp(a, b, t):
    return np.asarray(a, float) + (np.asarray(b, float) - np.asarray(a, float)) * t[..., None]


# ---- backdrop: charcoal, lit from behind the bass, dark at the edges, like the photo ----
r = np.hypot((xx - cx) / W, (yy - H * 0.45) / H)
img = lerp((52, 53, 57), (12, 12, 14), np.clip(r / 0.62, 0, 1) ** 1.2)

# ---- body outline: half-width along the body (fraction of its length), viol-shaped shoulders ----
top, bot = 385 * S, 888 * S
L = bot - top
t_pts = [0.0, 0.04, 0.10, 0.20, 0.29, 0.38, 0.45, 0.52, 0.62, 0.74, 0.84, 0.92, 1.0]
hw_pts = [24, 52, 90, 118, 120, 104, 92, 102, 138, 153, 152, 138, 118]  # a real bass: lower bout ~0.6 of the body length
spline = PchipInterpolator(t_pts, np.array(hw_pts) * S)
t = (yy - top) / L
hw = spline(np.clip(t, 0, 1)) * np.sqrt(np.clip(1 - ((t - 0.86) / 0.14) ** 2, 0, 1) * (t > 0.86) + (t <= 0.86))  # round bottom
body = (t >= 0) & (t <= 1) & (np.abs(xx - cx) <= hw)

# ---- quilted maple: a bumpy height field, lit from the upper left ----
gpy, gpx = np.mgrid[0:H:16 * S, 0:W:22 * S].astype(float)
seeds = np.c_[(gpy + rng.uniform(-7, 7, gpy.shape) * S).ravel(), (gpx + (gpy // (16 * S) % 2) * 11 * S + rng.uniform(-10, 10, gpx.shape) * S).ravel()]
dist, _ = cKDTree(seeds).query(np.c_[yy.ravel(), xx.ravel()], k=2)
gap = (dist[:, 1] - dist[:, 0]).reshape(H, W)            # 0 on the crease between two pillows
n = 1 - np.exp(-gap / (6 * S)) + 0.15 * gaussian_filter(rng.standard_normal((H, W)), 3 * S) / 0.03
n = gaussian_filter(n, 1.2 * S)
gy, gx = np.gradient(n * 26.0)
shade = (-gx * 0.6 - gy * 0.8) / np.sqrt(1 + gx * gx + gy * gy)
q = np.clip(0.45 + 1.3 * shade + 0.25 * (n - n.mean()), 0, 1)
d = distance_transform_edt(body)
burst = np.clip(d / (48 * S), 0, 1) ** 0.8               # darker towards the edges
arch = np.exp(-(((xx - cx + 25 * S) / (90 * S)) ** 2) - (((t - 0.35) / 0.35) ** 2))  # broad gloss on the arched top
v = np.clip(q * (0.3 + 0.7 * burst) + 0.18 * arch, 0, 1.2)
top_col = lerp((5, 30, 120), (60, 165, 255), np.clip(v, 0, 1) ** 0.95)  # bright VR.FX blue
top_col += (np.clip(v - 0.85, 0, None) * 2.0)[..., None] * np.array([120, 160, 200])  # bright flame tips

# worn spots: bare pale wood where hands and stands rub, as on the HH
rough = gaussian_filter(rng.standard_normal((H, W)), 3 * S)
rough /= rough.std()
wear = np.zeros((H, W), bool)
wa = np.zeros((H, W))
for (ty, sx, rx, ry) in [(0.70, 1, 9, 26), (0.90, -1, 14, 12), (0.24, -1, 7, 16)]:
    ex = cx + sx * spline(ty) * 0.92
    wa = np.maximum(wa, 1 - (np.hypot((xx - ex) / (rx * S), (yy - (top + ty * L)) / (ry * S)) + 0.3 * rough))
wa = np.clip(wa * 4, 0, 1) * body                       # soft-edged: the finish wears through gradually
wood = lerp((150, 110, 70), (228, 196, 150), np.clip(0.5 + gaussian_filter(rng.standard_normal((H, W)), (1 * S, 6 * S)) * 4, 0, 1))
top_col = top_col + (wood - top_col) * wa[..., None]

img = np.where(body[..., None], top_col, img)
binding = body & (d < 2.2 * S)
img[binding] = (226, 214, 190)
img[body & (d >= 2.2 * S) & (d < 3.2 * S)] = (20, 20, 26)  # purfling line

# soft floor shadow under the bass
sh = np.exp(-(((xx - cx) / (165 * S)) ** 2) - (((yy - 902 * S) / (14 * S)) ** 2))
img = np.where(body[..., None], img, img * (1 - 0.6 * sh[..., None]))

im = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8))
dr = ImageDraw.Draw(im)


def P(x, y):
    return (cx + x * S, y * S)


# ---- f-holes, either side of the waist ----
for side in (-1, 1):
    x0 = side * 74
    pts = [P(x0 + side * (10 * np.sin(k / 20 * np.pi * 2) * (1 - abs(k - 10) / 14)) , 596 + k * 6.4) for k in range(21)]
    dr.line(pts, fill=(6, 6, 10), width=4 * S, joint='curve')
    for (px, py), rr in ((pts[0], 5), (pts[-1], 6)):
        dr.ellipse([px - rr * S, py - rr * S, px + rr * S, py + rr * S], fill=(6, 6, 10))
    mx, my = pts[10]
    dr.line([(mx - 5 * S, my), (mx + 5 * S, my)], fill=(6, 6, 10), width=2 * S)

# ---- neck heel, pegbox and scroll, same blue ----
cream, ink = (226, 214, 190), (8, 10, 18)
dr.rounded_rectangle([*P(-20, 132), *P(20, 395)], radius=10 * S, fill=(8, 30, 85))  # the neck, under the fingerboard
# the pegbox and scroll get the same quilted top as the body
hm = Image.new('L', im.size, 0)
hd = ImageDraw.Draw(hm)
hd.rounded_rectangle([*P(-19, 44), *P(19, 140)], radius=7 * S, fill=255)
hd.ellipse([*P(-25, 2), *P(25, 56)], fill=255)
hmask = np.asarray(hm) > 0
hdst = distance_transform_edt(hmask)
hv = np.clip(q * (0.45 + 0.55 * np.clip(hdst / (10 * S), 0, 1) ** 0.6) + 0.15, 0, 1)
hcol = lerp((8, 45, 150), (60, 165, 255), hv ** 0.75)
arr = np.asarray(im, float).copy()
arr[hmask] = hcol[hmask]
arr[hmask & (hdst < 2 * S)] = cream
im = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
dr = ImageDraw.Draw(im)
# the scroll's spiral: a groove winding in to a cream eye
th = np.linspace(0, 3.4 * np.pi, 160)
rad = 21 * np.exp(-0.2 * th)
sp = [P(rad[i] * np.cos(th[i] - np.pi / 2), 29 + rad[i] * np.sin(th[i] - np.pi / 2)) for i in range(len(th))]
for i in range(len(sp) - 1):
    dr.line([sp[i], sp[i + 1]], fill=ink, width=max(S, int((3.2 - 2.0 * i / len(sp)) * S)))
ex, ey = sp[-1]
dr.ellipse([ex - 3 * S, ey - 3 * S, ex + 3 * S, ey + 3 * S], fill=cream)
dr.rounded_rectangle([*P(-6, 54), *P(6, 132)], radius=3 * S, fill=(6, 6, 10))  # the pegbox opening
# brass plates down each side, figure-8 pearl keys, two per side
for side in (-1, 1):
    dr.rectangle([*P(side * 19 - (5 if side > 0 else 1), 60), *P(side * 19 + (1 if side > 0 else 5), 126)] if side > 0
                 else [*P(-24, 60), *P(-18, 126)], fill=(196, 160, 72), outline=(120, 90, 36), width=S)
    for y in ((70, 106) if side < 0 else (82, 118)):
        dr.rectangle([*P(min(side * 24, side * 32), y - 1.5), *P(max(side * 24, side * 32), y + 1.5)], fill=(176, 140, 60))
        for o in (0, 9):
            kx = side * (36 + o)
            dr.ellipse([*P(kx - 6, y - 6), *P(kx + 6, y + 6)], fill=(236, 230, 214), outline=(150, 120, 60), width=S)
        dr.ellipse([*P(side * 40.5 - 2, y - 2), *P(side * 40.5 + 2, y + 2)], fill=(196, 160, 72))
        dr.ellipse([*P(-2.5, y - 2.5), *P(2.5, y + 2.5)], fill=(40, 36, 30))  # the peg through the box

# ---- soft shadows of the fingerboard and tailpiece on the top ----
shl = Image.new('L', im.size, 0)
sd = ImageDraw.Draw(shl)
sd.polygon([P(-13 + 7, 392), P(13 + 7, 392), P(26 + 8, 592), P(-26 + 8, 592)], fill=170)
sd.polygon([P(-24 + 6, 708), P(24 + 6, 708), P(13 + 6, 840), P(-13 + 6, 840)], fill=150)
shl = np.asarray(shl.filter(ImageFilter.GaussianBlur(6 * S)), float) / 255 * body
im = Image.fromarray(np.clip(np.asarray(im, float) * (1 - 0.75 * shl[..., None]), 0, 255).astype(np.uint8))
dr = ImageDraw.Draw(im)

# ---- ebony fingerboard over the neck and onto the body ----
fb = [P(-13, 140), P(13, 140), P(26, 588), P(-26, 588)]
dr.polygon(fb, fill=(24, 20, 18))
dr.line([P(-13, 140), P(-26, 588)], fill=(60, 52, 46), width=S)
dr.rectangle([*P(-14, 137), *P(14, 142)], fill=(235, 228, 210))  # nut

# ---- bridge, tailpiece, tail wire and endpin ----
dr.ellipse([*P(-48, 650), *P(48, 670)], fill=(5, 14, 40))  # the bridge's shadow
dr.polygon([P(-44, 660), P(44, 660), P(35, 626), P(-35, 626)], fill=(214, 182, 128))
dr.polygon([P(-35, 626), P(35, 626), P(28, 600), P(-28, 600)], fill=(228, 198, 148))
for hx in (-13, 13):
    dr.ellipse([*P(hx - 5, 630), *P(hx + 5, 641)], fill=(70, 50, 30))
dr.rectangle([*P(-7, 647), *P(7, 660)], fill=(70, 50, 30))
dr.rectangle([*P(-45, 658), *P(-30, 663)], fill=(190, 160, 110))
dr.rectangle([*P(30, 658), *P(45, 663)], fill=(190, 160, 110))
dr.polygon([P(-24, 702), P(24, 702), P(13, 834), P(-13, 834)], fill=(22, 18, 16))
dr.line([P(-24, 702), P(-13, 834)], fill=(70, 62, 56), width=S)
dr.line([P(0, 834), P(0, 886)], fill=(40, 40, 40), width=2 * S)
dr.rectangle([*P(-4, 886), *P(4, 934)], fill=(170, 175, 182))
dr.ellipse([*P(-6, 928), *P(6, 942)], fill=(30, 30, 30))

# ---- strings: nut to bridge to tailpiece ----
for k in range(4):
    a, b, c = -6 + 4 * k, -22 + 14.7 * k, -14 + 9.3 * k
    w = (2.0 - 0.3 * k) * S
    dr.line([P(a, 140), P(b, 600)], fill=(200, 204, 210), width=int(round(w)))
    dr.line([P(b, 600), P(c, 706)], fill=(170, 174, 180), width=int(round(w)))
    dr.line([P(a * 0.6, (70, 82, 106, 118)[k]), P(a, 140)], fill=(150, 150, 155), width=S)

# ---- the logo on the upper bout, as on the HH headstock ----
try:
    f = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf', 15 * S)
    dr.text(P(34, 440), 'vr.fx', font=f, fill=(235, 238, 245))
except OSError:
    pass

im = im.filter(ImageFilter.GaussianBlur(0.6)).resize((330, 960), Image.LANCZOS)
im.save(sys.argv[1] if len(sys.argv) > 1 else 'vrfx-upright.jpg', quality=90)
