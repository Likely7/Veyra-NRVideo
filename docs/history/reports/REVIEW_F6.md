# F6 independent read-only review - 2026-09-07

Reviewer: new context `final_readonly_review`. Taking over baseline 6f0ebaa, the subject is the native software delivery contract authorized by the current user, non-original specification ownership/public release license.

First review: preflight/phase5=0/0, but VERDICT FAIL: The default real-time file mistakenly reduces the 4K image; when canceling, the encoding callback capture object is destructed first; the second audio track source reading fails and is silent. Maker fixes and builds again.

Final GATE_EXIT=0/0, WORKTREE_MUTATED_BY_REVIEWER=no, VERDICT=PASS, no new P0/P1 found. Current EXE SHA256=70DD23C44337004FC734FBAE8BB6139E185C52370AE97CCE6C3432A3C6F30DE1.

independent retest `logs/delivery/9be0614da5d642e394a35c71d80f6207/result.json`, 40.31 seconds.

- All joint short tests passed, including real NR/NVOF, GBV, 4K input real-time FG playback, pause positioning, WIC, H264/HEVC native 4K audio and video export and decoding.
- When Live1080 is turned on, 4K still images are still saved at 3840×2160.
- NVENC EncodePicture was actually submitted 43 times before cancellation, and then drained and released. Exit3 was expected, only.partial was retained, and MP4 was not successful.
- The tracked diff and four repaired files SHA256 remain unchanged before and after the Reviewer is run.

Evidence boundary: real card, long-term stability, complete device-loss pressure is not proven; the failed branch of the track check completes the code review and no fault injection. Short-term testing and native delivery PASS do not equate to public distribution permission, full acceptance of the original complete specifications, or equivalent image quality to competing products.
