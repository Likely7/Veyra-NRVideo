# Native capture link repair report (N1/N3/N4, fallback after N2 attempt)

branch `codex/capture-decode-latency-20260916`(from merged main `2406f81` out). This report covers solutions
`docs/CAPTURE_DECODE_LATENCY_PLAN_2026-09-16.md` §8 Construction and real machine data of native links N1–N4.

## 1. Deliverables

| item | state | Notes |
| --- | --- | --- |
| N4 video pin buffer negotiation | Delivered | Three settings (auto/minimum/driver default) + pre-connection suggestions + post-connection requested/actual logs; default v17, panel and `--capture-buffer=` |
| N3 format sorting and delayed annotation | Delivered | NV12/P010 → YUY2 → RGB24/32 → UYVY/YVYU/RGB555/565 → compression; delay gear per line; one-time prompt for high-cost format (capture-preferences v2) |
| N1 pixel-by-pixel conversion on GPU | Delivered | UYVY/YVYU/BGR24/RGB555/RGB565 retains the original packing, and the callback only copies rows/blocks;`PackedCaptureToLinear` Unpacked on GPU; direction contracts intact;`--capture-cpu-unpack` Can be rolled back |
| N2 merges two copies | **Rewind after trying** | The function has been broken but the actual measured net loss is (see §4). It will be removed entirely according to the user's instructions and the path will not be left in the software. |

## 2. Evidence

- Build `out\build\veyra-build-x64-release.cmd` exit 0; fix contract 191 item 0 failed; default 66 group migration + v17 round trip;`veyra_capture_color_tests` failures=0; `veyra_hdr_color_tests` 15 formats × full/limited GPU color use cases passed (new format error=0).
- 4K Callback Copy Microbenchmark (new tool `veyra_capture_copy_bench`, 3840×2160, 30 times/frame, ms/frame): RGB24 **1.120** (old 5.23), RGB565 **0.828** (old 10.87), RGB555 0.791 (old 11.06), UYVY **0.640** (old 2.47), YVYU 0.595, YUY2 0.611, NV12 0.199. N1 targets (RGB24≤1.5 / RGB565/UYVY≤1.2) are all met.
- Real machine A/B (**Strictly the same agreement**: Submit before optimization = `checkpoint/pre-capture-decode-latency-20260916` (main `2406f81`), and after optimization, the same machine, the same card, the same command, 120 seconds each, no enhancement; the baseline was rebuilt from this submission and measured, and is no longer the historical data of different windows):

| Configuration | index | Before optimization (2 minutes) | After optimization (2 minutes) | change |
| --- | --- | --- | --- | --- |
| 1080p60 YUY2 | callback→Present P95 | **2.568 / 2.545 ms** (two samples) | **2.557 / 2.562 ms** | Flat (±0.2%) |
| 1080p60 YUY2 | processCpu P95 | 0.380 / 0.406 ms | 0.422 / 0.430 ms | +0.03~0.05 ms (picture side, see note below) |
| 1080p60 YUY2 | dropped frames/frame | 0 / 7178, 0 / 7177 | 0 / 7178, 0 / 7179 | none |
| 4K18 YUY2 | callback→Present P95 | **3.875 ms** (2150 frames, 0 dropped frames) | **3.586 ms** (2151 frames, 0 dropped frames) | **−7.5%** |
| 4K18 YUY2 | processCpu P95 | 1.126 ms | **1.028 ms** | **−8.7%** |
| 4K18 YUY2 | readAgeMs interval | 0.3–1.6 ms | 0.2–1.5 ms | consistent |

Conclusion: **4K native link reaches the solution acceptance line** (≥two improvements ≥5%: P95 −7.5%, processCpu −8.7%; dropped frames /readAgeMs without rollback). The gain mechanism is consistent with the microbenchmark: N1's flattened single memcpy brings the callback copy down to 0.611 ms from the old row copy (baseline microbenchmark 4K YUY2 ≈0.89 ms), a savings (≈0.28 ms/frame) that matches the end-to-end P95 improvement (0.29 ms).
**1080p is flat** (P95 is within ±0.01 ms in both rounds; processCpu on the side of the picture has a small movement of +0.03~0.05 ms. Both samplings can be reproduced but the amplitude only accounts for ~1.6% of the entire link P95. As of this report, the specific mechanism has not been located - the YUY2 entry code in the picture is the same as before optimization. It is suspected that the callback uses large memcpy It is related to the subsequent cache/bandwidth mode, recorded truthfully and not extrapolated). This unit does not have a capture format that can trigger N1 pixel-by-pixel conversion, and the 1080p conclusion is only valid for YUY2.

## 3. Boundaries of this card (no extrapolation allowed)

- N4: The driver of this card accepts the call but ignores the suggestion. The three levels are fixed to 10 buffers (`[capture-buffer] mode=… requested=2 actual buffers=10 (driver ignored; negotiation not applied)`). The income needs to be verified by a card that truly responds to the negotiation, and this card will be recorded with 0 income.
- N1: This card only provides YUY2/MJPEG, not UYVY/BGR24/RGB555/RGB565. The benefit of pixel-by-pixel format is only micro-benchmark + synthetic GPU color use case evidence, **not verified on real card**. The 4K callback copy benefit comes from the flat single memcpy fast path of N1, which also takes effect on YUY2.
- N3: Sorting/annotation/prompts are UI and unit testing evidence, and no UI automated click testing is done.

## 4. N2 rollback record (why not keep it)

Implementation: The callback is directly written into the upload buffer of the image (omitting the second full frame copy in "callback → mailbox frame + image memcpy → upload buffer"). The function was finally broken (real machine 1080p60/4K18 directly submitted 100%, 0 dropped frames, 1 history reset), but **net performance loss**:

| Configuration | write directly | Mailbox (current situation) | Difference |
| --- | --- | --- | --- |
| 1080p60 YUY2 | P95 3.536 ms / processCpu 1.494 ms | P95 2.629 ms / processCpu 0.429 ms | **+0.91 ms** |
| 4K18 YUY2 | P95 4.102 ms / processCpu 1.885 ms | P95 3.265 ms / processCpu 1.013 ms | **+0.84 ms** |

Reason: The combined write target is D3D12 upload heap (write-combined memory), and the cost of CPU writing WC + "flush/visibility wait before cross-thread writing and GPU reading" exceeds the saved RAM → upload buffer memcpy.
Disposal:`git revert 1b4ca81 14c965e 406bdf1`(net −194 lines), the software does not retain the direct write path and `--capture-direct-ingress` switch; debugging process and three pitfalls (fence index, CLI field loss, view frame `buf[0]=null`) remains in `docs/WORKLOG.md` For future reference.

## 5. Next step

- Compression decoding link (scheme §4 ①②③④⑦): Compressed sample direct connection → H.264/HEVC/AV1 D3D12VA → MJPEG parallel software decoding; this is the correct solution to the MJPEG/H.264 user delay problem.
- N4 requires a card that responds to buffer negotiation; N1 pixel-by-pixel format requires a card that can output UYVY/BGR24/RGB565 for real machine acceptance.
