[Veyra 2.1.9 "Welcome the arrival of GTA6" has been released]

This time, we directly upgraded from 2.1.6 to 2.1.9. The main updates are:

① New sunset color, new wordmark and startup animation, you can switch back to classic in settings.
② Start the music and play it once every time you open it. It will continue after the animation ends without looping; it will stop immediately when you open the media. The corner button only stops this time and will still play when reopened; only the setting switch will be closed permanently.
③ Full effect removal adds new red frame display, selection and dragging, the window/full screen position can be adjusted, hiding does not lose the area, screenshots and recordings do not have red frames.
④ Fixed the statistical infinite loop stuck that may be triggered by XeSS when capturing window size changes and browser video switching to full screen.
⑤ The audio input of the capture card is separated from the local monitoring: after selecting the audio input, turn off the monitoring, and there will still be game sounds during recording and instant playback. Do not select "Don't capture audio".
⑥ Supports capturing windows of other Windows virtual desktops; adds G-SYNC application configuration checking, repair and recovery.
⑦ For dual graphics cards, display card/processing card identification and cross-card prompts are added. For the secondary card, select and enable "Also use this graphics card for computing" in Settings → Performance, and reopen the media to take effect; cross-card frame dropping has not yet been cured.
⑧ AMD has added AMF FRC video frame generation 2X; the new configuration of RX9000 gives priority to FSR4 ML, and falls back to FSR3.1 when preview is unavailable. RX9000 ML is still waiting for more feedback from actual cards.

209 component regression items passed; music with the same configuration passed 8 restarts. Previous functions such as automatic deduplication, 60→30, F9 playback and microphone will continue to be retained. The ANR runtime component is still not distributed with the package.

Download: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.9
Select the NVIDIA or AMD package according to the actual graphics card used, and extract it to a new directory. The communication group has been updated to 12 groups. The QR code is on the release page and is valid until November 22.
