# NR intra-group mesh/list revision

The user cancels the layout of the independent mesh regulator and requests to place it directly in the manual areas of "Enhancement Variation" and "Screen Control" to complete the nine controls. Continue this time `codex/nr-web-editor-20261105`, starting point 684d906, archive `checkpoint/nr-web-before-inline-20261105`; Not compatible with main/push/release.

- Cancel independent panels, global switches, and entire sets of grayed out copies; version, model, resolution, and other controls return to their original positions.
- Each of the two groups has an independent "adjustment mode: mesh/list", shares the original parameters, and switches without copying or clearing.
- Enhanced four axes of change, the total change intensity is always a slider; manual control of nine axes, hue, chroma, neutral, primary color, brightness, shadow, highlight, local compression, and temporal stability are all included.
- The network and the list share the same set of parameter specifications to prevent the six-axis and nine-axis lists from bifurcating again. Automatic control only retains the original automatic intensity; manual mode and value are retained.
- The new preference nrResidualView/nrCorrectionView takes list or web; the old nrWebEditor is only used to migrate existing view selections when no new preference is selected, and there is no longer a global takeover behavior.
- Delete the two old packages of NrParameterEditor/NrWebControls, restore a copy of NrLayerEditor, and retain the verified NrWebPad gestures. Removed bridge fields added only for old automatic six-axis displays; no changes to the enhancement algorithm, parameter storage, or export protocol.

It was found that the user is still running the old test instance PID23760, so the new program, test configuration and logs are placed separately. `tests/logs/tmp/codex-nr-inline-editor-20261105`,Report `reports/nr-inline-editor-20261105`, do not change old programs/user configurations, and do not stop old instances.

The acceptance includes two sets of independent switching, nine-item value-by-value writing and switching back, automatic/manual retention, total residual amount, nine-axis label and input, late gesture blocking, two modes and AMD constraints, complete QtQuick/translation/save and restore, actual main program and screenshots. Build concurrency 2, ≤300 seconds per test.

## Implementation and acceptance results

`NrLayerEditor.qml`Restore a single complete editor, with residualSpecs/correctionSpecs for list and network sharing respectively; the order of the nine-item list is consistent with the original manual list. The old two packaging files and the qmldir entry are deleted; the manual adjustment method or network is not displayed in automatic mode, and the old read-only six-axis map is no longer constructed. The hidden list and the late input of the network are blocked, and the switching method only affects the display.

Build command:`python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-nr-inline-editor-20261105 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --label 2.1.2-nr-inline-test --reconfigure --jobs 2 --option VEYRA_RDNA3_NETWORK_SOURCE_DIR=E:/项目/Veyra/deps/amd-rdna3-nr-20261029/prepared veyra_qml_ui veyra_qml_quick_tests veyra_ui_contract_tests veyra_ui_i18n_tests veyra_nr_model_settings_tests`, passed in 73.9 seconds. Incremental confirmation of source code identity after final submission.

- Software draws complete QtQuick: **170/0/0**, 38.98 seconds; group editor 11/0/0, GPU draws Pad13/0/0. Contains 240/280/330/500 logical pixel boundaries and non-overlapping of all nine-axis labels, item-by-item selection and writing, switching back to all nine lists, independence of two groups, mode sharing, migration of old preferences, AMD and missing component presets, etc.
- UI contract, i18n, NR model/size/save tests all passed; catalog 2739 items, traditional Chinese/English/Japanese missing translation and placeholder issues 0.
- The real program passed 23 items: two preference validity and illegal value rejection, no independent block/gray copy, each nine-axis parameter read back the actual bridge and list value one by one, automatic/manual value and view retention, total magnification and external size parameters, two actual screenshots; two sets of preferences and original parameters were restored after restarting. Both processes exited with 0, no engine or QML errors.
- Viewed actual full panel screenshot `tests/codex-nr-inline-editor-20261105/nr-web-ui.png`. A single group of PNGs retains a transparent background, and the overall screenshot reflects the actual dark background; no redrawing or falsification of the interface is required.

This round only performs control and layout regression. The real program uses unenhanced private file input to avoid competing with old user instances for NR load; it does not claim new inference performance, AMD real cards or physical delay verification. Normal playback/capture/export algorithm and format have not been changed. Neither the old test instance nor the manual configuration is written or stopped.

Manual entrance `tests/codex-nr-inline-editor-20261105/Start NR group adjustment test.cmd`, use a separate snapshot of the old test setup (if the old setup exists), and save the new two sets of adjustments. Only the UI/link configuration whitelist is migrated, credentials are not copied; automatic recovery and warm-up shutdown are enabled, and the input is actively selected by the user. See full receipt `reports/nr-inline-editor-20261105/FINAL.json`. Not merged with main, not pushed/released.
