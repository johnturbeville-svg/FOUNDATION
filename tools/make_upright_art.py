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
top, bot = 372 * S, 892 * S
L = bot - top
t_pts = [0.0, 0.04, 0.11, 0.22, 0.30, 0.40, 0.46, 0.53, 0.62, 0.74, 0.84, 0.92, 1.0]
hw_pts = [22, 46, 82, 104, 104, 86, 78, 88, 118, 134, 133, 118, 100]
spline = PchipInterpolator(t_pts, np.array(hw_pts) * S)
t = (yy - top) / L
hw = spline(np.clip(t, 0, 1)) * np.sqrt(np.clip(1 - ((t - 0.86) / 0.14) ** 2, 0, 1) * (t > 0.86) + (t <= 0.86))  # round bottom
body = (t >= 0) & (t <= 1) & (np.abs(xx - cx) <= hw)

# ---- quilted maple: a bumpy height field, lit from the upper left ----
n = gaussian_filter(rng.standard_normal((H, W)), (8 * S, 10 * S))
n /= n.std()
n = -np.abs(n) + 0.25 * gaussian_filter(rng.standard_normal((H, W)), 3 * S) / 0.02  # pillows with narrow dark seams
n = gaussian_filter(n, 2.5 * S)
n /= n.std()
gy, gx = np.gradient(n * 7.0 / S)
shade = (-gx * 0.6 - gy * 0.8) / np.sqrt(1 + gx * gx + gy * gy)
q = np.clip(0.5 + 1.6 * shade, 0, 1)
d = distance_transform_edt(body)
burst = np.clip(d / (38 * S), 0, 1) ** 0.7               # darker towards the edges
arch = np.exp(-(((xx - cx + 25 * S) / (90 * S)) ** 2) - (((t - 0.35) / 0.35) ** 2))  # broad gloss on the arched top
v = np.clip(q * (0.35 + 0.65 * burst) + 0.25 * arch, 0, 1.2)
top_col = lerp((6, 22, 75), (45, 135, 235), np.clip(v, 0, 1) ** 0.85)
top_col += (np.clip(v - 0.85, 0, None) * 2.0)[..., None] * np.array([120, 160, 200])  # bright flame tips

# worn spots: bare pale wood where hands and stands rub, as on the HH
rough = gaussian_filter(rng.standard_normal((H, W)), 3 * S)
rough /= rough.std()
wear = np.zeros((H, W), bool)
wa = np.zeros((H, W))
for (ty, sx, rx, ry) in [(0.70, 1, 9, 26), (0.88, -1, 14, 12), (0.24, -1, 7, 16)]:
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
sh = np.exp(-(((xx - cx) / (150 * S)) ** 2) - (((yy - 905 * S) / (14 * S)) ** 2))
img = np.where(body[..., None], img, img * (1 - 0.6 * sh[..., None]))

im = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8))
dr = ImageDraw.Draw(im)


def P(x, y):
    return (cx + x * S, y * S)


# ---- f-holes, either side of the waist ----
for side in (-1, 1):
    x0 = side * 62
    pts = [P(x0 + side * (8 * np.sin(k / 20 * np.pi * 2) * (1 - abs(k - 10) / 14)) , 592 + k * 5.6) for k in range(21)]
    dr.line(pts, fill=(6, 6, 10), width=4 * S, joint='curve')
    for (px, py), rr in ((pts[0], 5), (pts[-1], 6)):
        dr.ellipse([px - rr * S, py - rr * S, px + rr * S, py + rr * S], fill=(6, 6, 10))
    mx, my = pts[10]
    dr.line([(mx - 5 * S, my), (mx + 5 * S, my)], fill=(6, 6, 10), width=2 * S)

# ---- neck heel, pegbox and scroll, same blue ----
blue, dblue = (30, 92, 190), (8, 30, 85)
dr.rounded_rectangle([*P(-20, 118), *P(20, 380)], radius=10 * S, fill=dblue)
dr.rounded_rectangle([*P(-16, 40), *P(16, 132)], radius=6 * S, fill=blue, outline=(226, 214, 190), width=S)
dr.ellipse([*P(-18, 8), *P(18, 50)], fill=blue, outline=(226, 214, 190), width=S)  # the scroll, seen from the front
dr.arc([*P(-12, 14), *P(12, 44)], 200, 520, fill=dblue, width=3 * S)
dr.arc([*P(-6, 22), *P(6, 36)], 0, 300, fill=dblue, width=2 * S)
dr.rectangle([*P(-6, 46), *P(6, 126)], fill=(10, 8, 8))   # the pegbox opening
# brass tuners and their keys, two per side
for k in range(4):
    side = -1 if k % 2 == 0 else 1
    y = 60 + (k // 2) * 34 + (8 if side > 0 else 0)
    dr.rectangle([*P(min(side * 16, side * 30), y - 2), *P(max(side * 16, side * 30), y + 2)], fill=(170, 135, 60))
    kx = side * 36
    dr.ellipse([*P(kx - 7, y - 5), *P(kx + 7, y + 5)], fill=(205, 170, 95), outline=(120, 90, 40), width=S)

# ---- soft shadows of the fingerboard and tailpiece on the top ----
shl = Image.new('L', im.size, 0)
sd = ImageDraw.Draw(shl)
sd.polygon([P(-13 + 7, 380), P(13 + 7, 380), P(25 + 8, 586), P(-25 + 8, 586)], fill=170)
sd.polygon([P(-23 + 6, 694), P(23 + 6, 694), P(12 + 6, 824), P(-12 + 6, 824)], fill=150)
shl = np.asarray(shl.filter(ImageFilter.GaussianBlur(6 * S)), float) / 255 * body
im = Image.fromarray(np.clip(np.asarray(im, float) * (1 - 0.75 * shl[..., None]), 0, 255).astype(np.uint8))
dr = ImageDraw.Draw(im)

# ---- ebony fingerboard over the neck and onto the body ----
fb = [P(-13, 130), P(13, 130), P(25, 580), P(-25, 580)]
dr.polygon(fb, fill=(24, 20, 18))
dr.line([P(-13, 130), P(-25, 580)], fill=(60, 52, 46), width=S)
dr.rectangle([*P(-14, 127), *P(14, 132)], fill=(235, 228, 210))  # nut

# ---- bridge, tailpiece, tail wire and endpin ----
dr.ellipse([*P(-44, 640), *P(44, 660)], fill=(5, 14, 40))  # the bridge's shadow
dr.polygon([P(-40, 648), P(40, 648), P(32, 616), P(-32, 616)], fill=(214, 182, 128))
dr.polygon([P(-32, 616), P(32, 616), P(26, 594), P(-26, 594)], fill=(228, 198, 148))
for hx in (-12, 12):
    dr.ellipse([*P(hx - 5, 620), *P(hx + 5, 630)], fill=(70, 50, 30))
dr.rectangle([*P(-7, 636), *P(7, 648)], fill=(70, 50, 30))
dr.rectangle([*P(-41, 646), *P(-27, 651)], fill=(190, 160, 110))
dr.rectangle([*P(27, 646), *P(41, 651)], fill=(190, 160, 110))
dr.polygon([P(-23, 690), P(23, 690), P(12, 818), P(-12, 818)], fill=(22, 18, 16))
dr.line([P(-23, 690), P(-12, 818)], fill=(70, 62, 56), width=S)
dr.line([P(0, 818), P(0, 889)], fill=(40, 40, 40), width=2 * S)
dr.rectangle([*P(-4, 889), *P(4, 932)], fill=(170, 175, 182))
dr.ellipse([*P(-6, 926), *P(6, 940)], fill=(30, 30, 30))

# ---- strings: nut to bridge to tailpiece ----
for k in range(4):
    a, b, c = -6 + 4 * k, -21 + 14 * k, -13 + 8.7 * k
    w = (2.0 - 0.3 * k) * S
    dr.line([P(a, 130), P(b, 594)], fill=(200, 204, 210), width=int(round(w)))
    dr.line([P(b, 594), P(c, 694)], fill=(170, 174, 180), width=int(round(w)))
    dr.line([P(a, 70 + 14 * k), P(a, 130)], fill=(150, 150, 155), width=S)

# ---- the logo on the upper bout, as on the HH headstock ----
try:
    f = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf', 15 * S)
    dr.text(P(30, 430), 'vr.fx', font=f, fill=(235, 238, 245))
except OSError:
    pass

im = im.filter(ImageFilter.GaussianBlur(0.6)).resize((330, 960), Image.LANCZOS)
im.save(sys.argv[1] if len(sys.argv) > 1 else 'vrfx-upright.jpg', quality=90)
