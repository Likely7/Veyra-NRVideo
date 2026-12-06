# Document cleaning: NV memory growth and AMD real card caliber (2026-10-20)

## 1. Authorization and factual sources for this round

The user clearly stated two facts in the current conversation on 2026-10-20, and authorized the deletion of the conflicting error records in the warehouse:

1. **NV graphics memory continued growth issue has been resolved**. User's original words: The problem has been solved, "No one has mentioned it in several versions so far" - that is, there is no relevant feedback in multiple versions after 2.0.6.
2. **AMD actual testing has no problems**. User's original words: AMD has no problem in actual testing.

These two items are **user field caliber**, and the source is the confirmation of the user himself in the current conversation, not a new recurrence test in this round. This round does not involve rebuilding, running GPU regression, or performing actual card measurements, nor will "user confirmed that the problem has been solved" be expanded to "this machine has been reproduced and verified"**.

## 2. Cleanup rules

| category | Processing method |
| --- | --- |
| Current status class document (README / CURRENT_STATUS / WORKLOG top / 2.1.0 description) | Directly delete erroneous conclusions such as "NV memory has not been repaired" and "AMD real card has not been verified" and rewrite them to the current true status. |
| Historical investigation, troubleshooting and acceptance records | **Retain the original documents and investigation process**, only change the wording that is still valid at the moment, such as "not repaired/not located/not cured/still pending real card verification", into dated resolved annotations, without deleting the evidence collection content. |
| Published GitHub Release text | **Not moving this round**. The historical text of remote v2.0.5–v2.0.9 remains unchanged, and revisions require separate authorization. |

Annotation unified writing:`(2026-10-20 user confirmed that it has been resolved)`, AMD related writing `(2026-10-20 User confirmed that AMD’s actual test has no problems)`, to avoid being picked up again as a to-do in the future.

## 3. The actual scope of changes in this round

- Current external documents:`README.md`, `README_CN.md`, `docs/CURRENT_STATUS.md`, `docs/WORKLOG.md`, `docs/RELEASE_NOTES_2.1.0.md`. 
- History: Release notes, acceptance and merge reports for 2.0.0–2.0.9, and graphics memory troubleshooting, AMD integration, and merge documents from 2026-10-07 to 2026-10-12.
- Only change `docs/`, `README*.md` and `AGENTS.md`;** 64 uncommitted changes that do not touch product code, runtime libraries, models, drivers, real user configurations, and desktop checkouts**.
- Actual scale: modified 55 existing documents + added 1 new document, totaling 56 documents, ** all `.md`, without any code/script/resource file changes**;`git diff --check` Passed, no end-of-line mixing.
- Do not push, publish, or change any Releases or tags published on GitHub.

## 4. Boundaries that remain

This time, only the above two criteria that have been rejected by users will be corrected. **The following untested items will not be considered passed**:

- Complete coverage of RTX20/30/40, Intel and other models is still not done.
- AVerMedia's other models (GC553G2, etc.), Blackmagic real cards, real VRR and cross-screen/physical projection are still to be re-tested by the field.
- Optical end-to-end latency, screen refresh rate, and visual smoothness still cannot be replaced by software-submitted frame rates.
- On the AMD side, this is user actual measurement feedback; this machine does not have an AMD graphics card, and no AMD actual measurement data or performance percentages have been added to this warehouse.

## 5. Verification

- After cleaning the entire warehouse `docs/` and `README*.md` Review the words "Video memory continues to grow / not repaired / not located / not cured" and "AMD real card has not been verified / no AMD graphics card / still to be verified by real card", etc. The remaining items are manually confirmed one by one as statements of historical facts rather than current to-dos.
- `git diff --check` Passed, the links within the document and the image references have not been invalidated due to this edit.
- See [WORKLOG for details](../../WORKLOG.md) The corresponding entry at the top.
