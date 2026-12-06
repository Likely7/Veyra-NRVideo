# NR reticular regulators: research and three candidate directions

2026-11-05. Users requested research on interactive ideas; the NR interface or algorithm will not be changed in this round.

## in conclusion

You can learn from the interaction of dragging points directly on the grid, seeing multiple parameters at the same time, and retaining reference shapes, but you cannot apply DaVinci Color Warper to NR intact. Color Warper's grid has continuous hue/saturation coordinates; NR parameters are a mixture of model input, enhanced residuals, color preservation, time domain processing and run settings, with no natural continuous relationship between adjacent points.

Source: [Blackmagic Design Official Color Warper Introduction](https://www.blackmagicdesign.com/products/davinciresolve/color). The NR conclusion here comes from this repository `NrLayerEditor.qml`, `NrSettings`, `ResidualSettings`, `NrCorrectionSettings`, is not a capability statement of the upstream tool.

## Checked actual parameters

| category | Current parameters and range | Constraints on new interactions |
|---|---|---|
| Model input | Intensity/local shading/local structure 0–1; Skin type -1 means unspecified, specified value 0–2 | The skin texture effect has not been confirmed, and it is not suitable for beginners; AMD does not open NVIDIA style control |
| Enhanced variation | Total amount 0–5; darken/lighten/color/lightness 0–2, default is 1 | The total amount is multiplicative control and must be distinguished from the single item; 0 means canceling the corresponding change, not turning the image black |
| Manual screen control | Hue/Chroma/Neutral/Primary Color Preservation/Brightness Preservation/Dark Parts/Highlights/Local Compression/Temporal Stabilization, 0–1 each | It only takes effect when the control is turned on and manual is used; increasing protection usually reduces the corresponding NR changes, but does not mean that image quality will necessarily improve |
| automatic regulation | Generate protection value by style 0/1/2, intensity 0–1 | The automatic state cannot display the old manual values and pretend to be manipulating the actual output |
| time domain | There is also an anti-flicker switch and algorithm gear; when the control is turned on, the control takes over the stability | The pause screen cannot accept motion stability and cannot be overlapped with the old anti-flicker. |
| Run settings | Model version, performance model, internal dimensions, motion source, processing sequence | No graphics style nets are included; these will change capabilities/resources/history status, and some will rebuild the pipeline |

## Three candidate directions

### A: Adjust directly in groups, give priority to suggestions

Open the NR panel in one place, so parameters don't have to be expanded one by one. The three fixed tabs of "Change/Protect/Model" are retained, and the main controls on the page are visible at the same time.

- **Change Network**: The four directions are darkening, lightening, color, and brightness, which directly correspond to the existing four 0–2 parameters. Default is 1 in the middle circle; 0 in the center, 2 in the outer circle. The total change amount 0–5 is placed independently under the net, with SD "overall magnification" to prevent the total amount and individual items from seeming to overlap.
- **Protection Network**: First, the six axes of primary color retention, brightness maintenance, shadow protection, highlight protection, local compression, and temporal stabilization are displayed. Hue, chroma, and neutral color protection display detailed controls directly below the same page. The default values are different, using the default markers for each axis and the dotted default polygon, without forging a common default ring.
- **Model Page**: Intensity, local shading, and local structure are displayed directly; style and unproven items remain clearly labeled. AMD only displays the actual available items and does not draw fake control points.

Advantages: No hidden multi-parameter mapping, old presets are reversible value by value, and can be fully synchronized with professional numerical controls. Limitations: The role of "darkening change" and "protection" still needs to be explained; spider webs by themselves do not eliminate concept learning. It should be supplemented by a one-sentence effect reminder, default reference and picture comparison.

### B: A single complete parameter network, suitable for people who are familiar with parameters

The same network is divided into three sectors according to model/change/protection, and all valid parameters are visible; drag radially along the axis, and the current parameter description and value are displayed in the center.

Advantages: See everything at a glance. Problems: The axes are too dense, the ranges are inconsistent, the connecting lines of weakly correlated parameters will imply non-existent relationships, and the narrow sidebar is difficult to operate. It is not recommended as the default entry for beginners; at most it is the professional mode full-screen parameter adjustment panel.

### C: Screen Intent Network, long-term candidate

The main axis uses result languages such as "preserve color, preserve light and shade, control shadows, control highlights, texture changes, and motion stability". One point can affect multiple underlying parameters.

Among them, the first four items have direct parameters available; "Texture Change" cannot directly regard the local structure/total residual amount as general sharpness, and "Motion Stability" also requires acceptance during playback. Multi-parameter axes must first be calibrated with real-life, animation, low-bitrate, HDR, sports and other materials, and the mapping and conflict rules must be published before talking about ease of use. There is currently no promise that dragging a "detail" point will steadily improve all materials.

Advantages: The learning threshold may be the lowest. Cost: New product behavior and verification work, improper mapping will hide parameter complexity. It is not yet a proven algorithm that can be implemented directly.

## Recommended interaction details

1. Points are only dragged along their own axes; trawling arbitrary polygons and automatically pulling adjacent points does not have the default behavior because there is no geometric interpolation contract between NR axes.
2. Click the hit area to be at least 24–28 logical pixels; press the lock axis and drag out of the panel to still complete or cancel; Esc rolls back the drag.
3. Shows the original value, current value, and a specific impact when dragging, such as "Outward: color change with increasing NR"; does not use "bigger is better" area or scoring.
4. Both the default dotted line and the original shape of the opened panel can be referenced; double-clicking a single point restores the default value of the parameter, and the entire group returns to individual operation. Numeric input, directional pad fine-tuning and undoing are retained.
5. When automatic protection is turned on, the actual derived shape is displayed and read-only; after the user selects manual, the current automatic parameters are first used before editing to avoid sudden jumps. Before switching, make sure that it will overwrite the manual value, and the existing manual value should be reversible.
6. Provides current layer on/off comparison, frozen picture comparison and playback comparison; freezing is only suitable for spatial effects, and stability depends on movement. Multilayer NR makes it clear which layer is being edited.
7. All operations are still reused `edited(index,key,value)` Save structures with existing ones; run settings are not rebuilt over and over again due to drag points. The new network and the numerical control read the same settings.
8. There is no gradient rainbow to suggest that this is a color sampler; this design does not select a color or object. If you want to locally adjust the NR after absorbing color in the picture, that is an additional masking/selective synthesis function that needs to be designed separately.

## Pre-implementation acceptance threshold

- After the old preset is read in, nets and values are consistent value-by-value; ranges, unspecified values, AMD capability differences, and auto/manual status are correct.
- Mouse, touch, zoom, drag out controls, Esc, Enter, defocus, single point/whole group recovery, layer switching and undo are all submitted without error.
- Lists and node pages share components and do not copy two sets of parameter mappings; save, restart, and export pictures and videos to read the same parameters.
- There is no additional CPU/GPU readback, unbounded update, or model rebuild for dragging points; repeated modification of historical parameters respects the existing reset contract.
- Use a novice to complete the three tasks of "reducing color casts, retaining dark parts, and reducing flickering". Only if it is easier to find than the existing slider and can understand the results can it be considered an interactive benefit; acceptance cannot be based solely on appearance.

It is recommended to choose A to make a static interaction sketch first, and then decide whether to develop it. This article does not authorize the reinstatement of any withdrawn experiments.
