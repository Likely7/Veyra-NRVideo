# 1.4.4 XeSS A/B testing package

## Purpose

This round generates two independent 1.4.4 test packages, using the same section `p001.mp4` Compare current XeSS link vs.
1.4.3 XeSS link. Both packages retain 1.4.4's capture, HDR, subtitles, UI, output limits, NR
Time domain and other player fixes; only XeSS frame generation implementation compared.

This is not an image quality acceptance, nor a screen scan frame rate acceptance. The short test only proves that the program can start, enter XeSS,
Complete the 4X submission and exit normally, the user needs to do it on the same machine, the same monitor and the same settings
Comparison between naked eye and long time.

## The difference between the two packages

### A: Current XeSS

- Source workspace:`codex/fg-stability-20260921`,submit `0de0a1d4175ebb392d9f2f425df49f504548b2c8`, compiled according to the workspace state at build time.
- Use current `XessPacing` / `XessPresenter`, retain existing diagnostics and resource/rendering timing code.
- 默认 `frameRenderTime=0`;The source PTS time prompt is still an explicit diagnostic switch and is turned off by default.
- Sustained under-speed auto-pause of file playback without 1.4.3 XeSS gating.

### B: 1.4.3 XeSS Control

- The rest of the source code baseline is still the same `0de0a1d`, only in standalone worktree
  `E:/项目/Veyra/worktrees/xess143-compare-20260921-r1` Roll back the XeSS section.
- `XessPacing.h/.cpp`, `XessPresenter.h/.cpp` Revert to `v1.4.3`
  source commit `3b4570e1f3f7301fcce21b829003bb8ef7854e24`. 
- `VideoPresenter` Restore the XeSS provider calling method of 1.4.3: do not transmit the source PTS,
  `frameRenderTime` Fixed to 0.
- Restore 1.4.3 `XessGenerationGate`: Pause SDK generation when continuous underspeed reaches the threshold,
  Recover after consecutive healthy frames. This gate is the control variable, and B's automatic pause cannot be misjudged as "current
  XeSS has been fixed".

There is no fallback for DLSS, FSR, capture card, subtitles, HDR or UI code.

## Build and package

| Bag | ZIP | size | SHA-256 | EXE SHA-256 |
|---|---|---:|---|---|
| A Current XeSS | `Veyra-1.4.4-beta-xess-current-20260921-win64-portable.zip`(Historical product path:`../../../test-packages/1.4.4-xess-current-20260921-r2/Veyra-1.4.4-beta-xess-current-20260921-win64-portable.zip`, the original product is not retained with the current source code) | 472,386,611 | `03567900697B359C8BFC6DC797929F81167D331016F5C2745BB176E31C55FA11` | `931F342A7EBFA6F9D49190C8929B017E5B874B5237444F34E6276CB687B4F8F7` |
| B 1.4.3 XeSS | `Veyra-1.4.4-beta-xess143-20260921-win64-portable.zip`(Historical product path:`../../../test-packages/1.4.4-xess143-20260921-r1/Veyra-1.4.4-beta-xess143-20260921-win64-portable.zip`, the original product is not retained with the current source code) | 472,384,216 | `D6077DCE8A977203AF57E8980B5FDDFBC176340C7F610396FFBB312ACB2E75EF` | `81E3A2A579F3083B78589ABEA4CDC874EFF015ECDB066AA79D6095901CA0C727` |

Actual absolute path:

- `E:/项目/Veyra/test-packages/1.4.4-xess-current-20260921-r2/`
- `E:/项目/Veyra/test-packages/1.4.4-xess143-20260921-r1/`

Two packs `package-audit.json` Both are 123 files,`forbiddenFiles=0`, runtime identity and
License verification passed. The build logs are located at
`E:/项目/Veyra/logs/1.4.4-xess-compare-20260921/`. 

## Local smoke test

Command (the two packages are identical):

```text
Veyra.exe "E:/项目/Likely7 Personal Account/Deepseek Grok/p001.mp4" --fg-xess --fg-multiplier 4 --no-nr --no-sr --smoke-seconds 12
```

- A: exit 0, `failed=false`, 639 source frames, 1908 generated frames,`processedFps=60.00`; 
  XeSS log display `framesPresented=4`, the pacing stable section is about 4.167 ms.
- B: exit 0, `failed=false`, 668 source frames, 1995 generated frames,`processedFps=60.00`; 
  XeSS log display `framesPresented=4`, the pacing stable section is about 4.166 ms.

The running time and number of decoded frames of the two processes are slightly different. This set of short tests cannot be used to declare the image quality and power consumption of A or B.
Or better for long-term stability; it only confirms that both packages can actually get into 4X XeSS. Complete stdout/app log
in the same `logs/1.4.4-xess-compare-20260921/` Table of contents.

This round does not merge main, create a formal tag, push or release GitHub Release.
