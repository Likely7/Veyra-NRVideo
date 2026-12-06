# 2.1.0 Bilibili home page correction (2026-10-19)

Correct address provided by user:`https://space.bilibili.com/19500532?spm_id_from=333.1007.0.0`. 
The account ID of the original address is missing the last digit; HTTP 200 can only indicate that the page is accessible, but cannot prove that the account is correct.
This revision `QmlPlayerBridge::openSponsorLink`, Existing sponsorship page acceptance expectations and sponsorship page instructions.
Based on Claude's integrated main `e3453c2`, does not change the enhancement link, UI refresh frequency, version number, runtime library or model.

Build inheritance `docs/BUILD_2.1.0_TEST.md`, the tool is
`E:/项目/Veyra/tmp/bilibili-2.1.0-20261019/tools/build.py --check-clean --jobs 2 veyra_qml_ui`. 
Application build passed (234.8 seconds), receipt `E:/项目/Veyra/logs/bilibili-2.1.0-20261019/build-20261019-122231/receipt.json`; 
The compiled product contains the complete correct URL, excluding the old incorrect URL terminated by a null character; see `reports/bilibili-2.1.0-20261019/compiled-link.json`. 

By Claude `package210.py stage|seal|cold` Recipe reprinted for NVIDIA/AMD two packs,
The displayed version is still `2.1.0-test`. The tool copy only adjusts the task directory, source code working tree and this record path.
Output:`E:/项目/Veyra/test-packages/bilibili-2.1.0-20261019`. Original package retained.
Package audit, ZIP hash, cold start and playback results to output directory `DELIVERY.json`, `cold-start.json` shall prevail;
These operating results are generated after the packet is sealed and are not declared passed in advance. No GitHub pushes or releases.

## Result after packetization

`package210.py stage`, `seal`, `cold` All passed; each of the two packages was cold-started with D3D12 and the software interface.
GTA 4K videos played for 14 seconds each, actually delivering 399–404 frames, with no QML/GPU errors checked.
The AMD package checks boot and playback on native NVIDIA graphics cards, without revalidation for AMD NR inference.
`tmp/bilibili-2.1.0-20261019/verify.py` Compare Claude's original two packages: only the EXE and document are different.
QML, shaders, runtimes, models per file SHA256 identical; reporting `reports/bilibili-2.1.0-20261019/final.json`. 
ZIP and source code bound to packet submission `66b3210`;The acceptance result of this article is added after the package is sealed, and the code in the package will not be changed.
