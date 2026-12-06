# frame generation option copy and color (2026-11-13)

The user explicitly requested that VFG be added with 👑, gold and "top frame generation quality" after the name, and ANR be red and marked with "extremely poor quality". These two items are user-specified interface evaluation copywriting. There is no new image quality comparison conclusion in this round.

## accomplish

- `FrameGeneration.cpp`The same options source supplies both lists and nodes:`NVIDIA VFG 👑 (top frame generation quality) · RTX 30 (experimental) / 40 / 50`and`ANR FG (extremely poor quality) · Local experiment`, retaining hardware and experimental descriptions, original backend ID, capability limitations, and selection order.
- The VFG option adds the gold style flag, and ANR reuses danger. VMenu and VSelect use the existing Theme.warn gold #F5C84B and Theme.err red #FF5D5D; the menu is consistent with the selected item after being collapsed. The remaining options keep their original colors, and long copy uses menu line wrapping and selected item omission/prompt.
- Synchronized Traditional Chinese, English, and Japanese translations; no modifications to processing diagrams, frame generation algorithms, runtime libraries, or save formats.

## This verification

The source code is still `E:/项目/Veyra/worktrees/main-claude-anr-20261113` The local main, starting point is ccbf9d5. Reuse build/codex-main-claude-anr-20261113.

```powershell
py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task codex-fg-quality-labels-20261113 --root E:/项目/Veyra/worktrees/main-claude-anr-20261113 --build-dir E:/项目/Veyra/build/codex-main-claude-anr-20261113 --label 2.1.5-main-integration-test --jobs 2 veyra_qml_ui veyra_ui_contract_tests
py -3.11 -X utf8 -B -I scripts/i18n/extract.py --check
py -3.11 -X utf8 -B -I E:/项目/Veyra/reports/codex-fg-quality-labels-20261113/stage.py
py -3.11 -X utf8 -B -I E:/项目/Veyra/reports/codex-fg-quality-labels-20261113/verify.py
```

Both target builds passed in 12.2 seconds; the UI contract passed with 384 layouts/four DPI original checks. QtQuick198 passed, 0 failed, 1 skipped: The old spring raster test required an explicit output directory, which was not set this time; the screenshots of the real product in this round were saved and visually inspected. 2797 translations, 0 missing/placeholder issues in three languages. Real software rendering interface: List VFG golden menu/selected items, list ANR red, node ANR red menu/selected items, node VFG golden all passed; 6 backends are complete, RX9000 restrictions are retained, menu text is not cropped, and 👑 is displayed normally. The screenshot reports are the same as task/list-menu.png and node-menu.png, but the product has no ERROR; the test probe has been removed, and the 104 QML module files (including 86.qml) are consistent with the source code.

## Local programs and entrances

The user's old main test instance PID12588 is running, and it is not stopped or overwritten this round. The new program is placed separately `E:/项目/Veyra/tests/codex-fg-quality-labels-20261113/app`; EXE SHA256 `3b5d20a35f28e73a0fcbc2a82720590e3995f25f0da07e6c4e74c0c6fb5dad0d`. 397 immutable resources/running components are hard-linked, and QML/i18n/variable small files are privately copied; the entire project is not copied, and the bytes of the original running components are not changed.

Original `tests/codex-main-claude-anr-20261113/Start main integration test.cmd` It has been changed to start a new app, the original manual-profile and environment isolation path are maintained, and its settings are not written; the original launcher bytes are stored in reports and the same task/main-launcher-before.cmd. Also available `tests/codex-fg-quality-labels-20261113/Start frame generation quality label test.cmd` Using a new private configuration, it has been started and exited in 2500ms, with no ERROR. The currently running window is still the old version, and the new copy will be displayed after reopening from the entrance.

All new logs/reports/temporary files/configurations are located in E:/项目/Veyra's codex-fg-quality-labels-20261113 task directory; the final result is FINAL.json. The delivered stage private files total 43,495,978 bytes, and large running components are not repeatedly copied; the current build, delivery and necessary evidence are retained. There is no retesting of algorithm performance or real card latency, and this round of UI inspection is not used as quality rating evidence; there is no push, release, outgoing message or shutdown.
