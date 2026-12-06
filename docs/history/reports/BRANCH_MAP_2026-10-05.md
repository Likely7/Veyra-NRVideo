# Branch review 2026-10-05 / 2.0.4

The statistics are relative to main de18fc4 before integration; the first column is main's unique commit, and the latter column is branch's unique commit. The user's other working trees are retained and branches are not deleted.

| branch | Unique to main/exclusive to branch | deal with |
|---|---:|---|
| claude/field-fixes-20261005 | 2/0 | Already in the main history, keep the branch |
| claude/rtss-compat-20261003 | 150/2 | Only the 218c983/460aea9 historical performance plan; it has been covered by the PERF final account book and will not be rolled back to the new version of the document. |
| claude/ui-fixes-20261005 | 0/2 | Two NR submissions 9eb3b1c/33d6685 were included; another 18 unsubmitted UI files have been archived and transplanted |
| codex/avermedia-51-switch-20260917 | 437/1 | Historical archiving/diagnosis/withdrawal of experiments, non-current product fixes, not included |
| codex/beta-latency-ab-20260918 | 393/1 | Historical archiving/diagnosis/withdrawal of experiments, non-current product fixes, not included |
| codex/capture-xbox-field-20261005 | 0/3 | Both NR submissions and Xbox recovery 81b755b are included |
| codex/export-page-20261002 | 205/0 | Already in the main history, keep the branch |
| codex/field-2.0.1-20261002 | 151/0 | Already in the main history, keep the branch |
| codex/field-issues-20260930 | 207/0 | Already in the main history, keep the branch |
| codex/field-upgrade-20261003 | 142/0 | Already in the main history, keep the branch |
| codex/github-source-archive | 791/2 | Historical archiving/diagnosis/withdrawal of experiments, non-current product fixes, not included |
| codex/minimal-edge-hdr-review-20261004 | 133/0 | Already in the main history, keep the branch |
| codex/nr-strength-protection-20261005 | 0/2 | The two NR submissions 9eb3b1c/33d6685 are all included |
| codex/obs-resize-20261002 | 158/0 | It is already in the main history; the remaining patches of the OBS working tree have been covered by the newer implementation of main and will not be transplanted again. |
| codex/perf-nr-20261004 | 3/0 | Already in the main history, keep the branch |
| codex/playback-smoothness-20261004 | 120/0 | Already in the main history, keep the branch |
| codex/player-startup-speed-20261003 | 148/0 | Already in the main history, keep the branch |
| codex/release-2.0.0-20261002 | 155/0 | Already in the main history, keep the branch |
| codex/release-2.0.2-20261003 | 145/0 | Already in the main history, keep the branch |
| codex/release-2.0.3-20261004 | 125/0 | Already in the main history, keep the branch |
| codex/release-2.0.4-20261005 | 0/3 | This round of integration branch; including capture/Xbox+NR, copying Claude UI original bytes |
| codex/rtss-restart-loop-20261004 | 123/0 | Already in the main history, keep the branch |
| codex/runtime-size-20261004 | 131/0 | Already in the main history, keep the branch |
| codex/smooth-motion-experiment | 591/1 | Historical archiving/diagnosis/withdrawal of experiments, non-current product fixes, not included |
| codex/ui-overlay-release-20261002 | 158/0 | Already in the main history, keep the branch |
| codex/ui-qml-migration-20260925 | 209/0 | Already in the main history, keep the branch |
| codex/vfg-integration-20261003 | 134/0 | Already in the main history, keep the branch |
| codex/vfg-research-20261003 | 141/0 | Already in the main history, keep the branch |
| main | 0/0 | de18fc4 starting point; merge target of this round |

Claude's latest user authorization and completion message comes from local session d79d2036-17a9-402a-8925-f9b9e0335fb2 (2026-10-05 21:50–22:19 Asia/Taipei); UI source HEAD33d6685, 18 unsubmitted files. The original workspace has not been modified, and its patches, file ZIPs and SHAs are archived in this round.

Old OBS compatibility has been implemented in main's apps/veyra-qml/main.cpp, bridge and SettingsPage, and RTSS restart strategy has been further added. Keep its uncommitted files for history and do not overwrite modern versions. Other exclusions include AverMedia's incomplete diagnostics, the 1.4.2beta latency probe, the original source code archive, and the later withdrawn forced mutual exclusion Smooth Motion experiment. HDR/Dolby PR13/14 remains on hold.
