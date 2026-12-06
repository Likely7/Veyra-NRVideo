# Veyra Bilibili Module - Development History and Technical Records

> ⚠️ **Two things to note before reading**
>
> 1. In the text `<old project directory>\...` It is **record at that time**, that directory has been deleted on 2026-10-25,
>    For the current path, see the local work notes (not in this repository).
> 2. The "baseline recovery" mechanism of this article (`restore.py` + snapshot) **deprecated**, now used `git` manage.

**Compilation date**: 2026-10-25 (originally a running account added version by version, which has been rearranged)
**source**:`<Local Notes>\keep\veyra-history-README.md`(Moved into warehouse on 2026-10-25)

---

> **Document Map** (My own 3 technical documents, the author’s original 600+ copies are in `docs/` not moving)
>
> | document | Positioning in one sentence | when to watch |
> |---|---|---|
> | **docs/DOLBY_VISION.md** | Dolby Vision P5/P7/L1 Technical File | Change Dolby Vision related code |
> | **docs/BILIBILI_MODULE_HISTORY.md** | Bilibili module development history + unresolved issues | When there is a problem with the Bilibili function |
> | **docs/HISTORY.md** | Technical troubleshooting chain for 13 topics | Encountered specific technical obstacles (AMD optical flow, capture card...)|
>
> Work notes (build/deployment/rollback, what you have done) are not in this repository.

## 📖 If you are looking for something, look here first

| what do you want to check | Look which section |
|---|---|
| **What problems are still unresolved? ** | 1. Unresolved issues and known limitations |
| How to make the Bilibili module step by step | 2. Version evolution (v23 → v2, latest first)|
| Why coin tossing keeps failing | 1. Unresolved issues → Technical analysis of coin failure |
| Current module status and related PRs | Record work notes locally (not in this warehouse)|

---

## 1. Unresolved issues and known limitations

### 0. The search box does not respond when pressing Enter (**Resolved 2026-10-26**)

**The root cause is "the press event of the Enter key was swallowed by TextInput", which is not a focus issue. **

Actual measurement data on 2026-10-26 (run out after adding key-by-key logs):

| aisle | result |
|---|---|
| **Press Enter**(`16777220`)| **0 times** --Cannot reach the control |
| **Release** of carriage return (`16777220`)| **All arrivals on 29/29** |
| Backspace key press (`16777219`)| **3 times, can reach** |
| application level `eventFilter` | **0 times** - Can't see QML keyboard events |

**in conclusion:**
1. `TextInput` Just for my own editor to swallow the carriage return, **continuously `accepted()` Neither ** is issued; other keys are normal
2. **QML keyboard events are not passed `qApp` application level `eventFilter`**(Qt Quick directly calls
   `QQuickItem::keyPressEvent`, don’t leave `sendEvent`)

**Solution: Use the "release" event to trigger. **

```qml
Keys.onReleased: function(event) {
    if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
        root.triggerSearchFromField()
        event.accepted = true
    }
}
```

`onAccepted` and `Keys.onPressed` Keep it in mind, the 250 millisecond gate ensures only one search per key press.

**Why the first 4 times failed**: They were all chasing the "press" event (`onAccepted` / `Keys.onReturnPressed` /
`Basic.TextField` / window level `Shortcut` / C++ eventFilter), **and that event cannot arrive at all**.

**Lessons**: For this kind of "keys not responding" problem, first print the log key by key to confirm whether the event has arrived, and then change the code. **
Before this round, I changed it directly every time. I changed it four times without hitting the target.

---

### 1. The search box does not respond when pressing Enter (old record, outdated on 2026-10-25)


| project | content |
|---|---|
| Location | `qml/Veyra/BilibiliPage.qml` search box |
| Phenomenon | After entering the keyword, press Enter without searching; click the "Search" button to normal |
| Introduction version | **Existing problem**, it exists in baseline v16, it is not introduced later. |
| status quo | **2026-10-25 Retest: Still not responding** |
| alternative | Use the "Search" button |

**Notice**:`BilibiliPage.qml:879` It says ** `onAccepted: root.doSearch(true)`, 
But it doesn't trigger - it's not that I forgot to write, it's that the focus chain can't get the button (see evidence below). Read this section before changing the code.
Don’t think that no one picks up the signal.

**Evidence of Diagnosis** (in `QmlPlayerBridge.cpp` The eventFilter temporarily adds logs to get):
```
[ui-keys] key=16777249 isWindow=true focus=QQuickRootItem
```
- `16777249` = `Qt::Key_Control`: **Only the Ctrl key is received**, the typed letters and carriage returns are not entered in the eventFilter
- `focus=QQuickRootItem`: **The focus is on the window root node, not on the search box control**

**4 tried and failed solutions** (don’t repeat them again):

| # | plan | result |
|---|---|---|
| 1 | `TextInput.onAccepted` | Not triggered |
| 2 | `Keys.onReturnPressed` + `onEnterPressed` | Not triggered |
| 3 | Use instead `Basic.TextField`(18 are in use in the project, others can be entered)| Not triggered |
| 4 | `Main.qml` window level `Shortcut` + `searchFieldFocused` guard | Not triggered (guard judgment is false)|

**Root cause judgment**: Focus chain problem. Can't get the controls `activeFocus`, so the buttons cannot reach the control,
Nor does it trigger any focus-based pathways. The failure of option 4 just proves it - what the guard read `activeFocus` It's false.

**Directions you can try next** (not verified):
1. troubleshooting `Window.activeFocusItem` Actual value, look at it layer by layer `focusScope`
2. refer to `PlaybackRateDialog.qml`: it is in `onOpened` tune `input.forceActiveFocus()` The last carriage return is available.
   BilibiliPage is a permanent page. `onOpened`, but can be adjusted when clicking `forceActiveFocus()`
   --Note `MouseArea` Will block `TextField` For text input, the levels must be set correctly
3. in C++ `eventFilter` Directly identify Return and forward it (that area has crashed many times in history, so be careful)


### 1-1. View the five positions for progress reporting (finalized on 2026-10-25)

A maximum of 3 HTTP requests can be made for one viewing (`/x/click-interface/web/heartbeat`). 5 code positions
Here, the last three mutual exclusions - they will be taken away and cleared first. `biliWatch*`, whoever takes it away first will report it, and those who arrive later will find that the record is empty.
 (`biliWatchLastPos < 0`) returns directly.

| # | Location | Trigger time | reported value |
|---|---|---|---|
| A | `bilibiliPlayResolved` → `reportBiliWatchStartedAsync` | Click play, address resolution successful | **Starting position**: Resume=resume point, start from the beginning=0 |
| B | `tickSubtitles` detected `Transport::Ended` → `reportBiliWatchProgressAsync` | Playback ends naturally | **`-1`**(Already read)|
| C1 | `bilibiliPlayResolved` beginning `takeBiliWatchProgress` → within worker | Click on another **Bilibili** video | The final position of the previous video |
| C2 | `openPath()` → `flushBiliWatchProgress` | Open any new source (local files, etc.)| Same as above |
| C3 | `~QmlPlayerBridge()` → `flushBiliWatchProgress` | Program exits | Same as above |

**Typical sequence**

| scene | Report | Count |
|---|---|---|
| Start broadcasting → End broadcasting | Starting position → `-1` | 2 |
| Start broadcast → Cut to another Bilibili video midway | Starting position → Previous position | 2 |
| Start broadcasting → End broadcasting → Start another one | Start broadcast → `-1` → New broadcast | 3 |

**A must report the "actual starting position" and cannot always report 0**: The resume time 0 will overwrite the progress saved by Bilibili.
0. Next time you "continue last playback", you will not be able to find the position and will have to start from the beginning. In implementation, the calling position of A must be in
`biliResumeAt` After finishing the calculation (`resumeAt > 0 ? int(resumeAt) : 0`). 

**Differences from Bilibili web player**: During web playback, the heartbeat is about once every 15 seconds, which we do not do. So the program is
When forced to kill, the position after the last report will be lost; normal exit will not be affected.`openPath` and destructor will be reported later.

**Synchronous vs Asynchronous**: A and B take asynchronous slots `BiliOp::ReportProgress`(because
`media::biliReportWatchProgress` Internally, it is a synchronous HTTP POST. If you adjust it directly in the GUI tick, it will get stuck.
interface); C1 is originally in the worker; C2/C3 are synchronized, but it occurs when opening the source and exiting, which is acceptable.

### 1-2. "History" is not updated after playing the video (resolved 2026-10-25)

| project | content |
|---|---|
| Phenomenon | After playing a Bilibili video, click "History" on the left or the list before playing. You must click on the upper right corner to refresh. |
| reason | Recommended / Popular / History **share one card cache**,`load()` only `force = true` Only then re-request, and only the "Refresh" button passes true. Playback itself never invalidates the history cache |
| Amend the law | **`load("history")` Unconditionally force true** (do not eat cache); the item in the left column is also explicitly passed `force`. Other lists (recommended/popular) are still cached |
| Comes with | The video you click to watch from the history page will return to the same page after playing without going through the left column, so the end processing is `view === "history"` directly re-pull |
| Go through detours | First tried the solution of "set dirty mark after playback, consume when clicking on history" (`biliHistoryDirty`), but what the user wants is **refresh every time**, the marking scheme still shows cache in other cases - it has been changed back to unconditional force, and the marking has been deleted |

**Why the history cannot be cached like other lists**: The viewing progress is reported every few seconds during playback, and then reported again after watching
Once (the mark has been read), the data on Bilibili keeps changing, and the cross-play cache must expire.

### 2. How to implement "Continue last playback" (resolved 2026-10-25; flashing at the beginning is not a BUG)

| project | content |
|---|---|
| Phenomenon | Clicking "Resume last playback" will first display the opening screen, then jump to the target position, buffering for two rounds during the process. |
| reason | author's `EngineController::open()` It does not support specifying the starting position. You can only "open first and then seek from 0 seconds" |
| **qualitative** | **"Flash at the beginning" is the inevitable result of "open first and then seek", not a defect** (Confirmed on 2026-10-25). If you want to eliminate it, you can only change it `EngineController::open()` Support starting position at the cost of changing the author's core interface |
| status quo | **The resumption itself has been fixed** so that it can accurately jump to the last position (see below)|

**No longer treat "flash" as a to-do**. The real bug is "it doesn't jump at all when clicked", which has been fixed on 2026-10-25.

**Attempted to fix 4 times, 3 times caused playback to crash**, please see the failure record in the v13 chapter for details.
(I changed it several times `EngineController::open()`;The fix below does not touch the engine. )

#### 2026-10-25 Fix: Resume does not take effect at all (not "flash")

The phenomenon is "click to continue the last playback, or start from the beginning." After adding logs at both ends, it can be determined:

```
Manual seek: seek-call → seek-drain 3/3 successful within the same millisecond
Resume seek: only seek-call, no seek-drain at all 5/5 failed
```

**Root cause**: The continuation seek hits the snapshot of the **previous video**. The moment you click "Continue last playback", the engine is still
No new session was created,`impl_->snapshot` There is still the id/position/duration of the old session (next to the actual test seek
yes `pos=32.867 dur=103.533`, while the video being opened is 120.834 seconds). This seek falls just before being
On a dismantled session, the engine can never be retrieved; `biliResumeAt` Has been cleared to -1, new session has nothing to retry.

**repair**:`bilibiliPlayResolved()` Note the session number when clicked (`biliResumeAfterSession`), 
In tick, it is required that "the session number reported by the snapshot is different" before sending seek:

```cpp
const bool biliSessionIsNew = s.sessionId != 0
    && s.sessionId != impl_->biliResumeAfterSession;
if (impl_->biliResumeAt >= 0.0 && s.running && s.duration > 0 && biliSessionIsNew) { ... }
```

Basis: Executed every time the engine is turned on `snapshot_.sessionId = ++sessionId_` and `snapshot_={}`
(duration is reset to zero), so "session number changed + duration>0" is equivalent to "new session is ready".

**Verification**: Two videos are cut back and forth, and all three replays are taken away by the engine. The target values are accurate and consistent.
(7.000 / 3.000 / 15.000), latency 64-450 ms.

**Troubleshooting method (use it directly next time you encounter similar problems)**: `seekTo()` and engine taken away `seekSeconds_` of
Add a log in each place, see `seek-call` and `seek-drain` Whether to match - **If the pairing fails, it will not take effect**,
Much more reliable than looking at the interface.


### 3. After finishing playing, click the play bar button at the bottom → 403 (**Resolved 2026-10-25**)

| project | content |
|---|---|
| Phenomenon | After the video is finished, click the play button on the bottom control bar and it will report "Unable to connect to the server."|
| reason | `togglePlayPause()` Reuse expired Bilibili CDN address (with aging signature)|
| **repair** | remember `bvid/cid/ image quality` Re-parse, get a new signature address, and broadcast it from the beginning |
| **Key Points** | Bilibili branch must be ranked `togglePlayPause()` **Before the universal network address branch** - Bilibili source is also a network address (`liveKind=="url"`), that branch will first take the expired address and reconnect. |
| Location | `QmlPlayerBridge::togglePlayPause()`;The identity is recorded in `bilibiliPlayResolved()`, clean up in `openPath()` of `!keepBilibiliStream` branch |

**For the earlier time "I tried to fix it and it crashed", see chapter v13 - that's another way of thinking (changed `EngineController::open()`), 
It has nothing to do with this time. Only move this time `togglePlayPause()` dispatch order, without touching the engine. **

By the way, a "return to video details after playback is completed" switch is added (preference `biliReturnAfterEnd`, off by default).
By default, when it is turned off, it will stop on the playback screen after playing, and click the play button to replay from the beginning; when it is turned on, it will return to the details page after playing (original behavior).


### 4. Bilibili in-page playback + Esc to exit (abandoned)

The requirement is to move the minimalist playback interface to the Bilibili page. Technically subject to two limitations:

- **The native video window is always drawn on top of QML** - QML buttons placed within the screen cannot be clicked
- **Qt in full screen state `Shortcut` Esc** not received (reason unknown)

The control bar of the minimalist page is based on the **independent top-level window** (`FullscreenBar.qml`, `Qt.Tool | Qt.WindowDoesNotAcceptFocus`) solved,
Doing the same thing on the Bilibili page requires C++ changes. **Rolled back, not implemented. **


### 5. Construction precautions (not a bug, but very easy to avoid)

**Crash when clicking playback after changing to C++** - has been identified and solved, see v16 chapter.

The root cause is `build-nv` The directory is littered with old objs spanning 20 days, and incremental compilation produces binaries with inconsistent ABIs.

**Correct approach**:
```bash
cd <old project directory>\build && ninja veyra_qml_ui # Increment, about 10 seconds
# When changing the header file:
cd <old project directory>\build && ninja -t clean && ninja veyra_qml_ui # Full volume, about 1.5 minutes
```

**Unique build directory**:`<old project directory>\build`(Old `build-nv` and `veyra-cleanbuild` deleted).
---


### 1. Phenomenon

Click the "Insert Coin" button on the details page → `Coin failure (code=-401): illegal access`. 


### 2. Excluded reasons

**Actual measurement using the real cookies of this account (Python directly connects to Bilibili API, without going through Veyra): **

| Check items | result |
|---|---|
| Login status `/x/web-interface/nav` | `isLogin: true` ✅ |
| Query the number of coins inserted `/x/web-interface/archive/coins` | `code 0` ✅ |
| **Like** `/x/web-interface/archive/like` | **`code 0` ✅ Writing interface is normal** |
| **Insert coin** `/x/web-interface/coin/add` | **`code -401` ❌** |

**This set of comparisons is critical**: the same cookie, the same set of request headers, **like success, coin failure**.


### 3. All 6 parameter combinations of Web-side coin operation failed.

| test | result |
|---|---|
| only `bvid` + csrf | `-401` |
| `aid` instead of bvid | `-401` |
| add `Origin: https://www.bilibili.com` | `-401` |
| Obtained by adding SPI `buvid3` + `b_nut` Device cookies | `-401` |
| **Full parameters of newBV**(`cross_domain=true` / `source=web_normal` / `ga=1` / `spmid=333.788.0.0`)| `-401` |
| Referer uses homepage vs video page | All `-401` |
| Place coins on 3 different videos | all `-401` |


### 4. How newBV is made (key reference)

read `<Local Notes>\newbv\BiliHttpApi.kt` and `ApiSign.kt`: 

**1. newBV also uses the Web interface** for coin operation, not the App interface:
```kotlin
// PlayerViewModel.kt:488 - what is actually called
coinRepository.sendVideoCoin(aid = aid, preferApiType = getApiType())

// sendVideoCoinApp is defined, but the entire project has zero calls
```

**2. There is an important comment in the newBV source code** (`BiliHttpApi.kt:191`): 
> The locally randomly generated buvid3 is not registered in Bilibili, and sensitive operations such as coin input will return -401 (illegal access).

It obtains registered buvid3 in two steps:
1. `/x/frontend/finger/spi` take `b_3` / `b_4`
2. **Visited with buvid3 `https://www.bilibili.com/`,from `Set-Cookie` take `b_nut` Wait for device cookies**

**I followed this process and still `-401`**(verse 3, line 4).

**3. `-401` Not related to WBI signature**:
`encApiSign()` Only for `wbi` path signature.`/x/web-interface/coin/add` No wbi included, no signature required.


### 5. Why doesn’t the App interface work?

newBV defines `sendVideoCoinApp(avid, multiply, like, accessKey)`,Walk
`https://app.bilibili.com/x/v2/view/coin/add`. 

**Actual measurement (no access_key, only Web Cookie): **
```
App interface + Web Cookie → -101 Account not logged in
App interface + No Cookie → -101 Account not logged in
```

**App interface only recognizes `access_key`, does not recognize Web Cookies at all. **

To use it you must implement:
1. Complete set of App OAuth login (`app.bilibili.com/x/passport/...`, independent of web cookie login)
2. Persistent storage and refresh of access_key
3. **Still not guaranteed to succeed** --The App interface also has risk control

**And newBV itself has not taken this path** (`sendVideoCoinApp` zero calls), indicating that it is not a shortcut.


### 6. Conclusion and suggestions

**The coin operation function is not available in Veyra because the Bilibili server controls the account. **

| plan | feasibility |
|---|---|
| Continue to adjust the Web interface parameters | ❌ Exhausted 6 combinations |
| Use App interface | ❌ Requires complete OAuth, high cost and no guarantee |
| **Go to the web page to insert coins** | ✅ **Recommended** |

**What has been done in the code**:`-401` The prompt was changed to "Bilibili's risk control has rejected this operation, please go to the web page to complete it."
Let the user know that this is not a program error.

**If you want to try again**, please confirm first:
1. Does the browser also require a verification code when adding coins to a video? If you want → server-side risk control, the code cannot be bypassed
2. Change the Bilibili account to test the same code → If that account can invest coins, it is confirmed that it is account-level risk control
---



---

### Subtitles: Station-side BCC access and three failed real-time handovers (2026-11-03/04)

**Phenomenon**: There are no subtitles when playing Bilibili videos, but the web version does, and it can be bilingual.

**Root cause**: There is no subtitle track in the DASH stream at all. The station uses an independent interface to press `aid + cid` Provided, we never asked for it.

#### interface

`GET /x/player/wbi/v2?aid=&cid=`(**Requires wbi signature**). unsigned `/x/player/v2` will also return
tracklist but `subtitle_url` It's all empty - it looks like "this video has no subtitles", which is easy to misjudge.
After getting the URL, what is downloaded is JSON (called BCC on the site):

```json
{"font_size":0.4,"font_color":"#FFFFFF","background_alpha":0.5,
 "background_color":"#9C27B0","Stroke":"none",
 "body":[{"from":1.01,"to":6.02,"location":2,"content":"Hello everyone\nHello"}]}
```

#### Two easy points to step on

**1. The Chinese subtitle track itself is bilingual**. a cue `content` It's "Chinese⏎English", the web version
The "Bilingual Subtitles" switch controls **whether to keep the second line**, not to join the two tracks together. Press the track and you will get three lines,
Repeat in English (actual test).

**two,`Stroke` Uppercase and lowercase vary**. Use capital letters for AI subtitles `Stroke`, use lowercase for normal subtitles `stroke`
(newBV’s `@JsonNames` The comments also mention this).

#### Implementation path

`biliSubtitleList` → `biliSubtitleBody` → Write SRT to `<data>/subs/bili-{cid}.srt` →
Leave it to ready-made `loadSubtitleFile`. Rendering, offset, font size, main and secondary tracks are all reused, there is no new code.

Style field mapping (draw side `SubtitleOverlay.cpp` All in use):
`font_color`→`primary`, `background_color`+`background_alpha`→`back`, 
`Stroke`→`outlineWidth`, `location`→`alignment`. 

#### Loading timing (stepped on)

When the video source is opened `refreshSubtitles()` will be cleared `subTracks`. The first version is loaded when a playback request is initiated.
turn out"`external loaded tracks=1` After 0.47 seconds it becomes `tracks=0`"--It was installed and then cleared.
Now change it to: the task only saves the path, and the main loop is `snapshot.running` Then it is queued to the next round of event loop to parse and load.

#### Three failed "real-time switching during playback"

Goal: When changing "Load subtitles/bilingual subtitles", it will immediately apply to the currently playing episode. All three times `0xC0000005`: 

| try | practice | result |
|---|---|---|
| 1 | Request + `subTracks.erase()` pick off the old track | collapse |
| 2 | Request + change only `subPrimary` Do not touch the container | collapse |
| 3 | Write two SRTs (monolingual/bilingual) + read local files and replace them in place `subTracks[idx]` | Collapse (at the beginning) |

**The common denominator is not a certain line of code, but any additional actions on the subtitle chain being played**. This boundary has not yet been determined.
The current behavior is: the switch change takes effect the next time it is played.

#### Another point: the format badge window will collapse

Found during debugging `FormatBadgeWindow::show` Will crash under open symbol construction (`+0x9f`, main thread,
Depend on `showFormatBadge` from the main tick), and the **version without subtitle code is also reproduced**. After disabling this call
Both symbolic and production builds are stable. The code is retained and the calling point is added. `return`. 


### The screen does not jump when clicking the progress bar in full screen/minimalist mode (2026-11-04, to be fixed by upstream)

**Phenomenon**: Bilibili and local videos are the same

| state | Click on the progress bar |
|---|---|
| Professional mode **Windowed** | Normal, screen jumps |
| Professional Mode **Full Screen** | Don't jump |
| **Minimalist Mode** | Don't jump |

**The author's original version is also reproduced**, not introduced here. After confirming with the author, he acknowledged the problem and left it for the next version to be fixed.

#### Confirmed facts (with logs, not speculation)

Use temporary probes (`console.log` + `setWindowMask` Log) measured:

1. **The mouse event reaches the progress bar** -- `[seek-probe-cine] pressed x=130 / 70 / 178.5 / 175`
2. **The window mask is correct**-- `setMask rect=(0,440 860x92)`,and `CineBar` Right there `y=440`,high `92`
3. **`onReleased` Never executed** - there is no seek record between those four clicks
4. The engine side is completely normal: the same click is used when windowing. `seek-latency ... ptsMs=4487458.000`, only 38 ms away from the target

So it's not a problem with the seek link, it's that the gesture was taken away by another handler after being pressed, and the progress bar only received `onCanceled`. 

#### Suspect point (not verified)

`CineBar.qml` Used for dragging windows `DragHandler`: 

```qml
DragHandler {
    enabled: !bar.fullscreen && !volumeSlider.pressed && !volumeSlider.editing
    grabPermissions: PointerHandler.CanTakeOverFromHandlersOfDifferentType
                   | PointerHandler.ApprovesTakeOverByAnything
}
```

`bar.fullscreen = !win.cinema`, so minimalist pages and full-screen pages (`cinema`) where it is **enabled**; and
`ApprovesTakeOverByAnything` Allows it to take over gestures from any handler after the pointer crosses the drag threshold.
When windowed `bar.fullscreen = true` Turn it off, so it's normal there - exactly the same as measured.

The comment on the line above it says exactly "Never take a drag over from a control", but
`ApprovesTakeOverByAnything` To allow exactly this, annotations and configurations are contradictory.

#### Tried amendments (reverted without verification)

give that `DragHandler` of `enabled` plus `&& !seekArea.scrubbing`: The progress bar is true as soon as it is pressed.
Drag the window out of position, then release it and return it to its original position. The reason for rolling back without actual testing is because it has been confirmed to be fixed by the upstream and we don’t want to leave a local fork.

#### One of the things I fixed by the way (already pushed)

During the investigation, it was found that Bilibili **does not retry a single image when it fails to open for the first time** (the guard conditions include `had`, requesting "Already exited the screen"),
This is exactly the scenario for a single CDN node 403. remove `had` Later actual measurement:

```
open failed 403 -> retrying mirror 2/3 -> 403 -> retrying mirror 3/3 -> 403
```


## 2. Version evolution (latest first)

> Reverse order from v23 to v2. Each section records the changes made at that time, problems encountered and verification results.

### Baseline v23 (2026-10-24 17:30)

Based on v22: Remove the self-made scale bar and restore the author's own scroll bar; fix the problem of not loading after maximizing.

### Change 27: The scroll bar returns to the author's VScrollBar

Give up on homemade scale bars (three attempts):

| try | question |
|---|---|
| 1. Dock style vertical zoom | The scale position is fixed, only the size is changed, and the neighbors overlap into one piece. |
| 2. Scale horizontally and highlight the current row | The scale is squashed under long lists, and the mapping is messed up when 4K is maximized. |
| 3. viewport highlight strip | Same as above, the essence of the mapping is "one row, one pixel", which does not hold true for long lists. |

The final solution: use the components defined by the author in qml/Veyra/VScrollBar.qml,
All lists in the program (settings pages, professional mode, menus) use it.

Features: 6px thin strip, no track or arrow, drag-and-drop, hover-brightening, consistent with the entire program.

About 180 lines of code were deleted: the scale bar body, the outer packaging Item, and the code that only serves it
properties such as flashRow, tileRow, totalRows, visibleRows, topRow, etc.

### Change No. 28: Fixed the problem that cannot be loaded or scrolled after maximizing

Phenomenon: After loading the card on the Bilibili homepage for the first time, after clicking Maximize (4K), it cannot load more or scroll.

Root cause:

    function maybeLoadMore() {
        if (contentHeight <= height) return // If the content does not fit into one screen, scrolling is considered unnecessary.
        ...
    }

30 cards can be rolled under the 1280 window, but after 4K maximization:

    grid height about 560 becomes about 2000
    A page of 30 pages, 12 columns, 3 rows multiplied by 200px equals 600px content
    contentHeight(600) <= height(2000), so always return

Moreover, the check triggered by onHeightChanged is also blocked by the same condition, and the content will not grow and cannot be scrolled.

Fix 1: Change the condition to "or" - continue loading even if the content does not fit into one screen.

Fix 2: Add listExhausted to prevent infinite loops.
The new conditions will cause the content to continue loading if it is not full for one screen, and an infinite loop will occur when the interface returns empty.
Therefore, when the batch is empty or there is no new addition after deduplication, it will be marked to the bottom, and it will be reset when the column is cut, refreshed, or added successfully.

Covers all 5 reset points: load cache hit, load new request, openFavFolder, doSearch, and after successful append.

#### Baseline v23 hash

    veyra_qml_ui.exe = EE6B14D92E7A4608 (unchanged, v22)
    veyra_qml_ui.exe.p5           = EE6B14D92E7A4608
    qml/Veyra/BilibiliPage.qml = 155F8FC14C5839C2 (the only change this time)
    src/ui/QmlPlayerBridge.cpp    = 2C5106F693AECE3E

### Experience note: Viewport height changes are a hidden dependency of list loading

Any writing method that says "if the content does not fit on one screen, it is considered unnecessary to scroll, so it will not be loaded" will deadlock when the window becomes larger.
Correct approach: You should continue loading even if the content does not fit into one screen, but you must have an "end" mark to prevent idling.

### Baseline v22 (2026-10-24 16:30)

Add **Bilibili grid infinite scroll** based on v21.

### Change 26: Infinite scroll loading

**Requirement**: Scroll to the bottom to automatically load more, instead of fixing 30 cards to the bottom.

**C++ (1 place)**: kind support for trailing page numbers for asynchronous channels

```cpp
// "popular:2" / "search:<word>:2" / "fav:<id>:2" Get the specified page;
// Recommendation/History/Watch later There is no page number parameter, just adjust it again (the Bilibili interface itself has no paging)
int page = 1;
QString base = kind;
const int lastColon = kind.lastIndexOf(QLatin1Char(':'));
if (lastColon > 0) {
    bool okPage = false;
    const int parsed = kind.mid(lastColon + 1).toInt(&okPage);
    if (okPage && parsed > 0) {
        const QString head = kind.left(lastColon);
        // detail:/qualities:/related: It contains bvid or cid, not the page number
        if (!head.startsWith("detail:") && !head.startsWith("qualities:")
            && !head.startsWith("related:")) { page = parsed; base = head; }
    }
}
```

**Paging capabilities of each interface (actual measurement)**:

| interface | Pagination | Notes |
|---|---|---|
| `popular` | ✅ `page` | real paging |
| `search` | ✅ `page` | |
| `favorites` | ✅ `page` | |
| **`recommended`** | ❌ | use `fresh_type=4` Return new batch without page numbers |
| `history` / `watchlater` | ❌ | No page number |

### Key Issue 1: Scroll to the bottom and jump back to the top after loading

**Root cause**:
```qml
root.cards = merged // ← New array → GridView overall reconstruction → contentY reset to zero
```

**This is QML framework behavior**: GridView/ListView reset scroll position whenever model is replaced.

**Amendment**: use instead `ListModel` incremental append
```qml
ListModel { id: cardsModel }

function appendCardsToModel(list, startIndex) {
    for (let i = startIndex; i < list.length; ++i)
        cardsModel.append({ bvid: ..., title: ..., cover: ..., ... })
}

// When appending, only the new part is appended and contentY is not touched.
root.appendCardsToModel(merged, root.cards.length)
```

`cards` Arrays are reserved as cached and paged data sources (double-write).

### Key issue 2: After switching to ListModel, the cover is completely empty

**Root cause**: Naming conflict
```qml
Rectangle {
    id: cover // ← this id
    Image { source: cover || "" } // ← resolves to a Rectangle, not a ListModel role
}
```

**The priority of id in QML is higher than the context attribute (ListModel role name). **
Used before `modelData.cover` There was no ambiguity, and it was a hit after changing the character name.

**Fix**: Rename component id
```qml
Rectangle { id: coverBox } // Avoid character name cover
y: coverBox.y + coverBox.height + 5 // Three references are changed simultaneously
```

### Implementation details

| project | practice |
|---|---|
| trigger threshold | 1.5 lines from bottom (advanced to avoid users seeing white space)|
| Remove duplicates | according to `bvid`, the batches returned by the recommendation interface may overlap |
| Prevent duplicate requests | `lastRequestedPage` Block the same page |
| empty batch | Write down the page number and don’t ask again. |
| cache | `cardCache[key]` + `cardCache[key + ":page"]` |
| Cut column | `activeListPage` reset, scroll position reset (normal)|

#### Baseline v22 hash

```
veyra_qml_ui.exe              = EE6B14D92E7A4608
veyra_qml_ui.exe.p5           = EE6B14D92E7A4608
qml/Veyra/BilibiliPage.qml    = A2BAEFE193F51E87
src/ui/QmlPlayerBridge.cpp    = 2C5106F693AECE3E
```

### Experience record: Two pitfalls after changing ListModel

1. **Do not replace the entire array** - this will reset the scroll position. use `ListModel.append()`. 
2. **The component id should not have the same name as the role name** - id has a higher priority and will silently parse the wrong object.
   The image/text is completely empty, but no error is reported.
---


### Baseline v21 (2026-10-24 15:40)

Based on v20, fix **quick click playback stutter** + supplement **feedback on playing from the beginning**.

### Change 24: Play requests no longer pile up

**Phenomenon**: Quickly click "Continue last playback" and "Play from the beginning", and the interface gets stuck.

**Root cause**:`bilibiliPlay` There are 4 serial synchronous requests, all on the GUI thread:
```cpp
flushBiliWatchProgress() // ① Progress reporting
media::biliVideoPage(bvid) // ② Another view request
media::biliResolvePlay(...) // ③ playurl analysis
media::biliResumePosition(...) // ④ Historical query
```
Clicking 3 times will freeze the interface for 3 seconds.

**Modification 1: Anti-reentry (RAII guard)**
```cpp
if (impl_->biliPlayResolving) {
    log::info("bilibili", "play request ignored: the previous one is still resolving");
    return false;
}
struct ResolveGuard {
    explicit ResolveGuard(bool* f) : flag(f) { *flag = true; }
    ~ResolveGuard() { *flag = false; } // ← All return paths are reset
} guard(&impl_->biliPlayResolving);
```
Use RAII instead of manual reset, and the abnormal path will not be stuck.

**Modification 2: Save one view request**

New `bilibiliPlayCid(bvid, cid, qn, fromStart)`:cid by QML from `detail.parts` Bring it here
No more adjustments internally `biliVideoPage`. 

By the way, take a cut of the shared tail `bilibiliPlayResolved()`, the two entrances will not drift.

### Change 25: Feedback from playing from the beginning

**Phenomenon**: There is no prompt after clicking "Play from the beginning". I don't know if it has taken effect.
(This is the reason for clicking multiple times in succession)

**Modification**: Add source mark to the prompt for successful playback:
```
Continue from last play → Now playing: Title 3840x2160 hevc
Play from the beginning → Now playing: Title 3840x2160 hevc (from the beginning)
```

This mark is not displayed when the video has no history to avoid misleading.

### Design basis for the resume button (analysis after asking questions)

**User question**: After clicking "Play from the beginning", should the status of "Continue last play" change?

**Answer: It shouldn’t change. ** `resumeAt` What I am reading is Bilibili history,
"You last saw 1:00" is an objective fact, and rewatching it won't make it go away.

If you change the main button to "Play" by clicking "Start", there will be inconsistencies:
After switching points or refreshing, the button jumps back to "Continue last playback", which looks like a bug.

**Industry practice comparison**:

| product | Behavior when there is progress |
|---|---|
| YouTube | Thumbnail red bar + floating layer "Play from start", click on the title to resume playback by default |
| Netflix | There are two options on the elastic layer: "Resume" and "Play from beginning"|
| Bilibili website | "Last seen 03:24" is displayed, the default is to resume, and there is "Play from the beginning" in the menu|
| Plex/Emby | "Resume" primary button + "Play from start" secondary button |
| **This project** | Primary button "Continue last play (1:00)" + "Play from the beginning" secondary |

**Conclusion: The design of this project is consistent with that of major manufacturers. The only thing missing before was operational feedback, which has now been added. **

#### Baseline v21 hash

```
veyra_qml_ui.exe              = 643F9DBA4C6FB4E6
veyra_qml_ui.exe.p5           = 643F9DBA4C6FB4E6
qml/Veyra/BilibiliPage.qml    = 6C277C97A969DF6A
include/veyra/ui/QmlPlayerBridge.h = E952E1734C4F6F16
src/ui/QmlPlayerBridge.cpp    = 1AF226E360D627FD
```

### Actual measurement of graphics card/refresh rate (correcting early error records)

**Early recording error**: I once wrote "The user monitor is 120Hz, and the P50 latency dropped from 25.3ms to 4.9ms."
That is a misquote and does not match the actual situation of this machine.

**Actual test**:

| refresh rate | UI frame rate (qml-frames) | Log evidence |
|---|---|---|
| 60Hz | 62 FPS (main=619~632/10s)| `refresh=60.000 Hz` |
| 120Hz | 82 FPS (main=819/10s) | `refresh=120.000 Hz` |

Modes supported by the monitor (WmiMonitorListedSupportedSourceModes measured):
```
3840x2160 @ 60 Hz
2288x1430 @ 61 Hz
1920x1080 @ 60 Hz
```

All early functional tests (asynchronization, adaptive grid, detail page optimization) were completed at 60Hz.
---


### Baseline v20 (2026-10-24 15:00)

Based on v19: ** All network requests in Bilibili are asynchronous **.

### Changes 21-23: Asynchronous loading

**Why we do it**: All Bilibili interfaces are synchronous HTTPS requests, running on the GUI thread.
A request takes 200-800ms, during which the interface is completely frozen - this is why the skeleton screen cannot be seen at first:
`listLoading = true` Then it was blocked again without a chance to redraw.

**The practice is copied from the author’s ready-made model** (`tickCapture` of `captureQuery`): 

```cpp
// Startup: The GUI thread sets the cookie and then throws it to the worker
int QmlPlayerBridge::bilibiliLoadList(const QString& kind) {
    media::setBiliCookie(media::loadBilibiliCookie()); // ← Key: cannot be set in worker
    const int generation = ++impl_->biliListGeneration;
    impl_->biliListQuery = std::async(std::launch::async, [kind]() {
        ListFetchResult r;
        ... // Read-only, does not touch global state
        return r;
    });
    return generation;
}

// Collection: wait_for(0) in GUI tick, the result does not transfer live objects across threads
void QmlPlayerBridge::tickBiliList() {
    if (!impl_->biliListBusy) return; // ← There is only one judgment when idling
    if (impl_->biliListQuery.wait_for(0s) != ready) return;
    auto r = impl_->biliListQuery.get();
    emit bilibiliListReady(kind, r.items, generation);
}
```

### Coverage

| ask | kind | return |
|---|---|---|
| Home page recommendation | `home` | card list |
| Popular | `popular` | card list |
| Follow the news | `follow` | card list |
| History | `history` | card list |
| See you later | `watchlater` | card list |
| My collection (by folder)| `fav:<id>` | card list |
| Search (by keyword)| `search:<word>` | card list |
| **Video details** | `detail:<bvid>` | **Single object** |
| **image quality list** | `qualities:<bvid>:<cid>` | image quality list |
| **Related recommendations** | `related:<bvid>` | card list |

A single object takes independent signals `bilibiliObjectReady`, the list goes `bilibiliListReady`. 

### Three safety designs

| risk | deal with |
|---|---|
| **`g_cookie` Data competition** | `setBiliCookie` Called on the GUI thread, **before** starting the worker; worker read-only |
| **Expired results overwrite new results** | `generation` Incrementally, three sets of independent checks on the QML side (detail / qualities / related / list)|
| **Results are passed across threads** | Pass `std::future` pass,`.get()` Execute on GUI thread |

### By the way, another duplicate request is saved.

`bilibiliQualities(bvid, pageIndex)` It would have been adjusted internally `biliVideoPage()` take cid,
and `detail.parts[]` There is already cid in it. The asynchronous version is passed directly:`qualities:<bvid>:<cid>`. 

### Detail page loading order (revised)

```
Click video at 0ms → switch page immediately + display "Loading..." (no blocking)
Asynchronous ① detail return → title/cover/description/point P fill
         └─ resumeAt (synchronous, light)
         └─ Start asynchronous ② qualities
Asynchronous ② qualities return → image quality drop-down available
Next round detailFillTimer:
         ├─ interaction (synchronous, light)
         ├─ Start asynchronous ③ related
         └─ loadDanmaku (synchronous)
Asynchronous ③ related return → related recommendation filling
```

**Reduced from 6 blocking times to only 2 lightweight synchronous calls** (`resumeAt`, `interaction`). 

#### Baseline v20 hash

```
veyra_qml_ui.exe              = E9420258E3256BB6
veyra_qml_ui.exe.p5           = E9420258E3256BB6
qml/Veyra/BilibiliPage.qml    = A796C325AFC8961D
include/veyra/ui/QmlPlayerBridge.h = F3AD09A641D2E080
src/ui/QmlPlayerBridge.cpp    = FE601BC4E29ACFD7
src/media/BilibiliApi.cpp     = 7472EAC387166932
```

### Impact on non-Bilibili functions (check after user inquiry)

| project | Influence | evidence |
|---|---|---|
| main tick loop | **can be ignored** | `tickBiliList` When idling, only make a bool judgment once and then return |
| BilibiliPage resident | How many MB of RAM | QML object is resident (original design by the author), all Timers have `running` guard |
| Column cache cardCache | Hundreds of KB | One card array per column |
| Local playback / professional mode / settings / capture / streaming | **none** | Relevant code paths are not involved |

Three Timer guards:
```qml
detailFillTimer: repeat false → trigger only once
biliPlaying Timer: running: root.biliPlaying → only when Bilibili is playing
qrPoll: running: session && root.current → only when scanning the QR code and on the Bilibili page
```
---


### Baseline v18 (2026-10-24 13:30)

Based on v17: ** Bilibili details page opens faster** + **Coin failure prompts are clearer**.

### Change No. 19: Detail page loading optimization

**Problem**: When you click on a video to enter the details page, there is an obvious feeling of waiting.

**Root cause**:`openVideo()` There are **6 serial synchronous HTTPS requests**, all in the GUI thread, and the interface is unresponsive throughout.

```qml
detail      = bilibiliVideoDetail(bvid)        // ① /x/web-interface/view
qualities = bilibiliQualities(bvid, 0) // ② playurl (may also include wbi)
resumeAt = bilibiliResumeAt(bvid, 0) // ③ Request view again internally!
interaction = bilibiliInteractionState(bvid)   // ④
related     = bilibiliRelated(bvid)            // ⑤
loadDanmaku() // ⑥ (when the Danmaku switch is turned on)
```

**After optimization**: 3 blocks + 3 delays.

| Stage | content |
|---|---|
| Blocking (required for page)| `detail` / `qualities` / `resumeAt` |
| postpone (`Timer{interval:0}`)| `interaction` / `related` / `danmaku` |

**key:`resumeAt` No more repeated requests**

New `bilibiliResumeAtCid(bvid, cid)`: 
```cpp
double QmlPlayerBridge::bilibiliResumeAtCid(const QString& bvid, qlonglong cid) {
    // Without adjusting biliVideoPage, cid is brought from detail.parts by the caller.
    if (cid <= 0) return -1.0;
    return media::biliResumePosition(bvid.toStdWString(), cid);
}
```

turn out to be `bilibiliResumeAt` There is inside `biliVideoPage(bvid)`, is a complete view request;
and `detail.parts` There is already cid** in here, waiting for a round trip is in vain.
The same is used when switching points P `parts[index].cid`. 

> **Current situation (2026-10-25)**:`bilibiliResumeAtCid` Removed along with other synchronous methods, use asynchronous instead
> `bilibiliRequestResumeAt(bvid, cid)`, the result is `bilibiliResumeReady` Back to QML.
> The above paragraph is a record of the time and is left as background.

**Security measures for deferral**: Check after each deferral request `root.view !== "detail"`, 
No more requests will be sent after the user has left.

### Change 20: Coin failure prompt

`checkCode()` for `-401` Special branches added:

Before change:`Coin failure (code=-401): illegal access`
After modification:`Coin investment failed: Bilibili's risk control rejected this operation, please go to the web page to complete; likes and collections of the same account will not be affected`

#### Baseline v18 hash

```
veyra_qml_ui.exe              = 852AA37585397022
veyra_qml_ui.exe.p5           = 852AA37585397022
qml/Veyra/BilibiliPage.qml    = FAC1BDFD0BCBBF0A
include/veyra/ui/QmlPlayerBridge.h = 15FEEB24289BE4F7
src/ui/QmlPlayerBridge.cpp    = D3E8B2560752A06C
src/media/BilibiliApi.cpp     = 7472EAC387166932
```

---

> **Why the coin function is not available** → The complete research has been moved to the first section of this article
> "1. Unresolved issues and known limitations → Technical analysis of coin failure".
> Conclusion: Bilibili server’s risk control on this account is not a code defect; unless Bilibili relaxes risk control or switches to
> App OAuth (high cost, no guarantee of success).


### Baseline v17 (2026-10-24 12:40)

Based on v16, **column independent caching** has been added to the Bilibili page. Pure QML.

### Change 18: Independent caching of columns

**Problem**: Clicking any column in the left column will re-request Bilibili, including columns that have already been viewed.

**Root cause**:`root.cards` All columns share the same array.
```
Enter home page recommendation → cards = recommended data
Click "Popular" → cards = popular data ← recommended data is overwritten
Click back to the home page for recommendations → Determine there is no cache → Request
```

**Implementation**: Add a new cache table and store it by column key.

```qml
property var cardCache: ({})
```

| Column | cache key |
|---|---|
| Home page recommendation | `home` |
| Popular | `popular` |
| Follow the news | `follow` |
| History | `history` |
| See you later | `watchlater` |
| **My Collection** | `fav:<folder ID>`(Each favorite is independent)|
| **search** | `search:<keyword>`(each search is independent)|

### refresh strategy

| operate | Behavior |
|---|---|
| Click on any column in the left column | **Use cache to switch instantly** |
| Switch favorites folder | Switch folders you have viewed instantly |
| Search the same keyword repeatedly | Use cache |
| Click "Refresh" | Force reload of current column |
| Entering the Bilibili page for the first time | Mandatory (no cache reusable)|
| Click the "Search" button | Mandatory (explicitly required to search)|
| Scan code to log in successfully | **Clear all caches** + Refresh (account permissions changed)|
| Log out | **Clear all caches** (old account data)|

#### Baseline v17 hashes

```
veyra_qml_ui.exe              = 5E31FA77943105BF
veyra_qml_ui.exe.p5           = 5E31FA77943105BF
qml/Veyra/BilibiliPage.qml = 7EF41232D7B9D0E7 ← The only change this time
qml/Veyra/Main.qml            = FC9399240F5D785B
src/ui/QmlPlayerBridge.cpp    = 7E8A0A1B851385E9
src/media/BilibiliApi.cpp     = E9C6E6C67EDC65D3
src/media/DemuxSession.cpp    = 69E9092E1C128EDD
src/media/BilibiliResolver.cpp= 0B79E65B08E8F030
src/media/DanmakuOverlay.cpp  = EBA91C2B3FCFB48A
```

### Known unresolved issue: The search box does not respond when pressing Enter (existing, not introduced this time)

**Phenomenon**: After entering keywords in the search box and pressing Enter, the search is not executed; clicking the "Search" button works normally.

**Also exists in baseline v16** (Same there `onAccepted: root.doSearch()`). 

**Diagnostic evidence (log added by C++ eventFilter)**:
```
[ui-keys] key=16777249 isWindow=true focus=QQuickRootItem
```
- `key=16777249` = `Qt::Key_Control`, only the Ctrl key, typed letters and carriage return are not entered in the eventFilter**
- `focus=QQuickRootItem`: **The focus is on the root node of the window, not on the search box**

**Tried 4 options, all failed**:
1. `TextInput.onAccepted` - does not trigger
2. `Keys.onReturnPressed` / `onEnterPressed` - does not trigger
3. Use instead `Basic.TextField`(Project mainstream control, used in 18 places) - not triggered
4. `Main.qml` window level `Shortcut` + `searchFieldFocused` Judgment - not triggered (focus judgment is false)

**Conclusion**: This is a focus chain issue, not an API usage error. **Alternative: Use the Search button** (Fully functional).

To completely solve the problem, you need to troubleshoot the Qt focus chain (`Window.activeFocusItem`, `focusScope` level),
or reference `PlaybackRateDialog.qml` approach - it is `onOpened` time tune `forceActiveFocus()`, 
But BilibiliPage is a permanent page, there is no `onOpened` opportunity.
---

> **Summary of known issues** → Has been moved to the first section of this article "1. Unresolved issues and known limitations"
> (Sort by "Does anyone need to check again?": those that can be reproduced, have a diagnosis, and have alternatives are ranked first).


### Baseline v16 (2026-10-24 11:00)

Based on v15, the **Bilibili barrage master switch** is added, and the **exe is replaced with a fully clean and rebuilt version**.

### Change 17: Barrage master switch

**Requirement**: Add a barrage switch to Bilibili's playback settings. If it is turned on, new videos will have barrage, and if it is turned off, it will not.

**C++ (only change, 1 line)**:`setPreference` Add to whitelist `biliDanmaku`. 

```cpp
static const QStringList flags{..., "biliAutoCdn", "biliDanmaku"};
```

**Key Pitfalls**:`setPreference` With explicit whitelisting, unlisted keys go `else { return false; }`
**Silent rejection**, no error reported. So when I clicked the switch for the first time, there was no response - it was not a UI problem, it was C++ rejection.

**QML (three places)**:

| Location | content |
|---|---|
| property | `readonly property bool danmakuDefault: !!veyra.preferences.biliDanmaku` |
| | `property bool danmakuOn: danmakuDefault` |
| function | New `loadDanmaku()` / `unloadDanmaku()`, the setting switch is shared with the details page button |
| `openVideo` | `if (root.danmakuDefault) root.loadDanmaku()` |

**UI Layout** (specified form):
```
Barrage [●]
When the video is opened, the barrage is loaded; after it is closed, the new video does not have the barrage, and the details page can also be opened and closed separately.
```
The title and switch are on the same line (`RowLayout`), the next line of description text (`ColumnLayout`). 

### Big discovery: C++ changes must be fully rebuilt (to avoid crashes)

**Phenomenon**: Use after changing C++ `build-nv` Incremental compilation will crash when you click playback `0xC0000005`. 
5 times in total:`0x3AEB5D` / `0x3AED7D` / `0x3AE56D`(x2) / `0x3AE35D`, all within the 2.6KB area.

**Troubleshooting process**:
1. All 41 dumps are analyzed: the crash threads are all GUI main threads, and the addresses are concentrated in the same area.
2. Discover `build-nv` Li obj time span 2026-10-04 ~ 2026-10-24
3. **It crashes even if only one line of string constants (whitelist) is changed**, it has nothing to do with the playback path - proving that it is not my code problem
4. Comparison of three builds (same source code 36/36 consistent):

| exe | How to build | size | result |
|---|---|---|---|
| `BCB218CA` | Baseline (early build) | 7,646,208 | ✅ |
| `E00CA2BB` | **Incremental Renumber** (2 obj) | 7,647,744 | ❌ Click play and crash |
| `1029509D` | Full clean rebuild | 7,646,720 | ✅ |
| `F6BDBA89` | Full reconstruction + barrage switch | — | ✅ |

**Conclusion**: Incremental compilation only recompiles 1-2 objs, and is mixed-linked with 340 old objs,
Produces ABI-inconsistent binary → access violation. **Not a problem with the porter's code. **

### The correct process for changing C++ in the future (important)

```bash
# Disabled: build-nv incremental compilation (will mix in old obj)
# Correct: full rebuild in clean build directory
cd /d/DSH/.dsh-tmp/veyra-cleanbuild
ninja -t clean && ninja veyra_qml_ui # About 10-15 minutes, 227 compilation units
```

`veyra-cleanbuild` is from `build-nv` Copied standalone build directory,
The configuration is exactly the same but the product is clean and proven to be reliable.

#### Baseline v16 hash

```
veyra_qml_ui.exe = F6BDBA8954C28D4A ← Full reconstruction, reproducible
veyra_qml_ui.exe.p5               = F6BDBA8954C28D4A
qml/Veyra/BilibiliPage.qml        = 08EF8942F909A20C
qml.p5/Veyra/BilibiliPage.qml     = 08EF8942F909A20C
src/ui/QmlPlayerBridge.cpp = 7E8A0A1B851385E9 ← Add biliDanmaku to the whitelist
src/media/BilibiliApi.cpp         = E9C6E6C67EDC65D3
src/media/DemuxSession.cpp        = 69E9092E1C128EDD
src/media/BilibiliResolver.cpp    = 0B79E65B08E8F030
src/media/DanmakuOverlay.cpp      = EBA91C2B3FCFB48A
qml/Veyra/Main.qml                = FC9399240F5D785B
```

### backup

The old baseline exe (working but not reproducible) is backed up at:
```
<Local notes>\bili-audit2\baseline-exe-backup.exe = BCB218CAC229A3A7
```

### v16 cumulative function

```
17 fixes/features:
Playback core Bilibili can play / recover from network disconnection / CDN retry guard / switch back to the details page after playing
Bilibili functions favorites / watch later / b23 short link / image quality points / lazy loading / scan code to log in
          Continue broadcast (read Bilibili history)/Dynamic play button/View history report/Barrage master switch
Secure Cookie DPAPI Encryption
Performance Danmaku memory leak/log refresh
Interface Full-screen exclusion of bili pages / ComboBox true binding / Unified UI style / 5-column adaptive grid
```
### Baseline v16 revision (2026-10-24 11:50)

**exe updated to `5E31FA77`**(User testing passed).

Reason: v16 is used for initial curing. `F6BDBA89`, it comes from `.dsh-tmp\veyra-cleanbuild`. 
The build directories are now unified into `<old project directory>\build`, re-deploy after full build, user verification is available.

```
veyra_qml_ui.exe    = 5E31FA77943105BF   ← 
veyra_qml_ui.exe.p5 = 5E31FA77943105BF
qml/Veyra/BilibiliPage.qml = 08EF8942F909A20C (unchanged)
```

### Build directories have been unified (important)

Removed two redundant build directories:

| Table of contents | size | reason |
|---|---|---|
| `<old project directory>\build-nv` | **1,000 MB** | obj time span 10-04~10-24 (20 days), **is the root cause of 5 playback crashes** |
| `<Local note>\veyra-cleanbuild` | **391 MB** | Temporary location, replaced by the new build directory |

Now the **only build directory**:
```
<old project directory>\build        320 MB
  132 objs, all from the same full build
  build.ninja no old path remains
  CMakeCache points to itself
```

### Measured construction time (corrected previous erroneous statement)

Previously, the README wrote "10-15 minutes for full consumption" which was **wrong**. Actual test:

| scene | Order | Actual measurement time |
|---|---|---|
| No changes (only QML copied)| `ninja veyra_qml_ui` | **0.46 seconds** |
| Change a.cpp | `ninja veyra_qml_ui` | **9.5 seconds** |
| Full size (227 compilation units)| `ninja -t clean && ninja veyra_qml_ui` | **1 minute 24 seconds** |

**Conclusion**: Incremental compilation can be used with confidence (10 seconds), and the full amount (1.5 minutes) is only required when modifying files.

### The right workflow

```bash
# Only change QML (no need to compile)
cp qml/Veyra/*.qml <deployment package>/qml/Veyra/
cp qml/Veyra/*.qml <deployment package>/qml.p5/Veyra/

# Change.cpp (increment, 9.5 seconds)
cd <old project directory>\build && ninja veyra_qml_ui

# Change to.h or not sure (full volume, 1.5 minutes)
cd <old project directory>\build && ninja -t clean && ninja veyra_qml_ui
```

### Deployment must be written in all four locations

```
veyra_qml_ui.exe ← main exe
veyra_qml_ui.exe.p5 ← P5 version (the startup script will overwrite the main exe with this)
qml/Veyra/*.qml
qml.p5/Veyra/*.qml ← startup script /MIR will overwrite qml/ with this
```

**Users please use `Start-P5 repair version.cmd` Start**: It will replace the P5 shader, synchronize qml.p5, with the correct `--data-dir`. 

### Disk Cleanup Records (2026-10-24)

| batch | content | release |
|---|---|---|
| temporary directory | 14 (dsh-im-sandbox 627MB, bili-verify 202MB, etc.)| 1,034 MB |
| log/dump | 77 files | 123 MB |
| Build directory | build-nv + cleanbuild | 1,391 MB |
| **total** | | **Approx. 2,548 MB** |

**All files go to the Recycle Bin** and can be restored from the Recycle Bin.

Reserved directories:
```
<old project directory>\build 320 MB unique build directory
<Local notes>\veyra-baseline 19 MB baseline
<Local notes>\bili-audit2 9 MB with baseline exe backup
<Local notes>\newbv 1 MB newBV reference implementation
```
---


### Baseline v15 (2026-10-24 00:20)

Based on v14, replace the **native controls on the Bilibili page with author-designed system components**. Pure QML.

### The 16th fix: Bilibili page UI style unified

**Question**: Bilibili page uses Qt native `Button` / `ComboBox`, they follow the system theme and appear as
**Dark text on white background**, completely inconsistent with Veyra’s dark style. User screenshot pointed out.

**change**:

| turn out to be | Replace with | quantity |
|---|---|---|
| `Button` | `VButton` | 16 places |
| `ComboBox` | `VSelect` | 2 places |

**Button list**:
- Left column: Log out/Scan QR code to log in
- Top: search, refresh
- Bilibili settings: − plus / − minus (`implicitWidth: 34` narrow button)
- Details page: ← Return
- Details page: Like, vote, collect, watch later, view comments
- Favorites selection: Favorites (`primary: true`),Cancel(`ghost: true`)
- Play line: Play/continue last played (`primary: true`), play from the beginning, barrage switch

**Drop down box list**:
- Score P:`value` from `selectedPart` derived
- image quality:`value` from `selectedQuality` derived

**Incidentally simplified logic**:
`VSelect` use `value` + `options`(Normal binding), the original is no longer needed
`currentIndex = Qt.binding(...)` Rebind manually because `value` Read the latest for each evaluation
`selectedPart` / `selectedQuality`, itself will not fail.

**User Acceptance**: Passed (screenshot confirmation).

#### Baseline v15 hash

```
veyra_qml_ui.exe = BCB218CAC229A3A7 (not recompiled)
veyra_qml_ui.exe.p5               = BCB218CAC229A3A7
qml/Veyra/BilibiliPage.qml = FB419776F994E009 ← The only change this time
qml/Veyra/Main.qml                = FC9399240F5D785B
src/ui/QmlPlayerBridge.cpp        = C3142FF70CD12755
src/media/BilibiliApi.cpp         = E9C6E6C67EDC65D3
src/media/DemuxSession.cpp        = 69E9092E1C128EDD
src/media/BilibiliResolver.cpp    = 0B79E65B08E8F030
src/media/DanmakuOverlay.cpp      = EBA91C2B3FCFB48A
```

### v15 cumulative functional status

```
16 fixes + 3 new features:

Playback core Bilibili can play / recover from network disconnection / CDN retry guard / switch back to the details page after playing
Bilibili functions favorites / watch later / b23 short link / image quality points / lazy loading / scan code to log in
          Continue broadcast (read Bilibili history) / dynamic play button / watch history report
Secure Cookie DPAPI Encryption
Performance Danmaku memory leak/log refresh
Interface Full-screen exclusion of bili pages / ComboBox true binding / Unified UI style
```

### Known limitations that still exist

| question | alternative |
|---|---|
| Flash the beginning once again + buffer twice | none(`EngineController::open` Specifying starting position is not supported)|
| After playing, click the play bar button and it will get 403 | Go back to the Bilibili page and click play again / use "play from the beginning"|
| When switching pages after playing, only the natural end can be detected. | Active stop requires manual switch back |
| Bilibili in-page play + Esc to exit | **Abandoned**, Qt Shortcut cannot receive Esc in full screen |
---


### Baseline v14 (2026-10-23 23:58)

Based on v13, ** Bilibili automatically switches back to the details page after the video is played**.

### Fix 15: Switch back to the details page after playing

**Requirement**: Since clicking to play can automatically jump to the minimalist page, it should also automatically switch back to the Bilibili page after playing.

**Implementation: Pure QML, zero C++ changes. **

The reason is that the C++ side `openPath` Three crashes after four recent changes (see failure record below),
Use QML to read it instead `veyra.position` / `veyra.duration` Test yourself.

```qml
property bool biliPlaying: false
property real lastSeenPosition: 0

function playSelected(fromStart) {
    ...
    root.biliPlaying = true
    root.lastSeenPosition = 0
    veyra.bilibiliPlay(...)
}

Timer {
    interval: 500
    repeat: true
    running: root.biliPlaying
    onTriggered: {
        const pos = veyra.position
        const dur = veyra.duration
        if (dur <= 0) return
        if (pos > 0.1) root.lastSeenPosition = pos
        if (root.lastSeenPosition > 1 && pos >= dur - 0.4) {
            root.biliPlaying = false
            root.requestPage("bili")
        }
    }
}
```

**Key Design**:
- `lastSeenPosition > 1` Ensure that it is judged to be over after it has actually been played (position=0, duration undetermined when first opened)
- `pos >= dur - 0.4` Determined to finish broadcasting
- Set immediately after triggering `biliPlaying = false`, Timer stops, only cuts once
- `requestPage("bili")` is a ready-made signal (`Main.qml:316` picked up `onRequestPage: p => root.goPage(p)`)

**User Acceptance**: Passed.

**Known limitations**: Only "play to the end" can be detected, "user actively stops" cannot be detected (requires C++ signal).

#### Baseline v14 hash

```
veyra_qml_ui.exe = BCB218CAC229A3A7 (same as v13, not recompiled)
veyra_qml_ui.exe.p5               = BCB218CAC229A3A7
qml/Veyra/BilibiliPage.qml = F31C2014F8BDE03B ← The only change this time
qml/Veyra/Main.qml                = FC9399240F5D785B
src/ui/QmlPlayerBridge.cpp        = C3142FF70CD12755
src/media/BilibiliApi.cpp         = E9C6E6C67EDC65D3
src/media/DemuxSession.cpp        = 69E9092E1C128EDD
src/media/BilibiliResolver.cpp    = 0B79E65B08E8F030
src/media/DanmakuOverlay.cpp      = EBA91C2B3FCFB48A
```

### Failure record: The abandoned "Bilibili in-page screen + Esc to exit" plan

**Requirement**: After clicking play, stay on the Bilibili page to play, move the minimalist control bar over, and exit with Esc.

**Try process**:
1. change `Main.qml` of `videoRect`, let the bili page return to the real screen area → partially successful (the screen appears on the right)
2. Plus full width coverage + `Shortcut` Esc to exit → **Esc has no effect at all**
3. Troubleshooting:`playingVideo` The flag is indeed true (log proof), the two Esc Shortcut conditions are mutually exclusive,
   `FullscreenBar` statement `Qt.WindowDoesNotAcceptFocus`, the video window is `WS_CHILD` child window
4. Conclusion: ** Qt in full screen state `Shortcut` Esc** not received, reason unknown

**Rolled Back**. To use this function, you must switch to C++ `eventFilter` (`QmlPlayerBridge.cpp:8049`), 
But that's where crashes occur.

**Technical Constraints Record (Important)**:
- The native video window (HWND) is always drawn on top of QML, and **QML buttons placed within the screen cannot be clicked**
- The control bar of the minimalist page relies on **independent top-level window** (`FullscreenBar.qml`, `Qt.Tool | Qt.WindowDoesNotAcceptFocus`)solve
- To make playback controls on the Bilibili page, you need to open a separate window, which is a C++ change.
---


### Baseline v13 (2026-10-23 22:21)

Based on v12, **Bilibili Continue** and **Dynamic Play Button** are added.

### Fix 13: Bilibili video resumption

**Problem**: Veyra playing Bilibili videos always starts from 0 seconds and will not continue from the last time you watched it.

**reason**:`rememberPosition()` There is one `QFileInfo(file).isFile()` Judgment, only record local files;
Bilibili broadcasts the CDN network address.`isFile()` Returns false so the position is never logged.

**Implementation** (cross-end synchronization, read Bilibili’s own history):

| Location | effect |
|---|---|
| `BilibiliApi.cpp` New `biliResumePosition()` | check `/x/web-interface/history/cursor`, match with bvid + cid |
| `bilibiliPlay()` | Check once before opening and save the result `biliResumeAt` |
| `tickSubtitles()` | Wait until the session is actually running `seekTo(at)` |

**Judgment Rules**:
- Not in history (never watched it) → -1, broadcast from the beginning
- `progress <= 0`(opened but not read) → -1
- `progress >= duration - 2`(Finished reading) → -1
- Otherwise → return progress (seconds)

**Use cid instead of bvid to match**: Multi-part P videos have different progress for each part-P and cannot be mixed.

### Fix 14: Dynamic play button

The original button on the details page is called "Play (using Veyra enhanced pipeline)", and users cannot tell the difference between it and "Play from the beginning".

**Change to**:

| Condition | button text |
|---|---|
| Has historical progress | Continue from last playback (1:00)|
| No | play |

**accomplish**:
- New `Q_INVOKABLE double bilibiliResumeAt(bvid, pageIndex)`, check once when QML loads details
- Check again when switching points P (the progress of each point P is different)
- New `formatSeconds()` Format seconds into `m:ss`

#### Baseline v13 hash

```
veyra_qml_ui.exe              = BCB218CAC229A3A7
veyra_qml_ui.exe.p5           = BCB218CAC229A3A7
src/ui/QmlPlayerBridge.cpp    = C3142FF70CD12755
src/media/BilibiliApi.cpp     = E9C6E6C67EDC65D3
include/veyra/media/BilibiliApi.h      = 89EDC1BE8C0D1BD8
include/veyra/ui/QmlPlayerBridge.h     = 916B057FFD55B5DE
qml/Veyra/BilibiliPage.qml    = 00CBF75117558637
qml/Veyra/Main.qml            = EEB0C08D9804A7F2
src/media/DemuxSession.cpp    = 69E9092E1C128EDD
src/media/BilibiliResolver.cpp= 0B79E65B08E8F030
src/media/DanmakuOverlay.cpp  = EBA91C2B3FCFB48A
```

### Known defects of v13 (found in actual testing)

**Buffering twice during resumption. **

Log timing (taking 26 seconds after starting broadcast as an example):
```
14:26:01.028 net-session opened ← Open connection from 0 seconds
14:26:01.090 prebuffering -> playing ← 1st buffering (0 seconds)
14:26:03.311 seek to 26000 ms ← seek after 2.2 seconds
14:26:03.722 prebuffering -> playing ← 2nd buffering (target)
```

**Reason**: Original by the author `EngineController::open()` Specifying the starting position is not supported.
It must be opened (buffered from 0) before it can be sought (buffered again).

**Attempt to repair failed record (important, don’t repeat it)**:
1. First time: change `PlayerOptions` add `startSeconds` pass in `seekSeconds_` → The measured buffer is still there twice
2. The second time: through 4 layers (EngineController → SourceOpenDesc → MediaFileSource → DemuxSession)
   exist `openContext` directly after `av_seek_frame` → **The user clicks playback and crashes directly**
3. The third time: change to the author `resumeSession` mechanism + local `positions` map (bili:bvid:cid is key)
   → **Crash**
4. The fourth time: only change `bilibiliPlay` Local first read + `flushBiliWatchProgress` Save locally → **Crash**

**Three crashes out of four attempts, the crash addresses are all in `0x3AE5xx~0x3AEDxx`(within 2KB),
Same form:`[bilibili] play` Success → `[open] headers=` →Crash after 0.37 seconds. **

None pdb/cdb cannot be located symbolically. **Conclusion: There are ununderstood problems in this area, so stop trying. **

### After playing, click the play bar button → 403 (**Repaired on 2026-10-25**)

**Root cause**:

`togglePlayPause()` inside:
```cpp
if (liveKind == "url" && (transport == Ended || ...)) {
    openNetworkAddress(sourceLabel); // Reopen with old CDN address → Address has expired → 403
    return;
}
```

When playing Bilibili `liveKind = "url"`, so after playing, the expired address will be reused. The Bilibili CDN address has a time-effective signature.
Expiration returns 403 Forbidden.

**Why was it difficult to repair in the first place**: This branch is in `togglePlayPause()` forward position, directly `return` dropped,
So any Bilibili judgment added behind it won't reach. And add to the attempts elsewhere (change `EngineController::open()`
Support starting position) has caused crashes.

**Final solution**: Put the Bilibili judgment **before this branch** and press the remembered `bvid/cid/ image quality` Re-parse.

```cpp
// At the beginning of the function, before all network addresses are processed
if (biliSourceActive && !biliReplayBvid.isEmpty() && biliReplayCid > 0
    && (s.transport == T::Ended || !s.running)) {
    bilibiliPlayCid(biliReplayBvid, biliReplayCid, biliReplayQuality, /*fromStart=*/true);
    return;
}
```

broadcast from the beginning (`fromStart=true`): When the playback is finished, the position is at the end. If the continued playback position is used, it will end immediately.

**Didn't touch the engine**, just adjusted it `togglePlayPause()` Distribution order, so there is no risk of crashing back then.

### known but accepted behavior

- The window position will change after exiting in full screen (original design by the author, the user decided to keep it)
- After playing and replaying, you need to take the above two alternative paths.
---


### Baseline v12 (2026-10-23 22:00)

12 fixes total. Newly added: Bilibili viewing history reporting.

### Fix 12: Watch history reported

Background: After Veyra plays a Bilibili video, the Bilibili history is not updated - because it was never reported.
The method of newBV is to beat every 15 seconds; here is a simplified version (select),
Only report when switching/opening/closing to avoid interface stutter every 15 seconds (Bilibili requests are executed synchronously on the GUI thread).

accomplish:

| Location | effect |
|---|---|
| tickSubtitles() every 16ms | Continuous caching during playback biliWatchLastPos / biliWatchDuration |
| bilibiliPlay() starts | Report the progress of the previous video |
| openPath() begins | Report (overwrite local file/URL switching)|
| ~QmlPlayerBridge() | Report when closing the program |
| BilibiliApi.cpp New | biliReportWatchProgress() -> POST /x/click-interface/web/heartbeat |

Key design:
- When the broadcast reaches the end (position >= duration - 1), -1 is reported, and Bilibili marks it as "finished" (copied from newBV)
- Cache the playback position instead of reading the real-time snapshot: the engine may have split the session when flushing, and real-time reading is unreliable.
- Clear the status after reporting and will not report again.
- Silent on failure (log::warn), never affecting playback

End-to-end verification (real data):
```
Log: play BV1xbRhBKEfn -> watch progress reported played_time=13
       play BV1jfp76KEwB -> watch progress reported played_time=6
Bilibili History:
  BV1jfp76KEwB progress=6 <- consistent with log OK
  BV1xbRhBKEfn progress=13 <- consistent with log OK
```

Pitfalls (important): The first version used biliWatchReported to mark repeated reporting, but there was no way to reset it after setting it to true.
Causes all to be skipped from the second playback. The log shows that 5 videos were played and 0 reports were made.
The second version uses "cache location + clear status after reporting" to be correct.

#### Baseline v12 hash

```
veyra_qml_ui.exe              = 07D8F3BADE361E60
veyra_qml_ui.exe.p5           = 07D8F3BADE361E60
src/ui/QmlPlayerBridge.cpp    = B3B57616A243092C
src/media/BilibiliApi.cpp     = B3BD794131E014C8
qml/Veyra/Main.qml            = EEB0C08D9804A7F2
qml/Veyra/BilibiliPage.qml    = 6479A46EF1FC424C
src/media/DemuxSession.cpp    = 69E9092E1C128EDD
src/media/BilibiliResolver.cpp= 0B79E65B08E8F030
src/media/DanmakuOverlay.cpp  = EBA91C2B3FCFB48A
```

### User cookie status

DPAPI encryption is in effect: 662 bytes, prefixed by VBCK, no SESSDATA plaintext in the ciphertext.
(User re-login triggers encrypted write)

### Known limitations of simplified version reporting

- No real-time synchronization during playback: only reported when switching/off
- Close the browser page halfway through reading (without closing the program) -> the progress is not updated
- If real-time synchronization is required, a 15-second QTimer needs to be added, but this will cause periodic stutter.
---


### Baseline v10 (2026-10-23 21:05)

**10 fixes** accumulated. Actual measurement confirmed: Bilibili videos play normally, barrage is normal, full screen is operable,
The image quality is displayed correctly, the code is scanned and pages are cut without lag, and the request is not wasted during startup.

### Full repair list

| # | Location | content | Visible to users | Verification method |
|---|---|---|---|---|
| 1 | `Main.qml:172` | When leaving the bili page `videoHost.syncRect()` | ✅ **Bilibili videos can be played** | Actual measurement + log `pre-open: 1280x720` |
| 2 | `DanmakuOverlay.cpp:238` | `draw` beginning `active_.clear()` | ❌ Save memory 204MB/h→0 | Independent test: 3.41MB→0 |
| 3 | `QmlPlayerBridge.cpp:1609` | CDN retry plus `biliOpenGen` check | ❌ Eliminate timing hazards | Independent test: removed → retained correctly |
| 4 | `BilibiliApi.cpp:587` | Remove redundant owner overrides | ❌ Hidden danger cleaning | Real data: 40 zero differences |
| 5 | `Main.qml:231` | Full screen branch exclusion `bili` | ✅ **List can be operated after full screen** | Actual test + 7 pages exhaustive |
| 6 | `BilibiliPage.qml:1090` | image quality /minP ComboBox plus real binding | ✅ **The display is consistent with the actual** | Actual measurement (15 points P) + Qt assertion |
| 7 | `BilibiliPage.qml:59` | Start lazy loading | ✅ No request is sent during startup | Log: Start request count 0 |
| 8 | `BilibiliPage.qml:361` | Scan QR code to poll `running: session && root.current` | ✅ No page lag when cutting pages | Tested + Qt 5 assertions |
| 9 | `BilibiliApi.cpp:587` | (Same as 4)| | |
| 10 | `DemuxSession.cpp:1366/1287` | `failed_` Cleared when recover/seek succeeds | ⚠️ Need to disconnect from the Internet for testing, users have not tested it yet | Independent test 6 assertions all passed |

#### Baseline v10 hash

```
veyra_qml_ui.exe       = 264D6A72A55CF949
veyra_qml_ui.exe.p5    = 264D6A72A55CF949
qml/Veyra/Main.qml     = EEB0C08D9804A7F2
qml/Veyra/BilibiliPage.qml = 6479A46EF1FC424C
src/media/DemuxSession.cpp = 69E9092E1C128EDD
src/media/DanmakuOverlay.cpp = EBA91C2B3FCFB48A
src/ui/QmlPlayerBridge.cpp = C8CBFCFF0414A2E9
src/media/BilibiliApi.cpp = 3815BEC215AA192F
```

### Explicitly reserved author settings (do not change)

1. **After exiting full screen, the window position changes to the top** - `toggleFullscreen()` Restore only `visibility`, 
   x/y is not recorded. This is the author's original design, which the user decided to keep on 2026-10-23.
2. **`seek()` exist `failed_ && !autoReconnect` Return false** directly when automatic reconnection is turned off
    seek does not reconnect secretly, which conforms to the setting semantics. Fix 10 intentionally left this in place.

### Not fixed yet (sorted by remaining value)

| question | Location | Influence | risk |
|---|---|---|---|
| `bandwidthLow` Gate failure | `DemuxSession.cpp:611` | Weak network protection is not triggered (<0.33×bit rate)| 🔴 High (Network Core)|
| Synchronous network blocking UI | `QmlPlayerBridge.cpp` bilibili* | Open the video for tens of ms to several seconds | 🔴 High (architecture)|
| Cookie clear text placement | `BilibiliResolver.cpp:239` | Security Question | 🟡 Medium (need to scan the code again)|
| Barrage LRU cuts the budget in half at a time | `DanmakuOverlay.cpp:101` | Frame drops periodically when 4K+200% font size | 🟡 Medium |
| The barrage jump threshold of 2 seconds is too small. | `DanmakuOverlay.cpp:226` | UI pauses >2s, seek is misjudged, and the barrage is rearranged. | 🟢 Low |
| `biliRelated` Availability | — | Revised (Item 4)| |

### False positives refuted in this round of audit (important, to avoid repeated pitfalls)

| claim | actual |
|---|---|
| P0: `std::format(L"...")` Compilation error | The original text is a narrow string, and the compilation passes |
| P1: Cookie read disk 4096 bytes truncated | `while(ReadFile(...))` Loop to read EOF, measured 18088 bytes complete |
| P1: `csrfForm` Empty token returns `csrf=` | have `if (token.empty()) return {};` |
| P1: `liveBackCap_` permanent zoom | The subagent withdraws itself (cleared when entering Playing)|
| P2: `capacity`/`videoStarved_` | Subagents withdraw themselves (design trade-off)|

### Rollback method (available at any time, tested 3 times)

```bash
cd /d/DSH/.dsh-tmp/veyra-baseline
python restore.py # Just look at the differences
python restore.py --apply # Perform restore (no recompiling required)
```

---


### Baseline v6 (2026-10-23 20:35)

Contains 5 verified fixes. Actual measurement confirmed: Bilibili video plays normally, barrage is normal, no stutter,
After full screen, you can see and operate the Bilibili list normally.

### Five fixes

| # | Location | content | Visible to users |
|---|---|---|---|
| 1 | `Main.qml:172` | When leaving the bili page `videoHost.syncRect()` | **can be seen**: Bilibili videos are played directly from the Bilibili page |
| 2 | `DanmakuOverlay.cpp:238` | `draw` beginning `active_.clear()` | Can’t see (save memory 204MB/h → 0)|
| 3 | `QmlPlayerBridge.cpp:1609` | CDN retry plus `biliOpenGen` check | Invisible (eliminate timing hazards)|
| 4 | `BilibiliApi.cpp:587` | Remove redundant owner override rows | Can’t see (hidden danger cleaning)|
| 5 | `Main.qml:231` | Full screen branch exclusion `bili` Page | **can be seen**: Bilibili list can operate normally after full screen |

### Fix 5 exhaustive verification (1920x1080 full screen)

| page | before repair | After repair |
|---|---|---|
| **bili** | **1920x1080 (covers the screen)** | **0x0 (hidden screen)** |
| home / set | 0x0 | 0x0 |
| min / pro / node / exp | 1920x1080 | 1920x1080 |

Only the bili page changes, the remaining six pages behave exactly the same.

### Explicitly reserved author settings (not bugs, do not change)

**After exiting in full screen, the window position will change to the top, not the original position. **

- reason:`Main.qml:494-506` of `toggleFullscreen()` save/restore only `visibility`
   (`fullRestoreVisibility`), **never log the x/y coordinates of the window**.
- This is the author's original design and was not introduced to fix bugs.
- This applies to all pages (the same as min/pro/node/exp), not limited to bili pages.
- **User 2026-10-23 made a clear decision: follow the author's settings and not modify it. **
- If it needs to be repaired in the future: it needs to be recorded before entering full screen. `x`/`y`(may include width/height),
  Use when exiting `Qt.callLater` One frame delayed restore (on Windows `visibility` Switching and coordinate settings have
  Due to timing competition, the immediately set coordinates may be overwritten by the system).

#### Baseline v6 hash

```
veyra_qml_ui.exe       = 6327EFAF9E6C31C0
veyra_qml_ui.exe.p5    = 6327EFAF9E6C31C0
qml/Veyra/Main.qml     = EEB0C08D9804A7F2
qml.p5/Veyra/Main.qml  = EEB0C08D9804A7F2
DanmakuOverlay.cpp     = EBA91C2B3FCFB48A
QmlPlayerBridge.cpp    = C8CBFCFF0414A2E9
BilibiliApi.cpp        = 3815BEC215AA192F
```

### Known issues that have not yet been fixed (sorted by impact for subsequent reference)

| question | Location | Influence |
|---|---|---|
| Synchronous network blocking UI | `QmlPlayerBridge.cpp` bilibili* all | Open video 1.5-6 seconds stutter |
| 3 requests are issued immediately upon startup | `BilibiliPage.qml:59-62` | postpone first frame |
| Scan the QR code to poll and cut pages without stopping | `BilibiliPage.qml:344` | Blocks every second, up to 180 seconds |
| The image quality drop-down box display does not match the actual | `BilibiliPage.qml:1086` | After exchanging points, the display is inconsistent. |
| Full screen exit window position change | `Main.qml:494` | **Author's setting, has decided not to revise** |
| `bandwidthLow` Gate failure | `DemuxSession.cpp:611` | Weak network protection is not triggered (<0.33×bit rate)|
| `failed_` Never reset | `DemuxSession.cpp:865` | After being disconnected for a long time, seek cannot be rescued. |
| Cookie clear text placement | `BilibiliResolver.cpp:239` | Security issues (need to re-scan the code)|

---


### Baseline v5 (2026-10-23 20:20)

Contains 4 verified fixes. Actual measurement confirmed: Bilibili videos play normally, barrage is normal, and there is no stutter.

### four fixes

| # | Location | content | Visible effect | Verification basis |
|---|---|---|---|---|
| 1 | `qml/Veyra/Main.qml:172` | When leaving the bili page `videoHost.syncRect()` | **can be seen**: Bilibili videos are played directly from the Bilibili page | log `pre-open: 1280x720`(before repair `0x0` + error)|
| 2 | `src/media/DanmakuOverlay.cpp:238` | `draw` beginning `active_.clear()` | Can’t see (save memory)| Independent test: 1 minute 3.41MB → 0 |
| 3 | `src/ui/QmlPlayerBridge.cpp:1609` | CDN retry plus `biliOpenGen` check | Invisible (eliminate timing hazards)| Independent test: Pushed → Correctly retain new source |
| 4 | `src/media/BilibiliApi.cpp:587` | Remove redundant owner override rows | Can’t see (hidden danger cleaning)| Real data: 40 zero differences |

### Fix root cause of 1 (Important)

`bili` page `videoRect()` return `{width:0, height:0}`(This page is a browser, not a player).
`openPath` inside `emit navigate("min")` It is a synchronization signal, but the page cutting animation is `showTimer` Delay 150ms before `syncRect`. 
`preOpen()` Execute immediately on the same stack → read `0x0` → `main.cpp:1051` newspaper `no valid client rectangle` and return
→ **The native video window is not placed and playback fails**.

Correction method: put `bili` Join now `syncRect` list of pages (and `home`/`set` Similar, they are all pages without images).

### Fix 3 background

Original code `QTimer::singleShot(150, ...)` The retry lambda does not have any validation.
Change the video source within 150ms → try again to remove the new source, and `openPath` Cleared `pendingHeaders` → An address without Referer will result in 403.
Amendment:`openPath`/`openSourceUri` Increment `biliOpenGen`, compare within lambda, and give up if inconsistent.

### Baseline hash

```
veyra_qml_ui.exe       = 6327EFAF9E6C31C0
veyra_qml_ui.exe.p5    = 6327EFAF9E6C31C0
qml/Veyra/Main.qml     = A5F6305FC0029B9E
qml.p5/Veyra/Main.qml  = A5F6305FC0029B9E
DanmakuOverlay.cpp     = EBA91C2B3FCFB48A
QmlPlayerBridge.cpp    = C8CBFCFF0414A2E9
BilibiliApi.cpp        = 3815BEC215AA192F
```

### Rollback capability tested again (v5)

1. Past `BilibiliApi.cpp` Append garbage lines → md5 `3815bec2...` → `3b7bf470...`
2. `python restore.py` Check out "1 file needs to be restored"
3. `python restore.py --apply` recover
4. md5 return `3815BEC215AA192F`, the junk row disappears ✅

### Known issues not yet fixed (sorted by impact)

| question | Location | Influence |
|---|---|---|
| Synchronous network blocking UI | `QmlPlayerBridge.cpp` bilibili* all | It takes 1.5-6 seconds to stutter when opening a video, and it will take longer on a slow network. |
| 3 requests are issued immediately upon startup | `BilibiliPage.qml:59-62` | postpone first frame |
| Scan the QR code to poll and cut pages without stopping | `BilibiliPage.qml:344` | Blocks every second, up to 180 seconds |
| The Bilibili page video window fills the screen when full screen | `Main.qml:231` | The list cannot be seen after pressing F11 |
| The image quality drop-down box display does not match the actual | `BilibiliPage.qml:1086` | After exchanging points, the display is inconsistent with the actual value. |
| `bandwidthLow` Gate failure | `DemuxSession.cpp:611` | Weak network protection is not triggered (below 0.33×bit rate)|
| `failed_` Never reset | `DemuxSession.cpp:865` | Even after being disconnected from the Internet for a long time, seek cannot save me. |
| Cookie clear text placement | `BilibiliResolver.cpp:239` | Security issue (need to re-scan the code to fix)|

---


### Baseline v2 update (2026-10-23 19:15)

Bundle **`dovi-el-gpu` Log refresh fix** merged into baseline.

### Fix content

`src/pipeline/EnhanceGraph.cpp:2528` The original judgment conditions are flawed:

```cpp
if (p7BoundCount <= 3 || ...) // p7BoundCount is always 0 → always true → print every frame
```

Ordinary Bilibili HEVC film sources are not satisfactory `p7Ready_ && doviElFrame_ && uploadElLuma()` Three conditions,
`p7Bound` Always false, the counter is always 0, so **write one line for each frame**
`[dovi-el-gpu] bound=0 frames=0 ready=0 el=0`. 

Modification: Add `p7Bound &&` Precondition, only printed when the enhancement layer is actually bound.

### Actual measurement effect

| index | before repair | After repair |
|---|---|---|
| `dovi-el-gpu` number of items | 5432 (64%) | **0** |
| Total number of log lines | 8491 | **918** |
| Log size | 1.29 MB | **0.20 MB** |
| `stalls` | 0 | 0 (no degradation)|
| `bandwidthLow` | false | false |
| `seek` first frame | 345ms | Not tested (no seek this time)|

#### Baseline v2 hash

```
veyra_qml_ui.exe      = 54552D4A453A4520
veyra_qml_ui.exe.p5   = 54552D4A453A4520
EnhanceGraph.cpp      = 04CB44FA5BF8AEC9
```

### Rollback capability has been verified by actual testing

1. deliberately `EnhanceGraph.cpp` append garbage lines → md5 becomes `45490720...`
2. `python restore.py` Correctly checks out "1 file needs to be restored"
3. `python restore.py --apply` Perform recovery
4. md5 back after recovery `04CB44FA5BF8AEC9`, the garbage row disappears

**Conclusion: This set of baselines is really usable, not a decoration. **

---



---

## 3. Original description (keep it as is)

### what is this for

Completely archive the code and deployment package at this moment. If it is changed in the future, a single command can restore it to a state where it can play normally.


### Directory contents

| content | Location | quantity |
|---|---|---|
| Source code snapshot | `src-snapshot/` | 35 files |
| Deployment package snapshot | `deploy-snapshot/` | 124 files (exe + all QML)|
| Source code list | `manifest.json` | Contains MD5 of each file |
| Deployment checklist | `deploy-manifest.json` | Contains MD5 of each file |
| recovery script | `restore.py` | See below |


### How to restore

```bash
cd /d/DSH/.dsh-tmp/veyra-baseline

# 1) Check first (do not change any files)
python restore.py

# 2) Execute recovery after confirmation
python restore.py --apply
```

The script only restores files with inconsistent MD5, and leaves consistent files intact. Just start the program directly after restoring, **no need to recompile** (the exe is also restored together).


### Key states included in the baseline

### exe
```
veyra_qml_ui.exe      = 807E76FDC3F737C7
veyra_qml_ui.exe.p5   = 807E76FDC3F737C7
(.orig author original untouched = 1C111E8724F529FC)
```

### Included Bilibili feature fixes
- Favorites selector (click Favorites to pop up the selection folder)
- Watch later/Collection status correction (bvid used as aid bug)
- b23.tv short chain expansion
- `pending*` Field leak fix (local video no longer inherits Bilibili audio address)
- Relevant recommended heights are calculated based on the actual number of columns
- Clean up old barrages when splitting P
- The "Bilibili" icon at the top is changed to the word B

### Rolled back, not within baseline
- Barrage type filter switch (scroll/top/bottom)
- The default font size for barrages is 175% (the baseline is 100%)
- seek threshold adaptive
- Select node for starting broadcast speed test
- `Main.qml` The bili syncRect fix


### ⚠️ Known issues (also present in baseline)

1. **An error may occur when playing from the Bilibili page**
   `Main.qml:172` original `if (prev === "home" || prev === "set")` Missed `bili`, 
   And the bili page `videoRect()` Returns 0x0, resulting in `pre-open` Got 0x0.
   Modification: Change to `if (prev === "home" || prev === "set" || prev === "bili")`. 
   (It has been verified to be valid, but it requires rolling back to the 17:55 state, so it is not within the baseline)

2. **Network Rate Measurement Flaw**
   `DemuxSession.cpp:553` of `serverRateLocked()` use
   "Decapsulation bytes ÷ av_read_frame time consumption" measures packet spitting rate rather than network bandwidth.
   Actual measurement comparison: the same FFmpeg library and the same address, ffmpeg.exe is 32 times faster, node curl is 61 MB/s,
   But Veyra logs show 0.2 MB/s.
   **Not fixed** as it may cause new instability.


### Related logs

```
<old project directory>\Veyra-2.1.0-NVIDIA-win64-portable\logs\veyra-qml.log
```


### Medium

- This snapshot is in `.dsh-tmp` Next, the user decides when to clean up
- Don't delete `src-snapshot/` and `deploy-snapshot/`, otherwise the baseline is invalid
- The baseline only covers Bilibili module related files and does not include third-party libraries and build products.
---


### End of session (2026-10-23 21:30)

**User decision: The remaining problems will not be fixed. Use it for a period of time and then discuss the problems after discovering them. **

### Final state: Baseline v11, 11 fixes

```
veyra_qml_ui.exe              = BCAE9C4458EAE928
veyra_qml_ui.exe.p5           = BCAE9C4458EAE928
qml/Veyra/Main.qml            = EEB0C08D9804A7F2
qml/Veyra/BilibiliPage.qml    = 6479A46EF1FC424C
src/media/DemuxSession.cpp    = 69E9092E1C128EDD
src/media/BilibiliResolver.cpp= 0B79E65B08E8F030
src/media/BilibiliApi.cpp     = 3815BEC215AA192F
src/media/DanmakuOverlay.cpp  = EBA91C2B3FCFB48A
src/ui/QmlPlayerBridge.cpp    = C8CBFCFF0414A2E9
```

### User's current environment

- Monitor: 2560x1440, **120Hz** (set by user, performs well)
- Network: measured up to 44 MB/s, Bilibili source code rate 0.15-2.6 MB/s
- Rendering: Software UI (`[app] software UI`)
- GPU: RTX 5080
- Settings: Buffering gear Auto, automatic reconnection true

### Verified performance (confirmed)

| project | state |
|---|---|
| Bilibili video playback | ✅ Normal, 4K is also ok |
| barrage display | ✅ Normal, no glitches |
| Drag progress bar | ✅ 345ms out first frame (measured at 60Hz)|
| full screen | ✅ The video window is normal and the Bilibili list is operational |
| image quality /minP display | ✅ Consistent with reality |
| Favorites selector | ✅ Flexible options |
| Watch later/favorite | ✅ Available |
| b23.tv short link | ✅ Parsable |
| Performance at 120Hz | ✅ P50 latency 4.9ms, zero stutter |

### Known but actively not repaired (user decision)

1. **Full screen exit window position changes to the top** -- Author's original design, retained
2. **`bandwidthLow` Gate failure** - the user's network speed is too low and the risk of modification is high
3. **Synchronized network blocking UI** -- Users have weak perception of fast network speed and heavy engineering workload
4. **Barrage LRU cut in half at a time** --Requires 4K+200% font size+intensive barrage
5. **Barrage jump forward threshold of 2 seconds**--Requires UI pause for more than 2 seconds

### To be observed by users

- Whether to stutter when playing for a long time (more than 10 minutes)
- Cookie encryption will not take effect until the next login

### Important reminder (must read next time you take over)

1. **All changes have not been submitted or pushed** and will be decided after acceptance in the work area.
2. **This set of baselines has been rolled back three times**,`python restore.py --apply` Can return to the current state at any time
3. **The list of audit false positives is in the previous section**. If you re-audit, look there first to avoid duplication of work.
4. **`Main.qml:172` and `:231` These are two key fixes for the bili page**. Do not roll back when changing QML.


---



---
