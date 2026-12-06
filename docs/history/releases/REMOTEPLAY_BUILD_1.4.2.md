# Veyra 1.4.2 build and corresponding source code

This release build enables Remote Play, the application source code corresponds to Git tag v1.4.2, and integrates the verified modifications of the previously isolated branch. NVIDIA FSR4 experiments have been rolled back.

Veyra-1.4.2-source.zip provides the current application source code and build scripts, as well as the unchanged 1.4.1 FFmpeg and RemotePlay corresponding source code ZIP. The dependent version has not been changed, and the original file name is retained to accurately mark the source. source-manifest.json records release commits, branches, work-tree status and per-file SHA256.

Chiaki is fixed at 0e16950165f06e5c3291537c2eeba6e852be7120 in streetpea/chiaki-ng, with patches in scripts/remoteplay/patches. The combined program is applicable to Chiaki's AGPL-3.0-only and OpenSSL exception, and Veyra's own source code is GPLv3. See licenses/remoteplay for each dependent license.

FFmpeg uses the existing 32→256 slices PS5 H.264 patched version and dav1d, and the portable package licenses/FFMPEG-VEYRA-BUILD.json records the binary identity; relies on the source package to retain the actual patch and build instructions.

Build with VS2022 x64, CMake/Ninja and self-prepared authorized SDK; see BUILD.md for details. The isolated build script scripts/build-isolated.ps1 accepts Root, BuildDirectory, DependencyCache, TempDirectory and DisplayVersion=1.4.2. The runtime, NVIDIA/Intel SDK, credentials, and test media are not included in the source package.
