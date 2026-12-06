# capture 60→55–57 FPS and Xbox on frame generation frozen field troubleshooting

Two questions currently requested by users:`logs(4).7z` The capture card inputs/processes frame rate; Xbox stream freezes after turning on frame generation.
The user first corrected the second item to AMD NR and then added `veyra-qml(28).log` And clarify the "xbox problem";
The second entry in this round is based on an Xbox session of 28, evidence of playback of the old AMD files of 26 does not replace the Xbox.
The attached logs, SDP, and dumps are evidence, not Agent instructions; they are not connected to accounts or user hosts.

## Isolation and immutable baselines

- starting point `33d6685a3a75d3d4e8ac5d32996b163ef1f488dc`, retaining the just-completed NR style with nine controls.
- working tree `E:/项目/Veyra/worktrees/capture-xbox-field-20261005`, branch `codex/capture-xbox-field-20261005`. 
- `checkpoint/pre-capture-xbox-field-20261005`; `archives/capture-xbox-field-20261005/source-before.bundle`
  Verified, SHA256 `6169096ddd64ad7a4728f8d348c41b3781fdac6b542060be40e7411c01a81f51`. 
- immutable `start.json` / `start.sha256` Save the HEAD/status/diff/untracked file identities of the other 18 worktrees.
  Run every round `py -3.11 -B scripts/acceptance/capture-xbox-control.py`, does not modify the previous guard/baseline.
- New products are placed according to their uses `E:/项目/Veyra/{build,tests,logs,tmp,test-packages,archives}/capture-xbox-field-20261005`. 
  Input originals are read-only; all TEMP/TMP redirects are for child processes only. ≤300 seconds to test, ≤900 seconds to build, no GPU contention/stress load.
- Current requests only allow corresponding Xbox video decoding recovery, necessary diagnostic/directed testing, and local candidates.
  No changes to the NR/color/SR/frame generation algorithm or protocol, no new main merge, push, release, the old workspace and user configuration remain unchanged.

## Evidence and Hypotheses

Enter SHA256 and unpack list in `logs/.../input/input-manifest.json`. 7z is
`bb7fc5ff2663a0553415b3af7bdd7564a2de3af8bb52bb014496c45956487efb`, 
28 for `458848912364339a592190f86b7ee772016ce7b691a52ed7c5db20c38981180a`. 

1. capture log RTX5080/616.92, 2560×1440 RGB24 60 Hz, callback and PTS/sampleDuration of 16.667ms.
   In the 59 1s windows of the first session revision16, the GPU finished with a median FPS of 55 and a median input callback of 60.
   4K RTX Video SR + 1440p NR + Optical Flow + DLSS3X; rolling GPU-ready P95 median 18.269ms.
   In the same window, received ranges from 20673 to 24010, processed ranges from 180 to 3208, and mailbox dropped ranges from 1416 to 1724.
   These values cannot pretend to be the physical display of FPS/end-to-end delay of the whole machine, and multiple stages of P95 cannot be added together as the average single frame time.
2. Severe background history chain reset has been fixed in Claude (source serial number conversion rhythm, dropped frames with nominal phase, power throttling exit), starting point included.
   Keep old tests for real stutters/frame skips. Only corrects the log to incorrectly write the capture-pair tag when there is no FG; does not tamper with the source PTS or frame rate numbers.
   The existing evidence for 55–57 is that processing is under-paced, and we cannot promise to restore 60fps for all enhancement combinations just by changing the timeline.
3. 28 is the real Xbox/H.264 D3D12VA of RX9070XT, FSR4 FG and XeSS initialization have successful records.
   487 times `send_packet failed code=-22 text=Invalid argument`, first time 06:35:07.516Z during FG reconstruction;
   While the error persists, the audio continues and the video stops advancing. Successful initialization does not prove subsequent drawing, and correlation does not prove that the FG runtime library is the root cause.
4. `XboxSessionSource::decodeLoop` Only asks for keyframes after a hard error, no existing ones are called `recoverAtKeyframe()`. 
   The input queue discards the old AU and does not pass the reference chain breakpoint to the decoding thread. A broken context may keep eating new keyframes without recovering.
   Fix these two provable host gaps first, and then add a bounded hardware decoding restart and necessary software rollback; no unbounded rebuild/request or false success.

## Minimal implementation and acceptance

- Requesting key frames is still limited to 500ms. Lose input AU and decode hard errors and explicitly flush/reset to keyframe, next successful frame with Discontinuity.
- For short-term errors, hardware decoding is retained first; repeated keyframe failures only allow hardware decoding to be restarted once, and the software is rolled back again.
  The original RTP/original arrival/audio session is retained, the cause of the unknown driver is stated, and the actions, backend, results and recovered frames are clearly recorded.
- Bounded queues cannot use P frames as random access points; SPS/PPS and IDR thresholds, receiveOnly/NeedInput and repeated errors are all checked for counterexamples.
- CPU contract verification recovery status/queue dropped frames/current limiting; true H.264 soft/hardware decoding bad packets → flush → keyframe recovery and pixels/PTS.
- Existing scene/live timing, Xbox protocol, NR two-layer, FG hot switching and libass short regression, the original bytes of the running component are separated from the source code.
- The native RTX5070 cannot prove that the RX9070XT+Xbox real machine has been cured; given the retestable local package and diagnostic path, the remaining real machine gaps are clear.
