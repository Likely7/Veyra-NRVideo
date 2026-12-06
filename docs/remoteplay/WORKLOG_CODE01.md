# Remote Play Code Delivery 01 - Implementation Record

> Historical stage record: This article retains the status of Code 01 when it was delivered, including "native compilation not executed" and `BLOCKED_NATIVE_BUILD` Expired. The Windows x64/MSVC native Chiaki probe has completed steps 248/248 and is actually initialized successfully. Current facts, required deficiencies, and next steps are determined only by [`../REMOTEPLAY_INTEGRATION_HANDOFF_2026-09-11.md`](../history/reports/REMOTEPLAY_INTEGRATION_HANDOFF_2026-09-11.md) shall prevail.

> The secondary audit has been written into Section 18 of the main handover: the ordinary callback replaces the metadata extension of this package; H.264 first frame, PCM and PTS fail in the actual source, and the 67 original package core tests do not cover them. Currently, instead of continuing to repeat native initialization, we need to repair the data adaptation layer first.

2026-09-11, Baseline: Veyra `ff4122befc5909682d7a4df29da086d5f5bb619d`; Chiaki `0e16950165f06e5c3291537c2eeba6e852be7120`. 

## Implemented (code)

`Types/Validation`, `AnnexB`, `Timeline`, `VideoIngress/AudioIngress`, `LatestMailbox`, `PacketPump`, `InputGate`, `SessionInbox` There are real implementations and offline tests.

`ChiakiBackend/ChiakiRegistration` Using the verified real API, the metadata extension is saved in auditable JSON; this part only completes the source code, native compilation and real machine calls are not performed.

## Correspondence to the overall plan

| Overall Program Responsibilities | The implementation location of this package | state |
|---|---|---|
| Strict verification of configuration, Account-ID, and pairing code | `Types.h` / `Validation.cpp` | Offline test passed |
| Callback metadata extension | `chiaki_metadata_patch.json` / `prepare_chiaki.py` | The fragment transformation test passed; the complete upstream application was not executed in this environment |
| Bounded video input and recovery | `VideoIngress` | Offline test passed |
| Audio buffering and sample count per channel | `AudioIngress` | Offline test passed; WASAPI missed |
| Time base, frame number expansion | `Timeline` | Offline test passed; this machine is probably not the remote PTS |
| AVFrame latest frame mailbox | `LatestMailbox<T>` | The ownership logic test passes; the actual T needs to be bound to the AVFrame reference |
| EAGAIN package pump | `PacketPump<Packet>` | Control flow test passed; real FFmpeg adaptation not connected |
| Session callback generation | `SessionInbox` | Offline test passes; does not impersonate full session controller |
| Chiaki Core Session/Pairing/Audio/Control | `ChiakiBackend.cpp` / `ChiakiRegistration.cpp` | Source code completed, BLOCKED_NATIVE_BUILD |
| Existing IFrameSource access, engine, interface | No production hook | NOT_IMPLEMENTED_IN_CODE01 |
| PS5, GPU, OBS, low latency | No hardware authentication | BLOCKED_HARDWARE |

Test evidence included with delivery package `TEST_REPORT.md` and `evidence/` supply. There are no changes to the production main program, existing capture cards, old enhancement backends, release builds or runtimes.

## The only next task

Configure real dependencies on Windows, apply fixed upstream metadata patches, and build/run native probes. If it fails, keep the real error location compilation dependency, and do not write the UI first to cover the native gap.
