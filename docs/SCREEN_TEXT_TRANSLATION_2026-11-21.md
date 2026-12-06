# Real-time translation: translation display of screen subtitles and local model acceleration (2026-11-21)

## feedback

The user uses the screen text on the PS5 capture card screen. Source: When the character speaks multiple sentences in a row, only occasionally there is a translation for one sentence, and then there is almost no translation. The log shows that OCR is normal (about 3.8 times/second, each time about 45 ms). The reason is in translation and display: local Qwen2.5 1.5B only runs on CPU (`--n-gpu-layers 0`, the thread is 1/4 of the number of cores), and a sentence takes several seconds; when the translation comes back, the original sentence has left the screen, and the old logic only displays the translation of the sentence that is still on the screen, and the late translation is only cached, so most sentences are never displayed.

## Revise

- `src/ui/CaptionPresenter.h`(portable, no Qt): Ported VI Translator's presenter (MIT,`src-tauri/src/main.rs` v1.2.3). The length of time each translation sentence is displayed is equal to the length of time the original sentence is on the screen, and the overall translation delay is postponed; the translation that arrives after the original sentence has left is still displayed; the next translation will be replaced after the current sentence has been displayed for enough time, and only the latest sentence will be kept to wait. Slow translators will not backlog; the translation will end up to 3 seconds later than the original sentence. Veyra Plus: Each sentence is displayed for at least 1.2–3.5 seconds (by word count), and sentences that are off-screen for more than 8 seconds are discarded.
- `LiveTranslation`(Screen source): Each sentence is numbered; only one request is sent at a time, and the request is always the current sentence on the screen. Sentences that are replaced during translation are skipped; requests are not interrupted in the middle and are handed over to the presenter for display after returning. The behavior of Windows Live Subtitles sources is unchanged.
- The local model uses the **Vulkan** package of llama.cpp b12240 instead (`llama-b12240-bin-win-vulkan-x64.zip`, 37,892,170 bytes, SHA-256 `9ea8f113…a8ac7`). Compared to the CPU package, the 23 shared files are byte-for-byte identical (SHA-256 consistent), with only more `ggml-vulkan.dll` (`345812d6…4522d`). default `--n-gpu-layers 99` The entire model is placed on the graphics card; the process on the graphics card automatically switches to the CPU when it exits or is not ready for 45 seconds; a "Run local model with graphics card" switch is added to the panel. CPU threads are changed to 1/2 the number of cores (2–8). Change the runtime directory to `llama-b12240-vulkan`, the old pure CPU runtime library will not be misidentified, and the model file does not need to be re-downloaded.
- MyMemory free quota is used up for the day (`responseStatus` 429 / `quotaFinished` / "MYMEMORY WARNING" text), the status bar clearly prompts to use another engine.
- Centered subtitle filtering: A whole block of text that spans the center line of the screen is also considered a subtitle if it is within 15% of the deviation from the center (OCR misses a few words at one end, or the entire sentence is no longer lost when game subtitles are not strictly centered); VI Translator’s original 4% rule and the two-side panel rules are retained.

## verify

| examine | result |
|---|---|
| `tests/unit/CaptionPresenterTests.cpp` (g++ 13, `-Wall -Wextra`) | 26 items passed (including VI Translator’s original 6 sets of use cases) |
| `tests/unit/ScreenTextTests.cpp` | 52 passed (2 new centering use cases) |
| File-by-file SHA-256 after decompressing the Vulkan package | 24 files, with `TranslationAssets.cpp` The fixed value is consistent |

`veyra_live_translation_tests`(The late translation is still displayed, the second sentence is displayed next, and it jumps to the current sentence when it is busy) The MSVC build is run on Windows CI. The results are shown in the release notes; the translation time on the real graphics card needs to be confirmed by the user's machine.
