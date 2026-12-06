# Screenshot of eight PR integration plans

The user explicitly requested that all be merged and compatible/adapted: Likely7/Veyra-NRVideo #140/#136/#133/#127/#115/#99/#96/#75. The current authorization includes updating GitHub main after completing review, adaptation, and build verification; it does not include new releases, running package replacements, shutdowns, or irrelevant outbound messages.

Isolated branch codex/pr-integration-20261118, the starting point is local main c11e166 (including the complete virtual camera and project organization that has not been pushed); the current remote bf596e1, the start label checkpoint/pre-pr-integration-20261118. All products E:/项目/Veyra/{build,tests,reports,logs,tmp,downloads,deps}/codex-pr-integration-20261118. Single Agent, compilation concurrency 2/≤900 seconds, each test ≤300 seconds.

## Fixed input

| PR | Fixed head | focus |
|---|---|---|
| 140 | 9194693cdee681a8e74106a9b5cca60f81aaecb6 | Xbox corrupted frame drop/IDR recovery, software decoding is only available on Xbox, scaled line count |
| 136 | db5a4e53b29be50182988af14ea7d6674a43e798 | Dolby Vision P7/EL, Bilibili page/barrage/subtitles, browser bridge; retain current virtual camera/culling/playback/timing/default values |
| 133 | 01fef670fb9fdb14ddd1c41d916ad0f38eb793e5 | Chiaki feedback package is moved back, independent dependency stage and testing, and does not cover existing dependencies. |
| 127 | 9e2b53919bea45aa2c596e5aa6e957631e41753c | Elgato4KX UVC single detection, HDR metadata/BT2020, other devices and manual selection |
| 115 | 4cab746301868841802261346b695d9b15a4baed | Korean/Font/Formatting/Layout; add new strings in this round, the original language will not be degraded |
| 99 | e18103423c704e426ef42fbfb060c5930e57b36c | SDR video screenshots are opaque, static transparent pictures are retained with HDR JXR |
| 96 | 719e2d89eaa3ff126d4130a4e3f7c2f48f8021d6 | Independent Linux OBS filter, Windows top-level build will not be changed to Linux or rely on libobs |
| 75 | 4422a85d95a9d2f7f85a850e8c904ae61e77626a | Volume 0–300%, Unity/Mute/Limiter, all controls and configurations, capture recording does not rely on local monitoring |

## implement

1. The GitHub connector reads metadata and complete patches; git fetch fixes the head, reviews each PR and combination conflicts, and does not automatically execute contribution branch scripts. Reports are stored in PR-info/patches.json and AUDIT.json.
2. #75/#96 already conflicts, #96 is a draft; it is processed and verified in this isolation tree, and the main/dirty old tree is not overwritten. Integrate smaller fixes first, align all interfaces, colors and timestamps later on large #136.
3. #136 Place the compiled libdovi.dll/dovi.lib in the deps directory; continue to use the project source code/binary isolation, adapt it to an external rebuildable dependency on the E drive, and do not directly bring the DLL/LIB into the source code or new public history. libdovi source/license/fixed version and build records must be complete. If the original PR history cannot be directly merged, keep a clean ported submission from the author and source, accurately state the original PR status and adopted features, and do not falsely claim that the original head has been merged.
4. Browser/HTTP entry review input, Origin, URL/protocol, cookie logs and persistence; default/existing preferences are maintained and extensions are not automatically installed or system protocol registration is changed.
5. Build the main Windows program with new tests using the current full SDK configuration; relevant units/UI, SDL/feedback, capture color, screenshot transparency, audio, DV compositing and virtual camera regressions. If the Linux environment is available, it will be built/tested in real time. The missing items in the environment must be clear. Passing Windows cannot be said to be passing Linux.
6. Summarize and combine the verified and actual unverified hardware, review the diff/dependency/source files, and finally update the main according to user authorization and check the remote and PR status; the original release ZIP/user configuration remains unchanged.
