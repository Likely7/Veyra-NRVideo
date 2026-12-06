# capture stability and live playback

Build an isolated working tree from local main af5ec15e. Repairs ranged from #169, #164, #145, #121, #150, #170, #126. Feature range is #131, #120, full screen Home time consuming, #157, #49.

- Capture validation checks input samples, deduplication, GPU processing, rendering, and audio separately. Use report data, dumps, homology comparison and fault injection to assist positioning. Conclusions for synthetic, real card, and reporter hardware are accounted for separately.
- Recordings are segmented by duration or volume, and existing segmented files and encoding lifecycles are reused. Each segment starts with an independently decodable frame and is time-aligned to the audio track.
- Drag-and-drop cropping uses source pixel coordinates, which can be accurately entered and applied repeatedly. Full screen Home uses existing pro panels and GPU/CPU timing data.
- RTP/UDP MPEG-TS is received by the existing FFmpeg demultiplexing path. Network time shift saves a compressed package window with an upper limit, supports rollback and return to live broadcast, and audio and video can be located together and reset the processing history.
- The product location is E:/项目/Veyra/{build,tests,logs,reports,tmp,downloads}/codex-capture-and-live-20261119.

## Use the entrance

- Select the window or monitor in "Screen Capture" and click "Preview and Drag". Drag the edge to adjust the range, drag within the frame, click "Apply Crop" and start capturing with the new range.
- Enter segment seconds, MiB, or both in the recording area of Settings. Waiting for keyframes after either limit is reached, the segment size may exceed the set value. Each segment uses the same encoding timeline and is packaged independently.
- Press Home in full screen to open the professional parameters or node canvas and performance panel. Elapsed time is derived from current processing graph and CPU scheduling observations, with average values and P95 values indicated respectively.
- Open the HTTP/HTTPS/RTSP or RTP/UDP MPEG-TS address in "Playback Address". The multicast address requires a port, which FFmpeg supports when using multiple network cards. `localaddr` parameter. You can choose a 1, 2 or 5 minute time-shift window before opening the live broadcast. The player progress bar can be replayed and returned to the live edge, and the compressed package cache has a 256 MiB limit.

## fix borders

- #121 On the DirectShow video sink side, empty compressed samples are acknowledged and skipped, raw video short packets, empty compressed audio packets, and real decoding errors continue to be handled according to their respective contracts.
- #126 Use the actual display refresh cycle to constrain the 2X generated frame wait after 60→30, leaving the display capacity of the real frame. The content deduplication link uses the existing callback jitter estimation. Based on software submission and timing models.
- #150/#170 capture A callback margin is reserved when audio is started and re-anchored. A large deviation in the same direction for 500 ms will trigger re-anchoring to prevent unsigned underflow caused by device clock regression. Real card and software injection results are recorded separately.
- #145 Ada mid-range uses a standalone CUDA context and releases waits handed to D3D12 when an async failure is detected. Simulated rejection of the SDK host interface can be retested with the same process, and real CUDA 700/driver resets depend on the reporter's graphics card and driver.
- Dump logging for #164 D3D12Core access violation. FSR fixes failed initialization, resource descriptions, and releasable module references. #169 Narrow XeSS resource annotation scope for swapchain backbuffer and verify guide texture size. The root cause of the originally reported hardware still needs to be retested by the combination.
