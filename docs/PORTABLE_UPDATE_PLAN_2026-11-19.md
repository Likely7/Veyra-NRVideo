# Portable ZIP online update

2026-11-19. Users confirm continued use of GitHub's NVIDIA and AMD portable ZIPs. Windows Public Publisher Signature is accessed separately. Testing and release verification use independent Ed25519 keys.

## User operations

2.1.9 Users exit the old version, decompress the first ZIP that supports updates, and start the root directory `Veyra.exe`. When you need the original settings, you can copy them from the old directory `runtime_local/user-data-2.0.0` and `runtime_local/luts` to the root directory of the new version `runtime_local`. The streaming account data of the same Windows user is still managed by the original user directory and protection mechanism. The browser extension's protocol registration can point to the portable directory's `Veyra.exe`, subsequent updates use the same entry.

Open "Settings → About → Check for updates". When there is a new package that can be verified, click "Update Now" to view the download percentage and installation steps in the same window. After the installation is complete, click "Restart Now" to switch and open the new version. Selecting "Later" or closing normally will keep the new version pending restart. The download can be canceled and restarted after the export is complete. The virtual camera is registered with the system using its standalone installer.

The "Download Route" on the same page can choose GitHub direct connection, GH-Proxy or GHFast. The default is direct connection, and the software will remember the selection. GH-Proxy forwards version checking and downloading, GHFast forwards list and downloading, and version checking still uses GitHub API. When the selected image or its response fails to be verified, the same request returns to GitHub direct connection and is retried. The transfer is stopped when the user cancels the download. The two mirrors only forward publicly released files, and the installation still checks the version, package type, Ed25519 signature, size and SHA-256 one by one. [GH-Proxy Service Documentation](https://gh-proxy.com/docs/github-accelerator) · [GHFast](https://ghfast.top/)

## Product placement and protection

- The root initiator is responsible for process mutual exclusion and selecting the active version. Each version of the engine, Qt, shader and GPU runtime is independent. Settings, LUTs and logs are located outside the version directory. User-defined files and previous full versions can be retained after updating. Please clean up the old version folders that are no longer used when the software exits. The active version and the rollback version are `current-version.txt` Two rows of records are specified.
- Keep the original GitHub latest official version check. Read the signature list from the corresponding Release, fix the warehouse, platform and package type, limit the download size and available redirect domain names. The client verifies the Ed25519 signature and ZIP size and SHA-256. Old versions, incorrect package types, metadata tampering, and corrupted downloads cannot trigger installation.
- The update process rechecks the manifest and ZIP while the main program is running, via the Windows Accessory Service and the system `tar.exe` Unpack and verify the new version starts with independent configuration. After passing, move the version directory into place and record the verified version and ZIP digest. The launcher atomically updates the active version after receiving a restart request. After the restart process waits for the installation lock to be released, open the new version from the original launcher and is compatible with the existing root launcher protocol. If the installation fails, continue to use the old version. You can also pass it when the new version starts abnormally. `Veyra.exe --rollback` Fallback.
- Internal test builds configure independent testing public keys and loopback addresses through CMake. Formally built warehouses and lines are fixed into the program. Version check and release page entries are provided when the public key is not configured. The first version requires the one that comes with Windows `tar.exe`. The installer and updater run with the current user rights.

## Issuance process

1. The Ed25519 private key is created and protected separately for distribution, and the raw 32-byte public key is exported using OpenSSL. The public key is passed to CMake as 64 lowercase hexadecimal characters `-DVEYRA_UPDATE_PUBLIC_KEY=...`. The Ed25519 SubjectPublicKeyInfo DER output by OpenSSL is 44 bytes, and the last 32 bytes are the public key. Private keys are stored in a controlled distribution environment in encrypted PEM.
2. Audit NVIDIA and AMD version stages according to the existing process. After the signature service is ready, first complete the Authenticode signature of your own EXE/DLL, and then generate the stage's file hash. built with the same `veyra_qml_ui.exe`, `veyra_portable_launcher.exe` and `veyra_update_worker.exe` Pack.
3. The two stages are executed separately `scripts/package-portable-update.py wrap`. The final file name is `Veyra-<version>-NVIDIA-win64-portable.zip` and `Veyra-<version>-AMD-win64-portable.zip`. 
4. implement `scripts/package-portable-update.py sign`, enter the two final ZIPs, version, optional release digest, and release private key. generate `Veyra-portable-update-v1.json`, the signature covers the exact manifest bytes. Treat the two ZIPs and manifests as assets of the same official Release, and then confirm that the complete file can be downloaded externally. Use a new version number when the ZIP content needs to be changed after publishing.

```powershell
py -3.11 -X utf8 -B -I scripts/package-portable-update.py wrap --version <version> --stage <vendor-stage> --build <build> --output <artifacts>
py -3.11 -X utf8 -B -I scripts/package-portable-update.py sign --version <version> --nvidia <nvidia-zip> --amd <amd-zip> --openssl <openssl-exe> --key <offline-ed25519-key> --notes <summary> --output <artifacts>
```

Windows trust uses Authenticode. Ed25519 verifies the completeness of the update manifest and download published by Veyra. Defender detection is still handled by Windows.
