# BMD black screen follow-up: driver cross-frame compatibility candidate

Users continue to report BMD black screens after 2.0.6, provide `veyra-qml(43).log`, and confirm that both the OBS video capture device and the Blackmagic source can be displayed. The current task only fixes this capture compatibility. The previous round of shutdown requests will not be used, main will not be merged, and it will not be pushed or released.

## Confirmed and unknown

- The log can continue to output frames after seven connections, and it is still black after the enhancement is turned off; HDYC has native direct connection, and the old crossbar repair cannot find the upstream at both entrances. There are 38 YUV/RGB black samples and 6 ARGB all-white samples. The latter cannot be restored as a real picture.
- The last round of reports only verified the synthetic interface, native USB and GPU color, without BMD real card acceptance. This round will not repeatedly declare that the real card has been repaired.
- Fixed commit against OBS libdshowcapture `c13d4b7b0c66979396ba0a9060c9aafc15bb7b22`: Its receive pin does not provide allocator/buffering requirements, ConnectDirect does not enforce media type, and the terminal exposes the renderer tag. Veyra native receiver proactively provides universal MemoryAllocator, 3 buffer requirements and N4 upstream recommendations. This is a real interface difference, not a confirmed field root cause.
- The card model, physical input, and actual signal format are still unknown; the driver GetFormat is a configuration and cannot be used for signal detection. It is prohibited to blindly cut HDMI/SDI, blind traverse formats, hide black frames or regard black points as loss of signal.

## This round of implementation and verification

1. Native video sink recognized only as Blackmagic/DeckLink uses OBS-style driver allocator negotiation: no sink allocator proposal, no hard-coded buffering requirements/upstream proposals, actual allocator driving NotifyAllocator retained for log reading; marking real terminal renderer. Normal capture is maintained with the audio policy.
2. BMD retains the DIB direction declared by the driver and no longer attempts negative height SetFormat; after SetFormat, the output pin provides the connection type and strictly checks the actual subtype/size/stride/direction/color/frame duration, and the change will clearly fail. You cannot secretly change formats in the name of compatibility.
3. Only BMD candidates in this round provide process-level `VEYRA_BMD_DSHOW_LEGACY=1` Compare switches, using the same EXE, runtime, media mode and private configuration. No automatic reconnection or black trigger switching. ReceiveCanBlock remains true S_OK, Stop/flush/dynamic mode checks continue to take effect.
4. Real COM allocator/sample test coverage driver provides buffer, read-only sample, original bytes unchanged, short frame/dynamic change/stop/flush/reconnect and COM identity; existing common video/audio allocator, format/color, GPU ingress and native USB 1080p60 return. ≤300 seconds per test, no stress or concurrent GPU testing.
5. from current main `dbfceab` Isolate construction and reuse the same tested products `71723e0` Cache the build input, recompile the two product sources and related tests, and link the same set of product objects; the build input is SHA checked successively. All new products in `E:/项目/Veyra/{reports,archives,build,tests,logs,tmp,test-packages}/blackmagic-followup-20261009`. 
6. Local candidates, corresponding source code, real commands/logs/failure records, and concise implementation steps are delivered. 38 The original working tree and 495 uncommitted files are protected by immutable start; the old guard/start does not change. The runtime library, SDK, and models will not be entered into Git, and the driver, user configuration, or other algorithms will not be changed. There are no child agents.

## refer to

- [OBS CapturePin / terminal filter](https://github.com/obsproject/libdshowcapture/blob/c13d4b7b0c66979396ba0a9060c9aafc15bb7b22/source/capture-filter.cpp), LGPL-2.1-or-later, Copyright (C) 2023 Lain Bailey; reuse negotiation logic, preserving Veyra's RAII, status/layout checks, and allocator diagnostics.
- [OBS direct connection](https://github.com/obsproject/libdshowcapture/blob/c13d4b7b0c66979396ba0a9060c9aafc15bb7b22/source/device.cpp). 
- [Microsoft GetAllocator](https://learn.microsoft.com/en-us/windows/win32/api/strmif/nf-strmif-imeminputpin-getallocator): The output pin determines the actual allocator; GetAllocator after NotifyAllocator returns the selected allocator.
- [Microsoft IAMFilterMiscFlags](https://learn.microsoft.com/en-us/windows/win32/api/strmif/nn-strmif-iamfiltermiscflags):source/renderer A type tag should be provided; this tag is not pixel-correct proof.
