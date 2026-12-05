# Generates qml/Veyra/backdrop-light.png and backdrop-light-strong.png, the window
# background for the 浅色 (light) palette: a calm, low-glare alabaster/paper radial
# gradient computed in float with fine triangular dithering so 8-bit displays show
# zero contour rings. Fixed seed, reproducible.
import sys
from pathlib import Path
import numpy as np
from PIL import Image

OUT = Path(sys.argv[1]) if len(sys.argv) > 1 else Path('qml/Veyra')
W, H = 1280, 800

y, x = np.mgrid[0:H, 0:W].astype(np.float64) + 0.5
r = np.sqrt(((x - 0.12 * W) / (1.2 * W)) ** 2 + (y / (0.9 * H)) ** 2)
r = np.clip(r, 0, 1)


def render(stops, filename, seed):
    img = np.zeros((H, W, 3), dtype=np.float64)
    pos = [s[0] for s in stops]
    for c in range(3):
        img[..., c] = np.interp(r, pos, [s[1][c] for s in stops])
    rng = np.random.default_rng(seed)
    grain = rng.random((H, W)) + rng.random((H, W)) - 1.0  # triangular -1..1
    img += 0.45 * grain[..., None]
    out = np.clip(np.round(img), 0, 255).astype(np.uint8)
    Image.fromarray(out, 'RGB').save(OUT / filename, optimize=True)


# Level 1 (default): gentle studio paper wash
render([(0.0, (0xF9, 0xFA, 0xFC)),
        (0.48, (0xF1, 0xF3, 0xF7)),
        (1.0, (0xE7, 0xEB, 0xF2))],
       'backdrop-light.png', 20261201)

# Level 2 (strong): richer sunlit-corner gradient
render([(0.0, (0xFF, 0xFF, 0xFF)),
        (0.45, (0xEE, 0xF1, 0xF7)),
        (1.0, (0xDB, 0xE2, 0xED))],
       'backdrop-light-strong.png', 20261202)

print('backdrop-light.png, backdrop-light-strong.png ->', OUT)
