# Play on Veyra

The extension passes the direct HTTP or HTTPS address of the currently playing HTML5 video to Veyra, and also supports opening tabs with direct media addresses. Web page login, DRM, blob addresses and browser-specific video streams need to be played in the browser.

1. Open the extension management page in Chrome or Edge and enable developer mode.
2. Select "Load unzipped extension" and select this directory.
3. Open the media address, click the extension button, and then click "Open address with Veyra".

When Veyra is running, extensions pass `127.0.0.1:18765` Shipping address. If you want to start Veyra from a shutdown state, you can first run the `install-protocol.cmd` register `veyra://play`. You can also paste HTTP, HTTPS or RTSP media links directly into the player through the "playback address".
