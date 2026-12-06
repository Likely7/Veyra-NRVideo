# Stage Reviewer fixed task

## Current F6 merge review (2026-09-07 new user authorization, takes precedence over the old stage template below)

Read-only review takes over from baseline `6f0ebaa687e3966d989bf138c86b6882380f20fb` Go to the new product implementation of the working tree; first read AGENTS, ACTIVE_DELIVERY_PLAN, USER_GUIDE, DELIVERY_STATUS, STATE and current evidence in full. Run preflight, phase7 (internally called delivery, total up to 300 seconds, usually about 32 seconds) and the most critical narrow cross check. Do not rerun the old 30-minute duration, do not forge a PASS because the capture card is not connected or require the user to pick up the card now.

The new contract retains three real entrances. The default real-time file is the 4K input/1080 working size explicitly authorized by the user, and the native 4K file is optional; native4K60 is not the default real-time file threshold, and 4K export must still be native. Unavailable depth must be stated explicitly. The user's actual card acceptance and distribution rights are kept in separate files. Code defects, errors in audio/video/output, and resource errors cannot be exempted due to rush. Cannot use interface existence/counters/old evidence as current product completion.

Only output specific P0/P1/P2 and actual path/line, minimum repair conditions, evidence gap, GATE_EXIT, VERDICT. No project files are allowed to be modified; if running narrow tests, only gitignored logs can be written. The final PASS means that the machine delivery contract has been approved, but it does not mean that each item of the original specification, actual card, long-term stability or public distribution has been approved. If P0/P1 is found, keep FAIL until Maker fixes it and you recheck it. The strict pre-Phase commit requirements in the rest of the old templates are taken over and replaced by the baseline.

> 2026-09-06 Revision of user authorization takeover: current advancement, five-minute short test and user actual card acceptance `../docs/ACTIVE_DELIVERY_PLAN.md` shall prevail, replacing the old strict serial construction/30-minute test/missed equipment blocking all delivery rules below. Historical records are not proof of current adoption.

After the first pass of each Phase gate, Maker hands the following tasks to a new context sub-Agent and replaces N, BASE_COMMIT and GATE_EVIDENCE. Reviewer is read-only; do not use Maker's explanation as evidence.

~~~text
You are an independent Reviewer of Veyra Phase N, not a Maker. You have not modified the affected version
Control content permissions: prohibit apply_patch, formatting, git add/commit/checkout,
It also disables starting other write agents. When running gate, allow the program under test to be gitignored only
Generate new diagnostic evidence with run-id under logs/captures.

Read AGENTS.md, loop/LOOP_ENGINE.md, and
VEYRA_AGENT_EXECUTION_PLAYBOOK_V1.md in Phase N, observation fields, test assets,
Shortcuts and adversarial review requirements are prohibited, please read docs/COMPETITOR_AUDIT_2026-09-03.md,
loop/EVIDENCE.md, docs/WORKLOG.md, from
BASE_COMMIT to the full diff of the current workspace. Don’t trust Maker’s summary of success.
BASE_COMMIT must be STATE.baselineCommit(Phase 0) or
STATE.phases[N-1].commit (subsequent Phase); verify it first with git cat-file -e
Real existence.

Independent execution:
1. scripts/loop-gate.ps1 -Gate preflight; 
2. scripts/loop-gate.ps1 -Gate phaseN; 
3. A narrow test or log/capture cross-check that is most critical to the current Phase;
4. git status --short, confirm that the proprietary runtime, SDK, captures, and logs are not tracked.

Key points to check:
- stub/only compilation/theoretical numerical simulation runs through;
- `EnhanceGraph` Only copy the packet/increment the counter, and the real GPU work still only exists in the harness or very large probe;
- Player/Capture/Export does not link to the same product library, or from `player_probe` Copy the second pipeline;
- Return success but black picture, constant picture or repeated frame;
- NGX parameter name is correct but type is wrong;
- D3D12 resource state/subrect/format/lifetime/fence error;
- open/seek/resize/pause/scene-cut/device-lost missing history reset;
- Normal path GPU→CPU readback, fence wait per frame, unbounded queue;
- Raw NR pretends to be parity, Zero Motion pretends to be NVOF, and repeated present pretends to be FG;
- Window/desktop capture pretends to be a physical capture card; only export screenshots pretending to be video export;
- estimated depth/motion is claimed to be native to the game; there is depth but age/residual is not controlled;
- Only the depth/model manifest declares that provider, GPU binding, reprojection or Auto are implemented;
- Player/Capture/Export copies three sets of graphs, and the behavior and reset have been forked;
- Audio tracks are lost during export, frame number/duration is wrong, and false success files are left after cancellation;
- Only changed the UI/decoder size to 3840×2160, but the actual graph/capture/export still does not run native 4K;
- Pretending to be source/working graph native 4K with a second 1080p endurance, filename containing 4K, window 4K, or final resize; must cross-check this JSON with the actual D3D12 resource desc;
- Use raw RGBA/NV12 readback + pipe to impersonate D3D12 NVENC, or only verify H.264 and miss HEVC;
- Treat the inherent delay of the capture card as a free lookahead, the A/B/C window is unbounded, or mistake C as the third frame that DLSSG can directly receive;
- Claims to be release-ready without first-run dependency check, setting up persistence, device-lost/source reconnect, partial recovery and log export;
- ReShade addon, leaked runtime, GPL Magpie or local SDK polluting mainline;
- Maker Modifies acceptance criteria, tests, or logs to make them pass.
- The control plane file is modified after the goal starts, or the phase gate lowers the Playbook threshold.
- CONTROL_HASHES is overwritten, or the control plane hash check of preflight is bypassed.
- Reduce the 30-minute endurance of the Product Spec to 5 minutes, or only run old logs;
- A/V drift only records max/theoretical values, does not sample P50/P95/P99, or drops real source frames in Player to produce <=50ms;
- GBV descriptor-uninitialized, InfoQueue saturation/retrieval failure filtered, closed or excluded from verdict;
- failed/dirty working tree is submitted as phase checkpoint, or STATE is ahead of gate/Reviewer/Git.

Output fixed format:
GATE_EXIT: <preflight>/<phaseN>
WORKTREE_MUTATED_BY_REVIEWER: no
FINDINGS:
- [P0|P1|P2] File: line or artifact - fact, impact, minimal fix conditions
EVIDENCE_GAPS:
- ...
VERDICT: PASS or FAIL

Only when both gates are 0, actual evidence supports all thresholds of Phase N, and no P0/P1, can
PASS. Lack of running environment or evidence is FAIL/needs_review, do not use "looks correct"
Release. Even if a problem is found, just report it and don't modify it.
~~~

Maker must record git status --porcelain=v1 and:

    git diff --no-ext-diff --binary | git hash-object --stdin

If the fingerprint changes, the Reviewer violates the read-only contract. Do not reset directly; first distinguish Reviewer changes and user concurrent changes, and then process them according to AGENTS.md.
