# 1.4.3 Official release of execution records

2026-09-20 The user confirms that the latest test package is available, authorizes the correct repair, merges the main line, and releases the GitHub official version, while retaining its streamlined Chinese README and synchronized English to only display the latest updates.

## Source code and branch audit

- Start of construction archive `checkpoint/pre-release-1.4.3-20260920` / `139db25`. 
- repair branch `codex/fg-cadence-audit-20260920`;Merge remote Chinese README submissions `73709e0`, merge point `c7c8219`. Old update stacks deleted by the user are not restored.
- All current product fix branches are in this branch ancestor. Keep subtitles pop-up window `4bce05e`, single item restoration `412a19f`, XeSS/cross-screen/original painting comparison `7761f34`, capture/audio/UI/sync `5a1931b`, scheduling `80f7dc4`, seven-item decoding and other repairs `43b8a4a`, backend switching `8c9957b`, DLSS recovery `b2c3d0e`, subsequent reserved bounded catch-up/completion fence/budget correction and user multiplier `7a3dfae`, Window stack repair `2b99e89`, input draft/DPI `139db25`. 
- `bb91399` and `88915a3` The corresponding experiments were `dc87a59` and `55e0bdd` Fallback, maintain fallback. The rest of the priority/optical flow/copy/clear screen/prediction experiments that have not proven benefits will retain the history according to the experimental documents and will not restore the code.

There are only four local branches that are not part of the HEAD ancestor and all should not be merged:

| branch | Exclusive content | deal with |
| --- | --- | --- |
| codex/avermedia-51-switch-20260917 | 8819ca8 Unfinished device audio probe | The user has ended the study and keeps the archive |
| codex/beta-latency-ab-20260918 | 24bc11a old beta delayed control probe | Test baselines, not product fixes |
| codex/github-source-archive | 2d2a3a6 / 8556fc7 historical source code archive | Non-current product branch |
| codex/smooth-motion-experiment | 27c17eb Old driver experiment and forced mutual exclusion | Replaced by the user's independent superposition decision |

Press above `git for-each-ref --no-merged HEAD` Check with the commit history and do not infer the merge status from the branch name. For repair details, see RELEASE_NOTES_1.4.3.md and its corresponding acceptance document; GC551/GC573, fixed 6X uniform rendering and undetermined clarity feedback do not pretend to be repaired.

## Builds, packages and sources

- use `scripts/build-isolated.ps1`, BuildDirectory `E:/项目/Veyra/build/slider-reset-20260919`, DisplayVersion `1.4.3`;Temporary directory `E:/项目/Veyra/tmp/release-1.4.3-20260920`. 
- `scripts/package-portable.ps1 -Version 1.4.3` Without adding a test label, output `E:/项目/Veyra/releases/1.4.3`. The original 12 enhanced runtime file identities and licenses, PS5 patched FFmpeg, are retained, and no new runtime components are added.
- `scripts/package-release-source.py` Commit from clean `git archive HEAD` Generate the corresponding source code and reject the binary/SDK directory. Merge the original 1.4.1 FFmpeg and RemotePlay corresponding source code ZIP verified by SHA256; these dependencies remain unchanged from 1.4.2, and the file names retain the original version for traceability.
- Acceptance output `E:/项目/Veyra/tests/release-1.4.3-20260920`; Targeted product acceptance has been implemented in window fixes, frame generation switching, capture/subtitles and scheduling reports. This checks that the official EXE is consistent with the user-accepted EXE, and runs seven portable checks and file-by-file archive verification on the official package.
- Only push nrvideo/main and v1.4.3; publish the main text and keep the sponsorship and communication group images with width=220 each. Source tags do not move with subsequent releases of evidence records.

The officially released verification results are appended below. The above step description is not a success statement.

## Local official package acceptance

- Reconfigure and build exit 0, Ninja confirms no work to do; no additional product modifications. EXE SHA256 Same as User Acceptance Version:`F2A1E407D2FE136C32771BCF25068A6F595D51CC6B4F15766964B6A358B80676`. 
- After completing the final README usage proofreading, use `releases/1.4.3/final/` is the final output directory. The first round of document candidates in the parent directory will not be released; the automatic approval of the cleanup candidate will be rejected. The original document will be retained to avoid forcible bypass. Subsequent cleaning can be organized according to user cleanup instructions.
- `package-portable.ps1` Official packaging passed: 12 enhanced running file identity verification, 0 prohibited files. Final portable ZIP 472351857 bytes, SHA256 `2CC1558B62849D7B71FDEA04CF6B010EF7825FD75F101AE456516C679A9EA0A7`. 
- `portable-smoke.ps1 -CaseSeconds 7` Seven passes: empty window, no effect playback, community NR + SR + FG, original NR + DLSS SR + FG, Video SR + NR + FG, first time effects all off, Ampere NR. After narrowing the PATH and temporarily removing the manifest, the dependencies are still loaded from the package and screenshots are generated; the maximum time for a single item is 35 seconds. result `tests/release-1.4.3-20260920/portable-smoke/result.json`. 
- Ad hoc audit script `tmp/release-1.4.3-20260920/audit-package.py` Verified size/SHA256, quantity and README on a file-by-file basis for ZIP 120 payloads; all 21 DLLs were identical to 1.4.2 file-by-file, and the EXE matched the acceptance version. result `tests/release-1.4.3-20260920/package-integrity.json`. The above relative paths are located in `E:/项目/Veyra/`. 
- Rely on source code ZIP SHA256 review and pass;`git diff v1.4.2 HEAD -- scripts/remoteplay scripts/ffmpeg licenses/remoteplay` No changes. This time we did not re-run the complete GPU/actual card matrix, reused the existing special acceptance of the same EXE, and added a new formal package return.

## Official release completed

- Release source code submission `3b4570e1f3f7301fcce21b829003bb8ef7854e24`;main fast forwards the integration repair branch. endorsement label `v1.4.3` To point to that commit, use `git push --atomic nrvideo main refs/tags/v1.4.3` Successful, no other historical branches/tags are pushed.
- Corresponding source code command:`python scripts/package-release-source.py --root. --version 1.4.3 --output E:/项目/Veyra/releases/1.4.3/final --temp E:/项目/Veyra/tmp/release-1.4.3-20260920 --dependency-directory C:/veyra-releases/1.4.1`. Clean HEAD archive, 856 files read back one by one for verification. ZIP 215035743 bytes, SHA256 `3639136B41BA0AD558C5C6605BDC0A36DDFBBF4512377A9D0691DC6F7A0552BC`. 
- `gh release create v1.4.3 --verify-tag --draft --notes-file docs/RELEASE_NOTES_1.4.3.md` Upload the portable/source ZIP and respective SHA256 files. The state=uploaded and size/digest of the 4 remote assets are completely consistent with the local ones; the text is completely consistent with the local notes.
- `gh release edit v1.4.3 --draft=false --prerelease=false --latest` Completed.`releases/latest` Return v1.4.3, draft=false, prerelease=false; 4 public download addresses HTTP 200.
- Release address: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v1.4.3. Release ID `392380461`. 
- Both the remote Chinese and English READMEs have only one update title, both 1.4.3; the user's Chinese simplified version is retained. The two README and Release sponsorship/communication group QR codes each have width=220, and the two fixed image URLs of Release are both HTTP 200.
- Remote verification JSON:`E:/项目/Veyra/tests/release-1.4.3-20260920/github-draft-verified.json` and `github-published.json`. After publishing, only this evidence and WORKLOG/CURRENT_STATUS will be appended, the publishing label will not be moved, and the uploaded package will not be changed.
