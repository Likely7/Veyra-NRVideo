# Bottom bar and selector UI v4: independent read-only review

Reviewer: Existing independent sub-Agent `/root/review_ui_v3`(Planck). The main Agent is the only writer; this file is compiled by the main Agent and its true return conclusion is not pretended to be a Reviewer who has personally performed the test.

scope:`AppShell.cpp`, `Theme.h`, `PopupSelector.h`, `TransportLayout.h`, Lucide SVG/Generator/License, and evidence of this round of testing. The stage is still Phase 7 / `needs_review`. 

The defects pointed out in the first round have been corrected:

- After the total enhancement is turned off, the bottom column SR no longer displays the cache value to be restored; it displays the actual shutdown status, and click to restore the total enhancement.
- `CB_SHOWDROPDOWN(FALSE)` The custom pop-up layer can be closed; the parent window is in `CBN_DROPDOWN` When synchronously canceled in the callback, it will also terminate before the window is created.
- Tab / Shift+Tab moves to the next / previous control respectively after canceling; the external window does not regain focus when it gets focus.
- Subtitle option names include "On/Off" and assistive technology can read the current status.
- The SR prompt was changed from the inaccurate "4K on the longest side" to "Scale up to 3840×2160".

If the actual window finds the same HWND and repeatedly receives HIDE/SHOW in a DeferWindowPos, the hidden flag will be retained. The layout now collects the final intent of each HWND before submitting each one. Reviewer checked this correction and found no overlap between the 720px daily and narrowest professional layouts.

Reviewer's final original conclusion: "The current source code limit review passed, and no unclosed P0/P1/P2 was found." The EXE it checked is `AAEF44C6A860EA1975B5A91A41641716A089E06C361F7D7D7542B0217795E5F1`, corresponding to 14 elastic layer scenes through recording `logs/ui-controls-v4/d24c191e9d9e400fa59e3760da470a97/result.json`. The test covers positive and negative Tab, long list, Esc, program cancellation, synchronous notification cancellation/destruction, asynchronous refresh and combo/owner destruction.

The only product change since then is that the narrow window SR button width has been changed from 48 to 60 DIP to avoid text omission. Final EXE `7EEA31511FFA649F3E6B0829F5D1D3A5D454010167A70137786D4430F71E9514` Re-passed the layout/14 scene bounces, 40 mode switches and native NR/SR control specialization, and actually checked the 720px window. These 12 DIP adjustments and final screenshots are reviewed by the main Agent; we do not pretend that previous Reviewers have seen subsequent versions.

Lucide's 24 mappings come from 23 original SVGs, and there is also a complete LICENSE; the Reviewer checks the manifest one by one for a total of 24 file hashes, and the ISC/Feather MIT notification is complete. This round did not achieve or claim that Phase 7 passed overall.
