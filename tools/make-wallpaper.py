#!/usr/bin/env python3
"""Render the FOS home landscape: a large planet over dunes, from procedural noise only."""
import sys
import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter, map_coordinates

W, H, SS = 1280, 720, 2
rng = np.random.default_rng(11)


def spectral(size, slope, low=1):
    f = np.hypot(np.fft.fftfreq(size)[:, None], np.fft.rfftfreq(size)[None]) * size
    amp = np.where(f >= low, np.maximum(f, 1.0) ** -slope, 0)
    out = np.fft.irfft2(np.fft.rfft2(rng.standard_normal((size, size))) * amp, (size, size))
    return (out - out.mean()) / out.std()


def sample(tex, x, y):
    n = tex.shape[0]
    return map_coordinates(tex, [np.mod(y, n), np.mod(x, n)], order=1, mode="grid-wrap")


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


w, h = W * SS, H * SS
u, v = np.meshgrid((np.arange(w) + 0.5) / SS, (np.arange(h) + 0.5) / SS)
soft, fine = spectral(1024, 2.3), spectral(1024, 1.7, 3)

# Sky with a warm glow behind the planet and long, wind-drawn cloud.
px, py, pr = 1012.0, 268.0, 206.0
distance = np.hypot((u - px) / 1.25, v - py)
glow = np.exp(-(distance / 330.0) ** 1.6)
horizon = np.exp(-((v - 290) / 120.0) ** 2)
sky = np.array([0.045, 0.040, 0.046]) + glow[..., None] * np.array([0.50, 0.30, 0.185]) + \
    (horizon * smooth(250, 1000, u))[..., None] * np.array([0.27, 0.155, 0.09])
cloud = sample(soft, u * 0.42 + 90, v * 1.5 + 200) * 0.7 + sample(fine, u * 0.6, v * 2.3) * 0.3
cloud = smooth(0.25, 1.9, cloud) * smooth(330, 900, u)
image = sky * (1 + 0.5 * cloud[..., None]) + cloud[..., None] * glow[..., None] * np.array([0.17, 0.10, 0.065])

# Planet: a textured sphere lit from the upper left.
dx, dy = (u - px) / pr, (v - py) / pr
rr = dx * dx + dy * dy
z = np.sqrt(np.clip(1 - rr, 0, 1))
light = np.array([-0.62, -0.60, 0.50]) / np.linalg.norm([-0.62, -0.60, 0.50])
lit = np.clip(dx * light[0] + dy * light[1] + z * light[2], 0, 1)
lon, lat = np.arctan2(dx, z + 1e-6), np.arcsin(np.clip(dy, -1, 1))
surface = sample(soft, lon * 150 + lat * 60 + 400, lat * 260 + 100) * 0.6 + sample(fine, lon * 210, lat * 330) * 0.4
albedo = 0.83 + 0.085 * surface
body = (0.10 + 0.98 * lit ** 0.85)[..., None] * albedo[..., None] * np.array([0.97, 0.70, 0.49])
body += ((1 - z) ** 3 * lit ** 0.5)[..., None] * np.array([0.30, 0.22, 0.15])
haze = smooth(150, 330, v)[..., None] * 0.55
body = body * (1 - haze) + (sky * 1.15) * haze
edge = smooth(1 + 1.2 / pr, 1 - 1.2 / pr, np.sqrt(rr))[..., None]
image = image * (1 - edge) + body * edge
image += (np.exp(-np.clip(np.sqrt(rr) - 1, 0, 9) * 13) * (1 - edge[..., 0]) * np.clip(-(dx + dy) * 0.6 + 0.35, 0, 1))[..., None] * np.array([0.30, 0.19, 0.11])
band = (cloud * smooth(190, 370, v) * 0.55)[..., None]
image = image * (1 - band) + np.array([0.47, 0.30, 0.20]) * band

# Small moon.
mx, my = (u - 752) / 17.5, (v - 150) / 17.5
mr = mx * mx + my * my
mz = np.sqrt(np.clip(1 - mr, 0, 1))
moon = (0.09 + 0.52 * np.clip(mx * 0.75 - my * 0.35 + mz * 0.45, 0, 1))[..., None] * np.array([0.92, 0.70, 0.54])
moon_edge = smooth(1.07, 0.95, np.sqrt(mr))[..., None]
image = image * (1 - moon_edge) + moon * moon_edge


# Dunes: a height field in perspective, resolved with a running horizon per column.
def ground(x, d):
    warp = sample(soft, x * 0.20 + 300, d * 0.20) * 26
    ridge = 1 - np.abs(sample(soft, (x + warp) * 0.17, d * 0.13 + 500)) * 0.95
    ridge = np.maximum(ridge, -0.3)
    height = 52 * ridge * smooth(200, 800, d) + 14 * sample(soft, x * 0.09 + 700, d * 0.09)
    height += 165 * np.exp(-np.abs((x + 150) / 330) ** 1.5 - ((d - 1500) / 420) ** 2)
    height += 225 * np.exp(-np.abs((x - 1150) / 420) ** 1.4 - ((d - 1900) / 480) ** 2) * (1 + 0.16 * sample(soft, x * 0.5, d * 0.5))
    near = smooth(330, 120, d)
    height += near * (62 * np.exp(-((x - 120) / 85) ** 2) + 2.6 * sample(fine, x * 2.3, d * 2.3) + 5 * sample(soft, x * 1.2, d * 1.2))
    return height + 0.35 * sample(fine, x * 1.1, d * 1.1)


focal, eye, sky_line = 900.0, 150.0, 268.0
depth = np.geomspace(105, 5200, 1500)
column = (np.arange(w) + 0.5) / SS - 640
X = column[:, None] * depth[None] / focal
D = np.broadcast_to(depth, X.shape)
G = ground(X, D)
screen = sky_line + (eye - G) * focal / depth
running = np.minimum.accumulate(screen, axis=1)
rows = (np.arange(h) + 0.5) / SS
index = np.empty((h, w), dtype=np.int64)
for c in range(w):
    index[:, c] = np.searchsorted(-running[c], -rows, side="left")
hit = index < len(depth)
index = np.minimum(index, len(depth) - 1)
cols = np.broadcast_to(np.arange(w), index.shape)
x, d = X[cols, index], depth[index]
e = 1.5 + d * 0.004
nx = -(ground(x + e, d) - ground(x - e, d)) / (2 * e)
nd = -(ground(x, d + e) - ground(x, d - e)) / (2 * e)
norm = np.sqrt(nx * nx + nd * nd + 1)
sun = np.array([0.86, 0.30, 0.30])  # Low light from the right, behind the ridges.
sun /= np.linalg.norm(sun)
shade = np.clip((nx * sun[0] + nd * sun[1] + sun[2]) / norm, 0, 1)
ripple = sample(fine, x * 1.7, d * 3.1) * smooth(2200, 300, d) * 0.035
land = (0.03 + 1.45 * shade ** 1.35 + ripple)[..., None] * np.array([0.88, 0.55, 0.35])
land *= (smooth(120, 420, d) * 0.93 + 0.07)[..., None]
fog = (1 - np.exp(-np.maximum(d - 500, 0) / 2600.0))[..., None]
fog_color = np.array([0.40, 0.245, 0.155]) * (0.25 + 0.95 * smooth(150, 950, u))[..., None]
land = land * (1 - fog) + fog_color * fog
hit = hit[..., None]
image = np.where(hit, land, image)

# Leave calm, dark space for the interface on the left and at the bottom.
base = np.array([0.040, 0.040, 0.049])
left = smooth(700, 130, u)[..., None] * 0.94
image = image * (1 - left) + base * left
low = smooth(318, 452, v)[..., None]
image = image * (1 - low) + base * low
top = smooth(90, 0, v)[..., None] * 0.5
image = image * (1 - top) + base * top
right = smooth(1180, 1330, u)[..., None] * 0.35
image = image * (1 - right) + base * right

image = np.clip(image, 0, 1)
image = image.reshape(H, SS, W, SS, 3).mean(axis=(1, 3)) * 255
image += (rng.random((H, W, 1)) - 0.5) * 1.0
Image.fromarray(np.clip(image + 0.5, 0, 255).astype(np.uint8)).save(sys.argv[1])
