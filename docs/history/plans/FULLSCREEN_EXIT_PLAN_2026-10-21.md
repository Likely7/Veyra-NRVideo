# Full screen exit button and Esc fixes

User Feedback 2.1.0 Neither the top button nor Esc can exit after full screen. Archive checkpoint/pre-fullscreen-exit-20261021, starting point 4ae285b, isolation branch codex/fullscreen-exit-20261021; product E:/项目/Veyra/{tests,tmp,logs,reports,archives}/fullscreen-exit-20261021.

## Reproduced and source

- Release package private copy, independent configuration, GTA4K original video, real mouse click on the top button without state change; toggleMaximized returns directly in fullscreen, the button still displays "maximized". This code is from 4fbc2b0 (October 1st) and is not a recent addition to the UI software drawing fix.
- Real Escape doesn't work and F11 works. Only the test copy plus activatedAmbiguously log confirms the Esc conflict; after adding visible && active to the playlist Escape alone, the real Escape exits successfully. Playlist Unlimited Escape from e6ead9f (October 9), hidden tool windows also participate in the match.
- The same search found that the node page has two identical connection Escapes and a multi-selection Escape; merge them into a single visible state action to avoid connection/multi-selection conflicts again. Professional protected drawing Esc and full screen actions also need to be mutually exclusive.

## Construction scope

Only Main/PlaylistWindow/NodePage/ProPage QML windows and shortcut key points, necessary regressions and documentation. The top button goes to full screen and toggleFullscreen restores the original window state and prompts the display to be restored. List Esc/Delete/Return is only enabled when the list is visible and active. Full-screen Esc unified scheduling, first cancel visible protected drawing or node operations, close the panel first in game mode, and exit the rest; do not grab keys for hidden pages.

Do not change the GPU/software UI default, do not refresh Timer/requestUpdate, do not change 33ms/250ms or video/enhancement/frame generation/driver/runtime library, do not touch user configuration/other working trees; no sub-Agent, main merge/push/Release/shutdown.

## verify

Use computer-use skill native input to reproduce and return minimalist/pro/node fullscreen buttons, Esc, lock, window/maximize resume of GPU/software interface, retain paused state; verify key ownership and node cancellation of hidden and activated playlists. The test copy is isolated and the original release directory is not modified. Directed Qt Quick test and existing component/layout check, build check; single test ≤300 seconds, build ≤900 seconds concurrency limit. Reports on truly passed and uncovered items, and does not treat short tests as performance or full hardware acceptance.
