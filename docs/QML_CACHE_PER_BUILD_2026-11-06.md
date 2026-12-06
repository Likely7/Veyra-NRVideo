# Each build uses its own interface compilation cache (2026-11-06, Claude)

- **Branch**:`claude/qmlcache-20261106`, working tree `E:/项目/Veyra/worktrees/claude-qmlcache-20261106`. 
- **Baseline**: main `edd901e`(2.1.3 Products `7a2d15d` add documentation).
- **Status**: Not committed, not merged, not pushed/Release.
- **User request**: First check "2.1.3 RTX video super resolution three models cannot be selected", and then ask to "implement repair" after confirming the cause.

## Reason (for troubleshooting, see `E:/项目/Veyra/reports/claude-sr-qmlcache-20261106/FINDINGS.md`)

- **Qt’s caching rules**: Qt places the compiled interface in a shared location shared by each user. `%LOCALAPPDATA%\Veyra\Veyra\cache\qmlcache`. The cache file name is SHA-1 of the full path of the interface file; as long as the path and modification time remain unchanged, it will be used directly without comparing the contents.
- **The timestamps of both release ZIPs are the same**: almost all files are 1980-01-01.
- **result**:
  - When 2.1.3 is decompressed to the same path used in 2.1.2, the ProPage compiled in 2.1.2 is used;
  - old processing `Number(id)` Bundle `rtx`, `rtx-hb`, `rtx-st` becomes 0 and jumps back to DLSS.
  - A total of 9 interface files have been changed from 2.1.2 to 2.1.3. Users who upgrade in place may still have the old interface.

## change

**`include/veyra/ui/QmlDiskCache.h` and `src/ui/QmlDiskCache.cpp`(New)**:`chooseQmlDiskCache` Determine which cache directory to use for this build.

- **Calculation method**: For the Veyra interface module that comes with the program (`<program>/qml/Veyra`, about 101 files, 1.9 MB), the "relative path + size + content" is calculated as SHA-256, and the first 16 bits are taken as the cache directory name `qmlcache-<summary>`. 
- **Does not count Qt's own modules**: When Qt is upgraded, Qt itself will check the version and compilation hash.
- **KEEP EXPLICIT SETTING**: Set `QML_DISK_CACHE_PATH` remain motionless;`QML_DISABLE_DISK_CACHE` If it is non-0, no setting is made.
- **When it cannot be calculated**: If the module cannot be found or the file cannot be read, leave Qt as is and record the reason.

**`apps/veyra-qml/main.cpp`**: Call the above function before creating the QML engine, put `QML_DISK_CACHE_PATH` set to `<user cache directory>/qmlcache-<summary>`. 

- Add a new line to the log `[qml-cache] folder=… digest=… files=… bytes=… ms=…`. 
- Used by Qt `fromLocal8Bit` Read this variable. If the system code page cannot represent this path, turn off the interface compilation cache instead (it would rather be slower than returning to the shared directory).
- `VEYRA_TEST_QML_CACHE_ROOT` For testing only, used to change the cache root directory to a private directory.
- When the program automatically restarts with exit code 42, the child process inherits the same settings; the directories corresponding to the same build are inherently the same and are not affected.

**`CMakeLists.txt`**: `veyra_qml_ui` Add new source files and add `veyra_qml_cache_tests`. 

**Not done**:

- Do not automatically delete old ones `qmlcache` Or cache directories for other builds: about 2–3 MB for one build, and old directories will no longer be read by new programs.
- Do not change the packaging timestamp: the reproducibility and summary checking of the released package remain unchanged.

## verify

**Build**:`scripts/acceptance/build-recording-handoff.py --task claude-qmlcache-20261106 --label 2.1.3-qmlcache-test --jobs 2 veyra_qml_ui veyra_qml_cache_tests`, create a new build directory `build/claude-qmlcache-20261106`, 301.0 seconds passed, new file compiled with no warnings.

**Unit testing `veyra_qml_cache_tests`**:pass. Covers these cases:

- The same files get the same directory, regardless of installation location and listing order;
- If the same name, the same size, and the same 1980 timestamp are used but the content is different, change to a new directory;
- Change to a new directory when renaming or adding new files;
- explicitly set `QML_DISK_CACHE_PATH` reserve;
- `QML_DISABLE_DISK_CACHE=1` stay closed,`=0` Doesn’t count as closure;
- When there are no modules or no cache root, keep the Qt default.

**Real Program**:

- **Method**: Script `E:/项目/Veyra/tmp/claude-sr-qmlcache-20261106/qmlcache_fix_run.py`. 
  - Extract 2.1.2 in the fixed directory and run it to fill in the old shared `qmlcache`; 
  - Then unzip 2.1.3 to the same location and overwrite it, keeping the 1980 time in the ZIP both times;
  - Private cache root directory, private configuration and logs;
  - Probe simulation selects FSR, high bitrate, FSR, standard, FSR, streaming, FSR, DLSS in sequence.
- **result**:

| run | cache directory | ProPage compile cache | marquee width | Three RTX submissions |
|---|---|---|---|---|
| Unfixed 2.1.3 program | old share `qmlcache` | Follow 2.1.2 | 150 | 0 / 0 / 0 (jump back to DLSS) |
| Repaired version, first boot after upgrade | `qmlcache-69f354eeebfa5bcb`(101 files, digest 15.7 ms) | Recompile; the old directory remains unchanged | 210 | 17 / 2 / 21 |
| Repaired version, second startup | Same as above (12.3 ms) | Reuse | 210 | 17 / 2 / 21 |
| Only change one number of ProPage (the size remains the same as the time of 1980) | `qmlcache-2d41dc8775b7b895` (13.5 ms) | Recompile | 150 (changes take effect immediately) | — |
| Change back to the original release | return to `qmlcache-69f354eeebfa5bcb` (12.4 ms) | Reuse | 210 | — |
| Repaired version, externally set `QML_DISK_CACHE_PATH` | Keep external settings (log `kept`) | — | — | — |

- After testing, ProPage has been restored byte-for-byte to the content of the 2.1.3 release.

## No verification part

- **Not verified in field**: Not verified on the user's RTX 3080. Users who have been infected need to switch to a new version of the program with this fix before they can be automatically restored; users who are still using 2.1.3 should be deleted according to the troubleshooting report `qmlcache` Table of contents.
- **Code page fallback has not been tested**: "Close caching when the code page cannot represent the path" branch only has code review and has not been tested on systems with non-Chinese code pages.
- **Startup time**: The machine summary is about 12–16 ms; it may be longer when the mechanical hard disk is cold started, not tested.
- **Remaining Tests**: Did not rerun the full set of QtQuick and other contract tests. No QML changes were made this time, and no C++ changes other than the startup cache settings.
- **Test Copy**:`E:/项目/Veyra/tests/claude-sr-qmlcache-20261106/install` About 1.1 GB, can be regenerated and left to be cleaned up after submission; the EXE inside has been replaced by this test build.

## product

- **Troubleshooting Report**:`E:/项目/Veyra/reports/claude-sr-qmlcache-20261106/`. 
- **This receipt**:`E:/项目/Veyra/reports/claude-qmlcache-20261106/FINAL.json`. 
- **log**:`E:/项目/Veyra/logs/claude-qmlcache-20261106`(Build vs. Unit Test) and `E:/项目/Veyra/logs/claude-sr-qmlcache-20261106/fx-*.log`(real program).
