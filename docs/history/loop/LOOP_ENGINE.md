# Veyra Loop Engine v1.1

> 2026-09-06 Revision of user authorization takeover: current advancement, five-minute short test and user actual card acceptance `../docs/ACTIVE_DELIVERY_PLAN.md` shall prevail, replacing the old strict serial construction/30-minute test/missed equipment blocking all delivery rules below. Historical records are not proof of current adoption.

This document implements the Goal-based loop as the unattended execution protocol for the Veyra project. It is not a prompt to "continue working until it is completed", but a set of state machines that are recoverable, acceptable, and capable of shutting down.

The design is based on the Goal-based loop described by the Claude Code team: manually triggered, with "goal completion or maximum number of rounds" as the stop condition, using deterministic completion criteria and second Agent review to reduce self-release. Veyra builds on this by adding GPU/proprietary file security gating and disk recovery states.

## 1. Goal and Source

The goal is to complete Launch V1 (Phase 0 to Phase 7) defined in the Product Spec: the three closed loops of physical capture card, player, image/video export, 4K SDR, D3D12 NVENC, and product recovery/diagnosis are all completed. It’s not a minimal MVP. Quality requires evidence from the same source; comparisons must not be avoided, nor claims of "better" without evidence must be made.

Information priority:

1. Actual files, compilers, test results and run logs;
2. Security and licensing rules for the root directory AGENTS.md;
3. The loop and shutdown rules of this document;
4. Construction details of VEYRA_AGENT_EXECUTION_PLAYBOOK_V1.md;
5. Product boundaries for VEYRA_PRODUCT_SPEC_V1.md;
6. State confirmed by evidence in loop/STATE.json, loop/EVIDENCE.md, docs/WORKLOG.md.

When the documentation conflicts with the actual results, the actual results shall prevail, but the conflict must be recorded; secretly changing the acceptance criteria to make the results "pass" is not allowed.

## 2. Why use a single writer?

Veyra's D3D12 device, resource state, NGX parameters, history/reset, color transfer and playback clock are highly coupled. Multiple agents write the same checkout at the same time, and timing errors may remain if the merge is successful. therefore:

- The main Agent is the only Maker and is responsible for modifying the workspace.
- Reviewer only reads diff, code, log and access control results and does not modify files.
- Each Phase starts a new context Reviewer only once after the access control of this phase is passed.
- Do not create parallel write agents. To achieve parallelism in the future, independent Git worktrees must be used and task files must not overlap at all; V1 Loop is disabled by default.

## 3. Persistent files

Each Goal round must be read first:

- AGENTS.md
- loop/LOOP_ENGINE.md
- loop/STATE.json
- loop/BACKLOG.md
- loop/INBOX.md
- Last entry in docs/WORKLOG.md
- git status --short, git diff --stat, git log -5 --oneline (after Git initialization)

Responsibilities:

- loop/STATE.json: Machine-readable current position, failure count, and next action.
- loop/BACKLOG.md: Atomic tasks sorted by dependencies, not a random wish list.
- loop/JOURNAL.md: Write the hypothesis first in each round, and write the actual results after the round.
- loop/EVIDENCE.md: Evidence index through gates; large logs are not copied.
- loop/INBOX.md: Only real blocking that requires new authorization from the user or external conditions.
- docs/WORKLOG.md: Handover-oriented stage recording.
- loop/STOP: User emergency stop switch. Save state and exit immediately if present; Agent must not delete itself.

STATE.json is not a substitute for facts. If it conflicts with Git, files or logs, execute RECONCILE first, correct the status and then work again.
STATE.phases must always hold the full ledger from 0 to 7. Only neighbors are unlocked when entering the next Phase; gateEvidence, reviewEvidence, and commit must not be filled with speculative values.

### 3.1 Revocation agreement that has passed the stage

If subsequent review proves that the old gate is inconsistent with the current Product Spec, the stage status must be revoked and cannot be continued on the grounds that "there is already a checkpoint":

1. Keep old commits, logs, and EVIDENCE to indicate which components they only prove; prohibit rewriting history;
2. Change earliest affected stage to current `in_progress`, its gate/review/commit field is cleared;
3. `lastGoodCommit` Return to the content checkpoint of the previous valid stage;
4. All subsequent stages are changed to `locked`, but the subsequent unsubmitted code is retained as a takeover asset and will not be reset;
5. Write the specific false pass conditions and new fail-closed conditions of the old gate in BACKLOG;
6. Let the new gate fail on the current defects first, and then repair and implement it;
7. Only after both the new gate and the independent reviewer have passed, can the writing be rewritten. `passed`. 

2026-09-06 Phase 5 has been reopened according to this agreement: the old gate accepts manifest-only depth, the second 1080p endurance pretends to be 4K location evidence, and EnhanceGraph only counts. Phases 0–4 remain active, Phase 6 experimental code remains but status is locked.

## 4. Permissions and Prohibitions

Allowed when unattended:

- Read, edit, build and run this project;
- Initialize the local Git repository and create a small local checkpoint commit;
- Obtain dependencies from the official or upstream projects specified by the Playbook and put them into the ignored local directory;
- Run tests, GPU capture, and diagnostics in native RTX/NVIDIA environments;
- Start a read-only Reviewer;
- Choose the minimum implementation solution within the existing interface and acceptance definitions.

Prohibited when unattended:

- push, create remote warehouse/PR, publish, upload artifacts, sign or make installation packages containing proprietary files;
- Install/downgrade graphics card driver, turn off security mechanism, modify system-level DLL search path;
- When searching for or downloading other "stealth versions" to run, modify/resign nvngx_dlssnr.dll;
- Load, inject, link, rename or distribute renodx-dlss5-1.addon64;
- Copy the Magpie GPL source code into the closed source mainline;
- git reset --hard, force checkout, clean up user changes or other destructive Git operations;
- Lowering thresholds, removing failing tests, faking logs, or stubbing implementations to gain access;
- Make decisions for users on their own regarding licenses, missing SDKs, needing an account to accept terms, etc.

After Goal is started, the following is a read-only control surface, and neither Maker nor Reviewer may modify it:

- AGENTS.md
- README.md
- .gitignore
- loop/LOOP_ENGINE.md
- loop/GOAL_PROMPT.md
- loop/REVIEW_PROMPT.md
- loop/CONTROL_HASHES.json
- scripts/loop-gate.ps1
- scripts/gates/README.md
- VEYRA_AGENT_EXECUTION_PLAYBOOK_V1.md
- VEYRA_PRODUCT_SPEC_V1.md

Write INBOX when a control plane flaw is discovered and continue other security tasks. You cannot "fix the rules" on your own. Allow creation and modification of scripts/gates/phase0.ps1 through phase7.ps1; they belong to the product validation code being reviewed and not to the control plane.

preflight will verify the control plane content according to loop/CONTROL_HASHES.json. Any hash drift is fail closed; the warning must not be eliminated by rewriting the manifest or underlying gate.

BACKLOG only allows updating status and adding atomic subtasks that do not lower the original threshold; deleting or rewriting acceptance items is prohibited. STATE, JOURNAL, EVIDENCE, INBOX, and WORKLOG are running states and can be updated by protocol.

## 5. State machine

    BOOT
      |
      v
    RECONCILE -> SELECT -> SPECIFY -> IMPLEMENT -> FAST_VERIFY
                     ^                         |          |
                     |                         |          v
                     |                         +------ REPAIR
                     |                                    |
                     |                                    v
                     +---- CHECKPOINT <- REVIEW <- PHASE_GATE
                              |
                              +---- next microtask / next phase

Exception branch:

- STOP File exists: PAUSED.
- 3 different scenarios failed for the same failure fingerprint: ESCALATE.
- No new verifiable evidence added for 5 consecutive rounds: ESCALATE.
- User authorization/license/hardware is the only one remaining blocked: BLOCKED.
- Not completed after 120 complete cycles: NEEDS_HANDOFF, leaving a state that can be continued directly.
- The definition of completion for all Phases 0 to 7 actually holds: COMPLETE.

## 6. Fixed protocol for each round

### BOOT / RECONCILE

1. If loop/STOP exists, update STATE.status to paused, record the reason and exit.
2. Read the files listed in Section 3.
3. run:

       powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate preflight

4. Correct STATE against disk, Git, and last log. Do not restart from the beginning after a crash; first confirm whether the last patch exists and whether the command is actually completed.
5. If preflight fails due to binary identity, tracking proprietary file, or STOP, do not enter IMPLEMENT.

Fixed order when first initializing Git:

1. First confirm that preflight is 0;
2. git init -b main; 
3. If this repository does not have user.name/email, only set the repository-local identity Veyra Goal Agent / veyra-agent@local.invalid, and do not change the global config;
4. Use git check-ignore -v to confirm the two root directory binaries, runtime_local, third_party_local, reference_local, captures, and logs respectively;
5. Explicitly add only control planes, status documents, and existing solutions, and check that there are no proprietary files in git diff --cached --name-only;
6. Create chore: establish Veyra baseline, record the real hash as STATE.baselineCommit;
7. Create and switch to agent/veyra-v1-loop, and then commit the STATE pointer using a separate loop: record baseline commit.

If Git already exists, it does not re-init and does not change the branch history. It first identifies the current branch and the changes that the user has not committed.

### SELECT

Select only the first unfinished, pre-satisfied, and non-blocking atomic task of the current Phase in loop/BACKLOG.md. A cycle can only have one main task, and it is expected that the loop can be closed in one small patch and one verification. If the earlier task is explicitly marked as BLOCKED due to user EULA/external hardware, you can continue the independent TODO of the same Phase, but the final gate cannot bypass the blocking.

Selection order:

1. Fix deterministic failure of current gate;
2. Replenish tests/diagnostics that expose current risks;
3. Implement the next dependency of the current Phase;
4. Clean up the problems caused by this round and blocking the gate.

It is forbidden to "do UI by the way", "refactor by the way" or "build all the subsequent interfaces first".

### SPECIFY

Before changing the code, first add the beginning of this cycle in loop/JOURNAL.md and write at least:

- cycle number and current Phase;
- sole task;
- falsifiable hypothesis;
- Anticipated modification of files;
- Quick check command;
- What evidence will be added after passing?

If you cannot write a definite verification method, the task is not small enough, so continue to split it.

### IMPLEMENT

- Modify the minimum range.
- New behaviors are added first if they fail automatically or testable probes.
- Keep error codes, HRESULT, NGX result, resource format/size, and GPU timing recordable.
- Does not overwrite users or unconfirmed modifications from the previous round.

### FAST_VERIFY

Run the narrowest check first, then run the current Phase gate. All commands and exit codes are written to JOURNAL. Just compiling does not mean that it runs successfully.

Unified entrance at the current stage:

       powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate phaseN

phaseN must be replaced by phase0 to phase7. scripts/gates/phaseN.ps1 must be created by the corresponding Phase, and check the actual acceptance results of the Phase in the Playbook. The lack of a gate script itself is a failure and cannot be manually orally released.

All phase gates must comply with scripts/gates/README.md: do not modify the source code, control surface or STATE, fail closed, actually run the test and parse the quantified results. Gate can trigger the program under test to generate new evidence with run-id under ignored logs/captures, but it cannot forge, rewrite or modify the results by itself, nor can it only grep PASS in old logs.

When the narrow test passes and this round generates real evidence of progress, a local small commit can be created with the message format phase-N work: <atomic outcome>. Only explicit stage files of this round are listed again before submission; failure status, compiled products, runtime and captures are not submitted. This commit is not Phase passed and cannot be written to lastGoodCommit.

### REPAIR

Generate stable fingerprint on failure:

    phase | command | exit/result code | first actionable error

For the same fingerprint:

1. The first time: locate the most likely local cause and make minimal repairs;
2. The second time: collecting additional diagnostics to test another hypothesis;
3. The third time: Change the implementation path or reduce the recurrence;
4. Still fails: stop repeating, write to INBOX/STATE, and only transfer tasks that do not depend on the blocking in the current Phase; if there are no independent tasks, BLOCKED.

"Rerunning the same command without new information" does not count as a different attempt and increases noProgressCycles.
failureLedger must accumulate attempts, assumptions, commands and results according to fingerprint; switch to other errors and then come back, the number cannot be cleared. lastFailureFingerprint just quickly restores the pointer.

### PHASE_GATE

The current Phase can be marked as passed only if all of the following are true:

- The current phaseN gate exit code is 0;
- gate output and key logs registered to EVIDENCE;
- Real execution of the run matrix required by Debug/Release or Playbook;
- Git does not track proprietary runtimes, local SDKs, captures, or large logs;
- No known P0/P1 defects;
- WORKLOG has the actual command, results, failures, and next steps written.

Additionally, the gate must verify that "the product library performed the work" and cannot just verify that a similar link exists within the harness. For 4K, source/working/output extent must be proven from this resource descriptor/JSON; cannot be inferred from filename, window size, or second 1080p run. Relying on the manifest only proves identity and cannot meet the provider/image quality implementation threshold alone.

### REVIEW

After the stage gate passes for the first time, a new context Reviewer is started, and the task must be explicitly "read-only, not modify the workspace". Reviewer wants:

1. Read AGENTS, this cycle, current Phase definition and git diff in full;
2. Independently rerun phaseN gate;
3. Review item by item against the Definition of Done of the Product Spec and the current phase of the Playbook;
4. Find false completions, error types, resource status, history resets, licenses, and evidence gaps;
5. Only output P0/P1/P2 findings, evidence and conclusions.

Maker must repair P0/P1 and rerun gate and Reviewer. P2 can only enter BACKLOG if it does not affect the current gate/subsequent correctness. If the platform does not have available sub-Agent capabilities, it cannot claim to have "passed independent review"; the status is changed to needs_review instead of automatically entering the next Phase.

### CHECKPOINT

After Reviewer passes:

1. Update BACKLOG, EVIDENCE, JOURNAL and WORKLOG, and set the status of this stage in STATE to review_passed, and the commit field is temporarily null;
2. Check git diff --check, staged names and git status;
3. Create a local checkpoint commit of verified content, message format:

       phase-N: <verified outcome>

4. Read git rev-parse HEAD immediately; write this real hash to STATE.lastGoodCommit and STATE.phases[N].commit, and set the status of this phase to passed, and the next adjacent Phase will be unlocked;
5. Create a second state-only commit with loop: record phase N checkpoint. lastGoodCommit points to the previous "verified content commit", so there is no impossible self-referencing that would have the file refer to its own commit hash;
6. Automatically enter the next phase without waiting for the user to confirm step by step.

No push or merge to any remote end.

At the end of each cycle (regardless of success or failure), cycle.completed is only increased once, and currentTask, nextAction, and updatedAt are updated; if there is new evidence, noProgressCycles is cleared, otherwise it is incremented by 1. First verify that STATE can be read by ConvertFrom-Json before ending this round.

## 7. Stage access control summary

The specific parameters, commands and thresholds are subject to the Product Spec and Playbook. Only exit conditions that cannot be omitted are defined below.

| Phase | results that must be proven |
|---|---|
| 0 | Correct toolchain and D3D12 device; 4-slot fence ring; native GPU/driver; two file identities; DLSSNR required exports; Debug/Release probe live running |
| 1 | RGBA8 Proxy directly enters Feature 18; Create is successful; Continuous 300/300 Evaluate is successful; Raw output is not black, non-constant, and changes with parameters/inputs; resource and timing logs are complete |
| 2 | Original→Parity Encode→Feature18→Parity Decode; CPU/GPU shader comparison is within Playbook tolerance; identity/bypass, color scale/transfer/range are correct |
| 3 | FFmpeg shares D3D12VA decoding of D3D12 device; no normal path CPU pixel readback; seek/reset; 30 minute playback and bounded queue |
| 4 | DLSS SR access; correct render/output subrect and reset; bypass when SR is turned off; no NR pretending to be SR |
| 5 | Unified graph, true SR→NR, scene/cadence, NVOF motion/confidence, optional DAV2 depth/Auto fallback, 1080p/4K quality matrix and 30 minutes endurance |
| 6 | DLSSG 2X true generated frames; A/B and A/B/C modes; generated non-repeated/non-blended; 4K PTS/cadence/reset; D3D12 present, WASAPI, delay and queue |
| 7 | 4K Player, true 4K60 Capture, Image Export, D3D12 NVENC 4K H.264/HEVC Export and product UI/recovery all passed end-to-end; audio, subtitles, cancellation, memory/video memory, license evidence complete |

HDR, 3X/4X, VFR native exports, or vendor-proprietary capture SDKs may not be used to delay V1; nor may 4K, capture, Depth Anything/Clear Auto fallback, D3D12 NVENC, or exports be removed from V1.

## 8. Advance evidence and anti-fraud rules

One of the following is considered "progress in this round":

- Added new automatic check from fail to pass;
- The failure items of the current gate are reduced;
- Get new actionable error codes/logs that rule out an explicit hypothesis;
- Complete an atomic task that is buildable, runnable, and covered by tests;
- Phase Reviewer closes a P0/P1.

Lines of code, interface stubs, TODOs, compilation only, theoretical FPS, returning 0 but black images do not count as progress.

Logs and captures are saved in ignored directories; EVIDENCE only writes relative paths, commands, hashes/summaries, exit codes, and conclusions. Artifacts that do not exist must not be registered.

## 9. Blocking and strict order

When encountering a blockage, first determine whether it will affect all subsequent work.

- NVOF SDK/account terms are not available: Mark the corresponding backlog item as BLOCKED and complete the interfaces, graph, scene/cadence, depth manifest and synthetic tests that do not rely on the SDK in the current Phase; Phase 6/7 must not be started if the Phase 5 gate fails.
- DLSSNR hash does not match, signature is invalid, required export is missing: safe shutdown, no DLL replacement.
- The current GPU/driver does not meet the requirements for actual operation: only pure CPU/configuration/diagnosis work in the current Phase will continue, and the GPU gate remains unpassed; subsequent Phases must not be marked as started in advance.
- Require users to accept a license, provide credentials, publish publicly, or perform system-level changes: write to INBOX, no unauthorized consent.

A goal is marked blocked only if the same blockage exists for three consecutive Goal rounds and there is no safe independent work to do.

## 10. The only condition for COMPLETE

A Goal can only be ended if the following conditions are met at the same time:

1. Phases 0 to 7 are passed in both BACKLOG and STATE;
2. Each stage has phase gate exit 0 evidence and Reviewer passing conclusion;
3. Each item in Product Spec Section 14 and Playbook Phases 5–7 has real logs, counters, capture, presentation and export evidence;
4. No unresolved P0/P1;
5. Proprietary files and local SDKs are not tracked or packaged by Git;
6. Final Debug/Release build and end-to-end running real execution;
7. STATE, EVIDENCE, and WORKLOG are consistent with Git; baselineCommit/lastGoodCommit/each Phase commit actually exists and is the ancestor of the current HEAD;
8. Only P2/future extensions that do not affect the V1 definition are allowed to be listed.

Reaching the cycle limit, approaching budget exhaustion, finishing the documentation, or being "theoretically possible" are not COMPLETE.

## 11. Manual takeover

When users come back, they only need to see:

1. status, phase, nextAction of loop/STATE.json;
2. Is there any authorization problem with loop/INBOX.md?
3. The last gate of loop/EVIDENCE.md;
4. The final stage log in docs/WORKLOG.md.

To stop immediately, create loop/STOP in the project root directory. Deleted by the user before continuing; Agent does not have deletion permission.
