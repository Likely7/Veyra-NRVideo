# Veyra 1.0.2

## Chinese

Download **Veyra-1.0.2-win64-portable.zip**, decompress it completely and run **Veyra.exe**. The remaining source code packages are for developers to use.

- Fixed an issue where PS5 would permanently run out of reconnections after resuming playback. After 30 seconds of continuous normal decoding, the next time the stream is interrupted, up to 3 retries will be obtained; a brief recovery of one or two frames will not refresh the count.
- When a manual connection encounters a host temporarily occupied by an old streaming session, it will wait for a limited time to retry and no longer give up immediately. Do not force preemption of other users' sessions.
- Each time a session is re-established, a 30-second wait for first frame is given to avoid using the 6-second disconnection timer of the old session; retries will still be stopped if the authentication is rejected and explicitly terminated.
- If the connection fails, the specific reason and error code will be displayed, and re-pairing will no longer be required. Add session cleanup log; keep the previous log after restart, and record separately for multiple instances.
- Retains 1.0.1's capture audio buffering fixes, as well as existing PS5, enhancement, frame generation, screenshot and export functionality.

This is a recovery logic fix and is not guaranteed to eliminate Wi-Fi packet loss or host outages. The computer and PS5 preferentially use wired connections.

Upgrade: Exit the old version, unzip it to a new directory and run it. Saved PS5 pairings remain in the current Windows user directory and there is no need to re-enter the pairing code. Migrate when enhancement settings need to be preserved `runtime_local/*.v1` and `veyra.ini`. 

The boundaries of the seven enhanced running files and experimental functions remain unchanged, and the community NR is still marked. `HashMismatch`;Allows users to replace DLLs. The SDK/runtime does not enter the source code Git, and comes with the corresponding source code, patches and licenses for FFmpeg and streaming dependencies. PS5 H.264 hardware decoding slicing patch remains.

## English

Download **Veyra-1.0.2-win64-portable.zip**, extract it completely and run **Veyra.exe**. The source archives are for developers.

- Fixed PS5 retry allowance remaining exhausted after playback recovered. Thirty seconds of continuous decoded progress renews up to three retries for the next outage. Brief recovery does not renew the allowance.
- Manual connections now retry temporary console session occupancy within a bounded allowance, without forcibly taking over another session.
- Every new session receives a 30-second first-frame window instead of inheriting the previous session's six-second stall deadline. Explicit terminal failures still stop retries.
- Connection failures retain their actual reason and codes instead of always suggesting pairing again. Added teardown diagnostics; GUI logs survive restarts and concurrent instances use separate files.
- Retains the capture-audio buffering repair from 1.0.1 and existing streaming, enhancement, frame generation, screenshot and export features.

These changes improve recovery; they do not eliminate Wi-Fi packet loss or console outages. Wired networking is recommended for the PC and PS5.

Close the old version and extract to a new directory. Saved pairing remains in the Windows user profile. Presets can be migrated using `runtime_local/*.v1` and `veyra.ini`.

The same seven enhancement runtimes and experimental boundaries remain. Community NR retains `HashMismatch`; user DLL replacement is allowed. Proprietary SDKs/runtimes stay out of source Git. Matching streaming and patched FFmpeg source, patches and licenses are supplied separately, including the PS5 H.264 hardware-decoding slice fix.
