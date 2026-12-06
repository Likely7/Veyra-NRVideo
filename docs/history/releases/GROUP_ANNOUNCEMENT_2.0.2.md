Veyra 2.0.2 has been released. This time we have organized the new features and subsequent fixes of 2.0.0:

• New interface: Minimalist/Professional mode, node editing, up to four layers of NR, independent color correction and a new export queue, supporting four languages.
• Added PC (Sunshine/Moonlight) and experimental Xbox streaming, sharing enhancement chain with PS5 and capture card.
• NR now has three switchable versions: 50-series NVIDIA original, Lecram, and 20–50 series SF-v2. The original settings are retained.
• Added automatic resume from last time: After turning it on in settings, start automatic recovery of video and progress, or open the capture card according to the last configuration; the startup page can be minimalist/professional.
• Both minimalist and professional modes add 1× / 1.5× / 2× / 3× video speed and maintain sound tone.
• Fixed the stuck/abnormality caused by RTSS superposition of small aircraft. It is automatically compatible by default and the monitoring values are only superimposed on the video.
• Fix the exception when Xbox negotiates null values and disconnects, and completes the video feedback; fixes the problem of VRR capture input repeatedly clearing the frame generation history.
• Includes fixes such as breakpoint recovery after GPU reset during export, screen freezing after anti-flicker is turned off, no sound when continuing to capture, multi-layer NR load display and color grading effects.

The automatic exit window for abnormal full-screen memory has been changed to a setting switch and is turned off by default. The root cause of the 5060 Ti graphics memory increase has not yet been confirmed; affected friends are asked to continue to provide feedback on the long-term stability of the Xbox and the VRR capture effect of the host. There is no guarantee that all devices have been resolved.

You only need to download a compressed package, decompress it completely and run veyra_qml_ui.exe. It is recommended to unzip to a new directory and keep the old version for easy rollback. When using small aircraft and OBS game capture at the same time, enable "Use Microsoft Detours API hooking" for Veyra in RTSS, or use OBS window capture instead.

Download: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.0.2
