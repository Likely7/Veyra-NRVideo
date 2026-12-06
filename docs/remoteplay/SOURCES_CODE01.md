# Source code basis and license record

> The current status has been resolved by [Fix Execution Log](../history/reports/REMOTEPLAY_REPAIR_EXECUTION_2026-09-11.md) Update: metadata patch has been restored, shared production CMake and UI have been connected, the old body is retained for traceability and is not used as the current failure/success conclusion.

> The original subject of this article is the historical source record of the user's Code 01 package. 2026-09-11 Second audit confirmed: The current working tree has not imported its `prepare_chiaki.py` / metadata JSON / PatchToolsTests; the actual backend uses ordinary video callback instead, and metadata loss has been listed as an issue that must be fixed. The current native build uses the five-file MSVC patch, and the initialization has passed; the current source adapter has real decoding/PCM/PTS failures. Status and commands end with [Main Handover Section 18) Subject to this, you cannot search for non-existent metadata scripts according to the historical description below.

## Veyra Review Baseline

`https://github.com/Likely7/Veyra-NRVideo/tree/ff4122befc5909682d7a4df29da086d5f5bb619d`

This round confirms HEAD through GitHub connection and reads `AGENTS.md`, related input/engine/UI files, compared with the previous review plan. The local direct clone was not successful, so it was not claimed that the complete warehouse was built in this container.

## Chiaki real API source

fixed:`https://github.com/streetpea/chiaki-ng/tree/0e16950165f06e5c3291537c2eeba6e852be7120`

Where to use and check:

- `lib/include/chiaki/common.h`: `chiaki_lib_init`, target, codec. 
- `lib/include/chiaki/session.h`: Connection data, events, video callbacks, stop/join, PIN, control and IDR.
- `lib/src/session.c`: Structure zeroing, connection initialization, profile and code rate unit.
- `lib/include/chiaki/regist.h`, `lib/src/regist.c`: Pairing information with `fini` inner join.
- `lib/include/chiaki/opusdecoder.h`, `lib/src/opusdecoder.c`: per channel `samples_count`. 
- `lib/include/chiaki/controller.h`: Button enumeration and idle initialization.
- `lib/include/chiaki/log.h`:Callback signature; avoids forwarding the original key log.
- `lib/src/videoreceiver.c`: Configure different emission points, frame_index and reference-recovered of headers and picture samples.
- root and `lib/CMakeLists.txt`, `third-party/CMakeLists.txt`: Actual dependencies and targets `chiaki-lib`. 
- `COPYING`, `LICENSES/AGPL-3.0-only-OpenSSL.txt`: Upstream license and OpenSSL add-on license.

Metadata patches are auditable change data, not fake upstream APIs that already exist;`prepare_chiaki.py` Explicitly add `CHIAKI_VEYRA_VIDEO_METADATA_API`, the adapter fails to compile without it.

## FFmpeg packet pump behavior reference

Official send/receive API description:
`https://ffmpeg.org/doxygen/trunk/group__lavc__encdec.html`

EAGAIN does not consume input; it must be received first and then resent the original packet. Currently PacketPump's control flow has been verified with a scripted codec; this package does not include FFmpeg and makes no claims about actual decoding or hardware decoding passing.

## License boundaries of this package

Newly written source code: GPL-3.0-only. Chiaki itself and modified derivatives retain its AGPL-3.0-only/OpenSSL license. This package has no proprietary SDKs, runtimes, models, third-party binaries, or real PSN credentials. Source code license records do not replace future distribution reviews of the complete program/runtime combination.
