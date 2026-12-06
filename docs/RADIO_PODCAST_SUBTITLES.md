# Radio/Podcast subtitles

Veyra uses local audio fingerprinting to identify known recordings and display pre-made fine-tuned subtitles from the corresponding playback position. Works with capture card and local video, does not require reading game memory, and does not require online transcription or translation. It is turned off by default; turn it on to directly match the subtitle library included with the package.

## Built-in package and independent update

The official release (portable ZIP and installer) defaults to `app/GameSub` Comes with embedded Python 3.12 runtime, recognition scripts, and Simplified/Traditional bilingual subtitle library (`Radio_library_CHS.sqlite` and `Radio_library_CHT.sqlite`, source [GTAVI-Radio-ZH](https://github.com/liusihang/GTAVI-Radio-ZH)), ready to use out of the box.

If you need to manually deploy from the source code to a separate directory (including the optional built-in GTA VI simplified and traditional subtitle library), prepare Python 3.12 and uv on Windows, exit Veyra, and run in the source code directory:

```powershell
py -3.12 scripts/gamesub/stage_runtime.py --prepare --include-gtavi-db --player-dir "D:\Veyra" --cache "D:\Veyra-deps\GameSub"
```

to use `Veyra.exe` Portable installation of launched version, supporting new version stable layout `app\` with old version `versions\<ver>\`;You can pass in the root directory or the executable file directory. When the program is running, the portable root directory is read first `GameSub/` The user-defined subtitle library under `app/GameSub/` Subtitle library. The following filenames are supported:

| file name | Subtitle library |
| --- | --- |
| `Radio_library_CHS.sqlite` | Simplified Chinese |
| `Radio_library_CHT.sqlite` | Traditional Chinese |
| `library.sqlite` | Compatible with older versions of naming |

Traditional Chinese interface is preferred `Radio_library_CHT.sqlite`, other interfaces will be used first `Radio_library_CHS.sqlite`. When the preferred file does not exist, try first `library.sqlite`, try another Chinese library; only install one of the files to use it. When all three exist at the same time, only one copy is loaded, and subtitles or fingerprints are not merged. Switching between Simplified and Traditional interfaces will clear old subtitles, restart the recognizer, and reselect the library without restarting Veyra; the actual file names used are written to the log. The file name is only used for library selection, and does not convert subtitle text or change the database format; damaged or incompatible preferred libraries will still report errors and will not be quietly switched to another one.

Close the player when updating subtitles, in the portable root directory `GameSub/` The built-in library can be overwritten by placing the directory into the corresponding database of the new version (you can also click "Open Directory" directly in "Settings → Subtitles and Real-time Translation → Radio/Podcast Subtitle Library Directory").

## use

Enable it in "Minimalist/Full-screen Playback Bar → Subtitles/More Operations", "Professional Mode → Subtitles", "Subtitle Settings" or "Settings → Subtitles and Real-time Translation"; you can also press **Shift+F7** when the window is in the foreground. You can choose Chinese first, original text only or bilingual, adjust font size and position, and fine-tune synchronization offset (positive value advance). Display clock uses Veyra compensated audio playback time. During the activation period, the display position of the built-in real-time translation will be given up without changing its settings; the original behavior will be restored after shutdown or startup failure. Normal subtitle tracks remain separate.

The identifier repeatedly compares spectral peaks in the capture window and index. After it is locked, the expected playback position is tracked; when changing channels or temporarily being unable to hear clearly, the current sentence is allowed to be played to the end of the sentence, and the next sentence will not be displayed if there is no new evidence. Pause, stop, jump or change source to instantly clear old sentences. Optional browser sources for OBS are `http://127.0.0.1:8765/`;set up `GAMESUB_OBS_PORT=0` Can be disabled. Recognition does not rely on the network or GPU.

## Create a test library with your own materials

Execute the following command in the player directory (the root directory for portable installation of different versions). The first one imports the recording you have permission to use and creates a library; the second one imports the Chinese subtitles (SRT or VTT) corresponding to the same recording. Here's `demo` Just be consistent in both commands. Source code and testing do not include game recordings, subtitles or fingerprint databases.

```powershell
.\GameSub\runtime\python.exe -m gamesub --db GameSub/library.sqlite --config GameSub/engine.json add example.wav --id demo --title Demo
.\GameSub\runtime\python.exe -m gamesub --db GameSub/library.sqlite --config GameSub/engine.json cues demo example.zh.srt --role translation
```

## Development verification

Run backend tests and translation checks from the source code root directory:

```powershell
$env:PYTHONPATH = (Resolve-Path scripts/gamesub/python).Path
uv run --no-project --python 3.12 --with-requirements scripts/gamesub/requirements.txt python -m unittest discover -s scripts/gamesub/tests -v
py -3 -B scripts/i18n/extract.py --check
```

Compile according to the upstream Windows build process `veyra_qml_ui`, `veyra_gamesub_host_tests` and `veyra_subtitle_overlay_tests`. When deploying the runtime in a test-only tile player directory with no user database, run the two native tests before executing:

```powershell
D:\test-player\GameSub\runtime\python.exe scripts/gamesub/ci_smoke.py --stage D:\test-player --work D:\new-smoke-output
```

The smoke test will generate short audio and temporary libraries, play them back with a real player, verify subtitles, pause clearing, close the function when the library is missing, and clear the temporary library. It doesn't require a game, internet, capture card or real user profile.
