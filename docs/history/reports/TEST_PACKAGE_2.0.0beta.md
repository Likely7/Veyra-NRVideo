# Veyra 2.0.0 Beta Testing Instructions

> 2026-09-30 Subsequent feedback fixes only form independent local candidates, and the original beta directory/ZIP has not been modified. Changes and unfinished items such as the current candidate NR dual version, pure playback full-screen synchronization, HDR/motion/5–7K, etc. can be found in [Execution Record of this Round](FIELD_ISSUES_EXECUTION_2026-09-30.md). Candidates contain native AMD/Intel path references, and the instructions of the old beta below that "the entire folder can be copied" cannot be applied; a new portable package has not been produced in this round.

The new interface program is `veyra_qml_ui.exe`. The entire folder can be directly copied to another computer for operation. All settings and logs are stored in this folder.
The 1.4.4 configuration will not be touched.

## Tested on every machine

1. Open a 4K or 1080p video, turn on NR, and see if the picture is normal and the frame rate is stable.
2. Turn on DLSS frame generation, and try 2X, 3X, 4X, and 6X in sequence (40/30 series, try as many times as you can) to see if frame generation takes effect, and whether there is any screen blur, stutter, or crash.
3. Professional mode → Quality page → "Output Stabilizer · Anti-flicker": Turn it on to see if the flicker of still images is reduced and whether there is smearing of moving images.
4. NR layer → Experiment → Turn on "Time Domain Anti-Flicker", switch to four anti-flicker gears, and check the picture and smoothness.
5. Save a preset with multi-layer NR, restart the software and read it back to make sure the settings are not lost.

## Key points of each generation of graphics cards

| graphics card | focus |
| --- | --- |
| RTX 50 | Frame generation follows the NVIDIA native path (without patching); NR uses Lecram by default, check whether it is normal and is omitted compared to 1.4.4 |
| RTX 40 | frame generation goes 310.9.1 + DLSSG-Transfusion patch (Ada). **Focus on whether frame generation can be opened, whether 3X/4X/6X is available, and whether HUD/text is more stable than 1.4.4** |
| RTX 30 | Frame generation goes to 310.9.1 + Transfusion patch (Ampere, with optimized kernel); NR uses SF-v2. **Focus on whether they can be opened and what the frame rate is** |

## When frame generation cannot be opened, switch back to the old solution (30/40 series)

1. Exit the software completely.
2. backup `runtime\experimental\nvngx_dlssg.dll`. 
3. Bundle `runtime\experimental\fallback-dlssg-310.7\nvngx_dlssg.dll` Copy to `runtime\experimental\`, overwriting the file with the same name.
4. Reopen the software: It will automatically return to the 310.7 unlocking scheme of 1.4.4. Please write down your performance before and after switching back.

## Please include when giving feedback

- Graphics card model, driver version, Windows version;
- `logs\veyra-qml.log`(After a problem occurs, exit the software before copying. There is a record of whether the frame generation patch is effective in the file. Search `fg-compat`, `transfusion`, `nr-ampere`); 
- Take screenshots or screen recordings when something went wrong.

## What is known

- This package has only been verified on RTX 5070. The 40/30 series patches and SF-v2 have not been tested on real cards at all, which is what we will test this time.
- The frame generation optimized kernel and community NR runtime are experimental components and do not represent NVIDIA certification or support, nor are they authorized by the author. They are for internal testing only and are not allowed to be shared externally.
