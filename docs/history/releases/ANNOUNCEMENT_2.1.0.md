Veyra 2.1.0 is released!

The key updates this time:

1. AMD NR is upgraded to lmxxf 0.44. RX9000 can switch Small/original model through "Enable Performance Optimized Version", which is enabled by default and supports independent selection and saving of each layer. This time there is no new NR support for RX6000/7000.
2. Added FXAA/SMAA/MLAA anti-aliasing, which can be used for lists and nodes. It can be used with super resolution to improve edge aliasing. The 4K standard test overhead of RTX5070 is about 0.15–0.30ms, which varies depending on the material.
3. A new independent beauty effector is added: dermabrasion and face original painting protection are switched on and off separately, supporting 468-point facial contours, facial features protection and multiple adjustments. Face original painting protection can restore the face before all effects are processed and reduce NR excessive changes to the character. The final measured single-face grid version is about 0.93ms for 1080p and about 1.42ms for 4K.
4. Fixed the unselectable/missing items of capture card resolution, frame rate and pixel format, added a new searchable complete list of old versions and custom size check; clearly reported an error when the driver did not support it or changed the format without authorization, related settings and continued saving from the last shared session.

At the same time, fixes such as network buffering/reconnection, slow server playback, AVerMedia multi-channel audio, window capture zoom recovery, professional full-screen accidental pause, minimalist full-screen mouse not hiding, and export/node saving are integrated. The QR code of the new 6 groups has been updated to the README and release page.

Downloads and full updates:
https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.0

Software knowledge base (software, capture card FAQ):
https://qcnv4i7tnd7l.feishu.cn/wiki/space/7688258025282358221?ccm_open_type=lark_wiki_spaceLink&open_tab_from=wiki_home

Select the NVIDIA or AMD package according to the graphics card and completely extract it to the new directory. This time, the original package accepted by everyone is released directly without repackaging. The interface shows that 2.1.0-test is normal. AMD's new model does not yet have native card performance data. Feedback on specific models, settings and logs is welcome.
