# Home page copy and "Sponsored Author" page (2026-10-19, Claude)

User request: "What to watch today?" on the home page should be changed to "Veyra NR Video", and the small text below should be changed to "This software is open source and free. If it is helpful to you, you can → invite the author for a cup of coffee."
Click on the small words to jump to the newly added sponsorship page in the settings; the sponsorship page first places the author account (Bilibili, Douyin, X, GitHub, YouTube, with icons and "Go to homepage" button, no link is displayed),
Below are the sponsorship codes (WeChat on a green background, Alipay on a blue background) and the Ko-fi coffee button (the same as on the GitHub README). "We are now a little unable to make ends meet, so we need to attract more sponsorships."

branch `claude/sponsor-20261019` (main `1dc8c18`), working tree `E:/项目/Veyra/worktrees/sponsor-20261019`. There are no main merges, pushes or releases.

## change

| Location | content |
|---|---|
| `qml/Veyra/HomePage.qml` | Title "Veyra NR Video"; small text "This software is open source and free. If it is helpful to you, you can → ☕ Ask the author for a cup of coffee." The second half of the sentence emphasizes the color. The entire line can be clicked (hover the underline) to issue `requestSponsor` |
| `qml/Veyra/Main.qml` | `showSponsor()`:Cut to the settings page `sponsor` Partition and then enter settings |
| `qml/Veyra/SettingsPage.qml` | "Sponsored Authors" (pink heart-shaped icon, easy to find) were added at the end of the left column; the "About" Li Yuan "Communication Group and Sponsorship" button has never been connected (only prompts "Not yet connected"), split into "Sponsored Authors (Ko-fi, WeChat and Alipay) → Go" (jump to this page) and "Communication Group → View" (open the project README, the group QR code is there) |
| `qml/Veyra/SponsorPanel.qml`(new) | Title; emphasis color gradient description card; five platform cards for "Follow the Author" (brand icon, name, "Go to homepage", the whole card can be clicked and hovered to float); "Buy the author a cup of coffee" (the amount is optional, every support is a great encouragement). First put the Ko-fi official style "Buy me a coffee" button, and below "Mainland Chinese users·can use WeChat or Alipay to scan the code" put two code cards (220 px Wide and narrow windows automatically wrap); "Sponsorship is completely voluntary and does not affect any functionality" footnote |
| `src/ui/QmlPlayerBridge.cpp/.h` | `openSponsorLink(id)`: The link is only written in C++ (the interface only transmits the id and does not display the URL);`openProjectPage()` Open instead `github.com/Likely7/Veyra-NRVideo#readme`; Prompt when the browser cannot be opened. test switch `VEYRA_TEST_SPONSOR_NO_BROWSER`(Not effective by default) Only logs and does not open the browser |
| `qml/Veyra/sponsor/` | Brand Icon SVG (`tools/qt_probe/make-sponsor-icons.py` Generated) and two payment codes PNG |
| `IconData.js` / `icons.js` | New Lucide `coffee`, `external` |
| `i18n/catalog.json` | 20 new articles have been added, and all Traditional Chinese/English/Japanese have been completed; old copy that is no longer used has been deleted. |

Link (2026-10-19 user corrected Bilibili ID): Bilibili `https://space.bilibili.com/19500532?spm_id_from=333.1007.0.0`;Tik Tok `v.douyin.com/9s06Bf2Inqc/`(Only the link is taken from the sharing copy pasted by the user, and the desktop browser jumps to
"Likely7 plays Ai's Douyin" homepage); `x.com/likely2002`; GitHub `github.com/Likely7`; YouTube `youtube.com/@Likely7Ai`; Ko-fi `ko-fi.com/likely7`. 
2026-10-19 The original acceptance record is HTTP 200 for each request; the HTTP status does not prove that the homepage ID is correct. This time it is corrected according to the correct address provided by the user.

## Second round (after user trial)

User: "It should be coffee in the front, and then users in mainland China can use two QR codes." Ko-fi moved to the first place under "Please give the author a cup of coffee" (remove the original "Overseas users can support through Ko-fi"),
The two code cards are grouped under the subtitle "Mainland Chinese users·can use WeChat or Alipay to scan the code"; the "About" prompt is changed to "Ko-fi, WeChat and Alipay". Both component testing and real program acceptance have added sequence checks.
(Ko-fi is above "Mainland China Users", and the title is above the code card).

## Source of material

- Brand graphics: Simple Icons 16.34.0 (npm, CC0-1.0, released on 2026-10-04), the path data is used as it is, only the background color block and color matching are added; Douyin uses the same musical note logo as TikTok,
  Press the Douyin color matching layer to stack cyan/red offset; the Ko-fi cup can be split and colored according to its official button (white cup, dark stroke, red heart, white edge). The original file is in
  `E:/项目/Veyra/deps/claude-sponsor-20261019/simple-icons-16.34.0`. CC0 only covers the graphics themselves, logos remain trademarks of their respective owners and are only used here to link to the author's own homepage.
- Coffee and external link icons: lucide-static 1.51.0 (ISC), which is under the same license as the project’s existing Lucide icon.
- Ko-fi button colors are taken from the official button image used in the README `kofi5.png`(Background color #72A4F2, heart #FF5A16, stroke #202020), redraw it with vector in the interface, and do not package the image.
- Payment code: Two original pictures provided by the user this time. Uniform to 572 px wide and round corners into pixels (software rendering without shader masks). script
  `E:/项目/Veyra/tmp/claude-sponsor-20261019/tools/qr_images.py` Verify one by one: After processing the image, and when it is reduced to 216 px wide, the payment receipt content is exactly the same as the original image (only comparison is made, the content is not printed).

## verify

- Build:`veyra_qml_ui`, `veyra_qml_quick_tests` (`E:/项目/Veyra/build/claude-sponsor-20261019`, 118 seconds).
- Qt Quick component test 88/88 passed, including new `tst_sponsor_panel.qml` 4 items: Each of the six entrances issues correct IDs, all 10 images (including SVG) are loaded and the code image display width is 220 px, Ko-fi is in front of the code card in mainland China, and the card wraps under the narrow width without crossing the boundary.
- Real program acceptance `scripts/acceptance/sponsor-gui.py`(Second round final `E:/项目/Veyra/logs/claude-sponsor-20261019/gui-20261019-111537`): Simplified Chinese/English 1280×900, Japanese/Traditional Chinese 900×800, English 900×800 150%,
  And the software rendering interface (OBS game capture compatible, the same path as the compatibility mode of monitoring software such as RTSS) Simplified Chinese 1280×900, a total of 6 groups passed.
  Each group uses the real mouse click delivered to the window (without moving the user cursor): small print on the homepage → set "Sponsored Author"; click on the five platform cards and Ko-fi in sequence, and record the six correct URLs in order in the log;
  "About → Go" Return to this page. The text in each card does not cross the boundary; decoded from the screenshot of the code card actually displayed by the program, the payment content of WeChat and Alipay is consistent with the original picture.
- Screenshots of the homepage and sponsorship pages are in each group in the above log directory. `home.png`, `settings.png`, `panel.png`. 
- During the first full run of the second round, the software failed to render that group once: after clicking on GitHub, the test script returned empty when looking for the YouTube card 0.6 seconds later (the same card had just been found in the previous step;
  The program log is the same line by line as when passed, without page switching or error reporting). After that, I ran it alone 7 times and passed 1 time in total. The GPU interface never appeared. Cause not identified; script has output on failure
  Whether the current page, partition and panel are in the scene, they can be positioned when they appear again.

## No verification

- Automatic testing uses a test switch instead of actually opening the browser; a real click to open the default browser requires the user to click to confirm in the beta version.
- Use your phone to actually scan the code on the screen (verified by using OpenCV to decode the screenshot from the program).
