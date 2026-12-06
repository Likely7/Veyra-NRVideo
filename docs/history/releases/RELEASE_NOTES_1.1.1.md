# Veyra 1.1.1

## Chinese

- Added **RTX 30 Compatible · Experimental** NR run version, independent of NVIDIA original and RTX 40/50 Community Edition, no need to manually overwrite DLL.
- **All enhancements are turned off by default at first startup**: NR, super resolution, and internal frame generation are all turned off to avoid loading high-load effects when the screen is opened for the first time. Saved settings are retained.
- Improved isolation and release of experimental run version switching, compatibility query is limited to selected NR components; system drivers or disk DLLs are not modified.

How to use: Professional mode → Enhance → NR running version, select the version corresponding to the graphics card, and then manually turn on NR. For RTX30, first try the real-time mode and turn off SR/FG, and then adjust after confirming that it can run normally. This option does not unlock DLSS frame generation.

**Verification Scope**: Real NR execution on RTX5070, three running versions in the same process switching and playback/screenshot/export regression. RTX30 real card performance, image quality and stability are still subject to user acceptance; do not interpret the experimental options as guaranteed support for the full range. Both community NR files are modified versions with signature status HashMismatch. Allows users to replace DLLs without enforcing hash locks.

Download **Veyra-1.1.1-win64-portable.zip**, unzip it completely and run Veyra.exe. To upgrade, please unzip to a new directory; copying the old settings will restore the original enabled effects. Smooth Motion is still managed by the NVIDIA App, and the software is turned off by default without changing the driver settings.

## English

- Added a separate **RTX 30 compatibility · Experimental** NR runtime option, alongside the original and RTX 40/50 community variants. No manual DLL overwrite is needed.
- **All enhancements are off on a fresh installation**: NR, super resolution and internal frame generation. Existing saved preferences remain intact.
- Scoped runtime compatibility and teardown to the selected NR component without modifying driver entry points or DLL files on disk.

Select the NR runtime in Professional mode, then explicitly enable NR. Start RTX30 testing with realtime NR and SR/FG disabled. This option does not unlock DLSS frame generation.

Actual NR execution, same-process runtime switching, playback, screenshots and export were tested on RTX5070. RTX30 performance, quality and stability still require hardware validation. Both community NR binaries have Authenticode status HashMismatch. User DLL replacement remains allowed.

Download **Veyra-1.1.1-win64-portable.zip**, extract fully and run Veyra.exe. Restoring old preferences restores their enabled effects. NVIDIA App continues to control Smooth Motion independently.

---

The RemotePlay-source and FFmpeg-source ZIPs provide corresponding dependency source and are not needed to run Veyra. Proprietary SDKs, credentials and development files are excluded. The portable includes the existing PS5 H.264 hardware-decoder slice fix; all experimental features retain their stated limits.
