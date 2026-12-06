# Remove duplicate frames and streamline entry

Users requested that "Content Rhythm" be renamed "Remove Duplicate Frames", and the options only retained 60→30 and automatic removal. Baseline 288772b, branch codex/dedup-mode-simplify-20261111, contains previously unbuilt software modifications.

- Lists and nodes share the same control, and the independent switches remain off by default; only two items are retained in the drop-down.
- Keep the existing stored values 0 (off), 1 (automatic), 5 (60→30) without renumbering. The old 2/3/4 files are normalized to automatic when the interface settings and the old default are applied; illegal values are still rejected.
- Synchronizes preset summaries, status text, and multiple languages without adjusting the actual deduplication/frame generation scheduling algorithm.
- Performing regressions for bindings, switches, mode switching, and old preset apps for both options; app building and packaging continues to be suspended.

Evidence E:/项目/Veyra/{reports,logs,tmp,tests}/codex-dedup-modes-20261111.

## Implementation and verification

- `DedupModeRow.qml` Commonly used for lists/nodes; label "Remove Duplicate Frames", drop down to "60→30" "Automatically Remove". The switch is turned off by default, and the pull-down is disabled when it is turned off; the current interface will remember the mode before it was turned off. Read the current value and search by ID, and do not treat the persistent ID 5 as a two-item array subscript.
- Don't change `contentRate` Preference keys, enum storage numbers, and worker ABI. Old preference 2/3/4 moved to 1; old preset keeps original file unchanged, switches to automatic when applied, new saved selection uses current number. 0 keeps it off, 5 keeps it fixed every other frame. Illegal 99 etc. are still rejected.
- The interface pending settings, submission, default application, summary and status are unified and normalized. There are no modifications to the capture, deduplication comparison, frame timestamp, or frame generation scheduling algorithms.
- Qt 6.8.3 Off-screen software returns 7/0/0, no QWARN: two options, not automatically enabled by default, synchronization of two controls, sparse ID No. 5, external value update, switch recovery mode, old value display and 240px wide layout.
- Compile the preset test tools separately and execute `--dedup-migration`: 251 passes, including actual old file save/reread/apply/no overwrite, illegal ID rejection, all 32 preset content combinations and optical flow option combinations. Only generate test tools, do not build applications; reuse existing unmodified veyra_base.lib.
- MSVC `/Zs` 8 translation units passed; the test tool actually compiled 3 additional units and linked them to run. There are no syntax errors in the QML check, but static warnings such as dynamic context still exist; there are 2797 multi-language items, three missing languages, and placeholder errors all 0.
- The actual application and GPU screen are not running, main, pushed or released. The user then explicitly cancels the shutdown. It has been checked that there is no pending system shutdown or shutdown auxiliary process for this task, and no shutdown will be performed.
