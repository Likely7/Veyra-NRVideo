# Fan subtitles and mouse penetration patch adaptation report

Adapted to the independent branch after main b571a44 `codex/fan-subtitle-passthrough-20261016`. Final product build submission `5f6a8a94ca860d3fa4fa9dba78f70e72534a57d2`, display version `2.0.8-fan-adapt`. There are no main, push, release or production user packages merged in this round; the NR sync fix branches from the previous round remain independent.

## subtitle

Adapting a fan-discovered 64MiB truncation issue in the shared subtitle cache and increasing the default cap on the on-demand compression cache to **4GiB**. This is a memory budget cap, not an allocation of 4GiB on startup, or preemption of video memory. environment variables `VEYRA_SUBTITLE_CACHE_MB` Supports 1–65536MiB, strictly rejects trailing garbage, negative values, overflow, etc. input and returns to the default value. Multiplication uses 64 bits from the first operand to avoid 4GiB becoming 0 in 32-bit unsigned arithmetic; does not have to be written as a single plain literal.

Preserves rectangle size, number of entries, bad data, text file size and unprotection. Log the budget and number of rejections. Repeated bitmap rejection logs are limited to the first three times per track to prevent long films from continuously flooding the screen.

The actual regression uses five independently written compressed PGS Matroska samples: 40 per track, 200 total, actual bitmap run data **78,643,200 bytes (75MiB)**. Under the old 64MiB budget of the same decoder, all five tracks of the back end are truncated; by default, under the new budget, the five tracks are complete, and all the back end subtitles at 119 seconds can be found and expanded to the correct pixels. Also back via PGS, SUP, VobSub, DVB, text formats, subtitle layer actual raster and asynchronous cancel/load. This sample is not used to pretend to be a fan's original video or any video has been accepted.

## Game modes, mouse positions and hotkeys

The global upper left corner video layout of fans is not directly applied. Aligning top left only solves the coordinate problem if the dimensions are also consistent, and will change normal movie playback. Now only in screen capture game mode, fit the screen host to the real visible boundary of the captured window, or the captured monitor area; convert it back to logical coordinates according to Qt's actual scaling, and then round to physical pixels. Normal video, professional mode playback bar and original full-screen layout maintain the original rules.

Windowed games keep their original position and size, and the remaining area is black; to fill the screen, set the game to borderless full screen. Use the system's real input penetration and do not add the process of injecting/resending the mouse into the game. The geometry cache for window movement/zooming follows the original 250ms heartbeat and only notifies the interface when it changes; this follow-up period is not an additional video cache delay.

Use the low-level keyboard hook direction to complete the following behaviors:

- An independent message thread receives keyboard events. The hook only tracks necessary states and delivers actions. It does not run Qt panels, window styles or expensive operations in callbacks.
- Distinguish left and right Ctrl/Alt/Shift, match the combination exactly, long press only triggers once, claimed lift and press match, and other inputs are allowed.
- The panel key only corresponds to the foreground context takeover in game mode; the exit key is available within the mode. Uninstall when leaving, the queuing action of the old session/old binding becomes invalid, and the penetration is refused if the monitoring cannot be started.
- Settings → Added shortcut keys "Game Mode: Adjust Screen" and "Game Mode: Exit Mouse Penetration". Default **Home / Ctrl+Alt+Home**, supports customization, conflict rejection, save, restart inheritance and all restore. The capture dialog box displays the current key position simultaneously with the panel closing prompt.
- Prevent QML Home and global hooks from being triggered repeatedly in game mode; retain the original Home panel function of normal video full screen. Win modifier keys will not be quietly discarded by the recording interface and saved as another combination.
- During the regression, it was found that Qt switched to a full-screen switch and did not accept focus before it was completed, causing the problem when re-entering. `requestActivate()` Report an error. After the full-screen entry is completed, a game mode takeover is queued and the game mode is restored immediately after exiting; the error disappears in the final log.

There are no increases to 33ms/250ms refresh rates, no modifications to NR/SR/FG, source timelines, render schedules or shaders, and no new frame-by-frame CPU waits. There is normal management overhead for adding new threads and initialization/window switching, and no performance percentage or end-to-end latency benefits are advertised.

## Practical verification and evidence

Native RTX 5070, Windows HDR desktop, private configuration; no changes to real user settings, drivers, SDKs or proprietary runtimes. First full build passed with 12 targets (119.1 seconds); revised incremental build with final 739 input/12 EXE identity review passes. Less than 300 seconds per test process and less than 900 seconds per build.

| examine | result |
| --- | --- |
| 13 related regression processes | Exit all 0; includes actual keyboard hooks, subtitle cache, format/raster/bitmap/async loading, UI contracts, effects chain, setup transactions, and Qt Quick |
| Qt Quick | 76 passed, 0 failed, 0 skipped, 0 blacklisted |
| native keyboard | Real SendInput passes WH_KEYBOARD_LL: only trigger once when pressed repeatedly, context release, left and right modifier keys, exit and re-entry; the action is still received after the receiving window is busy for 1.5 seconds |
| Actual player list mode | Actually capture the independent test window, the real click falls on the target customer area (100,100), F9 calls out/closes/reopens the panel, Ctrl+Alt+F10 exits and re-enters through |
| OBS software interface, 125% zoom | Independent process target registers Raw Input, disables traditional keyboard messages; the above operations still pass, no QML/GPU ERROR |
| native window position | The visible boundaries of the initial video and the target are the same (307,240)–(1193,803). After moving and scaling, they are the same (457,290)–(1443,903). The physical pixel boundaries are consistent. |
| Preference | Customized two keys, 9 types of valid/invalid checks, restart reading, restart again after restoring to default, unknown sentinel saved and passed; see receipt for complete results |
| translate | 2402 source strings, missing translations and placeholder errors in English/Japanese/Traditional Chinese are all 0; screenshot of English shortcut key page for review |

Actual command at the end:

```text
python -X utf8 -B -I E:/项目/Veyra/tmp/fan-subtitle-passthrough-20261016/build.py --label 2.0.8-fan-adapt
python -X utf8 -B -I E:/项目/Veyra/tmp/fan-subtitle-passthrough-20261016/restage.py
python -X utf8 -B -I E:/项目/Veyra/tmp/fan-subtitle-passthrough-20261016/checks.py
python -X utf8 -B -I E:/项目/Veyra/tmp/fan-subtitle-passthrough-20261016/preferences.py
python -X utf8 -B -I E:/项目/Veyra/tmp/fan-subtitle-passthrough-20261016/ui.py
python -X utf8 -B -I scripts/i18n/extract.py --check
python -X utf8 -B -I E:/项目/Veyra/tmp/fan-subtitle-passthrough-20261016/final-audit.py pre
python -X utf8 -B -I E:/项目/Veyra/tmp/fan-subtitle-passthrough-20261016/final-audit.py post
```

The actual receipt is in `E:/项目/Veyra/reports/fan-subtitle-passthrough-20261016/{build,checks,preferences,ui}.json`. final build log `build-20261016-223446`,test `checks-223730`, preference `preferences-224017`, player `ui-224204`, all in the logs directory of this task. The QML snapshot only verifies the interface. The native video window is not in the QML snapshot. The black screenshot area cannot be used to judge the video output.

The failure evidence has not been deleted: five assertions of the Raw Input fixture of the same process failed for the first time, and there was still no improvement after adjusting the wake-up method and key sending thread multiple times; this configuration registers the raw input to the listening/receiving test process itself, which is different from the architecture of capturing external games. Finally, the independent process Raw Input target was used to verify the main scene with the real player and passed. **The underlying cause of the same-process discrepancy has not been further determined and has not been claimed to have been fixed. ** Temporary input tracking has been removed from the product, and the product game mode does not take advantage of the keyboard Raw Input registration for this fixture. middle `ui-223056` The Qt focus ERROR has been fixed as above, finally `ui-224204` Does not contain ERROR. The original input thread/message wakeup speculation is not considered a proven cause.

True exclusive games, anti-cheating, elevated-privilege games, cross-screen mixed DPI and real hardware keyboard combinations have not been tested; exclusive full-screen still needs to be changed to borderless. The original input game may still observe physical buttons. There is no guarantee that the hook can block all game inputs. Shortcut keys that avoid the game's own actions should be selected. [Microsoft hook threads and timeouts explained](https://learn.microsoft.com/en-us/windows/win32/winmsg/lowlevelkeyboardproc),[Raw Input registration boundary](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-registerrawinputdevices). 

## Source, conservation and finish

Original patch 16,129 bytes, SHA256 `f0c74f69c37c82f3efeb4e7d89d972352fad12258328dc01d0e09237e7612b1c`;Description SHA256 `a06ee46d6df240b2380ee08283b23088577c0ac28f4d313e236c0166aca53c16`. The unsigned author does not make any assumptions; the difference between source and adaptation is written in THIRD_PARTY_NOTICES.

Modified files for subtitle implementation/new budget header; GamePassthrough, new GameHotkeys, QmlPlayerBridge header/source and QML host; Main/Settings/DialogHost/Pro/Node five pages; catalog, CMake, two regressions and PGS generation script, as well as authorization, plan, report, WORKLOG. No other enhancement/decoding/rendering implementations were modified.

Started archived 81 old working trees, 93 original branches, 509 uncommitted files and attachments, tags `checkpoint/pre-fan-subtitle-passthrough-20261016`;The bundle before modification was 74,957,056 bytes and verify passed. Close review of old state, attachment/archive SHA, 739 build inputs, 12 EXEs, 1544 shared run files; QA injection restores original bytes. The incremental source code bundle and final receipt are located in archives/reports of this task. The conclusion is `final.json` shall prevail. Only this round of independent branches are advanced, and main remains the same as the previous NR repair.

After the source code and evidence are submitted and saved, a normal shutdown is arranged according to the current user's requirements: executed after a background delay. `shutdown /s /t 0`, do not use `/f`, avoid non-zero `/t` Implicit force close. Actual arrangement of receipt-based tasks `reports/shutdown.json`; Scheduling does not equal an observed outage. There are no remote publishing, drop-in messages or new user packages.
