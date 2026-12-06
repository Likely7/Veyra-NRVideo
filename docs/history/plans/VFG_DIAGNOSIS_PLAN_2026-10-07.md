# VFG various gears and real-time downshift troubleshooting (2026-10-07)

The user requested that the community NR search be stopped, and that the existing GTA6 video be used to test each VFG gear first, and explain why Medium can only be 2X, High cannot be improved, and the performance ball is still green. This round starts with investigation and normal load measurement without first changing the algorithm or relaxing the deadline.

starting point main `af5bfc3a66afce3047868229a3070a91c0fc9c22`;Independent work tree `E:/项目/Veyra/worktrees/vfg-diagnosis-20261007`, branch `codex/vfg-diagnosis-20261007`. Keep the desktop's old working tree, main, other branches, user configurations, published packages and all runtime library original bytes. No sub-Agent, pressure/competition load, driver/display settings modification, merge/push/Release/shutdown.

## method

- Using a private test copy of the official 2.0.5 NVIDIA package, only appending the QML watch/action loader, no modifications to the production C++, shader, or original package.
- Same original GTA6 3840×2160/30 H.264 video, path `E:/Ai/Knowledge/Xiao Qijie/GTAVI_An_Extended_Look_4K_Native.mp4`, SHA256 has been saved `93db61292353f19aaf6bfa2fbd3a094d1140300785ab2d93b0c06aa7881f8b3f`, this round checks the file identity with ffprobe.
- RTX5070/616.56, GPU Normal. Private profile; NR original, single layer internal 1080p, intensity 1, style 0, controls off, zero motion; SR/HDR/color off; VFG final 4K. First test Low/Medium/High × 2..8, fix the starting clip of the video, process each round independently, warm up for 5 seconds and then observe for 20 seconds. Supplementary NR off control, optical flow or cutoff time control selected by evidence.
- Default Auto synchronization, output frame limit off; clearly record strict first frame admission switch, frame limit, actual backend/resolution, request magnification, output rate, measured stage time and scheduling rejection/reduction/expiration count. Single process ≤150 seconds; GPU use case is serial, only ending the child process owned in this round.
- The performance ball is the average time spent on **executed work** in the last second. It cannot be assumed that it indicates that the requested magnification is achievable; check the measurement caliber of the complete group and the 2X reduced group, and whether the GPU time includes the P95 difference of CUDA handoff, statistics and admission.
- Check VFG Run times/shared synchronization/command ring, audio clock deadline, presentation synchronization/frame limit, and interface magnification on a subframe-by-subframe basis. Compare with SDK public documentation/examples when necessary; do not use unknown binaries, do not skip real generation to fake magnification.

product unity `E:/项目/Veyra/{archives,tests,logs,tmp}/vfg-diagnosis-20261007/`. The report saves the actual command, source code/EXE/runtime identity, failure and untested range. Finally, give the actual measurement table, reasons and well-founded optimization directions first; do not pass the submitted FPS as a physical display FPS or subjective image quality.
