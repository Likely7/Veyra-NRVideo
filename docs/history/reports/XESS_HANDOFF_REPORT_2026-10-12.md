# XeSS motion boundary repair when optical flow is turned on (2026-10-12)

Claude's latest local session taken over this round is d6689aca-8401-42b5-8005-40a5adb7fb7f. The last user request is to fix the jelly after turning on optical flow, keep the automatic mode, and suspend the delay research. Two diagnostic commits 66e2407, 7fe3ea6 and five unfinished files from claude/jelly-20261012 have been inherited into codex/xess-handoff-20261012; the original tree, desktop tree and main are retained. Standalone start.json and source-before.bundle in E:/项目/Veyra/archives/xess-handoff-20261012.

## Confirmed issues and fixes

The grid vector of NVOF may cross the boundaries of characters and backgrounds, and the original check will also clear low-confidence areas. Claude's XeSS diagnostics show room for improvement with more accurate motion input; this proves that motion boundaries are an improveable factor, and it cannot yet be concluded that all of the user's jelly is caused by this one.

Keep Claude's two shader algorithms and complete the missing product wiring:

- FlowRefine selects the current→previous vector in the adjacent grid for each optical flow pixel that better matches the brightness block of the previous frame; FlowFill borrows nearby similar-colored, low-cost vectors for poorly matched areas. This is a bounded heuristic processing without modifying the XeSS model.
- This branch is only built with XeSS + explicit optical flow + NVIDIA NVOF. Automatic/Zero, AMD FidelityFX/GPU DIS optical flow and other frame generations follow the original path; NR/SR still uses the original verified optical flow. The initial delivery of f468dfb restored the FSR optical flow initialization repair in Claude's semi-finished product; this was a misjudgment of the takeover range, and has been separately patched later. See the explanation at the end of this report.
- Corrected creation order, shader/descriptor correspondence of 3 compute passes, SRV/UAV conversion and barrier, size scaling, resource budget and release. First frame, reset and no valid frame pair still send zero motion and maintain no history flag.
- Incorporate new work into existing GPU optical flow timing to avoid missed calculations in performance panels. No increase in UI Timer, no increase in 33ms statistics or ~250ms status update frequency, no change in GPU priority defaults. The test explicitly selects ordinary class 2; the original default of the current product is real-time class 5, and the two cannot be confused.

Normal playback does not increase GPU→CPU pixel readback, frame-by-frame CPU fence wait, or unbounded queue. Readback only exists for diagnostic tests.

## Build and repeatable commands

The command prefix is native Python 3.11 -X utf8 -B -I. The following relative product paths are based on E:/项目/Veyra. Each subprocess test takes up to 290 seconds, and the total build limit is 890 seconds.

1. tmp/xess-handoff-20261012/build.py: Final product receipt logs/xess-handoff-20261012/build-20261012-111040/receipt.json, 22.2 seconds, 17 dependent closure objects were verified/reorganized, and 16 EXE links were successfully linked. Use proven main to build objects and fixed dependencies, rather than clean and rebuild the entire project. All users of EnhanceGraph.h are reprogrammed by passing include.
2. tmp/xess-handoff-20261012/configure.py: configure-20261012-111144/receipt.json, complete product function configuration and new shader/test target registration successful; Qt Quick private redraw interface is not introduced.
3. tests/xess-handoff-20261012/harness/regress.py xess-motion chain contracts hdr video rollback: logs/xess-handoff-20261012/xess/tests-20261012-111135/receipt.json, six sets of exit 0. 160 real NVOF/GPU checks, 6 Actual changed motion frame pairs, D3D12 error 0; first frame /reset/Automatic is zero, the original check optical flow is consistent with the unenhanced real frame byte by byte, and the reconstruction/release is normal. Real GTA6 setup transaction, failback and HDR color regression passed simultaneously.
4. tests/xess-handoff-20261012/harness/ui.py perf-old perf-new lifecycle: logs/xess-handoff-20261012/xess-ui-20261012-111651/receipt.json, 40.3/40.0/50.1 seconds, three groups of exit 0. Actual GUI seek, pause-resume, 2X→4X, zero motion, AMD FidelityFX optical flow→NVOF, frame generation off/on pass. The log confirms that 4X's SDK framesPresented=4; AMD optical flow also has actual Dispatch result=0 on the native RTX, which does not mean AMD graphics card acceptance. Temporary QML probe removed, Main.qml restores source file bytes.
5. tmp/xess-handoff-20261012/rebuild-boundary.py Rebuild screen capture diagnostic test only: logs/xess-handoff-20261012/boundary-build-20261012-112011/receipt.json, 4.0 seconds; product and other EXE hashes preserved.
6. tests/xess-handoff-20261012/harness/quality.py: logs/xess-handoff-20261012/quality-20261012-112023/results.json, six groups of exit 0, each group of 11/11 intermediate frames after warm-up, debugging layer and capture errors are all 0.
7. tmp/xess-handoff-20261012/check-launcher.py: reports/xess-handoff-20261012/launcher.json, 9.6 seconds, actually start the test entrance and check the XeSS2X/optical flow/NVOF/original NR1080p configuration, and then exit on time; the check probe has also been deleted.

## image quality comparison

The same EXE and the same scene use VEYRA_TEST_FLOW_REFINE=0/1 to switch the old/new path, 2560×1440, XeSS 2X, optical flow 1280×720. The SDK test switch only displays interpolated frames, and then uses desktop copy to capture the actual display pixels; the SDR white level of the HDR desktop is restored at 4.75. 27/80 is the displacement pixels per 30fps source frame, not the playback frame rate.

| scene | Old Contour Band MAE8 | New Contour Band MAE8 | Error reduction |
| --- | ---: | ---: | ---: |
| Character running sideways at medium speed 27px | 6.8755 | 6.3781 | 7.23% |
| Character running sideways at high speed 80px | 8.2148 | 7.4180 | 9.70% |
| Background horizontal shift 80px | 3.7651 | 3.0332 | 19.44% |

The distant background MAE8 are 1.3340→1.2589, 0.4784→0.3884, 0.5131→0.3873 respectively, and there is no background negative return in this group of controls. After manual verification of the leg screenshots, it can be seen that the edges of the mesh have improved, but there are still residual thin strips and bends. Error reduction is not a "how much less jelly" user experience percentage.

The SDK's generated counter in "show interpolation only" diagnostic mode is 0; this count is not used as proof of successful generation. Each target in-between frame is found via pixel matching, matchedReal=0; normal GUI testing also has actual SDK 2X/4X commit records.

## Performance comparison and cost

Native RTX 5070, 616.56, user-specified GTA VI native 4K30 video, native NR one layer/internal 1080p, NVOF 1080p, SR/HDR/Color off, XeSS 2X. Both groups set ordinary GPU class 2 before opening the video without changing the real user configuration. After warm-up, the same source frames 300–840 were taken, for a total of 541 frames; 20 independent GUI second samples.

| index | old path | new path |
| --- | ---: | ---: |
| GPU processing graph median | 8.4835ms | 8.8310ms |
| GPU processing diagram P95 | 8.6534ms | 9.0396ms |
| Submit Median FPS | 60.0 | 60.0 |
| Median memory reading after warm-up | 1980MiB | 2037MiB |

The new GPU cost is about 0.348ms (+4.10% for this group), the fixed texture budget is about 56MiB, and the measured video memory reading is +57MiB. The GPU graph is calculated based on Color.begin→Residual.end of the same frame. The asynchronous FgBatch timestamp of the XeSS presenter cannot be mixed in, nor is the entire XeSS generation time or screen end-to-end delay. The existing "optical flow" statistics add about 0.57ms, which also includes densify/adapt that was not included in this range in the past; the actual new cost should be seen in the same boundary processing diagram above, and cannot be replaced by the difference between the two versions of the UI stage.

Analysis script tmp/xess-handoff-20261012/analyze.py, summary reports/xess-handoff-20261012/validation.json. The previous 110652 comparison was about +0.340ms/+57MiB, consistent with the final retest.

## Failure records and restrictions

- The first round of performance fixtures mistook sizePolicy=1 for real-time 1080p, which was actually Native 4K, and did not explicitly fix normal priority. xess-ui-20261012-110508 reserved, obsolete; 110652 and finally 111651 confirm the resource size and class 2 and retest.
- The second group of quality-20261012-111634 only captured 4/11 valid target intermediate frames: repeated desktop updates exhausted 64 frames of capacity, which was not a product error. The diagnostic test is changed to only retain adjacent screenshots with different pixels, the capacity is bounded to 128, and the completion condition is enhanced to 11/11 without capture errors. The six complete retests were consistent with the previous 11/11 results for 110221, without lowering the acceptance threshold.
- The independent heavy link test initially missed the cache library working directory, LNK1181; exit 0 after correction. The protection checker did not process the two detached HEADs at first, resulting in a false positive failure; it was corrected to show that 61 trees/509 dirty files were consistent after comparing the null reference with the start value None. Failure output is retained and does not count as success.
- The first launcher check waits for the inheritance pipeline to be closed before querying the process, missing the GUI that has exited normally; the log shows that both startup and exit on time are normal. It was also found that the seed configuration needs to be copied together with the chain-session.v1.field-render migration side file; after completion, the configuration assertion is read directly in the real GUI and the product persistence logic is not modified.
- This round does not include frame-by-frame true values of real game sources described by users, AMD/Intel graphics cards, long-term video memory, screen latency, and actual machine acceptance of all HDR+XeSS combinations. There is no claim to be a Jelly cure or that all devices will be faster; this round is about trading off small GPU/memory costs for measured motion boundary improvements.

## Local delivery and protection

Local running directory E:/项目/Veyra/tests/xess-handoff-20261012/app, version 2.0.6-xess-fix-test-20261012. The entrance Start-XeSS-Test.cmd uses an independent configuration directory; select the "optical flow" motion source of XeSS to test the new branch. Product EXE SHA256 43a5fea655a3b2840e5f5f25befac70c8ad6cd2de2f78c79385d8f83ea658edc.

The running component uses the original: libxess_fg.dll 1.3.1.78 / SHA256 EC5E0C65E075570C6EDE72618BB666D0BE0C2E10B2EA9762C0FE8CB8E375AB27; original NR E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E. 1626 The SHA check of the master package file remains unchanged; DLL, SDK, model, and test media are not included in Git. Protection, final commit, source-after.bundle and receipt hash are available in reports/xess-handoff-20261012/final.json. In this round, there will be no main merge, no push, no release, and no shutdown.

## Subsequent scope correction and joint delivery

After asking, the user re-read Claude's original session with JELLY_FIX_PLAN: it clearly includes the creation of optical flow when FSR is enabled alone; it was previously excluded by the Agent as an omission. Initial reported XeSS numbers still correspond to f468dfb, they are not renamed to FSR post-fix retests. The initialization condition, the real consumption test that passed after the old code failed/fixed, the FSR GUI life cycle, and the originally planned dense vertical bar horizontal movement control have now been completed in the same isolation branch. The new product EXE and independent entrance are tests/fsr-flow-followup-20261012; the original test directory and all old receipts are retained. See docs/FSR_FLOW_FOLLOWUP_2026-10-12.md for complete results. The railing model problem, delayed research and real user game perception acceptance have not yet been completed, and there is no claim to be fully accepted or cured.
