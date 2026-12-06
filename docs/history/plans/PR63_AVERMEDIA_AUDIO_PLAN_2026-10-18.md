# PR63 AVerMedia audio map access and adaptation

Users requested to merge and adapt PR63. Start main26c0d61, remote main f0cbbbf (only star map update); PR head4db24dada13748364d7e613bc4160224b330a7d2. 90 working tree/103 branch status hash, old desktop 466 dirty path ZIP (the other four old trees 43, total 509; correct the statistical caliber according to the original snapshot) And Claude Beauty 21 is changing the file hash, verified source-before.bundle and the original PR archive in E:/项目/Veyra/archives/pr63-avermedia-audio-20261018. Independent codex/pr63-avermedia-audio-20261018 completes the three-party merge 8147496, retaining the PR57 format enumeration/precise connection code. AMD0.44, full-screen input and Claude unmerged branches remain independent.

## real gap found

- The separate audio path only checks the existence of the component, which may select other AVerMedia cards; even if there is an identity, any audio is still rolled back, which violates the user's choice.
- The manufacturer's public 7d1250b4 header file callback is BOOL (AUDIO_SAMPLE_INFO by value, BYTE*, LONG). The original PR ignores metadata and has one more parameter, and also reads the private core+0x18 layout.
- The log extra is actually va_list, but it is dereferenced as a C string; external calls do not have the SEH protection of the existing switch module. Early failure leaks RemoveDllDirectory, starts lock-holding sleep, and does not roll back if asynchronous failure occurs.
- 6ch → 2ch/sampling rate change does not reconfigure CaptureAudioSession, the original model channel mask is guessed; manual PCM/receiver bit stream preference is bypassed.
- When the callback has no data or no new AC3, return before monitoring, and the 6-second recovery fails; PCM mode no longer detects new bit streams and may play compression noise; the initial cache 4-second PCM replay causes delay/queue rejection.

## Adaptation range

1. Strictly select the device selected this time. Other devices, PCM-only, and receiver transparent transmission preferences will follow the original path; do not share the manufacturer's image to the wrong device.
2. According to the public API ABI mirror, remove private offsets, restricted absolute path loading/release, external fault protection, STA message pump, lock-free sleep and clear start/failure status. Release the session after the callback exits.
3. Extract bounded carrier processing for real decoding testing: slice header/payload, effective burst count, PC/length/word order, continuity detection and format switching; the compressed carrier is not directly output as PCM, and there is no backlog of PCM for several seconds.
4. Use actual decoding layout/sampling rate, format changes to restart the original CaptureAudioSession and reset clock/history; retain volume/sync/recording and diagnostics. Necessary fixes for shared BitstreamDecoder format switching and input padding/no progress boundaries.
5. Real audio encoding fixture, fake manufacturer ABI/fault/thread/recovery testing, existing audio and capture regression; independent and complete Windows application construction. If the machine does not have a real card from AVerMedia, it is clearly not verified and the author’s screenshots will not be used to replace the certificate of the machine.

All products are in the pr63-avermedia-audio-20261018 directory on the E drive. It takes ≤900 seconds to build -j2/, and ≤300 seconds for each test. New source code/tests/instructions can be entered into Git; manufacturer binaries are not downloaded/distributed, drivers/components/user configurations are not modified, Agents are not dispatched, and 33ms/250ms/UI redraw frequency is not increased. After acceptance, PR63 will be merged according to user authorization and adapted to main and synchronized with GitHub normally. No new version will be released/Release will be changed, no comments will be posted on behalf of the user, or the system will be shut down. Recheck the remote head and local main before merging, and disable force.
