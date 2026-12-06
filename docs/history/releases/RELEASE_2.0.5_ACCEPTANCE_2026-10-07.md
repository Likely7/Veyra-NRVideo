# 2.0.5 Local integration acceptance record

A new 2.0.5 production build has been completed with the following targeted checks. Originated from 71483d5, the product repair ef2069f/4c917aa has been completed; the main original 578d63c, this candidate is merged according to user authorization. Compared with 71483d5, this round only has changes in version, documentation, acceptance and packaging scripts; the original tested engine/QML algorithm remains, and the NV display stub has not been located and has been clearly postponed.

Use unified commands `C:/Users/123/AppData/Local/Programs/Python/Python311/python.exe -B`. new product root `E:/项目/Veyra`,Task `release-2.0.5-20261007`, the source code worktrees have the same name. The actual receipt of each build/test/package is saved to the task logs, and the complete delivery identity is sent to test-packages/DELIVERY.json; the old version is not recorded as this execution.

27 old working trees, 495 uncommitted/untracked files and 14 release files have been frozen; guard passed the initial inspection, and main is only promoted according to this round of authorization. The source code bytes of 2.0.4 and its dependencies are kept public, no new Release is created, no push is done, and user configuration/driver is not changed. The runtime library inherits the approved original bytes.

## Actual build and inspection

Operating environment RTX5070/616.56, Windows11, Qt6.8.3. All GPU use cases are serial; no agents are dispatched, no stress or contention load is created. The build script timeout is 890 seconds, and each test process is ≤300 seconds; the private profile and TEMP/TMP are all directed to the E drive, and the user configuration is not modified.

| Actual command (common Python prefix omitted) | content and results |
|---|---|
| release-2.0.5-build.py build-production-tests | 13 production/targeting targets, new 513 step exit0; external dependencies maintained with patched FFmpeg/libass |
| release-2.0.5-tests.py units units | Effect chain, 258 repair contract, preset, i18n, 56 capabilities, rendering timing, HDR tuning 7 targets all exit0 |
| release-2.0.5-quick.py telemetry | Real VTelemetryValue, fast target update/convergence/hide/reduce motion effect/zero duration, 6/6 passed |
| release-2.0.5-tests.py graph graph | 10 examples of AMD shared GPU synthesis, including 4K output/internal 1080p, maximum code value error 0; diagnostic identity provider, not HIP inference |
| release-2.0.5-tests.py display display-sync | Window/borderless full screen × low queue × Auto/Vsync/Tearing, a total of 12 groups, the actual sync/flags/pixels are correct, D3D12 error 0 |
| release-2.0.5-tests.py fg-pixels presentation | Actual DLSS4X/6X/4X, resize/reset and double buffer multiplexing, pixel check passed, D3D12 error 0 |
| release-2.0.5-tests.py fsr-h264 fsr-export | FSR2X → D3D12 NVENC H264: 60 source + 59 generate + 1 hold = 120 encoding, 1280×720 |
| release-2.0.5-tests.py fsr-nr-hevc fsr-sr-nr-hevc | FSR SR→Original native NR→FSR2X→HEVC: 120 encoding, 2560×1440 |
| release-2.0.5-tests.py nr-stack-hevc field-stack-hevc | Dual-layer original native NR→HEVC, 60 source/60 encoding, 1280×720 |
| release-2.0.5-tests.py xess-rejection reject-xess | The real working process explicitly refuses XeSS frame generation export, 0 encoding, no final output, and is not replaced with DLSS |
| release-2.0.5-ui.py gui-amd-default-seed NVIDIA seed-dlss | Generate an independent old DLSS configuration fixture for this round, and keep the list/node settings separately. |
| release-2.0.5-ui.py gui-amd-default-migrate AMD migration | Unavailable DLSS configuration is restored to FSR2X, and the enabled and disabled node states are retained. |
| release-2.0.5-ui.py gui-amd-xess-keep AMD xess-keep | Reboot retains available manual XeSS selections |
| release-2.0.5-ui.py gui-nvidia-dlss-keep NVIDIA nvidia-keep | Restart to retain NVIDIA DLSS6X |
| release-2.0.5-ui.py gui-amd-catalog-v4 AMD catalog | When NVIDIA components are missing, the actual Node adds frame generation and list FSR/Flow defaults and passes; this is a verification of missing components on RTX and does not pretend to be an AMD real card. |
| release-2.0.5-ui.py gui-telemetry NVIDIA telemetry | Original 1080p NR real playback, pause/resume, full screen/return, seek, Node wiring execution, resume List and close animation, stop/complete shutdown, 30.094 seconds exit0 |
| release-2.0.5-ui.py gui-fsr-export-second NVIDIA export | Actual GUI FSR2X window/fullscreen/return with H264 export: 1280×720/60fps/120 frames, 19.016 seconds exit0 |
| release-2.0.5-ui.py gui-fsr-restore NVIDIA restore | Start again to retain FSR ratio/enable/Flow default, 4.922 seconds exit0 |
| release-2.0.5-export-timestamps.py | The above four actual videos all passed frame-by-frame decoding, and the real PTS was strictly CFR; FSR was 120 frames/60fps, dual NR was 60 frames/30fps, both 2 seconds |
| release-2.0.5-perf.py 205 gta-205 normal 40 --gta | User GTA VI 4K30, original single NR internal 1080, normal class2, production D3D12 UI/Auto synchronization, no diagnostic mandatory items; 49.875 seconds exit0 |

The median NR of the last 32 one-second averages is **6.294552ms**, the median UI submission is 36 times/second, and the video submission is 30fps; media SHA93db6129..., original NR SHAe16bcf15..., every D3DKMT query is successful/class2. This is a new build single round feature/performance check, not a new-to-old match A/B, nor a P95, screen lag, or full configuration guarantee. The reason for the approximately 7% gap is that fix2 matching/reverse verification still uses STABILITY_EXPORT_PRIORITY_REPORT as historical evidence and does not combine different rounds into new revenue percentages.

This round of EXE SHA256 **acd49a23074b58ec9698d260d63b2d5a59a640627e09a9b83f0127ae47ebb936**, PE File/ProductVersion are both 2.0.5.0; the interface shows that the version CMake is clearly 2.0.5. NVIDIA/AMD is the same as EXE/QML/shaders, retaining 215/694 original component bytes. The original/Lecram/SF-v2, TrueHDR/VFG, AMD model/HIP files will not be replaced; the SDK or runtime library will not be added to the source code Git.

## Failure and confrontation review

gui-amd-catalog uses the old fixture in the first round, and adds it again when the List fixed singleton frame generation already exists, triggering at most one; v2's attempt to delete the fixed tail node was also correctly rejected. After checking the actual NodePage menu and add/remove implementation, the addition was tested in the fresh Node context without relaxing the product rules. The actual addition/preset of v3 passed and the process exit0, but the test Timer was executed again before Qt.quit asynchronously exited, mistakenly treating the nodes added in the previous round as fresh draft and reporting FAIL; the failure receipt was retained. In the end, the fixture explicitly stops the timer when it succeeds/fails, and v4 all passes. **These are test prestate/lifecycle bugs, no production C++ or QML has been modified to cater for testing. ** The original failed app/console/engine logs and JSON are retained.

Strict source code scanning of the first round of packets found that the history has been tracked `scripts/acceptance/__pycache__/fg-utilization-matrix.cpython-311.pyc`(16053 bytes), aborted, no portable ZIP or DELIVERY generated. Do not delete/rewrite this existing Git file; the source code package explicitly excludes the cache and still protects its original SHA. The first uncompleted source code ZIP, first freeze and main merge records are archived separately; new freeze records distinguish between all tracking input and actual source code ZIP input. Adjusted to verify the full list first, write the partial and verify it before changing the name. The second submission only packages the /guard/evidence script and failure record. The product/EXE and 20 passing receipts remain unchanged, and local merging continues; the old baseline/guard remains unchanged.

The repair/old configuration test actually uses AMD packages and RTX hardware lacking NVIDIA components, and does not forge AMD manufacturer IDs; the AMD4K graph test only confirms the shared synthesis contract. The actual AMD HIP high-resolution export, AMD hard programming, FSR4 ML real card, real host/capture stability, user monitor tearing/VRR and NV graphics stub root causes are still not completed. This short test cannot replace the acceptance of these fields. PR19/20 and fix1 have been retained, PR13/14 will not be revived or the previous experiment was withdrawn.

## Merge, source code and final delivery verification

This record is frozen with the candidate source code, and does not fill in your own submission/ZIP SHA in a loop within the source code.`logs/release-2.0.5-20261007/tested-inputs.json` Freeze all tracking input, actual source code archive input, current EXE and 20 current passed receipts; old failed receipts are retained but not counted as passed.`main-merge.json` Record the merge of local main from 578d63c --no-ff into the actual measurement commit, and each merge of the packaging script renewal is exactly the same as the tree; only when the receipt and the independent check are passed, the merge is completed. The original branch/desktop and the rest of the working tree are maintained, and the old guard/start is not changed.

implement `release-2.0.5-package.py refresh` back `finalize`, generate AMD/NVIDIA portable ZIP and application source code ZIP, incremental Git bundle, SHA256SUMS and DELIVERY.json; file-by-file manifest, all ZIP CRC and payload SHA must pass. The corresponding dependency source code follows the released 2.0.4 bytes, SHA4eccde63..., and no new download/run components are added.`release-2.0.5-cold.py cold-final-zip --zip` It must be independently decompressed from the final ZIP, started only by system PATH/private profile, and checked the source of the Qt/FFmpeg module in the actual package;`release-2.0.5-evidence.py close` Then check the main tree, EXE, source code/ZIP, test receipt, 27 old working trees/495 modified files/14 release files.

Complete delivery with `test-packages/release-2.0.5-20261007/DELIVERY.json` with the same task `logs/final-check.json` **The actual passed=true** shall prevail, and the text of this process shall not be used as a substitute for the final execution. This time it is only tested locally, and the public 2.0.4 assets will not be replaced, pushed, published, messages sent on behalf of others, or shut down. The NV graphics memory issue has been clearly postponed to the next version.
