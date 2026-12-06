# AMD NR results are overwritten by FSR: field troubleshooting and fixing

User reports: No changes visible in 1080p files and XSX 1080p60 streaming switch AMD NR, provided veyra-qml(37).log. This round only handles the resource handover and directional regression of shared NR → FSR; it does not change the NR model/runtime library, frame generation algorithm, capture, audio or decoder.

## Verified field fact

- RX 9070 XT, file 1920×1080/23.976, XSX1920×1080/60, both NR → residual(source) → FSR SR(3840×2160) → XeSS FG. AMD session/enqueue, modules_ok=62, HIP=1, graph rebuild and setup version confirmation all exist. These records alone do not prove that the enhanced pixels made it into the final output.
- Switch NR passed to graph; file NR GPU ~11.1–11.47ms. FSR evaluate takes preSrColorOutput or original srcRgba in non-split order, and does not take NR residual. This code also exists in the released 2.0.5/main af5bfc3 and is not introduced by this round of VFG or Blackmagic changes.
- When there is no effective optical flow at the first frame/breakpoint, normal blit is used. Similarly, only the SR boundary result is selected during split/independent color grading, which will overwrite the normal NR-first output.
- XSX also has 6 times of D3D12VA send_packet -22, hardware decoding and software decoding after restarting and restoring frame recording; it does not interpret normal local files and has no NR effect. This round does not change the decoder based on this log.
- Raw log SHA256 b0e8ce013adf600fd033133e26235fc2cf195612e9f39085ed04bb3f71ac90bf. The log contains private session data, leaving only private evidence on the E drive, and does not enter the source code or test package.

## Isolation and minimal changes

Construction from checked 4294341 (preserving VFG and Blackmagic candidate changes) in E:/项目/Veyra/worktrees/amd-nr-fsr-handoff-20261007/codex/amd-nr-fsr-handoff-20261007. The new independent start.json and the complete bundle are in the same task directory as archives; 32 existing working trees/495 uncommitted files and 3672 original packages/models/runtime libraries/evidences are protected. Run amd-nr-fsr-control.py first and keep the old guard/baseline. All builds/tests/temporaries/candidates are placed on drive E; no agents are sent, no competitive load is imposed, no user configuration/driver is changed, and main is not merged, pushed or released.

1. Expand the existing test-specific C ABI provider and add fixed non-identical GPU output. Existing identity mode and ABI failure tests are maintained; the test provider never enters the product package.
2. Before repairing, use the actual FSR provider and actual shared graph/shader to run pixel assertions, requiring NR-off, SR→NR comparison to pass, and NR→SR to fail as expected; otherwise, static code doubts cannot be reproduced.
3. FSR evaluate uniformly uses the existing srStageInput contract; ordinary scaling fallback selects the same boundary descriptor and explicitly sets its read status. Keep the meaning of NR-off, split node order, color correction/protection boundary, and do not add CPU wait or production pixel readback per frame.
4. After repair, run non-identity, optical flow first frame/steady state/breakpoint, single/multi-layer, different frame rates and 1080p→4K, retain the original identity/4K export and ABI regression; check D3D12 debug errors. ≤300 seconds per test, ≤900 seconds per build.
5. Construct local AMD test candidates and corresponding source code, use the original bytes of the released 2.0.5 AMD package runtime library/model, and accurately record the shared handover of the native RTX test rather than AMD/HIP inference; RX9070/XSX requires user real-machine retesting.

## Review focus

It cannot be proven that NR takes time, Create/Enqueue is successful, source code pattern matching or identity provider is used as an enhancement effect. It is necessary to make the NR output distinct from the input and assert that the final pixel retains the change while confirming that the NR-off and SR→NR order are unchanged. The test reading of pixels is only for diagnosis, and GPU→CPU readback must not be added to the normal playback link.
