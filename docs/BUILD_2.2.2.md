# Veyra 2.2.2 build and corresponding source code

Windows x64 releases are built with MSVC 2022, Ninja Release, Qt 6.8.3, and Inno Setup 7.1.1. AMD and NVIDIA installers and portable packages use the same version of the core program and package their respective running components according to the actual GPU.

- The product source code is submitted as **52481824847b6ad20c9872af1fa3575ff8b74141**. The project version and display version are both 2.2.2, use the official Ed25519 update public key, and leave the test update port blank. The package manifest includes source code commits, file size, and SHA-256.
- FFmpeg uses n9.0.2, 256 slices, D3D12VA reference pool and deinterlacing patch. The corresponding source code contains the actual built configuration, dav1d and zlib source code and license.
- AMD RX 7000 workers use the MIT network layer from RedDuke 1.4.0, fixed at 3d7eb7cac4a5185455ae029d9a3339369d900f88. The FSR header file is 2.4.0, and the distribution runtime library uses the verified 2.3.0.
- The build versions of Chiaki and libdovi follow the corresponding source code of [2.2.1](BUILD_2.2.1.md). The new source page also provides shared archives. The source code archive does not include private runtime libraries, local presets, startup music and test materials.
- ANR B20, RIFE and real-time translation models are installed on demand. Startup music is only provided in the running package. The Windows installer is not yet signed by the Authenticode publisher, and the signature of the online update index can be independently verified.

[Source code assets and verification](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.2-sources) · [Complete update and measured data](RELEASE_NOTES_2.2.2.md) · [Third Party License](../THIRD_PARTY_NOTICES.md)
