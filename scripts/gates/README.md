# Phase gate contract

> 2026-09-10: The old Loop/Control Hash/Phase queue has been abandoned by the user, below is the historical contract. Currently directly executes the build, associated regressions and necessary `delivery.ps1`, without passing `loop-gate.ps1`, not subject to old STOP or CONTROL_HASHES. A single test lasts up to 300 seconds; runtime identity and source code isolation verification continues to take effect.

> 2026-09-06 Revision of user authorization takeover: current advancement, five-minute short test and user actual card acceptance `../docs/ACTIVE_DELIVERY_PLAN.md` shall prevail, replacing the old strict serial construction/30-minute test/missed equipment blocking all delivery rules below. Historical records are not proof of current adoption.

Each scripts/gates/phaseN.ps1 must:

1. Accepts required parameters param([string]$Root);
2. Set-StrictMode -Version Latest, non-zero exit on failure;
3. Do not modify the source code, control surface, STATE/BACKLOG/EVIDENCE/WORKLOG; you can run the program under test and let it generate new logs, counters and captures corresponding to this run-id under the logs/captures of gitignored;
4. fail closed: The command, log, capture, counter, hardware capability, or parsing field all failed;
5. To actually run the program/test at the current stage, you cannot just search for "PASS" in the old logs;
6. Check the run matrix required by Debug/Release and Playbook;
7. Print each check, actual value, threshold, artifact path and final exit code;
8. Do not access renodx add-on, do not connect to the Internet to change DLSSNR files, and do not upload artifacts;
9. Can be run repeatedly; generate a unique run-id each time, verify the run-id, time, input hash and current executable file hash of the evidence, and old residues cannot be mistaken for this result;
10. Exit 0 only means that the machine can verify that the conditions are passed at this stage, and does not replace the independent Reviewer.

Launch V1 Phase 5–7 additional requirements:

- `phase5.ps1` Real SR→NR graph, NVOF non-zero motion, confidence, DAV2/Auto fallback, scene/reset, and 1080p60/native-4K60 must be parsed for 30 minutes of endurance each; the old Zero-only gate must be rewritten and cannot be used anymore;
- `phase6.ps1` Must run real DLSSG + 4K present/audio probe, prove generated frame is not equal to before and after frames and 50/50 blend, and check A/B, A/B/C, PTS/cadence/latency/queue/VRAM;
- `phase7.ps1` It is a joint gate, 4K Player, true 4K60 DirectShow/UVC Capture, Image Export, D3D12 NVENC 4K H.264/HEVC Video Export, product UI/recovery, if one of the five sets of evidence is missing, it will fail;
- Hardware/SDK unavailability is an honest gate failure, not a skip item. Capability unavailable must not be automatically overridden as product completion.
- The gate must prove that the product library linked by Player/Capture/Export performs real work; only if `*_probe/main.cpp` Or rewriting a similar process in the harness cannot pass.
- Each run JSON must be bound to the current run-id and exe/input/config/runtime hash. The 4K check must also record the actual source/working/output extent and resource format; it cannot be inferred from the file name, window size, or final resize.
- The Product Spec does not shorten to 5 minutes when it requires 30 minutes. During the development period, you can run smoke alone for 5 minutes, but the field and gate names must be clear. `smoke`, cannot meet the endurance check.
- The manifest can only pass the dependency-identity check; it cannot pass the provider-created/evaluated/output-valid/quality check alone.
- Debug layer/GBV/InfoQueue must record stored/retrieved/failure/saturation/error/corruption; incomplete retrieval or descriptor-uninitialized fails, and the message cannot be filtered to produce 0 error.

Base `scripts/loop-gate.ps1` All Git tracked and unignored hashes will be hashed before and after phase gate.
Project file; phase gate can only allow the program under test to write ignored `logs/`, `captures/` or build
Table of contents. Any source code, gate, STATE/logging, or control plane changes will cause the outer gate to fail.

Suggested skeleton:

~~~powershell
[CmdletBinding()]
param([Parameter(Mandatory = $true)][string]$Root)
Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

# Resolve known executables and inputs from $Root.
# Run the actual test/probe and capture its exit code.
# Parse quantitative output and fail if any required field/artifact is absent.

if (-not $allChecksPassed) {
    exit 1
}
exit 0
~~~

Prohibited false gates:

- Just check if the exe or log "exists";
- Unconditional exit 0 after outputting PASS;
- Gate forges/rewrites the result file by itself, or uses placeholder to replace the real output of the program under test;
- Do not check run-id, input/exe hash, directly reuse any old log or capture;
- Replace Create/Evaluate/present evidence with current date, number of lines of code, and successful compilation;
- Black images, constant images, and repeated frames are captured and still pass because the API returns 0.
- Use window/desktop capture to impersonate a physical capture card, or only verify device enumeration but not continuous frame streaming;
- Only check the existence of the output file, do not use ffprobe/self decoder to check the frame number, size, duration, audio track and first and last content;
- Motion/depth texture exists but all zeros, constant, expired, or in the wrong direction still passes;
- Treat a simple blend, repeated present or theoretical 2X counter as a DLSSG generated frame.
- Use a 1080p→4K single-shot SR harness to impersonate native 4K Player/Capture/Export;
- A second run of the same 1080p footage named the JSON field 4K/endurance;
- `EnhanceGraph` Only packets are counted and copied, and the real GPU work is still performed by the harness private code;
- Mark the depth/NVENC/NVOF provider as complete simply because the model/SDK manifest exists;
- Use the whole frame GPU→CPU readback/raw pipe to impersonate D3D12 NVENC export;
- The capture A/B/C window exceeds the Product Spec upper limit, or the deliberate lookahead frames/ms are not recorded.
