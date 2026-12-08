#!/usr/bin/env python3
"""Build a targeted face-swap pack (see include/veyra/beauty/FaceSwapPack.h).

Pairs are formed positionally from the sorted files of --target-dir (the face
that gets replaced, e.g. Lucia) and --source-dir (the face that replaces her).
When one side has a single image it is broadcast to every pair; otherwise the
counts must match. One pair per (target, source) image; use 4-6 angles
(front, left/right 45, left/right profile, up/down) for the widest coverage -
the runtime picks the enrolled pose nearest the live face and fades the swap
out beyond the node's pose range.

Each pair is aligned to the same square crop the runtime warp uses
(face box long side x 1.30, eye line levelled), the source crop is
colour-matched to the target crop, and the manifest records pose proxies and,
with --rec-model, the target identity embedding (ArcFace w600k_mbf; the same
normalisation the runtime scorer uses). The reported self/negative scores
calibrate the pack's default identity threshold.

Output pack directory:
    pack.txt             token manifest v1 (read strictly by the C++ loader)
    e{i}_target.rgba     aligned target crop, raw RGBA8
    e{i}_source.rgba     aligned, colour-matched source crop, raw RGBA8
    e{i}_*.png           previews (ignored by the loader)

Models never enter the source tree: --model is the YuNet ONNX (searched in
the donor/install runtime models by default), --rec-model the optional
w600k_mbf ONNX.
"""
import argparse
import math
import os
import statistics
import sys

import cv2
import numpy as np

IMAGE_EXTS = {".jpg", ".jpeg", ".png", ".webp", ".bmp"}
CROP_SCALE = 1.30  # must match kFaceSwapCropScale in FaceSwapPack.h


def find_default_models():
    here = os.path.dirname(os.path.abspath(__file__))
    candidates = []
    for root in (os.path.join(here, "..", "..", "..", "..", "out", "donor-225"),
                 "S:/Apps/Veyra",
                 os.path.join(here, "..", "..", "..", "..")):
        candidates.append(os.path.join(root, "Veyra-2.2.5-NVIDIA-win64-portable", "app", "runtime", "models",
                                       "face_detection_yunet_2023mar.onnx"))
        candidates.append(os.path.join(root, "app", "runtime", "models", "face_detection_yunet_2023mar.onnx"))
        candidates.append(os.path.join(root, "runtime_local", "models", "face_detection_yunet_2023mar.onnx"))
        candidates.append(os.path.join(root, "runtime", "models", "face_detection_yunet_2023mar.onnx"))
    for path in candidates:
        if os.path.isfile(path):
            return path
    return None


def list_images(directory):
    files = [os.path.join(directory, name) for name in os.listdir(directory)]
    return sorted(f for f in files if os.path.splitext(f)[1].lower() in IMAGE_EXTS)


def load_image(path):
    img = cv2.imread(path, cv2.IMREAD_COLOR)
    if img is None:
        raise SystemExit(f"cannot read image: {path}")
    return img


def detect_largest(detector, img):
    h, w = img.shape[:2]
    detector.setInputSize((w, h))
    ok, faces = detector.detect(img)
    if not ok or faces is None or len(faces) == 0:
        return None
    areas = faces[:, 2] * faces[:, 3]
    return faces[int(np.argmax(areas))]


def align_crop(img, face, size, matrix_out=None):
    """Square crop: box long side x CROP_SCALE around the box centre, eye line levelled.

    The returned matrix maps destination (crop) pixels to source pixels; when
    matrix_out is a list it also receives that matrix (for landmark transfer).
    """
    x, y, w, h = (float(face[0]), float(face[1]), float(face[2]), float(face[3]))
    re_x, re_y, le_x, le_y = float(face[4]), float(face[5]), float(face[6]), float(face[7])
    centre = np.array([x + w / 2.0, y + h / 2.0])
    side = max(w, h) * CROP_SCALE
    roll = math.atan2(le_y - re_y, le_x - re_x)
    cos_r, sin_r = math.cos(roll), math.sin(roll)
    # dst pixel (u, v) -> src: centre + R(roll) * ((u/size - .5) * side, (v/size - .5) * side)
    a = np.array([[cos_r, -sin_r], [sin_r, cos_r]]) * (side / size)
    t = centre - a @ np.array([size / 2.0, size / 2.0])
    m = np.hstack([a, t.reshape(2, 1)])
    if matrix_out is not None:
        matrix_out.append(m)
    # m maps destination (crop) pixels to source pixels, hence WARP_INVERSE_MAP.
    return cv2.warpAffine(img, m, (size, size), flags=cv2.INTER_LINEAR | cv2.WARP_INVERSE_MAP,
                          borderMode=cv2.BORDER_REPLICATE)


def landmarks_uv(face, m, size):
    """Detector landmarks (5 points) transferred into crop UV by the align matrix."""
    pts = np.array(face[4:14], dtype=np.float64).reshape(5, 2)
    a, t = m[:, :2], m[:, 2]
    uv = np.linalg.solve(a, (pts - t).T).T / size
    return uv.ravel()


def pose_proxies(face):
    # Detection row: x, y, w, h, then landmarks (right eye, left eye, nose,
    # right mouth corner, left mouth corner), then score. The runtime measures
    # the same proxies over the mesh contour box, which is roughly 0.85 of the
    # detector box, hence the scale so entry picking compares like with like.
    x, y, w, h = (float(face[0]), float(face[1]), float(face[2]), float(face[3]))
    re_x, re_y, le_x, le_y = float(face[4]), float(face[5]), float(face[6]), float(face[7])
    rm_x, rm_y, lm_x, lm_y = float(face[10]), float(face[11]), float(face[12]), float(face[13])
    eye_mid_x, eye_mid_y = (re_x + le_x) / 2.0, (re_y + le_y) / 2.0
    mouth_mid_y = (rm_y + lm_y) / 2.0
    yaw = (eye_mid_x - (x + w / 2.0)) / (0.85 * w) if w > 0 else 0.0
    pitch = (mouth_mid_y - eye_mid_y) / (0.85 * h) if h > 0 else 0.0
    return yaw, pitch


def colour_match(source_bgr, target_bgr):
    """Per-channel histogram matching inside the central face ellipse.

    The documented classic correction (FaceSwap/FaceFusion colour correction):
    map each source channel through its own CDF onto the target's, so the
    swapped face carries the target's lighting distribution, not just its mean.
    """
    size = source_bgr.shape[0]
    yy, xx = np.mgrid[0:size, 0:size]
    mask = (((xx - size / 2) / (0.36 * size)) ** 2 + ((yy - size / 2) / (0.38 * size)) ** 2) <= 1.0
    out = source_bgr.copy()
    for c in range(3):
        s_vals = source_bgr[:, :, c][mask].ravel()
        t_vals = target_bgr[:, :, c][mask].ravel()
        if s_vals.size == 0 or t_vals.size == 0:
            continue
        s_count = np.bincount(s_vals, minlength=256).astype(np.float64)
        t_count = np.bincount(t_vals, minlength=256).astype(np.float64)
        s_cdf = np.cumsum(s_count) / max(s_count.sum(), 1.0)
        t_cdf = np.cumsum(t_count) / max(t_count.sum(), 1.0)
        lut = np.interp(s_cdf, t_cdf, np.arange(256)).astype(np.uint8)
        out[:, :, c] = lut[source_bgr[:, :, c]]
    return out


# MediaPipe 468 outline subset in shapes order (contour, outer lips, left eye,
# right eye, left brow, right brow) - must match kOutline in
# shaders/BeautyMeshDecode.hlsl so runtime mesh points correspond by index.
K_OUTLINE = [
    10, 338, 297, 332, 284, 251, 389, 356, 454, 323, 361, 288, 397, 365, 379, 378, 400, 377, 152, 148, 176, 149,
    150, 136, 172, 58, 132, 93, 234, 127, 162, 21, 54, 103, 67, 109,
    61, 146, 91, 181, 84, 17, 314, 405, 321, 375, 291, 409, 270, 269, 267, 0, 37, 39, 40, 185,
    263, 249, 390, 373, 374, 380, 381, 382, 362, 398, 384, 385, 386, 387, 388, 466,
    33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246,
    276, 283, 282, 295, 285, 336, 296, 334, 293, 300,
    46, 53, 52, 65, 55, 107, 66, 105, 63, 70,
]


def load_landmarker(model_path):
    """MediaPipe FaceLandmarker (tasks) or None when unavailable."""
    if not model_path or not os.path.isfile(model_path):
        return None
    try:
        from mediapipe.tasks import python as mpt
        from mediapipe.tasks.python import vision
        options = vision.FaceLandmarkerOptions(
            base_options=mpt.BaseOptions(model_asset_path=model_path),
            running_mode=vision.RunningMode.IMAGE, num_faces=1, min_face_detection_confidence=0.5)
        return vision.FaceLandmarker.create_from_options(options)
    except Exception as exc:  # mediapipe absent in this python: affine fallback packs
        print(f"warning: face landmarker unavailable ({exc}); writing packs without triangles", file=sys.stderr)
        return None


def mesh_subset_uv(landmarker, img_bgr, matrix, size):
    """All 468 mesh landmarks of the largest face, in crop UV (or [])."""
    if landmarker is None:
        return []
    from mediapipe import Image as MPImage, ImageFormat
    h, w = img_bgr.shape[:2]
    rgb = cv2.cvtColor(img_bgr, cv2.COLOR_BGR2RGB)
    result = landmarker.detect(MPImage(image_format=ImageFormat.SRGB, data=rgb))
    if not result.face_landmarks:
        return []
    lm = result.face_landmarks[0][:468]
    pts = np.array([[lm[i].x * w, lm[i].y * h] for i in range(468)], dtype=np.float64)
    a, t = matrix[:, :2], matrix[:, 2]
    return (np.linalg.solve(a, (pts - t).T).T / size).ravel().tolist()


def delaunay_triangles(pts_uv):
    """Delaunay triangulation over a stable subset of the 468 points.

    Dense triangulations amplify per-point detector noise into local smears
    (measured on the GPU case), so the warp uses the outline points plus a
    strided interior subset - the classic sparse-landmark warp, just with
    MediaPipe's canonical indices. Triangle indices are canonical (0..467);
    the runtime reads live points from its full 468 buffer by the same index.
    """
    if len(pts_uv) < 3:
        return []
    try:
        from scipy.spatial import Delaunay
    except Exception:
        return []
    pts = np.array(pts_uv, dtype=np.float64).reshape(-1, 2)
    if len(pts) != 468:
        return []
    outline = set(K_OUTLINE)
    # Eye rings keep only their corners (first point is one corner in the
    # MediaPipe loop order; the ring's extreme-x points are the corners).
    left_eye = K_OUTLINE[56:72]
    right_eye = K_OUTLINE[72:88]
    corners = set()
    for ring in (left_eye, right_eye):
        ring = list(ring)
        corners.add(min(ring, key=lambda i: pts[i][0]))
        corners.add(max(ring, key=lambda i: pts[i][0]))
    nose = [168, 197, 6, 102, 115, 131, 134, 156, 165, 209, 217, 236, 240, 250, 258, 262, 275, 281]
    # Central-face ellipse from the YuNet landmarks of the same face is not
    # available here; use the subset points' own extent instead.
    ex = (pts[263][0] + pts[33][0]) / 2.0
    ey = (pts[263][1] + pts[33][1]) / 2.0
    my = (pts[61][1] + pts[291][1]) / 2.0
    rx = abs(pts[263][0] - pts[33][0]) * 0.85
    ry = max((my - ey) * 1.35, rx * 0.55)
    cy = ey + (my - ey) * 0.42
    selected = []
    for i in range(468):
        if i in outline and i not in corners and (i in left_eye or i in right_eye):
            continue  # eye-ring interiors: corners only (above)
        if i in outline or i in nose:
            selected.append(i)
            continue
        du = (pts[i][0] - ex) / rx if rx > 0 else 9.0
        dv = (pts[i][1] - cy) / ry if ry > 0 else 9.0
        if du * du + dv * dv <= 1.0 and i % 3 == 0:
            selected.append(i)
    sub = pts[selected]
    tris = Delaunay(sub).simplices
    remap = {old: new for new, old in enumerate(selected)}
    kept = []
    for tri in tris:
        p = sub[tri]
        area = abs((p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[2][0] - p[0][0]) * (p[1][1] - p[0][1])) / 2.0
        if area > 1e-7:
            kept.append([int(selected[tri[0]]), int(selected[tri[1]]), int(selected[tri[2]])])
    print(f"  delaunay: {len(selected)} points, {len(kept)} triangles")
    return kept


def embed(net, crop_bgr):
    rgb = cv2.cvtColor(crop_bgr, cv2.COLOR_BGR2RGB)
    blob = cv2.dnn.blobFromImage(rgb, 1.0 / 128.0, (112, 112), (127.5, 127.5, 127.5), swapRB=False)
    net.setInput(blob)
    vec = np.asarray(net.forward(), dtype=np.float64).ravel()
    norm = np.linalg.norm(vec)
    if norm == 0:
        return None
    return (vec / norm).astype(np.float32)


# InsightFace arcface_dst (utils/face_align.py): the canonical 112 alignment
# template both the recognition embeddings and the GAN swapper were trained on.
ARC_FACE_TPL112 = np.array(
    [[38.2946, 51.6963], [73.5318, 51.5014], [56.0252, 71.7366],
     [41.5493, 92.3655], [70.7299, 92.2041]], dtype=np.float64)

# FaceFusion FFHQ template (normalized fractions) for the UniFace source frame.
FFHQ_TPL = np.array(
    [[0.37691676, 0.46864664], [0.62285697, 0.46912813], [0.50123859, 0.61331904],
     [0.39308822, 0.72541100], [0.61150205, 0.72490465]], dtype=np.float64)


def similarity_matrix(src_pts, dst_pts):
    """Least-squares similarity (rotation+uniform scale+translation), src -> dst."""
    s = np.array(src_pts, dtype=np.float64)
    d = np.array(dst_pts, dtype=np.float64)
    cs, cd = s.mean(0), d.mean(0)
    sc = (s[:, 0] - cs[0]) + 1j * (s[:, 1] - cs[1])
    dc = (d[:, 0] - cd[0]) + 1j * (d[:, 1] - cd[1])
    a = np.sum(dc * np.conj(sc)) / np.sum(np.abs(sc) ** 2)
    A = np.array([[a.real, -a.imag], [a.imag, a.real]])
    t = cd - A @ cs
    return np.hstack([A, t.reshape(2, 1)])


def template_crop(img, face_row, size):
    """ArcFace template-aligned crop (112 for embeddings, 128 for the swapper)."""
    lmk = np.array(face_row[4:14], dtype=np.float64).reshape(5, 2)
    if size % 112 == 0:
        ratio, diff_x = size / 112.0, 0.0
    else:
        ratio, diff_x = size / 128.0, 8.0 * (size / 128.0)
    dst = ARC_FACE_TPL112 * ratio
    dst[:, 0] += diff_x
    M = similarity_matrix(lmk, dst)
    return cv2.warpAffine(img, M, (size, size), flags=cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)


def ffhq_crop(img, face_row, size=256):
    """FFHQ-template-aligned source frame for UniFace conditioning."""
    lmk = np.array(face_row[4:14], dtype=np.float64).reshape(5, 2)
    M = similarity_matrix(lmk, FFHQ_TPL * size)
    return cv2.warpAffine(img, M, (size, size), flags=cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)


def source_alpha_mask(pts_uv, size):
    """Feathered face-only alpha for the source crop, from the mesh contour.

    The crop rectangle includes the source photo's hair/background at its
    edges; without this mask those pixels bleed into the blend at Lucia's
    contour as a dark rim. Contour polygon, lightly eroded, Gaussian feather.
    """
    if not pts_uv or len(pts_uv) != 936:
        return None
    pts = np.array(pts_uv, dtype=np.float64).reshape(-1, 2)
    contour = (pts[K_OUTLINE[:36]] * size).astype(np.int32)
    mask = np.zeros((size, size), dtype=np.uint8)
    cv2.fillPoly(mask, [contour], 255)
    k = max(3, int(round(size * 0.012)) | 1)
    mask = cv2.erode(mask, np.ones((k, k), np.uint8))
    mask = cv2.GaussianBlur(mask, (0, 0), max(size * 0.02, 0.5))
    return mask


def to_rgba_bytes(bgr, alpha=None):
    rgb = cv2.cvtColor(bgr, cv2.COLOR_BGR2RGB)
    if alpha is None:
        alpha = np.full((rgb.shape[0], rgb.shape[1], 1), 255, dtype=np.uint8)
    else:
        alpha = np.asarray(alpha, dtype=np.uint8).reshape(rgb.shape[0], rgb.shape[1], 1)
    return np.dstack([rgb, alpha]).tobytes()


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--target-dir", required=True, help="images of the face being replaced (e.g. Lucia)")
    ap.add_argument("--source-dir", required=True, help="images of the replacement face")
    ap.add_argument("--out", required=True, help="pack directory to write")
    ap.add_argument("--model", default=None, help="YuNet ONNX (default: searched in the local installs)")
    ap.add_argument("--rec-model", default=None, help="optional w600k_mbf ONNX for identity embeddings")
    ap.add_argument("--mesh-model", default=None, help="optional FaceLandmarker .task bundle for the Delaunay warp "
                                                       "(default: face_landmarker.task beside this script)")
    ap.add_argument("--size", type=int, default=256, help="crop size (128/256/512)")
    args = ap.parse_args()

    model = args.model or find_default_models()
    if not model or not os.path.isfile(model):
        raise SystemExit("YuNet model not found; pass --model")
    targets = list_images(args.target_dir)
    sources = list_images(args.source_dir)
    if not targets or not sources:
        raise SystemExit("both --target-dir and --source-dir need images")
    if len(targets) != len(sources) and len(targets) != 1 and len(sources) != 1:
        raise SystemExit(f"pairing needs equal counts or a single broadcast image (got {len(targets)} targets, {len(sources)} sources)")
    pairs = []
    for i in range(max(len(targets), len(sources))):
        pairs.append((targets[i] if i < len(targets) else targets[0],
                      sources[i] if i < len(sources) else sources[0]))

    detector = cv2.FaceDetectorYN_create(model, "", (640, 640), 0.6, 0.3, 5000)
    net = cv2.dnn.readNetFromONNX(args.rec_model) if args.rec_model else None
    mesh_model = args.mesh_model or os.path.join(os.path.dirname(os.path.abspath(__file__)), "face_landmarker.task")
    landmarker = load_landmarker(mesh_model)
    mesh_cache = {}
    src_emb_cache = {}

    os.makedirs(args.out, exist_ok=True)
    entries = []
    embeddings = []
    for i, (tpath, spath) in enumerate(pairs):
        timg, simg = load_image(tpath), load_image(spath)
        tface = detect_largest(detector, timg)
        sface = detect_largest(detector, simg)
        if tface is None or sface is None:
            print(f"entry {i}: no face detected in {'target ' + tpath if tface is None else 'source ' + spath}; skipped")
            continue
        tcrop = align_crop(timg, tface, args.size)
        smatrix = []
        scrop = colour_match(align_crop(simg, sface, args.size, smatrix), tcrop)
        slm = landmarks_uv(sface, smatrix[0], args.size)
        if spath not in mesh_cache:
            mesh_cache[spath] = mesh_subset_uv(landmarker, simg, smatrix[0], args.size)
        pts108 = mesh_cache[spath]
        tris = delaunay_triangles(pts108)
        yaw, pitch = pose_proxies(tface)
        name = "".join(c if c.isalnum() or c in "-_" else "_" for c in os.path.splitext(os.path.basename(tpath))[0]) or f"e{i}"
        tfile, sfile = f"e{i}_target.rgba", f"e{i}_source.rgba"
        ffile = f"e{i}_sourceffhq.rgba"
        with open(os.path.join(args.out, tfile), "wb") as f:
            f.write(to_rgba_bytes(tcrop))
        with open(os.path.join(args.out, sfile), "wb") as f:
            f.write(to_rgba_bytes(scrop, source_alpha_mask(pts108, args.size)))
        with open(os.path.join(args.out, ffile), "wb") as f:
            f.write(to_rgba_bytes(ffhq_crop(simg, sface, 256)))
        cv2.imwrite(os.path.join(args.out, f"e{i}_target.png"), tcrop)
        cv2.imwrite(os.path.join(args.out, f"e{i}_source.png"), scrop)
        # Embeddings from template-aligned crops (the alignment both the
        # recognition model and the GAN swapper were trained with), target for
        # the identity gate, source for the swapper's identity conditioning.
        emb = embed(net, template_crop(timg, tface, 112)) if net is not None else None
        if spath not in src_emb_cache:
            src_emb_cache[spath] = embed(net, template_crop(simg, sface, 112)) if net is not None else None
        semb = src_emb_cache[spath]
        entries.append((name, yaw, pitch, emb, semb, tfile, sfile, slm, pts108, tris, ffile))
        embeddings.append(emb)
        print(f"entry {i} {name}: yaw={yaw:+.3f} pitch={pitch:+.3f} files={tfile},{sfile}")

    if not entries:
        raise SystemExit("no usable pairs")

    default_match = 0.45
    if net is not None and all(e is not None for e in embeddings):
        self_scores = []
        for i, emb in enumerate(embeddings):
            others = [float(embeddings[j] @ emb) for j in range(len(embeddings)) if j != i]
            if others:
                self_scores.append(max(others))
        src_embs = [e[4] for e in entries if e[4] is not None]
        neg_scores = [float(s @ t) for s in src_embs for t in embeddings if t is not None]
        if self_scores and neg_scores:
            lo, hi = max(neg_scores), min(self_scores)
            default_match = min(0.7, max(0.2, (lo + hi) / 2.0)) if hi > lo else 0.45
            print(f"calibration: weakest same-face score {hi:.3f}, strongest other-face score {lo:.3f} -> default match {default_match:.3f}")

    with open(os.path.join(args.out, "pack.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write(f"VEYRA_FACE_SWAP_PACK 6 {args.size} {default_match:.4f} {len(entries)}\n")
        for name, yaw, pitch, emb, semb, tfile, sfile, slm, pts108, tris, ffile in entries:
            line = f"{name} {yaw:.5f} {pitch:.5f} {1 if emb is not None else 0} {1 if semb is not None else 0} {tfile} {sfile}"
            line += " " + " ".join(f"{v:.5f}" for v in slm)
            pts = list(pts108) + [0.0] * (936 - len(pts108))
            line += " " + " ".join(f"{v:.5f}" for v in pts)
            line += f" {len(tris)}"
            for tri in tris:
                line += f" {tri[0]} {tri[1]} {tri[2]}"
            if emb is not None:
                line += " " + " ".join(f"{v:.6f}" for v in emb)
            if semb is not None:
                line += " " + " ".join(f"{v:.6f}" for v in semb)
            line += f" {ffile}"
            f.write(line + "\n")
    print(f"pack written: {args.out} ({len(entries)} entries, default match {default_match:.3f})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
