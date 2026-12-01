# Generates pre-baked soft-edge PNG assets for ClassicIntro.qml and LightIntro.qml.
# Qt's default software scene graph has no shader effects, so all glows, fine rings,
# outline silhouettes and soft diffuse halos are pre-baked here in linear light.
import sys
from pathlib import Path
import numpy as np
from PIL import Image, ImageFilter

ROOT = Path(__file__).resolve().parents[2]
OUT = Path(sys.argv[1]) if len(sys.argv) > 1 else (ROOT / 'qml/Veyra')


def to_srgb(c):
    c = np.clip(c, 0.0, 1.0)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * (c ** (1.0 / 2.4)) - 0.055)


def to_linear(hex_code):
    s = np.array([int(hex_code[i:i + 2], 16) for i in (1, 3, 5)], dtype=np.float64) / 255.0
    return np.where(s <= 0.04045, s / 12.92, ((s + 0.055) / 1.055) ** 2.4)


def save_premul(name, premul):
    a = np.clip(premul[..., 3], 0.0, 1.0)
    rgb = premul[..., :3] / np.maximum(a, 1e-6)[..., None]
    data = np.dstack([to_srgb(rgb), a])
    Image.fromarray(np.round(data * 255.0).astype(np.uint8), 'RGBA').save(OUT / name, optimize=True)


def layer(rgb, alpha):
    return np.dstack([alpha[..., None] * rgb, alpha])


# --- 1. Classic Intro: restrained radial halos (amber & cool white) ------------
def make_halo(filename, core_hex, outer_hex, peak=0.46):
    size = 512
    y, x = np.mgrid[0:size, 0:size].astype(np.float64) + 0.5
    r = np.hypot(x - size / 2, y - size / 2) / (size / 2)
    a_core = peak * np.exp(-(r / 0.34) ** 2)
    a_wide = (peak * 0.35) * np.exp(-(r / 0.68) ** 2)
    edge_fade = np.clip((1.0 - r) / 0.14, 0.0, 1.0)
    p = layer(to_linear(core_hex), a_core * edge_fade) + layer(to_linear(outer_hex), a_wide * edge_fade)
    save_premul(filename, p)


make_halo('intro-classic-glow-amber.png', '#FF9B54', '#FF7828', peak=0.42)
make_halo('intro-classic-glow-white.png', '#FFFFFF', '#C8D2E8', peak=0.34)


# --- 2. Classic Intro: precision optical calibration ring ----------------------
def make_ring(filename, hex_code, radius_frac=0.86, width_px=2.2, gap_angles=None):
    size = 512
    y, x = np.mgrid[0:size, 0:size].astype(np.float64) + 0.5
    dx, dy = x - size / 2, y - size / 2
    r = np.hypot(dx, dy)
    rad = (size / 2) * radius_frac
    dist = np.abs(r - rad)
    core = np.clip(1.0 - dist / (width_px * 0.7), 0.0, 1.0) ** 1.4
    soft = 0.25 * np.exp(-(dist / (width_px * 3.0)) ** 2)
    alpha = np.clip(core + soft, 0.0, 1.0)
    if gap_angles:
        ang = (np.degrees(np.arctan2(dy, dx)) + 360.0) % 360.0
        for center, half in gap_angles:
            delta = np.abs(((ang - center + 180.0) % 360.0) - 180.0)
            mask = np.clip((delta - (half - 3.0)) / 6.0, 0.0, 1.0)
            alpha *= mask
    save_premul(filename, layer(to_linear(hex_code), alpha))


make_ring('intro-classic-ring-amber.png', '#FF9952', radius_frac=0.86, width_px=2.2)
make_ring('intro-classic-ring-white.png', '#F3F4F8', radius_frac=0.86, width_px=2.0)


# --- 3. Classic Intro: crisp outline silhouette derived from logo.png ----------
logo = Image.open(OUT / 'logo.png').convert('RGBA')
logo_hi = logo.resize((logo.width * 2, logo.height * 2), Image.LANCZOS)
# Clean interior weathered dust speckles via morphological closing before edge extract
a_bin = logo_hi.split()[3].point(lambda p: 255 if p > 110 else 0)
a_clean = a_bin.filter(ImageFilter.MaxFilter(11)).filter(ImageFilter.MinFilter(11))
# Remove tiny isolated exterior dust specks via opening
a_clean = a_clean.filter(ImageFilter.MinFilter(5)).filter(ImageFilter.MaxFilter(5))
dil = np.asarray(a_clean.filter(ImageFilter.MaxFilter(5)), dtype=np.float64) / 255.0
ero = np.asarray(a_clean.filter(ImageFilter.MinFilter(5)), dtype=np.float64) / 255.0
edge = np.clip((dil - ero) * 1.1, 0.0, 1.0)
edge_img = Image.fromarray(np.round(edge * 255.0).astype(np.uint8), 'L').filter(ImageFilter.GaussianBlur(0.65))
edge = np.asarray(edge_img, dtype=np.float64) / 255.0
save_premul('intro-classic-outline.png', layer(to_linear('#FFFFFF'), edge))


# --- 4. Light Intro: morning atelier radial mist & aperture rings --------------
size = 768
y, x = np.mgrid[0:size, 0:size].astype(np.float64) + 0.5
u = (x - size / 2) / (size / 2)
v = (y - size / 2) / (size / 2)
r = np.hypot(u, v)
edge_fade = np.clip((1.0 - r) / 0.2, 0.0, 1.0)
# Warm sunlit top-left lobe + cool calm lower-right mist (very subtle, airy)
r_warm = np.hypot(u + 0.14, v + 0.12)
r_cool = np.hypot(u - 0.16, v - 0.10)
a_warm = 0.24 * np.exp(-(r_warm / 0.56) ** 2) * edge_fade
a_cool = 0.18 * np.exp(-(r_cool / 0.62) ** 2) * edge_fade
mist = layer(to_linear('#F6B984'), a_warm) + layer(to_linear('#A6C4EA'), a_cool)
save_premul('intro-light-mist.png', mist)

# Subtle aperture arcs for LightIntro (segmented precision circles)
make_ring('intro-light-ring-warm.png', '#E56717', radius_frac=0.84, width_px=2.2,
          gap_angles=[(35, 16), (155, 16), (275, 16)])
make_ring('intro-light-ring-slate.png', '#475569', radius_frac=0.74, width_px=1.6,
          gap_angles=[(95, 18), (215, 18), (335, 18)])

print('Generated classic & light intro PNG assets ->', OUT)
