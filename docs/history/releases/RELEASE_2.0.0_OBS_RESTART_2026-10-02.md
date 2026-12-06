# 2.0.0 OBS switch, restart confirmation and local package

2026-10-02 User confirms previous OBS candidate is valid, asks to add yes/no restart confirmation, save settings and build new 2.0.0 package. Currently, the verified OBS five-file UI changes and this branch icon are integrated in codex/release-2.0.0-20261002; the main and OBS branches remain unchanged, and no commit/merge/push/public release is available.

The immutable baseline of the independent guard remains the same; only the four allowlists of bridge header/source, SettingsPage and translation table that are explicitly authorized this time are added. No engine/runtime/shader/CMake changes.

After the switch calls setPreference and successfully saves it, VConfirm will pop up only when the selected value is different from the current mode; otherwise, the pop-up window will be closed and the settings will not be rolled back. If restartApplication is called, if it is being exported, it will prompt waiting. In other cases, the location will be remembered and the event loop will exit. After the UI/engine/QApplication object of runApplication is destroyed, the outer main uses QProcess::startDetached to start the same EXE. Keep --data-dir, return to the settings page, and do not inherit the single --obs-game-capture or automatic opening/testing parameters; a local error box will be displayed if startup fails. No claims of automatic resumption of streaming.

Build: release-2.0.0-build.py build-obs-restart-v2.log veyra_qml_ui veyra_ui_i18n_tests successful. The first time git apply conflicted due to the insertion of icons at the same position (in the inspection phase, it was not applied), then the icons were retained one by one and OBS changes were integrated; build-obs-restart.log only shows the old icon status without incremental construction and is not regarded as repair acceptance.

The test script obs-restart-test.py temporarily adds QML Timer to the isolated copy of baseline-app, calls the real switch signal and yes/no button signal, and checks the persistence and active status after restart. It is not a mouse click test. The first version of the search was entered from Window instead of contentItem, and the switch was not found; the fixture was corrected, but the product was not changed. Failure evidence obs-restart reserved; fixed obs-restart-v2.

Product unification E:/项目/Veyra: build/tests/logs/tmp/archives/release-2.0.0-20261002; new package releases/2.0.0-obs-20261002. Old packages, tester candidates, and user configurations are retained. The final acceptance result will be provided separately.


Final settings return: no / enable / disable of obs-restart-v3 are all passed, the saved values are true/true/false respectively, the parent process exits at 0, and the child process completes the corresponding backend startup and exits. The enable of v2 has CHILD_PASS in the console.log, but the fixture only checks the parent app.log and makes a misjudgment; v3 uses the parent-child shared console.log instead, without changing the product. The UI log confirms that every time window icon size 10 is loaded successfully. i18n 1864 entries, 0 failures; git diff --check and range guard pass.

The user has accepted OBS-compatible video and zoom in the previous round; this round the mechanism of this mode remains unchanged, with only confirmation, normal life cycle restart and icon added. The earlier 720 scalings were re-done 720 times without writing them into new binaries.
