# Veyra Windows installation package

The installation wizard uses Veyra's sunset background, logo, and icon. Installs by default to the current user's %LOCALAPPDATA%\Programs\Veyra (NVIDIA) or Veyra (AMD). You can browse or enter other local directories. Desktop shortcut and launch on completion are both optional. The start menu contains Veyra and uninstall entries, and the Windows "Installed Applications" will also display the corresponding version.

Veyra.exe in the installation directory is a fixed startup entry. Programs and running components are located in the versions subdirectory and follow the version layout of existing signature updates. Installing into a directory writable by the current user retains write permissions required for updates and rollbacks. The official online installation still uses the Ed25519 public key built into the release version and the GitHub signature list.

The same installation package can be repaired and installed in the original location. Uninstallation will remove installed programs, shortcuts, version directories and update caches, retaining user configuration and LUTs under the root directory runtime_local, as well as other files placed by the user in the root directory. versions and.veyra-update are directories managed by the program. The virtual camera still registers and uninstalls with the system through the component entrance in the player.

## Build

Using Inno Setup 7.1.1 x64, Python 3.11 and Pillow. The installer is made from a single audited GPU stage. The program, launcher, and update worker are from the same build, and the build script checks the payload path, size, and SHA-256. The compiler license is placed with the package in the licenses directory of the version directory. [Official compiler download and verification](https://jrsoftware.org/inno-setup/downloads/verify)

```powershell
py -3.11 -X utf8 -B -I scripts/package-windows-installer.py --stage <GPU-stage> --build <build> --iscc <ISCC.exe> --output <artifacts> --work-dir <tmp> --log <compile-log> --local-test
```

For local verification use --local-test. Formal distribution uses the stage and corresponding source code that have passed the release review. When configuring formal Authenticode, pass the signing command to --sign-tool. This command uses the $f file parameter of Inno Setup to separately sign the Setup and the uninstaller within the package. The current local test product is unsigned. [Inno Setup SignTool](https://jrsoftware.org/inno-setup/documentation/topic_setup_signtool.htm)

The public release is the same as the existing portable ZIP, with NVIDIA and AMD production ready separately from the same build and the corresponding source code and license.
