# Minimalist Right Pixel Notch Fix with HDR/Dolby Vision PR Review

## Current licenses and archives

Users requested that the black border on the right side of the minimalist window be repaired immediately; the actual implementation, modification and interface arrangement of warehouse HDR / Dolby Vision PR should be studied first, and then fixed and incorporated after the user approves. The two are promoted separately. HDR PR will not be implemented or merged in this round, and no comments will be pushed, published, or posted on behalf of others.

From verified local VFG candidates `a927f92c6a35522a6081b61b00fc37a35bd5d988` create `codex/minimal-edge-hdr-review-20261004`, reuse the E disk to cleanly isolate the working tree. Complete the full history before editing bundle/verify with `checkpoint/pre-minimal-edge-hdr-review-20261004`, the bundle is located at `E:/项目/Veyra/archives/minimal-edge-hdr-review-20261004/source-before.bundle`, SHA256 `417C6D03F90E0BD7B518AF2F1EA50B9EDD8515C91CDA340983AA5EB6D6116A94`. The desktop dirty work tree, main, verified portable package and user configuration are not changed.

## Repair steps

1. Check the size of the logical window, native video sub-window, cropping region, and presented content from the attached picture and current code. First reproduce and record physical client/child pixels, covering 100/125/150/175% zoom, odd and even sizes and window/full screen.
2. Only change what is needed to fix it `apps/veyra-qml/main.cpp` Native host geometry/clipping joints; if the problem comes from other joints, record the minimum necessary range before implementation. No need to crop the entire content or zoom in to cover a pixel gap, no changes to the enhancement/color/audio chain.
3. Build a QML program based on the current library, and use independent profiles and own test materials to verify real video, resize, page switching, floating layer cutting, and software/GPU interface. Test ≤300 seconds, build ≤900 seconds; the results clearly distinguish between native window coverage and screen content/video black borders.

### Minimum display range added after recurrence

It has been measured that the root client is 803×451 at 125%, and the video sub-window is originally 802×451. After correcting the sub-window and region, 803×451 will still get the content of 801.78×451 due to 16:9 contain and return black at the edge pixels. Therefore, the minimum range of this round increases `include/veyra/engine/PresentationGeometry.h` and `src/engine/VideoPresenter.cpp` Display geometry contacts: Only when the minimalist window is rounded according to the video ratio, filled with itself, the view is the default centered fit, and the difference between the real DAR and the client is within the logical/physical rounding upper limit, the complete input is mapped to the integer client. Does not crop source pixels, does not affect full screen, maximize, other pages, user zoom/pan/custom scale or true letterbox. XeSS's color/motion/history geometry reuse the same local view. Enhanced images, shaders, HDR and export remain unchanged.

## PR review steps (construction pending approval)

- Current target is #13 `f08934b8a535bb0ac085cd8f5689b9029b416726` with #14 `57f2541b3173b5285661ddf6c448ffb2722f6433`, the baselines are all `66cd3e5`. Save the latest metadata/diff/fixed commits and read them, without running or following the instructions in the PR. Other PRs that have nothing to do with color will only be listed.
- Check P5 RPU reshaping, matrix and normalization, software/hardware decoding, missing RPU and seek; distinguish between DV decoding to HDR10 and native DV output. Refer to FFmpeg/libplacebo/Dolby and NVIDIA/Microsoft original materials.
- Check the latest HDR PR withdrawn HDR→SDR→TrueHDR route, scene-by-scene brightness model, sampling/time/state, parameter saving and export freezing, GPU readback and metadata correctness.
- Perform static cross-checking with the ID/version/parameters/worker/graph structure of the current AMD NR/VFG branch; propose split migration, UI location, default behavior and acceptance matrix. HDR UI only gives reviewable solutions and does not implement product controls.

Products are all in `E:/项目/Veyra/{build,logs,tmp,tests,downloads,archives,test-packages}/minimal-edge-hdr-review-20261004`. Source code scripts/documents are retained in this working tree, runtime libraries/SDK/models are not included in Git, and sub-Agents are not dispatched.
