# PR34 capture format and settings recovery

User authorization merges PR34, completes all formats of the current device, automatically saves capture page modifications, continues last time and starts automatic recovery.

Baseline local main 76f41b3, remote main 4ceb2df, PR original commit f1f53ace. Isolate the branch codex/pr34-capture-settings-20261012, retain author submissions and verified mainline fixes, and do not mix in XeSS experiments that have not yet been merged. 62 existing working trees and 509 uncommitted files are protected by E:/项目/Veyra/archives/pr34-capture-settings-20261012/start.json; the only main is promoted according to this authorization.

## Implementation and verification

- Retain resolution, frame rate, and pixel format linkage, enumerate driver media types and public discrete frame rates, do not use fixed resolutions or frame rate whitelists, and do not make up device combinations. Format reported by the device but inaccessible by the player still has restrictions listed, and silent replacement is prohibited.
- Adapt to DeckLink automatic mode, scan type, old format key, driver property page recall and query result expiration; no new capture buffer, pixel readback, GPU wait or continuous UI drawing are added.
- Devices/Formats/Audio/Framerate/Color are instantly saved, and rollover, SDR, audio mode and buffering are restored as global settings across edit modes. Continue using the same recovery path as last time and start auto-entering. Missing devices/formats/audio must not be silently replaced by another input.
- Building actual Windows products and associated formats, preferences, capture/DeckLink testing; actual GUI modifications in private configurations, disconnected exits, reboots, resumes and auto-restores. The parts without corresponding real cards are clearly listed as unverified.

Full product E:/项目/Veyra This task build/tests/logs/tmp/reports/archives directory. Maintains 33ms statistics and approximately 250ms state rhythm, GPU default priority, NR/SR/frame generation algorithm and runtime library originals. No sub-Agents are sent, and the real user configuration is not modified. No packaging, no Release, no shutdown; complete PR34 and necessary adapted main merge/normal push after verification, no forced push.
