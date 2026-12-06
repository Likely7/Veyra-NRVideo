# GPU and VFG default value adjustment (2026-11-13)

The user explicitly requested that the default GPU priority be changed to "High" and VFG automatic regulation be turned off by default. Directly in the work tree of integrated main `E:/项目/Veyra/worktrees/main-claude-anr-20261113` Modified, starting point 325f300, checkpoint checkpoint/pre-gpu-vfg-defaults-20261113.

- The initial value of the GPU status, the actual request when no preference is set, and the settings page options and prompts are unified to High. The explicitly saved Normal/High/Realtime is still read according to the original value; the two "uncapped" caps maintain Realtime, and the manual Realtime is not forced to High. It only adjusts Veyra's own GPU process priority and does not change the global settings of the system/driver.
- EnhancementSettings and EnhanceGraphDesc's vfgAutoRegulate are both changed to false. Global VFG switches that have been explicitly saved are still read and are not overwritten to false at startup. List/node bindings inherit the same switch.
- The prompts are synchronized with the trilingual translation. There are no changes to the frame generation algorithm, scheduling logic, or operational components.

Reusing the independent mainline build, the 4-target build passed in 235.0 seconds:

```powershell
py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task codex-gpu-vfg-defaults-20261113 --root E:/项目/Veyra/worktrees/main-claude-anr-20261113 --build-dir E:/项目/Veyra/build/codex-main-claude-anr-20261113 --reconfigure --label 2.1.5-main-integration-test --jobs 2 veyra_qml_ui veyra_vfg_settings_tests veyra_repair_contract_tests veyra_preset_library_tests
```

VFG setting 683, contract 308, preset 629 passed; i18n2797 items, three languages missing 0/placeholder errors 0. Three groups of real application private configuration tests passed:

| Condition | Settings page vs actual GPU request/readback | VFG automatic regulation |
| --- | --- | --- |
| Brand new configuration, VFG2X live broadcast | high, requested=4 actual=4 state=Applied | false |
| Manually save normal + open, exit and restart live broadcast | normal, 2/2/Applied | true reserved |
| Saved real-time + open, live broadcast | realtime, 5/5/Applied | true reserved |

In the first round of testing, the file was opened directly from the settings page, and "video host has no valid client rectangle" appeared in the log. Although subsequent playback and default value checks were successful, the strict error threshold was not passed. Keep UI-first-from-settings.json and the original log; adjust the test process to first cut the professional page and other layouts, and then open the file. There are no ERRORs in the three groups. Do not ignore errors or treat exit0 as passed; the window geometry logic is not modified in this round.

The new EXE has updated the current main test entry `E:/项目/Veyra/tests/codex-main-claude-anr-20261113/Start main integration test.cmd`, the original c343e428 mainline EXE is left independently in archives/codex-gpu-vfg-defaults-20261113 for traceability, and the entire run package is not copied. The actual user configuration and the old Claude/ANR working tree have not been changed, and the QML probe has been restored. Without redoing the window on-screen performance comparison of high-end VFG, we cannot claim that the problem has been cured. Not push/Release/shutdown.

See the new program identity and current main submission. `E:/项目/Veyra/reports/codex-gpu-vfg-defaults-20261113/FINAL.json`. The label is still 2.1.5-main-integration-test, which is not a new public release.
