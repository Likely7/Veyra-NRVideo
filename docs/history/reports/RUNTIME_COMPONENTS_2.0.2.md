# Veyra 2.0.2 NR runtime choices

All three choices appear in the same NR selector in List and Node mode. Changing the selection rebuilds every NR layer together. Existing saved selections and defaults are preserved: new RTX 50 configurations use Lecram; RTX 20/30/40 use SF-v2. The NVIDIA original is an explicit RTX 50 choice. Availability is experimental and is not a claim of validation on every model.

| Choice / choice | File relative to package | Version | Signature |
|---|---|---|---|
| RTX 50 · Lecram | `runtime/experimental/nvngx_dlssnr.dll` | 310.8.3.0 | HashMismatch; community modified |
| RTX 20–50 · SF-v2 | `runtime/experimental/nr-ampere/nvngx_dlssnr.dll` | 310.8.2.0 | NotSigned; community build |
| RTX 50 · NVIDIA original / original | `runtime/experimental/nr-original/nvngx_dlssnr.dll` | 310.8.0.0 | Valid / NVIDIA |

Original file: 165840496 bytes, SHA256 `E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E`. It is the previously approved local original, copied unchanged. The signature describes this binary; Veyra's experimental Feature 18 integration is not NVIDIA certification or complete official DLSS 5 support.

All other identities remain those of [2.0.0](RUNTIME_COMPONENTS_2.0.0.md). The complete 43-file publisher lock is `RELEASE_2.0.2_RUNTIME_LOCK.json`; the package includes `release-runtime-manifest.json`. Proprietary runtime/SDK files are not in source Git. Delete an unused variant's DLL to remove it; selecting a missing/incompatible variant fails explicitly and restores the previous working settings. Publisher hashes do not block replacement DLLs at application startup.

Both lists and nodes provide the above three types of NR. The entire chain is synchronized during switching, and the original selections and default values are retained. The historical ID 0 is still Lecram, ID 2 is SF-v2, and the retired ID 1 continues to be migrated to SF-v2; the original ID 3 is added to prevent the old default from being quietly changed to other DLLs. The validity of the original signature does not mean Veyra is officially certified by NVIDIA. Users can replace the DLL by themselves, and compatibility needs to be confirmed by themselves.
