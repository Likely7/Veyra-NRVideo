"""Picture quality of the original Veyra against this build, from the same paused frame.

The same rules as include/veyra/diagnostics/ImageQuality.h (Settings > Compare
with original > Picture quality), repeated with NumPy so a session can be
re-checked outside the app:

    python3 harness.py image-quality --work-dir "<Documents>/Veyra Compare/<session>"

reads image-quality/original.png and image-quality/fork.png (Pillow is needed for
PNG) and writes image-quality-check.json next to them.

Every number is a proxy. SSIM and PSNR say how alike the two pictures are, not
which one looks better. Sharpness also rises with over-sharpening, and the noise
estimate counts fine texture as noise.
"""

from __future__ import annotations

import math

import numpy as np

FOLDER = "image-quality"
REPORT_FILE = "image-quality.json"
REPORT_SCHEMA = "veyra-image-quality/1"
CHECK_FILE = "image-quality-check.json"
CHECK_SCHEMA = "veyra-image-quality-check/1"

BT709_LUMA = np.array([0.2126, 0.7152, 0.0722], dtype=np.float64)
SSIM_C1 = 6.5025
SSIM_C2 = 58.5225
SSIM_WINDOW = 11
SSIM_SIGMA = 1.5
CHANGED_LEVELS = 3.0
RELATIVE_NOISE_FLOOR = 0.02
MIN_ALIGNMENT = 0.5
MAX_SHIFT = 24

# key, label, unit, better, floor: as metricInfo() in ImageQuality.h.
METRICS = (
    ("sharpness", "Sharpness (Laplacian variance)", "", "higher", 1.0),
    ("edges", "Edge strength (mean gradient)", "lv/px", "higher", 0.02),
    ("noise", "Noise estimate", "lv", "lower", 0.05),
    ("mean_luma", "Mean brightness", "lv", "neutral", 0.5),
    ("contrast", "Contrast (luma std. dev.)", "lv", "neutral", 0.5),
    ("colourfulness", "Colourfulness", "", "neutral", 0.5),
    ("clipped_white", "Clipped highlights", "%", "lower", 0.05),
    ("crushed_black", "Crushed blacks", "%", "lower", 0.05),
)

METHOD = (
    "BT.709 coded luma; Gaussian SSIM (11x11, sigma 1.5, valid region); PSNR against 255; "
    "area resize to the smaller capture, then the integer offset with the best normalised "
    "cross-correlation (+-24 px) and a crop to the overlap. Proxies, not perceived quality."
)


def luma(image):
    return np.asarray(image, dtype=np.float64) @ BT709_LUMA


def _area_matrix(source, target):
    scale = source / target
    matrix = np.zeros((target, source), dtype=np.float64)
    for out in range(target):
        start, end = out * scale, (out + 1) * scale
        for src in range(max(0, int(math.floor(start))), min(source - 1, int(math.ceil(end)) - 1) + 1):
            weight = min(end, src + 1) - max(start, src)
            if weight > 1e-12:
                matrix[out, src] = weight
        matrix[out] /= matrix[out].sum()
    return matrix


def resize_area(image, width, height):
    image = np.asarray(image, dtype=np.uint8)
    if image.shape[1] == width and image.shape[0] == height:
        return image
    rows = _area_matrix(image.shape[0], height)
    cols = _area_matrix(image.shape[1], width)
    out = np.einsum("yh,hwc,xw->yxc", rows, image.astype(np.float64), cols)
    # As ImageQuality.h: round half up, with a bias that settles exact ties the
    # same way whatever the summation order.
    return np.clip(np.floor(out + 0.5 + 1e-6), 0, 255).astype(np.uint8)


def correlation(reference, candidate, dx, dy, step=1):
    height, width = reference.shape
    x0, y0 = max(0, -dx), max(0, -dy)
    x1, y1 = min(width, candidate.shape[1] - dx), min(height, candidate.shape[0] - dy)
    if x1 - x0 < 8 or y1 - y0 < 8:
        return -1.0
    a = reference[y0:y1:step, x0:x1:step]
    b = candidate[y0 + dy:y1 + dy:step, x0 + dx:x1 + dx:step]
    va = float(np.sum(np.square(a - a.mean())))
    vb = float(np.sum(np.square(b - b.mean())))
    if va <= 1e-9 and vb <= 1e-9:
        return 1.0
    if va <= 1e-9 or vb <= 1e-9:
        return 0.0
    return float(np.sum((a - a.mean()) * (b - b.mean())) / math.sqrt(va * vb))


def _halve(plane):
    height, width = plane.shape[0] // 2 * 2, plane.shape[1] // 2 * 2
    p = plane[:height, :width]
    return 0.25 * (p[0::2, 0::2] + p[0::2, 1::2] + p[1::2, 0::2] + p[1::2, 1::2])


def find_shift(reference, candidate, max_shift=MAX_SHIFT):
    def search(a, b, cx, cy, radius, step):
        best = (cx, cy, -2.0)
        for dy in range(cy - radius, cy + radius + 1):
            for dx in range(cx - radius, cx + radius + 1):
                score = correlation(a, b, dx, dy, step)
                closer = abs(dx) + abs(dy) < abs(best[0]) + abs(best[1])
                if score > best[2] + 1e-9 or (abs(score - best[2]) <= 1e-9 and closer):
                    best = (dx, dy, score)
        return best

    height, width = reference.shape
    if width >= 256 and height >= 256 and max_shift >= 4:
        coarse = search(_halve(_halve(reference)), _halve(_halve(candidate)), 0, 0, (max_shift + 3) // 4, 1)
        step = 2 if width * height > 1_000_000 else 1
        dx, dy, score = search(reference, candidate, coarse[0] * 4, coarse[1] * 4, 4, step)
        if step != 1:
            score = correlation(reference, candidate, dx, dy, 1)
        return dx, dy, score
    return search(reference, candidate, 0, 0, max_shift, 1)


def crop_overlap(reference, candidate, dx, dy):
    height, width = reference.shape[:2]
    x0, y0 = max(0, -dx), max(0, -dy)
    x1, y1 = min(width, candidate.shape[1] - dx), min(height, candidate.shape[0] - dy)
    return reference[y0:y1, x0:x1], candidate[y0 + dy:y1 + dy, x0 + dx:x1 + dx]


def _gaussian():
    offsets = np.arange(SSIM_WINDOW, dtype=np.float64) - SSIM_WINDOW // 2
    window = np.exp(-(offsets ** 2) / (2 * SSIM_SIGMA ** 2))
    return window / window.sum()


def _filter_valid(plane, window):
    k = len(window)
    rows = sum(window[i] * plane[:, i:plane.shape[1] - k + 1 + i] for i in range(k))
    return sum(window[i] * rows[i:rows.shape[0] - k + 1 + i, :] for i in range(k))


def ssim(a, b):
    if a.shape != b.shape or a.shape[0] < SSIM_WINDOW or a.shape[1] < SSIM_WINDOW:
        return None
    window = _gaussian()
    ma, mb = _filter_valid(a, window), _filter_valid(b, window)
    va = _filter_valid(a * a, window) - ma * ma
    vb = _filter_valid(b * b, window) - mb * mb
    cov = _filter_valid(a * b, window) - ma * mb
    value = ((2 * ma * mb + SSIM_C1) * (2 * cov + SSIM_C2)) / ((ma * ma + mb * mb + SSIM_C1) * (va + vb + SSIM_C2))
    return float(value.mean())


def psnr(mse):
    return None if not mse > 0 else 10.0 * math.log10(255.0 * 255.0 / mse)


def similarity(a, b):
    ya, yb = luma(a), luma(b)
    d = ya - yb
    mse_y = float(np.mean(d * d))
    mse_rgb = float(np.mean(np.square(a.astype(np.float64) - b.astype(np.float64))))
    return {
        "mse_y": mse_y,
        "mse_rgb": mse_rgb,
        "mae_y": float(np.mean(np.abs(d))),
        "psnr_y": psnr(mse_y),
        "psnr_rgb": psnr(mse_rgb),
        "ssim_y": ssim(ya, yb),
        "changed_percent": float(100.0 * np.mean(np.abs(d) > CHANGED_LEVELS + 1e-9)),
        "max_luma_diff": float(np.max(np.abs(d))) if d.size else 0.0,
    }


def stats(image):
    image = np.asarray(image, dtype=np.uint8)
    y = luma(image)
    rgb = image.astype(np.float64)
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    rg, yb = r - g, 0.5 * (r + g) - b
    out = {
        "mean_luma": float(y.mean()),
        "contrast": float(math.sqrt(max(0.0, float(np.mean(y * y)) - float(y.mean()) ** 2))),
        "clipped_white": float(100.0 * np.mean(np.any(image >= 254, axis=2))),
        "crushed_black": float(100.0 * np.mean(np.all(image <= 1, axis=2))),
        "colourfulness": float(math.sqrt(max(0.0, rg.var()) + max(0.0, yb.var())) + 0.3 * math.hypot(rg.mean(), yb.mean())),
        "sharpness": 0.0,
        "edges": 0.0,
        "noise": 0.0,
    }
    if y.shape[0] >= 3 and y.shape[1] >= 3:
        c = y[1:-1, 1:-1]
        l, rr, u, d = y[1:-1, :-2], y[1:-1, 2:], y[:-2, 1:-1], y[2:, 1:-1]
        ul, ur, dl, dr = y[:-2, :-2], y[:-2, 2:], y[2:, :-2], y[2:, 2:]
        laplacian = l + rr + u + d - 4 * c
        gx = (ur + 2 * rr + dr) - (ul + 2 * l + dl)
        gy = (dl + 2 * d + dr) - (ul + 2 * u + ur)
        noise = np.abs(ul - 2 * u + ur - 2 * l + 4 * c - 2 * rr + dl - 2 * d + dr)
        out["sharpness"] = float(max(0.0, laplacian.var()))
        out["edges"] = float(np.mean(np.sqrt(gx * gx + gy * gy) / 8.0))
        out["noise"] = float(math.sqrt(math.pi / 2.0) * noise.sum() / (6.0 * c.size))
    return out


def verdict(better, floor, original, fork, spread_original=0.0, spread_fork=0.0):
    if better == "neutral":
        return 0
    delta = fork - original
    noise = max(floor, abs(original) * max(RELATIVE_NOISE_FLOOR, spread_original + spread_fork))
    if abs(delta) < noise:
        return 0
    return -1 if (better == "lower") == (delta < 0) else 1


def compare_pair(original, fork):
    original = np.asarray(original, dtype=np.uint8)
    fork = np.asarray(fork, dtype=np.uint8)
    height = min(original.shape[0], fork.shape[0])
    width = min(original.shape[1], fork.shape[1])
    a, b = resize_area(original, width, height), resize_area(fork, width, height)
    dx, dy, score = find_shift(luma(a), luma(b))
    ca, cb = crop_overlap(a, b, dx, dy)
    so, sf = stats(ca), stats(cb)
    rows = []
    for key, label, unit, better, floor in METRICS:
        rows.append({"key": key, "label": label, "unit": unit, "better": better, "original": so[key], "fork": sf[key],
                     "delta": sf[key] - so[key], "verdict": verdict(better, floor, so[key], sf[key])})
    return {
        "original_size": [int(original.shape[1]), int(original.shape[0])],
        "fork_size": [int(fork.shape[1]), int(fork.shape[0])],
        "compared_size": [int(ca.shape[1]), int(ca.shape[0])],
        "resized": bool(original.shape != fork.shape),
        "shift": {"dx": int(dx), "dy": int(dy), "score": float(score)},
        "aligned": bool(score >= MIN_ALIGNMENT),
        "similarity": similarity(ca, cb),
        "metrics": rows,
        "method": METHOD,
    }


def agreement(app_report, check):
    """Largest differences between the app's image-quality.json and this recomputation.

    The app writes the PNGs it measured, so the same files must give the same
    numbers up to float rounding (the app keeps luma as float32).
    """
    out = {"schema_ok": app_report.get("schema") == REPORT_SCHEMA, "same_shift": False, "max_relative_difference": None}
    if not out["schema_ok"]:
        return out
    shift = app_report.get("shift", {})
    out["same_shift"] = shift.get("dx") == check["shift"]["dx"] and shift.get("dy") == check["shift"]["dy"]
    worst = 0.0
    pairs = [(app_report.get("similarity", {}).get(key), check["similarity"][key])
             for key in ("ssim_y", "psnr_y", "psnr_rgb", "mae_y", "changed_percent")]
    app_rows = {row.get("key"): row for row in app_report.get("metrics", [])}
    for row in check["metrics"]:
        mine = app_rows.get(row["key"], {})
        pairs.append((mine.get("original"), row["original"]))
        pairs.append((mine.get("fork"), row["fork"]))
    for app_value, value in pairs:
        if app_value is None or value is None:
            if app_value != value:
                worst = math.inf
            continue
        worst = max(worst, abs(app_value - value) / max(1.0, abs(value)))
    out["max_relative_difference"] = worst
    return out
