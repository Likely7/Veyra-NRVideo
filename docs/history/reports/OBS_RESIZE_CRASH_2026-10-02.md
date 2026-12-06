# OBS game capture + window resize crashes (2026-10-02)

Status: Release blocked, not fixed, not accepted after repair. The user requested not to build it first, and subsequent building and packaging were suspended; the icon version was previously compiled and has not yet been delivered.

## native facts

- Users using OBS game capture on an existing 2.0.0 native portable package crashed after resizing the window. OBS 32.1.2, RTX 5070, driver 32.0.16.1656.
- 17:38:02 PID 36744: Access violation, nvwgf2umx.dll+0x769587.
- 17:40:38 PID 11364: Access violation, d3d11.dll+0x72888, reading null address; failing thread 1728 is the video rendering thread in the application log. This thread has just completed present-sink resize.
- At the same time, UI thread 18324 continues to adjust the window; d3d12 capture freed, d3d12_init_11on12, and shared texture capture successful appear frequently in the OBS log, and the size corresponds to the QML main window.
- The original stack address of the exception context at 17:40:38 contains graphics-hook64.dll+0x2d26/+0x2f8b/+0x5d85/+0x5fa2; this is an address scan, not a call stack that completes symbol resolution and expansion. Initially, the old tool scanned the dump generation thread context, but later changed to read the exception context in ExceptionStream, retaining two outputs for tracing.
- The process includes OBS graphics-hook64.dll and NVIDIA nvspcap64.dll; the coexistence of multiple hooks cannot be ruled out. There is no evidence to attribute the failure to the new icons: users are still running the original package of old icons.

## Source code comparison and assumptions

Compared with OBS 32.1.2 original dxgi-capture.cpp: static dxgi_swap_data is process shared state; hook_resize_buffers unconditionally clears the capture state and calls data.free, without filtering according to the currently captured swap; hook_present also accesses this state. The static d3d12_data of d3d12-capture.cpp holds the D3D11On12 device/context, and is reset to zero after free. Veyra's QML UI and video use separate swap chains on different threads.

Therefore, the first assumption is that UI resize and video Present share the capture state through OBS at the same time, causing life cycle conflicts. It is consistent with the field log and exception context, but has not been confirmed by signed stack/isolated reproduction, and does not claim that OBS is the only responsible party.

Reference: https://github.com/obsproject/obs-studio/blob/32.1.2/plugins/win-capture/graphics-hook/dxgi-capture.cpp
Reference: https://github.com/obsproject/obs-studio/blob/32.1.2/plugins/win-capture/graphics-hook/d3d12-capture.cpp

## Subsequent verification requirements

- Preserves user OBS scenes and settings, using standalone Veyra configuration; compares no capture, OBS game capture, OBS Windows graphics capture, covering homepage/playback, continuous drag size, maximize/restore and close.
- Distinguish the threads where UI and video Present/Resize are located, and supplement the symbolic exception call stack; isolate NVIDIA overlay coexistence factors after the user agrees to the relevant setting changes.
- Does not pretend to be fixed by swallowing access violations, waiting for GPU every frame, disabling user dragging, blind cutting D3D11, or reverting canceled RTSS branches.
- If serial coordination is used, the Present/Resize/Destruction of Qt UI and video must be covered, as well as the internal Present of the frame generation; simply locking Veyra resize is not enough to protect third-party hooks. This option has not yet been implemented.
- This round only diagnoses/stores certificates, and does not change the presentation link or run user application recurrence; user requirements are not built yet.

Evidence directory: E:/项目/Veyra/tests/obs-resize-20261002. The original Windows WER full dump remains on the system and is not moved/deleted. The logs and minidumps in the package have been copied and saved.
