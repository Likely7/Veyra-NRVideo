# Stream fingerprint index

This standalone C++20 module contains the incremental extractor, rolling votes,
an immutable index reader, and a GSSTRM02 reference builder. Index storage is
independent of extraction and voting. The ctypes bridge lives in
`../../python/gamesub/stream_native.py`.

## Compact reference storage

`GSSTRM03` uses the existing compact inverted-index design: grouped hash/library
keys, starting offsets with a sentinel, and packed32 track/frame positions.
The current 5,854-track broadcast catalog needs 19 frame bits and 13 track bits.
Width is computed from the complete catalog; unrepresentable catalogs fail
explicitly rather than truncating positions. All rows and ordering, including
hot fingerprints and multiple positions in a track, are preserved. Per-library
hot-bucket caps and candidate rules are unchanged.

The reader accepts GSSTRM02 and GSSTRM03 with the same native ABI. Existing
builders can keep producing GSSTRM02, then convert the immutable reference:

```sh
python scripts/gamesub/pack_stream_index.py original.bin compact.bin
```

The adjacent `.bindings.json`, when present, is copied unchanged. The compact
file requires the updated reader; old DLLs cannot read GSSTRM03. Keep the DLL
and reference together when upgrading or rolling back. This source change
does not install resources or change player defaults.

## Build and test

```sh
cmake -S scripts/gamesub/native/stream -B <private-build> -DCMAKE_BUILD_TYPE=Release
cmake --build <private-build> --config Release --parallel 2
ctest --test-dir <private-build> -C Release --output-on-failure
```

Set `GAMESUB_STREAM_NATIVE_DLL` to the built DLL/dylib/so, then run:

```sh
python -m unittest discover -s scripts/gamesub/native/stream -p 'test_*.py' -v
```

Python tests use NumPy and synthetic PCM; no game audio, subtitle databases or
reference index downloads are required. They compare candidates and vote
diagnostics between the two storage formats and cover empty catalogs, corrupt
layouts, separate library caps, long positions and the exact packed32 boundary.
The C++ test independently recounts 160 consecutive rolling windows.

## Verification on 2026-12-05

All 52,017,276 ordered tuples in the complete broadcast reference were decoded
and compared independently: zero field differences and identical catalog.
File size changed from 832,512,648 to 210,767,512 bytes (74.68% smaller).
Windows compared 762 full-catalog input windows with the old DLL/old format,
new DLL/old format and new DLL/compact format; candidates and diagnostics were
identical. Warm reader timing over twelve samples per arm, including posting
decoding and hot caps, changed from 917.59 to 251.16 ns/query. This 3.65x ratio
is not an end-to-end subtitle speedup.

Two full six-resource replays each used 190.5 seconds of real-time PCM. Process
tree CPU normalized over sixteen logical processors changed from 2.22% to
2.17%, without new IDs, position/text errors or missed cues. Bounded A/B/B/A
repeats of transition and DJ overlap scenes had median differences of roughly
11-12 ms with crossing individual timings. This does not establish zero
latency difference or multi-hour game stability. Binaries, reference indexes
and recorded audio are not included in this source commit.
