# Veyra 2.1.3|Three types of RTX video super resolution, NR mesh adjustment and compatibility repair

This summary **After the official version of 2.1.2** Claude and Codex have been integrated into the mainline functions and fixes. Download the NVIDIA or AMD complete installation-free package according to the graphics card; there is no need to download the source code for normal use.

## 1. RTX video super resolution: three versions, independent gears

- **Standard**: Retain the original RTX video super resolution, support enlargement and same-size restoration.
- **High bit rate**: Added high bit rate model as another detail reconstruction option.
- **Streaming Media**: Added streaming media model, providing another processing style for compressed video.
- The digital gears are changed to **Low/Medium/High/Ultra High**; there are four levels each for standard and high bit rates, and streaming media provides **Medium/Ultra High**. Try to keep the corresponding gears when switching between the three versions.
- The basic super resolution and the second super resolution default to **mid-range**; when switching to the RTX version from DLSS/FSR for the first time and there is no old gear, it also starts from the mid-range. Explicitly saved selections and presets are maintained.
- High bit rate and streaming media are used for amplification; it will not run when the input has reached the target size. Please choose the standard version for same-size repair. Streaming requires RTX 30 or newer graphics card, feature availability is subject to actual device and running components.

### Comparison of old and new super resolution

![User provides: normal amplification, original standard ultra-high, new high bit rate ultra-high and new streaming media ultra-high](https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.1.3/docs/images/2.1.3/sr-comparison.png)

The original image is provided by the user and has not been redrawn. Normal zoom on the upper left for reference; original RTX video super resolution on the upper right (4); new high bit rate on the lower left (19); new streaming media on the lower right super high (23). In parentheses is the model mode number, not the frame rate or performance score**. Compare arrow fletching, hair, bowstring, and background foliage to observe changes in texture and edges. Different models have different processing styles, which are selected according to the film source and personal perception; this static picture does not represent the effect or running speed of all materials.

## 2. Three versions of dual super resolution and super sampling adaptation

- The second super resolution can independently select standard/high bit rate/streaming media, as well as its own gear, allowing the use of different versions from the basic super resolution.
- Maintaining the order of "basic super resolution → reduced to intermediate size → second super resolution", the super resolution card will display the processing size and two model summaries.
- "Retract to after super resolution" also supports three versions, which can shrink the super resolution results to the selected size.
- Settings, presets and restart restore unified saving of model selections; corrected the problem of preset format judgment still writing the old default value after changing the default gear.

## 3. NR parameter: intra-group mesh/list switching

- In **Enhancement Change** and **Manual Adjustment of Screen Control**, select "Mesh" or "List" respectively, and the two groups can use different adjustment methods.
- The amount of enhancement change is adjusted using a four-axis mesh, and the **total change intensity is still a slider**.
- Manual picture control completely covers nine items: **hue protection, chroma protection, neutral color protection, original image color retention, brightness maintenance, shadow protection, highlight protection, local compression, and temporal stabilization**.
- Mesh and list share the same set of parameters, and switching does not clear or save another set; the ability to adjust values, restore defaults, and save presets is retained.
- Auto/manual switching retains manual parameters and selected view; NR model, internal processing resolution and other settings remain in the original area.

## 4. RTX 30 VFG vs. RX 7000 NR

- Added **RTX 30 series VFG experiment compatible path** to reuse existing running components; RTX 40/50 continues to use the native path. The interface retains the experimental designation. Actual usability and performance depend on the graphics card and driver.
- Fixed the device identity matching of **RX 7000 core graphics + independent graphics environment**: NVAPI LUID follows the current computing context to avoid misidentification as another graphics card.
- NR worker selects the device according to the target graphics card before initializing HIP to avoid using the core graphics stream for independent graphics weight distribution; respects the external existing device visibility settings.
- Supplemented worker initialization phase, standard error and exception diagnosis to facilitate locating device creation failure. AMD packages have included updated open source NVAPI and workers, retaining the original model identity and license.

## 5. Playback, export and interface repair

- **Full screen progress bar**: Fixed the issue where the status change of the full screen control bar caused the drag to be canceled during the drag process; the pending jump state was correctly cleared when canceling the operation.
- **NVENC Export Jump**: H.264/HEVC Explicit synchronization of IDR cycles with existing GOP, recovery of cycle random access frames and MP4 jump index. Ordinary I frames will not be marked as safety key frames.
- **Menu text jitter**: Corrected the text bounce of the whole pixel after the spring animation reaches the end point drawn by the default software, retaining the original animation style and GPU drawing path.
- **NVIDIA Low Latency**: The high load warning is changed to red text, **only appears when "On + Enhance" is selected**, and hidden when "Off" and normal "On" are selected. For high loads, you can give priority to normal "on" and observe the effect according to your own equipment.

## 6. Validate data

- Final full software QtQuick return: **173 passes, 0 failures, 0 skips**; low latency prompt GPU drawing specialization **6 passes**.
- The actual program checks for new defaults, toggles prompts in lists/nodes, saves settings, and restores on reboot.
- Mainline integration verification: **7 groups of super resolution and dual combination, each group of 60 frames, a total of 420 frames passed the alignment check**.
- H.264/HEVC each exports **270 frames**, the period IDR is located at **0/120/240**, and the MP4 index is **1/121/241**; specially fixed acceptance coverage **14 groups of exports and 28 jumps**.
- The two final test packages of NVIDIA/AMD both completed file-by-file SHA256/ZIP verification, independent decompression, and minimum PATH to start playback. Software verification is primarily done on RTX 5070; the above numbers are verification results for the corresponding use cases and are not performance commitments for all graphics cards.

## Upgrade and keep settings

1. Download the package that matches the actual graphics card used by Veyra. **It is recommended to completely unzip it to a new writable directory**.
2. Completely exit the old and new versions. Default portable data in older versions `runtime_local/user-data-2.0.0`, copy to the corresponding location of the new version; copy the custom LUT separately `runtime_local/luts`. If the data directory is changed, the actual path displayed in "Settings → About" of the software shall prevail.
3. Start a new version and check the presets, source and model selections. Keep the old directory and make sure the new version is normal before sorting it out yourself.
4. After exiting, packages of the same graphics card type can be overwritten and decompressed, but old components are easily left behind; migration to the new directory is clearer. **Do not overwrite new versions of components with entire old runtimes or old DLLs, and do not mix NVIDIA/AMD packages. **

The new installation effect is turned off by default; the upgrade retains the settings that have been explicitly saved, and the default mid-range will not force overwriting of your choices.

## Downloads, source code and components

- NVIDIA/AMD complete runtime packages are on this Assets page; each package carries a file-by-file manifest, component sources, and licenses.`SHA256SUMS.txt` Provide download verification value.
- [Application and RX 7000 network corresponding source code](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.3-sources);[Build and fix dependency source code](https://github.com/Likely7/Veyra-NRVideo/blob/v2.1.3/docs/BUILD_2.1.3.md). Source code and running components are released separately.
- NR, RTX30 VFG and corresponding community-run components remain experimental. The component version, source, signature status and SHA256 are listed in the package manifest; they do not represent official certification or cooperation from NVIDIA.

## English summary

Since 2.1.2: three RTX Video SR families with medium defaults; independently selectable second-pass models; inline NR web/list editing with all nine manual correction controls; experimental RTX30 VFG compatibility; RX7000 multi-GPU identity/HIP selection repairs; fullscreen seeking, periodic NVENC IDR/seek indexes and software-rendered menu text fixes. Boost warnings appear in red only when On + Boost is selected. Existing explicit settings are preserved. Extract into a fresh directory and migrate only your user-data/LUT folders after exiting both versions. The supplied comparison shows model modes, not performance measurements.

## Support & feedback / Support & feedback

<p align="center">
  <a href="https://discord.gg/c9aREyMj8"><img src="https://img.shields.io/badge/Discord-Join%20Community-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join Veyra on Discord" height="36"></a>
  &nbsp;&nbsp;
  <a href="https://www.patreon.com/cw/Likely7" title="Patreon Home / Creator page"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/support/patreon-home.svg" alt="Patreon Home / Creator page" height="36"></a>
  &nbsp;&nbsp;
  <a href="https://www.patreon.com/Likely7/posts/buy-me-coffee-175018110" title="Buy me a cup of coffee · US$5 / Coffee support"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/support/patreon-coffee.svg" alt="☕ Buy me a cup of coffee · US$5 / Coffee support" height="36"></a>
</p>

<p align="center">
  Check out the author’s updates on the Patreon homepage; ☕ Click the coffee button to go directly to the US$5 sponsorship page.<br>
  Visit the creator page for updates, or open the US$5 coffee support page.
</p>

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="WeChat Sponsored" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.1.3/docs/images/community/group-8-20261102.png" alt="Veyra Communication Group 8" width="220">
</p>

Left: WeChat sponsorship (voluntary, does not affect functionality); Right: Communication group 8. The group code is marked in the picture and is valid before **2026-11-09**. Please check the warehouse for updates when it expires.

Left: optional donation; right: community group 8. QR valid before 2026-11-09.

[Veyra Software Knowledge Base / Knowledge base](https://qcnv4i7tnd7l.feishu.cn/wiki/space/7688258025282358221?ccm_open_type=lark_wiki_spaceLink&open_tab_from=wiki_home): A collection of usage documents for four group chats, covering software and capture card FAQs.

