# Parallel MJPEG decoding

Choose **CPU Fast** under **Capture card → MJPEG decoder** and reconnect. This enables parallel decoding and YUY2 output. **Stock decoder** is the default.

The parallel path accepts baseline 8-bit 4:2:2 MJPEG with embedded tables and a restart marker after each MCU. It uses even capture sizes up to 3840×2160. If a frame cannot be split safely or a worker fails, the decoder retries that frame whole and resumes parallel decoding on the next compatible frame.

Run `ctest -R veyra_mjpeg_bands --output-on-failure` to check pixels, timestamps and fallback against whole-frame decoding.
