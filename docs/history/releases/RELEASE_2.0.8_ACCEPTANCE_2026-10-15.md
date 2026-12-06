# Veyra 2.0.8 Release Input and Acceptance

The user has tried two 2.0.8 test packages on a real machine and explicitly allowed the release, only changing the external file name. There are no changes to the product/running components/package documents. This round only organizes the release documents, checks the original package and remote release, and does not rebuild or create new performance comparisons.

## Bound input

- Baseline main3107e00; product build 99435ae, 679 input/35EXE; original package source archive 80a3d7c.
- NVIDIA718608815 bytes/SHA256 `e89972d234fc79167c08b2183b42347c9ace606663b9ac363e2d09a547afe0ba`,1654payload/49 running component.
- AMD355816850 bytes/SHA256 `1740d7dbc6c8307d0dd8deefb9aaafac4398ed0e40022b1e40e66a86092ecda9`, 2093payload/534 running component.
- Two packages of the same EXE `a4676e9a5bf08738dcc85c6c6909045f0593ebadcf857e6108904e90d4df2432`, PE2.0.8.0, internally displays 2.0.8-test; the original test list status is not overwritten.
- Application source code 2011 file, SHA256 `4ca39a70797c6080ef02646e1d2aec0a392346ea3594206c8809f188a64d3d99`;No new proprietary SDK/runtime/models are added to Git.

## Original package verification

35 goals to build. 4 fields of directional playback/rollback/half-frame/33ms telemetry passed; 38 of the other 40 fields had zero failures, 22 abnormalities were reported for the first time in VFG synthesis, 2425 independent retests passed, and 189 items of manual delayed input passed. The original HDR desktop's strict RGB5 item threshold failure is the same as the original 2.0.7 baseline. Actual DLSS performance mode/VFGLow4X playback without GPU/QML errors, generated frame rendering submission 1233/4768.

Finally, the ZIP was decompressed independently, Windows-only PATH, private configuration, GTA4K original film, NVIDIA/AMD×D3D12/software passed four games; realPresented397/403/401/404. The actual identification of the software interface is confirmed, and the sentinel settings are retained. AMD packages running on NV machines are not accepted as AMD enhanced real cards.

Original receipt: E:/项目/Veyra/test-packages/claude-release-2.0.8-20261015/{DELIVERY.json,cold-start.json}; reports/test-2.0.8-handoff-20261015/final.json; [original test report](../reports/TEST_2.0.8_REPORT_2026-10-15.md). Complete failure/retest retention.

## What the Release Notes Data Means

The delay part is taken from Claude's actual T911 and screen capture verification (logs/claude-latency-min-20261013/r3-xess2x-nr-102052, corresponding screen-xess comparison); T9112K60NV12+NR+XeSS2X callback→Present returns 10→3ms mainly indicating that the submission is in advance, the GPU is still constrained to display about 8ms, and the total delay cannot be reduced by 70%. No NR screen 30fpsXeSS2X3.8→3.0ms and cycle offset 922/960→0/960 are light load comparisons. No data from theoretical PBP delay tables or old time attribution problems were used as screen gains.

DLSS performance mode is taken from logs/claude-fg-gpu-home-20261014/lite-{off,on}-6x-* and fg-ota-4x-*, R TX5070/T9112K60NV12+NR, the median P95 of stability window statistics: 6XGPU8.1→3.3ms, expired 7.7→1.0/s; 4X5.6→2.8ms. Optional modes may change image quality, do not extrapolate to RTX30/40.

GUI six-effector script original 65–80ms → current node 4.95/professional 5.05ms; mobile node still 61–64ms. Window capture continuous scaling only rebuilds once after about 300ms to stabilize, and the final initialization is still about 0.5s. The 33ms/250ms production refresh rhythm has not been increased.

The PS5 controller control was reported by users to be normal on the real machine; this machine had previously only had control failure/virtual controller/status process checks. Real VRR, GC550/BMD, AMD/Intel, real live broadcast companion parallel load and cross-device remote games still require corresponding device verification; completed items, simulations and pending verification are not confused.

## This round of release verification

According to the release plan, check that the original ZIP has the same SHA, CRC, all payloads/running components/EXE and source code as the officially named ZIP; only two user packages are uploaded, and the source archive is listed separately. 77 old tree/509 dirty files, five original archives, existing branches and old Release protection. The actual remote release results are separately written in RELEASE_2.0.8_REPORT_2026-10-15.md and E drive reports/release-2.0.8-20261015; it cannot be inferred from this checklist that it has been released.
