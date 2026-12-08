# Targeted face-swap packs

A pack is a folder of enrolled crops the beauty node's targeted swap uses:
for each enrolled angle, the target face (the person to replace, e.g. Lucia)
and the source face (the face to show), plus their ArcFace embeddings. The
runtime identity gate locks only the enrolled target face; everyone else is
never swapped.

## Enroll a pack

```
python enroll.py --target-dir <dir> --source-dir <dir> --out <pack-dir>
```

- `--target-dir` / `--source-dir`: folders pairing by filename stem. Give
  each side the same set of photo names (a `01-front.jpg` in both folders
  becomes one entry). Several angles (front, three-quarter, profile, a few
  expressions) make the gate and the warp/GAN conditioning much more robust;
  one good frontal photo per side is the minimum.
- `--rec-model` (optional): ArcFace ONNX used for the embeddings. Defaults
  to a shipped `face_recognition_w600k_r50.onnx` / `..._mbf.onnx` under the
  app's `runtime/models` or `runtime_local/models`. Without it the pack
  loads but the swap falls back to the largest detected face.
- `--mesh-model` (optional): MediaPipe FaceLandmarker task file used for the
  468-point enrollment landmarks (warp path); a copy is staged in the venv
  used for development. Without it the pack uses the affine warp only.
- `--size` (default 256): enrolled crop size.
- `--det-model` (optional): YuNet detector override; auto-detected from the
  shipped runtime models by default.

Enrollment needs OpenCV with the YuNet model, `mediapipe` + `scipy`
(for the Delaunay topology) only when `--mesh-model` is given. It prints a
calibration line (weakest same-face vs strongest other-face cosine and the
default match threshold written into the pack).

## Where packs live

Put each pack folder under the app-data directory's `face-swap/` folder
(`<user-data>/face-swap/<pack-name>/`) and pick it in the beauty editor's
shared face-detection group ("swap pack"). The editor toggle is per beauty
node; the pack choice is shared by the chain.

## GAN swapper model (optional)

With `inswapper_128.onnx` (fp32 preferred; the fp16 conversion was observed
to corrupt output with the shipped runtime) in the app's `runtime/models`
or `runtime_local/models`, the swap uses the InsightFace inswapper GAN
conditioned on the enrolled source embedding (projected through the model's
embedded embedding map). Without the model, the landmark warp swap runs
unchanged. The model file is never packaged into the patch ZIP.
