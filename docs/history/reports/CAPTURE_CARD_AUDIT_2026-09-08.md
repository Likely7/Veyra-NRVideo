# capture card 4K18 / 1440p capability check (2026-09-08)

## Conclusion and fixes

Veyra originally only retained 1920×1080 or 3840×2160, and 29≤fps≤61. This is an application filtering error that explicitly hides 4K18, which is already supported by this card, and will also hide 1440p from other devices. Now remove the default whitelist, display all valid sizes and device default frame rates within the existing 3840×2160 capture processing range, and mark YUY2/MJPEG/NV12 or original GUID. The original DirectShow index remains unchanged to avoid selecting the wrong format; the SetFormat HRESULT log is added. No modifications were made to export integrity checks, device drivers or firmware.

This time we don’t just change the list: both the local capture source and NR playback are executed successfully. Not all discrete framerate selectors for each resolution have been added yet; the default framerate does not equal the only selectable framerate for that size. The 4K card only has 18 levels.

## Native device identity and link

- The USB video name is USB3 Video, and the USB audio name is USB3 Digital Audio.
- VID345F/PID2131, REV3100, device serial string 20260128. This ID is consistent with the MS2131 scheme, but the machine has not yet been disassembled to check the chip or confirm the brand of the finished product, so the universal ID is not regarded as the only product model.
- Microsoft UVC driver 10.0.26100.8972; driver date/firmware version cannot be directly inferred from the sequence string.
- Read-only query for the actual parent USB hub/port1: bcdUSB0320, bcdDevice3100; EX_V2 operatingSuperSpeed=1, operatingSuperSpeedPlus=0. The current connection is SuperSpeed, not USB2 in the historical test. Looking at the device name or root hub name alone does not prove connection speed; look at the EX_V2 actual running flag as proof.
- Evidence: logs/optimization-goal-20260908/capture-usb-link.txt. Query interface description: [Microsoft USB connection information](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/usbioctl/ni-usbioctl-ioctl_usb_get_node_connection_information_ex_v2). No flash/configure firmware command was sent.

## Driver and USB descriptor verify each other

Directly read the local USB configuration descriptor (1380 bytes) and parse UVC VideoStreaming Frame Uncompressed(5) and Frame MJPEG(7), two formats with 12 sizes each: 1920×1080, 1600×1200, 1360×768, 1280×1024, 1280× 960, 1280×720, 1024×768, 800×600, 720×576, 720×480, 640×480, 3840×2160.

Discrete frame rates for the first 11 sizes are approximately 60/50/30/20/10; 3840×2160 only 18. There is no 2560×1440, nor 2048×1080. Therefore, even if the "2K" here is understood as 1440p or DCI2K respectively, it has not been announced.

FFmpeg DirectShow full enumeration is consistent with the above results; VideoInfo/VideoInfo2 will show duplicate rows. This product enumeration reads 48 original media types from the actual card, 4K18 YUY2 index 22/23, MJPEG index 46/47. As a cross-check, the product also reads 2560×1440@60 from the OBS virtual camera, proving that 1440p will no longer be filtered due to size designation.

Evidence: capture-native-options.txt, capture-usb-config.bin, capture-usb-frames.json, capture-product-formats.txt, all under logs/optimization-goal-20260908. FFmpeg's -list_options true ending with "Error opening input" is the exit behavior of the enumeration command and does not mean that continued capture has been attempted.

## Why is there 4K18 but not 2K30?

The bandwidth budget is not a menu of resolutions that can be automatically interpolated. HDMI input/loop-out capabilities, chip scaling output, firmware UVC frame size and frame interval table, and USB transmission capabilities are different constraints. The native firmware does not have a 1440p output entry, and ordinary applications cannot write unpublished gears into the menu and assume that it is supported.

Same as uncompressed 8-bit YUY2 (2 bytes per pixel, not including protocol overhead):

| model | Payload of image |
| --- | ---: |
| 3840×2160×18 | 298.5984 MB/s |
| 2560×1440×30 | 221.184 MB/s |
| 3840×2160×30 | 497.664 MB/s |

Therefore, "4K18 has it but 2K30 doesn't" cannot be interpreted as 2K30 simply having too high bandwidth. The direct and verifiable reason is that the current firmware mode table lacks this size; why the manufacturer chose this table, and whether the chip/board can increase 1440p through matching firmware, there is no evidence of the finished model.

Related chip research: [Steve Markgraf/HSDAOH first-hand speech](https://people.osmocom.org/steve-m/hsdaoh_slides/hsdaoh.html)Report MS2130 about 4K18/298.5MB/s capability; [ms-tools original project](https://github.com/BertoldVdb/ms-tools)Research MacroSilicon chips and firmware. These instructions indicate that the output of similar products is related to the firmware, and there is no guarantee that this card will work with any MS2130/2131 firmware. MacroSilicon's public MS2131 page failed to obtain this time (English 502, Chinese timeout), and the second-hand product summary was not passed off as a successful verification of the official conclusion.

Available options are: 4K18 real capture; 1080p higher frame rate capture; if native 1440p30 capture is required, you must confirm that the finished product manufacturer matches the firmware/hardware that clearly supports this UVC mode. 4K18 downscaled to 1440p still only has 18 source frames, frame interpolation or 1080p super resolution cannot pass off native 1440p30.

## Actual measurements and boundaries

- Build scripts/build.ps1 -Root <project> -Preset x64-release: The first link encounters a running exe occupation; rebuild exit0 and build-cycle80-retry.log after normal shutdown.
- veyra_capture_tests.exe --list: visible on both 4K18 and OBS1440 cards.
- veyra_capture_tests.exe capture:0:22:-1 and capture:0:46:-1: about 1 second each, actual configuration 3840×2160/18; SetFormat0x00000000; Run0x1; 6 frames received. The 4 mailbox overwrites that occurred during the consumer's deliberate pause of 300ms is the expected behavior of this test, and all ownership/dropped frames recovery checks passed.
- veyra.exe capture:0:22:-1 --realtime --nr --no-sr --no-fg --smoke-view professional --smoke-seconds 8: exit0, 107NR/106NVOF; callback18.02fps, captureDropped0, failed=false; NR Create0x1/SEH0. callbackToPresentReturnP9516.864ms is not HDMI to screen end-to-end delay. Log capture-4k18-app.log.
- Here 3840×2160 refers to the USB output and the size received by the program; it has not been confirmed whether the HDMI source itself is native 4K, and this value cannot be used to guarantee that there is no in-card scaling.
- Subsequently, FFmpeg single-frame image detection Run failed; at the same time, the user has started PID20272/capture:0:22:0. This failure occurred during concurrent occupation. It cannot be diagnosed independently, nor can it be proved that occupation is the only cause. No independent visual evidence of still frames was obtained.
- Users have restored 4K18 capture on their own in the updated version, keeping it running. Professional mouse operation and 4K18 sound/subjective fluency are still measured by users. The overall status of Phase7 is still not passed; this fix does not claim to solve existing 4K+FG timing issues.

Independent review_capture_modes scopedPASS: re-enumerate exit0, analyze the original USB descriptor offline and check it exactly the same, check the capture /NR actual measurement log, there is no new P0/P1/P2; it does not interfere with user capture. Final program SHA256: 2587E014D349402254C23C8B82108539B4C586E2C4C1D2C558BC636EB4AB34EB. preflight71PASS; the overall Phase7 status remains unchanged.
