# Generates qml/Veyra/logo-light.png from qml/Veyra/logo.png for the light color (light)
# palette. Preserves the exact 3:2 canvas, bounding box, and weathered pixel-gamepad
# silhouette while shifting the body to refined deep slate-graphite (#181C26 -> #2B3242)
# with a subtle directional highlight so it reads crisply on light surfaces.
import sys
from pathlib import Path
import numpy as np
from PIL import Image

SRC = Path(sys.argv[1]) if len(sys.argv) > 1 else Path('qml/Veyra/logo.png')
OUT = Path(sys.argv[2]) if len(sys.argv) > 2 else Path('qml/Veyra/logo-light.png')

orig = Image.open(SRC).convert('RGBA')
# Upscale 2x with crisp LANCZOS (matching logo-dusk.png's 720x480 resolution)
hi = orig.resize((orig.width * 2, orig.height * 2), Image.LANCZOS)
arr = np.asarray(hi, dtype=np.float64) / 255.0
alpha = arr[..., 3]
H, W = alpha.shape

# Subtle top-to-bottom slate graphite gradient across the gamepad body
ys, xs = np.where(alpha > 0.25)
y0, y1 = float(ys.min()), float(ys.max())
v = np.clip((np.arange(H, dtype=np.float64)[:, None] - y0) / max(1.0, y1 - y0), 0.0, 1.0)
top_rgb = np.array([0x24, 0x2A, 0x38], dtype=np.float64) / 255.0
bot_rgb = np.array([0x14, 0x18, 0x22], dtype=np.float64) / 255.0
rgb = top_rgb * (1.0 - v[..., None]) + bot_rgb * v[..., None]

# Preserve subtle internal luminance texture from original white distressed logo
orig_luma = (0.299 * arr[..., 0] + 0.587 * arr[..., 1] + 0.114 * arr[..., 2])
tex = np.clip((orig_luma - 0.85) * 0.22, -0.04, 0.04)
rgb = np.clip(rgb + tex[..., None], 0.0, 1.0)

out = np.dstack([rgb, alpha])
Image.fromarray(np.round(out * 255.0).astype(np.uint8), 'RGBA').save(OUT, optimize=True)
print(OUT, (W, H))
