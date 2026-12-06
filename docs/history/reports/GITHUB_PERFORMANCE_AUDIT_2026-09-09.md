# GitHub implementation and Veyra stutter attribution - 2026-09-09

Users have reported that the just-completed version has been tested without any problems. This time, GitHub source code, official interfaces, and existing local performance logs were only read-checked for new requests; no competing products were installed/run, no enhancement pipelines were modified, and no capture card was occupied for new controlled comparisons. Therefore, the structure and measured budget can be confirmed, and unfounded proportions such as "software accounts for 70% and hardware accounts for 30%" cannot be given.

## in conclusion

Both types of reasons exist simultaneously. The 5070 has no confirmed failures; the total load of native 4K NR and high-quality SR/high-magnification FG may indeed exceed 16.7ms/source frame; on the other hand, Veyra also has scheduling, synchronization, reset, and diagnostic overhead that need to be optimized. Changing the graphics card is no substitute for software fixes, and optimization software cannot promise to turn native 4K NR of about 23ms into 6ms.

Currently read-only nvidia-smi: RTX5070, driver616.56, GPU5%, memory 966/12227MiB, 46°C, 39.32W, 250W power limit, graphics 2625MHz. This is the light load state at the moment of query, not the data during stutter; it cannot be used to rule out frequency reduction or other software competition at full load. 99% of the user's old screenshots cannot locate the specific stage or prove hardware damage.

## Fixed audit version

The default branch head returned by the GitHub API, source code/documentation is only downloaded to ignored logs/github-audit-20260909; there is no execution of warehouse scripts, downloading of binaries or reuse implementation.

| storehouse | head |
| --- | --- |
| SAOG0721/Magpie | `ac1cc8b0f2efc78323898395cc1336bcbecdc276` |
| rigaya/NVEnc | `bf825096600e226b0923b7feed54ca5f83a38522` |
| DrC0ns0le/RTXVideoProcessor | `7ee725726025aa4f04dff178fb9346186d17c95b` |
| 2600th/dlss5-video-player | `335ddc4523e3614e6dfc507c7d271b8fe0c71ebb` |
| DaniilSokolyuk/video2dlssnr | `55a4ceb588a419b9b56497aa0b563d0c9e2b6c77` |
| jlrouzies-fr/DLSS5-Feeder | `d69d9174ef055f95a657750db814c93ac1ad6c1d` |
| Zonnery/dlss5-nr-player | `e9c37bec513991bf25a204e3e6dbfe4b8a7dffb2` |

## How to deal with similar

1. **Magpie Experimental**: SR/NR/DLSSFG separated native backend, estimation guidance, NR can reduce the internal input resolution. DLSSFrameGenerator uses multiFrameCount/index loop to generate subframes on the same pair of source frames, retaining the validity flag; there is D3D11/D3D12 shared fence and CPU waiting, which is not "no waiting at all". Front Edge Sync controls the basic input rhythm, the output remains in a bounded queue, and the rhythm is rebuilt after stutter without accumulating underframes. Its latest frame synchronization guide makes it clear that this time there is only a build/CPU check, and it cannot be used as a conclusion on GPU actual acceleration. Its own switching stutter report recorded a NR of ~15ms but a true rate of 31→7fps, thus also distinguishing between inference costs and capture/rendering stutters. Reference [frame synchronization](https://github.com/SAOG0721/Magpie/blob/ac1cc8b0f2efc78323898395cc1336bcbecdc276/docs/FRAME_SYNC_GUIDE.md), [FG source code](https://github.com/SAOG0721/Magpie/blob/ac1cc8b0f2efc78323898395cc1336bcbecdc276/src/Magpie.Core/DLSSFrameGenerator.cpp#L676),[its problem analysis](https://github.com/SAOG0721/Magpie/blob/ac1cc8b0f2efc78323898395cc1336bcbecdc276/docs/experimental/reviews/20260905-v0.6.5-r9-dlssnr-switching-stutter-REVIEW.md). Don’t draw performance conclusions about Veyra based on other people’s logs of different GPUs/different sizes.

2. **NVEnc**: Mature video processing tool, supports RTX Video VSR quality 1–4 and FRUC double/target fps. FRUC uses CUDA device pointers to maintain multiple handles according to the target output PTS. Each handle tracks its own last input; instead of repeatedly inputting the same instance, it directly becomes 4X. This supports the rationality of our multi-instance solution, but it has one less layer of D3D11 interoperability than ours, and is worthy of a native comparison of CUDA direct connection. It is an encoding pipeline and cannot be used directly as a real-time capture latency benchmark; its wrapper also ignores the FRUC repeat flag, which we will not copy. Reference [FRUC Scheduling](https://github.com/rigaya/NVEnc/blob/bf825096600e226b0923b7feed54ca5f83a38522/NVEncCore/NVEncFilterNVOFFRUC.cpp#L337), [CUDA interface](https://github.com/rigaya/NVEnc/blob/bf825096600e226b0923b7feed54ca5f83a38522/NVEncNVOFFRUC/NVEncNVOFFRUC.cpp#L185). 

3. **RTXVideoProcessor**: CUDA decoded frame pool → GPU color conversion → RTX VSR → GPU encoded frame, asynchronous demux. However, the source code still has GPU internal copy and cudaStreamSynchronize. The zero-copy in README mainly refers to not returning to the CPU, not zero copy/zero wait; there is also CPU fallback. It only does VSR/HDR and does not include Feature18 and DLSSFG, so its "4070 times speed" cannot prove that our 5070 and NR+FG should have the same throughput. Reference [GPU processing](https://github.com/DrC0ns0le/RTXVideoProcessor/blob/7ee725726025aa4f04dff178fb9346186d17c95b/src/rtx_processor.cpp#L485),[framepool/path](https://github.com/DrC0ns0le/RTXVideoProcessor/blob/7ee725726025aa4f04dff178fb9346186d17c95b/src/main.cpp#L114). 

4. **2600th/dlss5-video-player**: First perform frame-by-frame NR in the hidden worker, read it back and encode it into a neural cache, and then play the original film/cache. You can also open DLSS SR during playback. The cache preserves source size, SR independent. This allows file viewing without having to bear the full NR overhead of the field, but is not suitable for real-time capture where the future cannot be predicted. Reference [setup](https://github.com/2600th/dlss5-video-player/blob/335ddc4523e3614e6dfc507c7d271b8fe0c71ebb/docs/DLSS5_SETUP.md),[Offline loop](https://github.com/2600th/dlss5-video-player/blob/335ddc4523e3614e6dfc507c7d271b8fe0c71ebb/src/OfflineNeuralRenderer.cpp#L400). 

5. **video2dlssnr**: SR→optical flow→NR→the synthesis sequence is consistent with our main chain. The README says "no CPU round trip". The actual video path nr.cpp includes stdin fread, GPU EndAndWait, ReadbackRgba8, and stdout fwrite; there is a thread queue to increase overlap, and it is not a complete video memory pass-through. It cannot be inferred that it is superior to us based on the publicity. Reference [video loop source code](https://github.com/DaniilSokolyuk/video2dlssnr/blob/55a4ceb588a419b9b56497aa0b563d0c9e2b6c77/src/nr.cpp#L1385). Currently no license, no code reuse.

6. **DLSS5-Feeder**: Game ReShade depth and estimated motion → synthetic DLAA contract → neural consumer; does not have the same data premise as pure HDMI input. The current README also clarifies that the "optimization" label does not guarantee that every machine/game will be faster. This is an injection architecture reference, not a 5070 real-time video performance comparison. Reference [README](https://github.com/jlrouzies-fr/DLSS5-Feeder/blob/d69d9174ef055f95a657750db814c93ac1ad6c1d/README.md). 

Official [FRUC Guide](https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvfruc-programming-guide/index.html)Confirmed that NVOFA+CUDA, interpolation between two frames and D3D11/CUDA resources do not support the statement that "all only use optical flow dedicated hardware so there is no GPU overhead". [RTX Video SDK](https://developer.nvidia.com/rtx-video-sdk)Provides video super resolution/HDR; FRUC comes from Optical Flow SDK, and the two are not the same algorithm.

## Our targeted costs

The same USB3Video1080p60 controlled data before (not a new test in this round):

| Configuration | SR stage median ms | NR stage median ms | Actual source processing fps |
| --- | ---: | ---: | ---: |
| Highest video SR + native 4K NR | 6.617 | 22.911 | about 30 |
| Highest video SR + real-time NR | 6.497 | 6.100 | 51.16 |
| Video SR low + real time NR | 1.505 | 6.366 | 59.51 |

See PHYSICAL_CAPTURE_DIAGNOSIS_2026-09-09.md. Only the first line of SR+NR is about 29.5ms, not counting flow, FG, other passes and presentation; it cannot meet 16.7ms on the existing same queue dependency path. The margin in the second line is very small, and the third line is nearly 60, which shows that the entire software is not fixed at 30 or 5070 cannot handle 4K output. In the history "Turn on FG, 20ms changes to 6ms", we have found that the NR4K → 1080 setting string has been changed, and it has been repaired to single field real-time submission; it was not FG that accelerated NR.

FRUC's new short test 1080p is known to have a median translation phase interval of 2/3/4X=9.22/18.36/27.13ms, which includes GPU queue waiting and IPC submission, and is not pure core time-consuming. The obvious increase in cost by 3/4 times is the real result; this round does not have the same source and configuration as DLSS and complete A/B, so the old DLSS 2.5ms does not need to be directly calculated as a multiple.

## Points that do exist within the software but need to be quantified

- `EngineController.cpp:180–205`: The same thread waits for the entire batch of FGs to be valid, presented frame by frame according to PTS, and then reads the next source frame after completion. Having a slot ring on the GPU does not mean that decoding/processing/rendering is fully parallel; although the capture callback is independent, the capacity 1 mailbox will still overwrite the source frame when processing/rendering lags behind. Correct optimization is bounded production/consumption decoupling and retaining lease/fence. You cannot delete the wait and then let the texture be overwritten.
- `EnhanceGraph.cpp:1072`: FRUC restarts workers on all historical interrupts, which may "drop frames → restart → update dropped frames". Users currently say that there is no problem in actual testing, so this is still a stressful scenario risk and cannot lie about having reproduced their current experience. The reset reasons/numbers/time should be counted separately; lightweight reset must first conduct subsequent pixel consistency verification with the fresh worker.
- `Log.cpp:write` Each record holds fprintf+fflush lock; source, submission, GPU timestamp, etc. multiple records per frame. There is indeed a synchronization file writing overhead, but there is no A/B measurement of its proportion. Preserving error/identity/transaction evidence and buffering regular frame-by-frame events or sampling on demand is more reasonable than deleting logs.
- `EnhanceGraph.cpp:956`: Each source frame always retains two GPU copies of the original image and SR base image to ensure real-time comparison of the same frame. It may be optimized for on-demand/reference reuse, but the comparison semantics and lease life cycle need to be maintained, and necessary copies cannot be arbitrarily called bugs.
- `EngineController.cpp` TimingWindow/late samples are mixed across configurations, NR dials are NR single stage only. This display issue has been documented and must be fixed before users can reliably compare configurations.
- Ordinary files are currently decoded by software; you can learn from CUDA/D3D12VA hardware decoding + GPU frame pool, but the original YUY2 capture does not require NVDEC decoding as H264/HEVC, and hardware decoding will not make the 23ms of native 4K NR disappear.

## Prioritization and Decidable Experiments

1. Isolate statistics by settingsRevision: display input/effective source processing/effective generation/submit fps; separate SR/NR/FG stages, CPU decoding, GPU ready, deadline, Present, reset. First, let’s eliminate the misunderstanding that "6ms is the total delay".
2. The same 1080p60 and 4K18 sources are fixed in NR size, and the original image, VSR low/high, NR, and the combination of the two are DLSS2/4 and FRUC2/4 respectively. Each 60–120 seconds, independent log window, records nvidia-smi power consumption/frequency/temperature/load and aligns with the timeline. Real-time NR must not be used to pass off native 4K or cross-material ratios are time-consuming.
3. The same settings are used to test the log buffer and the original path, before and after decoupling the present: If the GPU duration in the stage is stable and the deadline/CPU wait/dropped frames decrease, it proves the benefits of software scheduling; if the GPU critical path exceeds the budget for a long time, it is still necessary to downgrade/internal size or stronger hardware.
4. FRUC also conducts a small comparison of CUDA direct resource interoperability, and only replaces the D3D11worker path after proving that the income and reset/color are correct. The existence of this structure in NVEnc is a feasibility reference, not a proof of inevitable acceleration.
5. File mode hardware decoding and optional cache are placed later; it does not change the product positioning of user real-time capture, does not change the processing order or use offline cache to pretend to be full time.

This conclusion: first practice observability and software scheduling, and then use homologous A/B to determine revenue; currently there is not enough basis for users to change graphics cards. Native 4K NR60fps is still not within the native default real-time file commitment. Test acceptance does not equal a public distribution license, and no source code or binaries are pushed/released.
