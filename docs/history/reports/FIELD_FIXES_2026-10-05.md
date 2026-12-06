# 2026-10-05 field problem fixed (Claude)

User requirements: preheating is turned off by default, settings page is reclassified; troubleshooting screen stutter when the software is not in the foreground (`logs(4).7z`, the user cannot reproduce it on this machine); AMD NR is invalid when turned on (`veyra-qml(26).log`); special effects subtitle support (users choose to introduce libass).

- working tree `E:/项目/Veyra/worktrees/field-fixes-20261005`, branch `claude/field-fixes-20261005`, based on the Codex performance branch `2dbf26c`(Not merged, not pushed).
- Build `E:/项目/Veyra/build/field-fixes-20261005/B` (`tmp/field-fixes-20261005/build.py`, follow 2.0.3 dependency cache), log `logs/field-fixes-20261005/`,test `tests/field-fixes-20261005/`. 

## 1. Preheating is turned off by default + Settings page classification

- `prewarmEnhancement` Default false (bridge three places,`EngineController::prewarmEnabled_` initial value), the switch prompt states about 0.8–1.8 GB of video memory resident; on RTX 30/40 (Ada/Ampere patch session) `enhancementPrewarmAvailable` If it is false, the switch will be grayed out and will no longer appear available but will not take effect.
- The settings page has been changed from 6 categories to 10 categories: Appearance, Launch & Windows, Playback, Audio, Performance, Compatibility, PS5 Streaming, Shortcuts, Components & Licensing, About. The original rows in "General and Appearance" and "Playback" are relocated as they are, and the objectName remains unchanged;`scripts/ui-check/slider-typed.qml` Change the volume to the "Audio" category. 12 new items were added in three languages,`extract.py --check` missing=0. 

## 2. Background stutter (capture + frame generation)

User log (RTX 5080 + AMD core display, 2560×1440@60 RGB24 capture, NR+SR+DLSS 3X) starting from 05:37:43: after a 50–100 ms interruption, it appears every 100 ms `scene history boundary cadenceBreak=true` + `reset-lifecycle`, `gpuCompletedFps` 60 → 22, continuing until the window regains the foreground. Two self-amplifying links:

1. Scene detection treats the PTS interruption caused by "engine's own frame skipping/capture mailbox dropped frames" as a source rhythm interruption (3×previous interval + 5 ms), and resets the NR/FG history each time; and the engine's bounded frame skipping strategy is intended to retain history within ≤250 ms. Instead, convert each frame interval according to the source frame sequence number step size (`SceneCadenceAnalyzer::analyze(..., sourceStep)`, `EnhanceGraph` incoming `sourceFrameId` (poor), the real source interruption will still trigger; incidentally, the "next frame after repeated frame is misjudged as an interruption" is corrected.
2. The presentation phase interval of capture frame generation follows the actual PTS span of A/B (≤100 ms is accepted). When crossing dropped frames, the span of 100 ms is regarded as the rhythm. The next pair of frames is elongated and displayed, and the mailbox drops frames again, stabilizing at about 10 pairs/second. Skip/dropped frames now use the nominal source interval (`capturePairInterval100ns(..., historyReset||gapCandidate)`). 
3. The trigger source is speculated to be Windows power throttling of non-foreground processes (EcoQoS execution speed, timer accuracy). passed during playback `SetProcessInformation(ProcessPowerThrottling)` Exit these two throttling, stop playing and return the system policy (`PlaybackPowerGuard`),log `[playback-power] process power throttling ...`. 

verify:`veyra_scene_tests` 18/18 (Added frame skipping does not count as interruption, real 400 ms frame break is still interrupted, and there is no misjudgment after repeated frames),`veyra_live_timing_tests` pass. This machine cannot reproduce the user's phenomenon. The effect on the real capture card + user system version is **not verified** and needs to be tested by the user; if it is still stuck, you can try "GPU Priority: High" in Settings → Performance.

## 3. AMD NR is invalid when enabled.

log:`normalized requested NVIDIA effects ... nr=false`, `ui-nr-rollback`. `disableUnsupportedNvidiaEffects` and `describeStages` (`enableNr` Requires NVIDIA adapter) turns off NR on non-NVIDIA graphics cards, so AMD NR in the checked user session does not take effect; previous host contract testing on the 5070 cannot prove AMD real card execution. Fix: The AMD adapter retains NR (the layer already has an lmxxf path and does not use NGX). If the NR optical flow is NVOF, AMD FidelityFX is used instead; the status prompt no longer claims that NR is turned off; exporting within the lmxxf budget (≤1920×1080 pixels, height ≤1080) is also enabled, and is clearly prompted when it is exceeded. 2 new items have been added to the contract test. RX 9000 real card inference/image quality **not verified** (this machine only RTX 5070).

## 4. Special effects subtitles (libass)

1.4.4 Actually only the "style class" ASS (its documentation states `\move`/`\t`/`\clip`/karaoke is not implemented). Now introducing libass 0.17.5 (vcpkg static `x64-windows-static`, DirectWrite/GDI font provider):

- `SubtitleTrack::ass` Save the full text of plug-in.ass/.ssa, or the codec header + raw event block of the embedded track; read Matroska font attachments (≤64 MB/piece, total ≤256 MB).
- `apps/veyra/ui/AssSubtitleRenderer` Render by video display area (including zoom/pan) and composite into the original layered subtitle window; only refreshed when libass reports changes or geometry changes. SRT/VTT, etc. still use the original rendering style (font size/stroke/background preferences remain unchanged).
- Actual measurement (`logs/field-fixes-20261005/sub-ext-v1`, `sub-mkv-v1`, `sub-srt-v1`): Plug-in and MKV karaoke with embedded ASS,`\move`, `\t` Color changing zoom,`\clip`, vector drawing, and fades are all correct; SRT comma/two lines return to normal.

Note on building: vcpkg/MSVC/meson fails in paths containing Chinese (D8050, cross-disk relpath, ninja link path encoding), the libass build tree and installation directory are placed in pure ASCII `E:/veyra-ascii-20261005/` (`installed/x64-windows-static` for link), and another copy `x64-windows-static-md` The products of failed attempts remain in `E:/项目/Veyra/deps/libass-20261005/`; vcpkg default binary cache is written `%LOCALAPPDATA%/vcpkg/archives`. Packaging must be accompanied by `share/*/copyright` License text (see THIRD_PARTY_NOTICES).

## return

Final package copy + new EXE actual operation: 6 new category screenshots on the settings page, preheating default off, and three sets of screenshots of subtitles, all with no ERROR. Early S4 normal playback B/C interleave 2 rounds each: both versions have a CPU side stutter of 0.5-2 s every 7-8 seconds (acceptance version B also has the same period, and the same configuration was 0 before), which was presumed to be an external load on the machine; both versions have no rhythm interrupt reset. See Section 5 for subsequent retests. The disappearance of stutter cannot be used to prove the specific root cause.

## 5. After playing the modified effect, the GPU time consumption is all displayed as "unmeasured" (found by user actual measurement)

The user used the first version of the test package (4K video source, turned on and off NR, added layers, and turned on 2X frame generation multiple times during playback) and found that the interface time was all "unmeasured", the log `enhancementProcessingMs=-1`,but `player-timing` The GPU time in each stage is normal. The reason is that the performance branch (2a/2c/2d) changed the processing graph to create a new object for each reconstruction, and "record GPU timing" is only opened once for the initial object when broadcasting; any new graphs obtained by subsequent reconstruction, cache reuse or warm-up takeover will no longer be recorded. Before optimization, the image objects were reused throughout the whole process, so there was no such problem; Claude’s tests during acceptance were all about setting the effects first and then starting the broadcast, which was not covered. Fix: Re-open the record for the current picture before each collection time (`EngineController.cpp` collectTimings). verify `logs/field-fixes-20261005/timing-toggle-v1`: Turn on NR after playing for 3 seconds. After reconstruction, the enhancement takes about 8.5 ms and continues to be valuable.

The user's "pause" records in this round: 0.2–2.4 s all correspond to the reconstruction when the effect is switched (about 2.4 s for the first NR, about 1.8 s for opening frame generation, and 0.2–0.8 s for switching/adding layers again); 330 records of about 50 ms are all during the pause period, which is a pause cycle of 50 ms polling recorded by the pause recorder, not stutter. Frame skipping 0 during playback, frame generation expired 3.

The phenomenon of "0.5-2 s stuck every 7-8 seconds" in the previous S4 comparison has disappeared in the retest: B/C interleaved two rounds each, >200 ms pause 0, frame skip 0, out-frame interval P99 about 17.2 ms. This group did not observe obvious version differences; no specific external process or causal chain was identified, and it could not be confirmed that it was an external load at that time.

## 6. Codex takeover review (2026-10-05)

The user explicitly requested to read Claude's latest chat and take over. Read `C:/Users/123/.claude/projects/E-----Veyra/b667394c-e878-4628-ae05-663760b1a66b.jsonl` Today's real user instructions, acceptance, field repair and final packaging call; Claude's last message is that the quota is exhausted, but the packaging process has been completed, and there is no need to re-print the same package.

Continue to use this working tree `claude/field-fixes-20261005`, HEAD `2dbf26cfe5d5dfe4491d68415064a8a0588b459b`;Inherit all uncommitted fixes. In this round of Codex, the product source code has not been changed, rebuilt, submitted, merged, pushed or released, and the old desktop work tree and user configuration have not been modified. The overall judgment of Claude's original acceptance report is still "conditionally passed". The GPU time-consuming P1 discovered later has been fixed in this branch. The original report cannot be understood as a zero remaining problem.

### Completed version 2 NVIDIA native package

- Bag:`E:/项目/Veyra/test-packages/field-fixes-20261005/Veyra-2.0.3-field-20261005b-NVIDIA-win64-portable.zip`, 714196456 bytes, SHA256 `85c8da0203abe79d07715a3afe08f1f377f278f5743aceaf16148235c84b75c6`. 
- Corresponding source code: same directory `Veyra-2.0.3-field-20261005b-veyra-source.zip`, SHA256 `93c773d6216caa908921869e5d43f30dd2ed35ca000797f3fec64f463198262d`; 1605 source code files are consistent with the original bytes of the working tree during takeover. This section and subsequent handover documents are not in the historical source code ZIP, and the production source code has not changed.
- Main program SHA256 `09b439d8faf4df121a0749b6eaaccf71de0b8c344d144feb1ea743cc7d973a14`, package, existing decompressed copy and `build/field-fixes-20261005/B` Consistent; Claude `build-6.log` Document actual build completion. There are no new builds pretending to be this round.
- Independent review of ZIP CRC/all 1578 payload SHA, source ZIP and 123 running component raw bytes passed; two inherited base/embedded ASS launches recorded in `DELIVERY-2.0.3-field-20261005b.json`. `b` is the package revision number. When the program is compiled, the display label is still `2.0.3-field-20261005`, the manifest displays the label record as `...05b`, this identity difference is clearly retained, and the interface label cannot be used to determine whether the latest EXE is obtained.

### This round of actual verification

Run: `takeover-20261005T061823Z-1ad4ac`. The following paths are in `E:/项目/Veyra/`: 

- log:`logs/claude-handoff-20261005/takeover-20261005T061823Z-1ad4ac/`; 
- Independent test copy and configuration:`tests/claude-handoff-20261005/takeover-20261005T061823Z-1ad4ac/`; 
- Fixture and sub-process TEMP/TMP:`tmp/claude-handoff-20261005/takeover-20261005T061823Z-1ad4ac/`; 
- Starting state, file-by-file hash, and original text before takeover:`archives/claude-handoff-20261005/takeover-20261005T061823Z-1ad4ac/`. 

The command is `py -3.11 -B <this round tmp>/handoff-check.py <run> audit|units|timing`, save separately `package-audit.json`, `unit-results.json`, `timing-results.json` with the original log. All five related test programs exit 0: scene 18/18, live timing, effect chain, repair contract 246/246, UI i18n.`git diff --check` pass.

Use an independent copy of the second version package, only inject test QML into the copy, play for about 45 seconds in real life, and execute seven stages in series: full effect off → turn on NR during playback → turn off NR → turn on NR again (log confirms feature-cache hit) → DLSS SR → DLSS 2X → second layer NR. UI GPU timings for all enabled phases are measured, with real samples; total enhancement is approximately 7.22 / 7.07 / 8.18 / 10.43 / 16.85 ms. Zero enhancement time is correct when the effect is turned off and does not require a value in the disabled phase. exit 0, no ERROR/FATAL/QML errors; this set of proof timings shows recovery, does not match A/B performance gain measurements, and does not extrapolate to physical delays or all combinations of passes. The test process has exited and no stress or competing loads were run.

### Remaining matters and next steps

1. **Next local work:** In standalone OBS compatibility mode, pause and then start game capture to verify the actual recording. Claude's P2-1 still only has static inference, and cannot be repaired or passed first; if it actually recurs, it will be minimally repaired and pause/resume regression.
2. RX9000 users' actual NR inference/image quality and over-budget export rollback, affected user background capture card stutter, require real machine logs, the current NVIDIA package cannot prove it; rejected stress tests will not be restored.
3. The NGX core/latest image cache life cycle on other RTXs has not been verified; the Auto file and the subjective image quality of first coarse and then fine have not been approved. 5070 evidence must be processed before public release and cannot be extrapolated.
4. The existing ASCII build path and vcpkg cache of libass are beyond the agreed product root and are still remnants of Claude's history; subsequent reconstruction will first process the path and dependency sources, and cannot continue to be written to the outside by default, nor will the original files be moved/delete for organization.

The current delivery is a local test package. Merging main, push, Release, deleting old UI and new function optimization will not be automatically authorized by this round of takeover.

## 7. Local main merge after user additional authorization (2026-10-05)

The user then explicitly requested "merge to main first, and then there will be other fixes waiting for you to do". The original bytes and patches of the 29 uncommitted files corresponding to this record have been saved and submitted as `6e9d827`, along with a complete history of the NR performance branch at `--no-ff` Merge into local main, merge and commit `f7ced91`. main is located in `E:/项目/Veyra/worktrees/main-merge-20261002`;The source branch is retained and not pushed or published.

The merge tree is exactly the same as the source branch Git tree of the actual retest in Section 6 of this section; only the documentation is added after the merge, without recompiling, changing the product source code or repackaging. The remaining acceptance gaps in Section 6 will remain, and new OBS and other fixes will not be promoted in this round. For archives, tags, commands and verification results, see [Merge Records](MERGE_MAIN_2026-10-05.md). 
