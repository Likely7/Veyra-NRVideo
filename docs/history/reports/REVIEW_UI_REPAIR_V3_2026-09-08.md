# UI fix v3 independent read-only review - 2026-09-08

Reviewer: `/root/review_ui_v3`(Separate context, read-only). The main agent implements and runs the test, and the reviewer does not modify the file or perform the GPU test again; the following conclusions are from the actual read-only review response and cannot be regarded as a second independent run.

Final conclusion: **This round of limited repair review was passed, and no unclosed P0/P1/P2 was found. **

- Check that the EXE hashes of build16 and the two sets of results are consistent:`B1892C51E8AFC27D7223E271D48D93107C34CAA96BC4014DFF6F45FDE0D7BF74`. 
- The 11 commands of the native special project passed in 81.001 seconds; the full set of UI commands passed in 141.187 seconds.
- Rollback testing only corrects the observation starting point, the assertion remains unchanged; the log verification draft is always retained, and the checkbox is subsequently synchronized.
- Switching P95 40 times, 8.191ms, maximum 9.963ms; 442 submissions, epoch remains 1, GDI and handles are stable. Pause, background export and cancel pass.
- Actual viewing of build14 red/blue screenshots: the control area changes color with the back window, and the idle video remains black; the picture and subtitles in video-red are clear. Screenshots do not pretend to run independently.
- The code confirms that video idle A=255 black, no path to draw glass into video pixels is found; DIB/DC/GDI+ release sequence is correct, diagnosis parent background has been unified.

Fixed under review: diagnosis of the original solid color of the parent panel, HTHEME without invalidation processing and raw-GDI text fallback destroying alpha, EDIT redraw missing paste/scroll/IME messages. Subsequently, it was verified that the topic reset and coverage-mask were rolled back and closed, and there was no new blocking P0/P1/P2.

build15 `bfc72bf...`Failed to retain: The checkbox is read only 34ms after the rollback ends, earlier than the 250ms UI timer. Build 16 puts the bounded waiting starting point after the background rollback is completed, and the original assertion remains unchanged; the final independent field log confirms that the checkbox has the old value and is correct after about 547ms, and the draft has been retained.

Conclusion is limited to this round of UI, materials, switches, drafts and SR fixes. The real IME candidate, real card and long-term stability have not been proven; the FAIL of the old protection gate is retained. After the Reviewer's final reply, the Main Agent completed 18 items of Repair, 23 items of the native 4K current contract, and final native screenshots; these three items were supplementary evidence by the Main Agent and did not lie to the Reviewer for separate execution or review.

Full logs, failure records, commands and limits: [delivery report](UI_REPAIR_V3_DELIVERY_2026-09-08.md). 
