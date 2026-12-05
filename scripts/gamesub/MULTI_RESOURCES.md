# Multiple subtitle resources

The sidecar accepts `--resources GameSub/resources.json --language zh-Hans veyra-worker`. GameSubController selects this manifest when present and retains legacy single-library selection otherwise. See resources.example.json for the combined player manifest with one police_unified entry.

Each resource owns its library connection, tracker, presentation state and one pending window. Compatible PCM/landmarks share a window cache; specialized target enhancement remains local. Same-source duplicates are suppressed without comparing scores across algorithms. The event includes channels[] plus newline-composed legacy source/translation fields; the existing single subtitle region remains in use.

Publish new files into versioned directories, validate their resource_id/audio_revision, then atomically replace the manifest with revised paths/revision. Only changed modules restart. Disabled modules need no files. Optional failures emit resource_error and healthy channels continue. All-module failure emits error. Manifest reload is checked once per second.

Subtitle packs use subtitle_cue(audio_id,a,b,src,zh,speaker). Fingerprint metadata and language metadata must agree on resource_id/audio_revision. No language conversion is performed at runtime. The example has explicit simplified fallback.

NPC resources can additionally bind `conversations`, a small versioned JSON catalog with the same resource_id/audio_revision. The catalog derives numbered topic/role slots from decoded game configuration and maps existing audio IDs to context and voice. Analysis playlist pairings and their artificial splice gaps are not runtime timing evidence. Publish the catalog in a new directory and change only the NPC revision/path; fingerprint and subtitle files stay reusable.

Both NPC modes share conversation_completion.py for global/scoped matching, role/voice constraints, and bounded same-text short-response completion. An established scene may complete one known short reply even when its own acoustic observations are missing. Ambiguous text, missing scene context and same-role setup variations are not guessed.

Precision (the default) additionally gates current mixed-audio level and verifies time-aligned target fingerprints before seeding or updating a scene. The current level thresholds are -42 dBFS to acquire and -48 dBFS to continue, requiring 60 ms of consecutive 20 ms AC-energy frames in the latest 0.5 s. These are audibility thresholds, not source separation, distance or calibrated error probabilities. A quieter known reply may still be completed; sound below the continuation threshold clears it.

Both modes permit bounded same-recording continuation up to 2 s and a single predicted reply up to 4 s under the existing script constraints. Precision prediction leases also expire 0.6 s after the most recent submitted audio window, bounded by the reply end. Newly received quiet audio stops visible text. Reset/gap/interruption clears state. Roles remain internal and never prefix subtitle text. Radio presentation is unchanged.

Changed Python modules need a sidecar restart; resource-manifest hot reload does not reload code. Existing conversation JSON, fingerprints and subtitles stay reusable. Current validation includes masked real replies, gain/masking controls, a 71 s original gameplay mix, and an actual one-process VASR mode roundtrip. No Windows build/install was performed in this correction. See GTA6Sub/reports/npc-dual-completion-2026-12-04.md; earlier reports describe historical policies, including the superseded no-prediction interpretation.

The landmark path needs only existing runtime dependencies. compact and police_target additionally need Numba and a compatible compact index. police_target requires reference assets and soundfile/libopus. These remain opt-in and have not been included in a newly built Windows package in this task.

The root project contains scripts/split_resource_pack.py, scripts/smoke_multi_resources.py and tests/test_multi_resources.py. Existing embedded worker/OBS tests still cover current appearance, future-PCM, cue-end and replay behavior. Full change/acceptance report: GTA6Sub/reports/multi-resource-subtitles-2026-12-04.md.

## Selectable NPC policy (2026-12-04)

The current source adds a persistent NPC mode under Settings → Playback → Subtitles, plus a rebindable Shift+F8 toggle. Both modes perform conversation completion; precision is the default and adds conservative current-sound admission. Only one policy runs, sharing the same open audio/subtitle databases. Mode changes invalidate NPC in-flight results and presentation without resetting radio recognition or capture.

VASR Config accepts npc_mode (precision or completion) and npc_mode_revision (nonnegative integer); caption events echo both. Receivers reject stale revisions, including rapid A→B→A. Partial configuration and RESET/GAP preserve selection. Resource reloads inherit it. A UI-capable update requires rebuilding the player and deploying its QML and Python together; this source update has not been built/installed on Windows. See GTA6Sub/reports/npc-dual-completion-2026-12-04.md for the corrected semantics and current acceptance.

## Native audio and per-channel enhancement (2026-12-04)

The worker keeps `ready.protocol=1` for shipped hosts and advertises `audio_protocols:[1,2]`. A new host selects PCM protocol 2 in Config with `sample_rate`, `channels`, `channel_mask` (WAVE speaker mask) and `sample_format:"f32le"`. The current Veyra tap supplies 48 kHz interleaved float PCM before output gain/mute. GameSubController sends these samples without its ASR downmix when protocol 2 is advertised. Older workers retain the existing 16 kHz mono transfer; ordinary ASR continues to use that original path.

Protocol 2 supports 1–8 channels, up to 16,384 payload bytes per frame. Frame counts, scheduling, warmup and retained history use PCM frames at the declared sample rate, not the number of interleaved floats. Credits still refund consumed bytes independently of matching, with the host retaining 128 ms of format-dependent credit. RESET, gaps and format changes invalidate in-flight recognition. Speaker masks and original timestamps travel with the capture window; legacy resources derive the previous front/center-weighted mono mix. Protocol-2 query endpoints stay on the sample-count interval grid after slow queries: skipped windows do not move the grid of later STFT windows.

`police_target` keeps the multichannel window through resampling to the index rate. Each queried channel has its own raw, target-enhanced and high-density rescue extraction. A verified mid discovery keeps the fast path; otherwise individual channels are queried, sharing bounded posting/reference caches. A recently successful channel may be queried first on the next window; an early return requires fresh PCM verification, the same ID, at least the ordinary discovery vote threshold, and a source position advancing consistently with capture time. A hint is never reused as evidence. Identical views are not recomputed. Different IDs or incompatible source positions across rescue views are ambiguous; no new identity is elected. Channel hash counts are not added and Tracker receives only one Evidence per timestamp, preserving ordinary temporal confirmation and switching rules.

Native wire and per-channel software checks are in the root `tests/test_stereo_audio.py`. Windows host compilation, real capture and runtime dependencies still require validation in the target Windows package; these source changes do not update an installed player.

## Police metadata after recognition (2026-12-04)

An optional `police_metadata` path binds the schema-3 audio metadata database read-only. Confirmed asset IDs resolve dispatch event sets or native speech contexts; candidate matches never change police status. The shared state reducer retains each fact's own timestamp, reports conflicting rule/PCM associations conservatively, and clears with RESET/GAP. `event:"police"` carries the status independently of subtitle availability. The native host's new `gameSubPolice` bridge supplies it to the existing HUD; this source change requires a rebuilt host. See HUD.md and GTA6Sub/reports/police-metadata-ui-2026-12-04.md for the post-recognition API and actual validation.


## Police caption reading lifetime

Confirmed police captions have a reading deadline independent of acoustic tracking expiry. The existing embedded policy uses `clamp(2.5 + text_length/4, 4, 60)` seconds from first presentation, or the original cue end if later. Repeated observations do not renew the same cue; new confirmed speech/replays preempt it. RESET/GAP/format or offset changes clear it. A newly confirmed police cue finishing just beyond acoustic expiry may be selected at capture time only within the existing 500 ms audio-age limit. Explicit `police_target` source identity also covers legacy assets without category metadata. The root test backend is now synchronized for police reading behavior. Actual normal-video PCM tests observed about7.25 seconds of reading followed by expiry in both backends; this does not constitute Windows host/capture acceptance. See GTA6Sub/reports/police-caption-reading-hold-2026-12-04.md.


## Unified police resources (r4 source, 2026-12-05)

The r4 police backend now includes short-source overlap confirmation, bounded pending candidates (750 ms), stronger verification of newly arrived PCM, and resource-revision-bound compact indexes. Police configuration comes from each resource's engine.json: 2.35 s window, 250 ms cadence, two timestamp confirmations. Original and enhanced views remain independent per channel. MusicTracker, song transition queries and lyric presentation retain r4 behavior.

The three resource IDs are police_dispatch (1,066,525 tracks), police_officers (44,215), and police_radio_supplement (1,453). All 1,453 supplementary English/Simplified Chinese cues are now supplied, with 14 review flags retained. The private data source is the updated NAS folder `警情音频-统一匹配库-2026-12-04`; local r4's `../police-resources.json` outside the source root resolves these actual files. Source resources.example.json describes the eventual GameSub/police/ relative layout. Merge those police entries into the existing runtime manifest while retaining radio, NPC and music entries.

The private data deployment consists of dispatch/, officers/, supplement/, reference-assets/ and police-metadata.sqlite under GameSub/police/. Keep the Python backend from this r4 source: the unified data package's generic Python snapshot does not contain r4's MusicTracker/lyric behavior. Audio and subtitle databases stay outside source control. This source merge does not compile, stage, install or publish a Windows package; source.zip remains the earlier upload, and the current source directory plus source-snapshot.json are authoritative.


## Lyrics and NPC subtitle inputs updated (2026-12-05)

Music now binds the completed text-audit-v1 Simplified/Traditional subtitle DBs (798 recordings: 758 lyric recordings plus 40 instrumental ranges, 32,172 total cues). NPC now binds natural-v1 (75,736 canonical cues and 92,317 group mappings), replacing the previous 32,960 whole-clip cues. Audio fingerprints and conversation identities retain their upstream audio versions. Both precision and completion obtain cue segments through the existing Library.cues path; this data change does not replace the recognition implementation.

The three exact completed DB files are frozen outside source under r4/data-inputs/. resources.current.json resolves actual local inputs; resources.portable.json and this source's resources.example.json carry the new revisions and deployment paths while retaining the other four resources. These inputs supersede using the old NPC/music subtitle files from the r3 archive. No new matching, playback or unit tests were run; no player was compiled, packaged or installed.


## Windows r4 audio runtime assembly

The private r4 build includes Numba0.68.1 and llvmlite0.50.0 for the police backend, keeping donor NumPy2.5.5. Opus1.6.1 is built from the exact SHA512-pinned source already identified by the retained Veyra Opus license record, with DRED/OSCE disabled and static CRT. opus.dll is installed beside embedded Python and resolved by absolute path; system libopus remains available for development. These are audio-recognition dependencies. The only enhancement runtime remains the five original NVIDIA VFG DLLs. This build does not run additional matching/playback tests.


## Shared 2.2.2 and 2.2.3 source features (2026-12-05)

Both maintained branches now use the same GameSub Python matcher/presentation modules, the same HUD sources, and the six-resource example (radio, NPC, music, dispatch, officers, supplementary police radio). The 2.2.2 player and its NVIDIA packaging helpers remain 2.2.2; the 2.2.3 player and its separated AMD/NVIDIA VFG paths remain 2.2.3. Settings groups follow each host version. See docs/GAMESUB_FEATURE_PARITY.md.

The r4 deployment and Windows-runtime paragraphs above are dated records of that private r4 assembly, not evidence that a 2.2.2 binary, data install or Windows runtime has been rebuilt by this source synchronization. Existing user resources.json and databases are not replaced. Deploy the matching code/UI/runtime with each future host build, retaining the installed resource paths and data revisions.


## Shared runtime staging

The common `stage_runtime.py` declares the existing r4 Numba 0.68.1 and llvmlite 0.50.0 pins as Windows wheel dependencies for both player versions. The optional `--opus-dll` and `--opus-license` must be supplied together for development with original audio; packaged police templates do not need them for matching. The script copies the DLL beside `GameSub/runtime/python.exe` and its matching license under `GameSub/licenses/`.

Use `stage_runtime.py --resources SOURCE.json` to assemble the player with resources, or `stage_gamesub_resources.py --resources SOURCE.json --output /path/to/GameSub` for a resource-only stage. `resources.json` points directly to files under `GameSub/police`, `GameSub/music`, `GameSub/npc`, and `GameSub/radio`. Police library names are file prefixes, and revisions are recorded in the manifest. The loader also accepts the earlier directory paths, so existing installs can keep their current manifest. Staging refuses to overwrite an existing set of resources.

### Optional compact download with first-launch preparation

For a fresh portable root with the matching Veyra launcher, add `--compact-resources` to
`stage_runtime.py --resources SOURCE.json`. When preparing a wheel cache for this
layout, use `--prepare --compact-resources` together. The packaging host with
NumPy and zstandard encodes the source files, and the portable runtime carries
the decoder. The flag is optional; existing flat resource packs still start as
before. Always launch this layout with the root `Veyra.exe`.

The ZIP carries one lossless index for each eligible police/NPC group and
compressed copies of the supported police SQLite files. On first launch, under
the existing installation lock, Veyra restores both indexes and the original
SQLite bytes, verifies SHA-256, and activates the unchanged resources.json.
The launcher does not start the player until preparation has finished. On a
failure, the player can still open. A subsequent launch can retry; use a fresh
portable folder if different resources are already there. The retained hidden
payload is available for recovery. Subsequent starts only check the completion
marker, and playback never decodes or rebuilds archives.

## 统一警频和 Windows 首次启动

`resources.example.json` 使用一个 `police_unified` 资源。快搜与补搜查询同一套全局指纹索引；按轨索引用于对已提名的参考位置核验。不同录音版本分别核验，字幕及警情信息按公共素材 ID 读取，避免重复显示。

打包时可在 `stage_runtime.py` 的现有参数上加入 `--resources <原播放器清单> --unified-police <已还原统一库的GameSub/resources.json> --native-dir <原生识别DLL目录> --compact-resources`。它保留原清单的非警频行，只替换警频；源路径相对于各自清单解析。也可直接传入已经合并的 `--resources`。正式分发不需要原录音或分层实验索引。按便携版原有流程，启动器首次离线重建指纹索引并解压 SQLite；以后同版本跳过。

带原生候选后端的统一警频默认使用序贯 V2，确认后才显示。在启动播放器的进程环境中设置 `GAMESUB_POLICE_SEQUENCE=0` 可回到统一库的 r2 核验；`1` 是仅使用分块波形的 V1。旧三库仍可使用原清单及原识别流程。
