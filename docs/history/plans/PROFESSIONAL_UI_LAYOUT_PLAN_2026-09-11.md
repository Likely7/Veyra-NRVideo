# Professional mode text and layout adjustment plan

Status: Pending user confirmation, panel rearrangement has not yet been implemented. This round only adds the live broadcast compatibility experimental switch.

## Current issues

current `SettingsWindow.cpp` The enhancement page mixes the NR master switch, running version, super resolution, NR size strategy, protection area and 12 sets of model/residual parameters; the audio is hidden at the bottom of the frame generation page. A large number of controls inserted by incrementally increasing y offsets are not grouped uniformly. The fixed area occupies 128 logical pixels, with resident version/request explanation and large restore button. The actual operable area is too small. Users must remember the location of parameters and scroll repeatedly, and some drop-down boxes only rely on the option content to explain their purpose.

The goal of this program is to find the function first and then adjust the parameters. Keep the layout of daily mode, glass vision, and video areas; don’t make space by reducing font size and hiding frequently used settings. Rearrangement does not change the order of enhancements, parameter meanings, or algorithms.

## Panel structure

The professional panel uses six fixed categories, and the narrow panel is also fully displayed without horizontal hidden scrolling:

```text
image quality frame generation sound
Show Preset Export
--------------------------------
Current category title Reset this page
Commonly used settings in this category
Fine settings for this category
```

The six categories use two rows and three columns of buttons of the same width, and their positions are always fixed. The total height of the classification bar is approximately 72 logical pixels. Cancel the current two-section technical prompt, and only retain one line of "Effective/Applying/Failure Recovered" in the normal state. When an error occurs, the reason is displayed, and there is no need to request a revision number to occupy the main operating area; revision, etc. are moved to diagnosis. Global restore is left on the default page by default, with the scope of action clearly stated next to it.

| Classification | Common areas | Follow-up area |
| --- | --- | --- |
| image quality | super resolution switch, algorithm, target size, quality; NR switch, running version, processing size | NR intensity and local adjustment, NR protection area, residual fine adjustment, experimental parameters |
| Frame generation | frame generation method, magnification, content frame rate strategy | Optical flow source and quality, AMD half-size option; no more sound |
| sound | Sync mode, manual offset, volume | audio/video deviation and device recovery status; currently unavailable device options are not forged |
| show | Live broadcast compatibility mode, adapt to window/original ratio, full screen | Original painting/enhanced contrast, split screen; clearly differentiated from the export target size |
| Default | Current preset, save, save as, load | Rename, delete, start default, restore all defaults |
| Export | Format, location, start export | Progress, Pause/Cancel, Priority Viewing, Restrictions |

The image quality page also provides a fixed "super resolution / NR / protection / fine adjustment" section positioning entry. Click to scroll to the corresponding paragraph, without creating four additional deep pages, and the paragraphs will always remain in the same order. Each category remembers its own scroll position.

## image quality page view

```text
super resolution resolution [switch]
Algorithm [RTX video super resolution]
Target size [2K] [4K] [8K]
Quality [Low][Medium][High][Highest]

NR picture enhancement [switch]
Running version [NVIDIA original]
Processing dimensions [real-time] [native]
Increase Strength 1.00
----------------------------------- Slider

NR protection area [switch]
Selected area 0 / 4
[Frame selection] [Clear]

Fine adjustments [expand arrow]
Experimental parameters [expand arrow]
```

Algorithm, running version uses existing glass selector, option set smaller size/mass/magnification uses segmented buttons. The quality level is only displayed when RTX Video SR is selected; no invalid quality control is left when DLSS SR is selected. The entire set of disabled settings retains the title and current value for easy finding and opening; frequently used settings are not included in the advanced area by default.

## Unified copywriting

| current text | Suggested text | Describe location |
| --- | --- | --- |
| Experimental NVIDIA NR enhancements | NR picture enhancement, with "experimental" mark next to it | Hover Explain Community Experiment Integration |
| NVIDIA Original · RTX 50 | NVIDIA Original | Option copy: RTX 50; community version RTX 40/50 needs actual machine verification |
| Community Compatible · RTX 40/50 Experiment | Community Compatible Edition | Experimental flags and hardware verification scope retention |
| Real-time NR · ~1080 internal processing | real time | Always show actual internal processing dimensions, don't just write "1080" |
| Native NR · High performance cost | Native | Actual dimensions always shown; performance cost tips |
| NR/DLSS Optical Flow · Performance/Balance/Quality | Motion estimation quality | Options only write performance, balance, quality |
| capture 60→30fps processing (PS5 30 frames) | 60Hz input is processed at 30fps | The prompt explains that this is a processing strategy, not a capture card mode. |
| capture audio sync | audio/video sync | Both file and capture are used; actual capability differences are stated in the status |
| Enhanced variation | Enhance blending | Review item by item based on the residual meaning of the code and cannot be written as sharpening/denoising |
| Local shading/local structure | keep current name | Do not give new meaning to the algorithm without evidence of image quality. |
| UI correction key | UI fixes (experimental) | Separate from "NR Protection Area", does not claim to be able to cull game HUD |

Do not repeat field names and long explanations in select boxes. Chinese fields are mainly used, NR, DLSS, and XeSS are reserved for identification algorithms; manufacturers/APIs/data formats, etc. are placed on the component page or hovered. Values have uniform decimal places, and the unit is pasted after the value; unknown delays are displayed as "unmeasured", and do not use 0 as a pretense.

## real time status

The real-time processing status retains an independent area, and the first screen displays priority: source frame processing fps, effective frame generation fps, display submission fps, and software delay. Specify where the "software latency" measurement starts and ends; it must not be renamed to include the total end-to-end latency of the capture card and display.

The following is the time spent in the expandable stages: frame acquisition, color, super resolution, optical flow, NR, frame generation, and rendering; the parallel stages cannot be directly added to pretend to be the total time spent. The actual running version, display mode and failure reason are placed here and will not be repeated on the parameter page.

## Size and interaction

- The panel width extends from 296 to 420 logical pixels and can be dragged within the range; 14px main field, 12px secondary text, 16px group title, scaled according to DPI, not abbreviated according to window width.
- The row height is 32 to 36, the control height is 32, the group spacing is 16 to 20, and the spacing between labels and controls is 4 to 6; the values are right-aligned, and long options are moved to the next line.
- The category and status are fixed at the top of the panel and do not scroll; the content scrolls independently by category. Value boxes, sliders, and selectors continue to prohibit scroll wheel changes.
- The keyboard tab order is consistent with the visual order; automatic scrolling occurs when the focus enters the off-screen control.
- Provides panel setting search: enter "40 / live broadcast / 30 frames / audio/video / super resolution" to list the corresponding fields. After selecting, jump to the category and location and highlight it briefly. Search is not a substitute for visible grouping.
- When the switch is being applied, "Applying" is displayed, and if it fails, the recovery status is displayed; to avoid the refresh of the progress text causing the entire layout to flicker.

## Implementation sequence and acceptance

1. Change the absolute y offset chain to the sequential row layout of each category; keep the existing control ID and callback, and prioritize avoiding behavioral regressions.
2. Implement six classifications and sound migration, image quality paragraph positioning, and scrolling memory for each page.
3. Organize the copy, numbers, units and conditions available status, and then search and compress the status.
4. Verify that all original settings can still be found, modified, saved and restored; no new professional parameter stacks are added in daily mode.

Checked at least 720x540, 1040x540 and 1280x900, no overlap or truncation at 96/144/192 DPI, all fields accessible via scrolling and keyboard. Users search for super resolution targets, NR versions, 30fps processing, audio/video synchronization, live broadcast compatibility and export, each with a maximum of one classification click; image quality details can have a maximum of one paragraph positioning. The layout can be said to be complete only after the actual interaction and screenshots have been measured.
