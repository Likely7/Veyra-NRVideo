# Building the patched FFmpeg libraries for Windows ARM64

Use the corresponding-source archive from the [Veyra 2.2.3 source release](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.3-sources). The SHA-256 of `FFmpeg-9.0.2-Veyra-patched-source.zip` is `e5d28cdf201a287964e146cf68a36ce1576ba3fa68bfd506ee633fa00305c268`. It includes FFmpeg n9.0.2, dav1d 1.5.4 and zlib 1.3.2. The three FFmpeg patches pinned by `scripts/ci/make-ffmpeg-overlay.py` are already applied.

On the ARM64 host, provide LLVM-MinGW with the native `aarch64-w64-mingw32` tools, CMake, Ninja, Meson, pkgconf and an MSYS2 shell with GNU Make, diffutils and coreutils. The build used Clang 23.1.7, CMake 4.5.1, Ninja 1.13.2, Meson 1.10.0 and GNU Make 4.4.1. The MSYS2 tools may be x64. Keep paths free of spaces for the FFmpeg Makefiles.

### Build the dependencies

Start in the extracted archive in an MSYS2 shell, with the tools above on `PATH`. Use a separate, absolute `WORK` directory for build and install output. Use native Windows versions of CMake, Ninja, Meson and pkgconf.

```bash
set -eu
: "${WORK:?Set WORK to an empty build directory}"
SRC=$PWD
mkdir -p "$WORK"
PREFIX=$(cygpath -am "$WORK/prefix")
export CC=aarch64-w64-mingw32-clang CXX=aarch64-w64-mingw32-clang++
export AR=llvm-ar STRIP=llvm-strip
JOBS=${JOBS:-2}

cmake -S "$SRC/zlib-source" -B "$WORK/build-zlib" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DZLIB_BUILD_TESTING=OFF -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_STATIC=ON
cmake --build "$WORK/build-zlib" --parallel "$JOBS"
cmake --install "$WORK/build-zlib"
# The Windows static target produces libzs.a, but the upstream zlib.pc requests -lz.
cp "$PREFIX/lib/libzs.a" "$PREFIX/lib/libz.a"

meson setup "$WORK/build-dav1d" "$SRC/dav1d-source" --prefix "$PREFIX" \
  --libdir lib --buildtype release --default-library shared \
  -Denable_tests=false -Denable_tools=false
ninja -C "$WORK/build-dav1d" -j "$JOBS"
meson install -C "$WORK/build-dav1d" --no-rebuild
```

### Build FFmpeg

```bash
export PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig"
mkdir -p "$WORK/build-ffmpeg"
cd "$WORK/build-ffmpeg"
sh "$SRC/ffmpeg-patched/configure" --prefix="$PREFIX" \
  --enable-cross-compile --arch=aarch64 --target-os=mingw32 \
  --cross-prefix=aarch64-w64-mingw32- --cc="$CC" --cxx="$CXX" --host-cc="$CC" \
  --enable-asm --disable-x86asm --enable-shared --disable-static \
  --disable-autodetect --enable-w32threads --disable-doc --disable-programs \
  --disable-avdevice --disable-debug --enable-avcodec --enable-avformat \
  --enable-avfilter --enable-swscale --enable-swresample --disable-filters \
  --enable-filter=bwdif,deinterlace_d3d12 --enable-d3d11va --enable-d3d12va \
  --enable-dxva2 --enable-mediafoundation --enable-libdav1d --enable-zlib \
  --enable-schannel --pkg-config=pkgconf \
  --extra-cflags="-I$PREFIX/include" --extra-ldflags="-L$PREFIX/lib"
make -j "$JOBS" V=1
make install
```

The x64 release used MSVC with the dynamic CRT and x86 assembly. Its filter DLL was built separately from the other five FFmpeg libraries. This build uses LLVM-MinGW with the Windows UCRT and AArch64 assembly, and builds the same two optional filters with the other libraries in a single configuration. It links zlib statically and dav1d dynamically. The application needs `libdav1d.dll` next to the six FFmpeg DLLs. Preserve the LGPL, dav1d and zlib notices and their corresponding sources when packaging.

### Use the libraries from MSVC

From an ARM64 MSVC developer PowerShell, set `$prefix` to the installed prefix. Build the import libraries from the exports of the six DLLs. Their import records must name the versioned DLLs in `bin`.

```powershell
$versions = @{ avcodec=63; avformat=63; avutil=61; avfilter=12; swscale=10; swresample=7 }
foreach ($lib in $versions.Keys) {
    $dll = Get-Item -LiteralPath (Join-Path $prefix "bin/$lib-$($versions[$lib]).dll")
    $exports = dumpbin /nologo /exports $dll.FullName
    if ($LASTEXITCODE) { throw "Cannot inspect $dll" }
    $names = @($exports | ForEach-Object {
        if ($_ -match '^\s*\d+\s+[\da-fA-F]+\s+[\da-fA-F]{8,16}\s+(\S+)') { $Matches[1] }
    })
    if (!$names.Count) { throw "No exports in $dll" }
    $def = Join-Path $prefix "lib/$lib.def"
    @("LIBRARY $($dll.Name)", "EXPORTS") + $names | Set-Content -Encoding ascii $def
    lib /nologo /machine:ARM64 "/def:$def" "/out:$(Join-Path $prefix "lib/$lib.lib")"
    if ($LASTEXITCODE) { throw "Cannot create $lib.lib" }
}
```

For Veyra's `-DVEYRA_FFMPEG_ROOT=<prefix>` option, place this module in `<prefix>/share/ffmpeg/FindFFMPEG.cmake`.

```cmake
set(FFMPEG_INCLUDE_DIRS "${VEYRA_FFMPEG_ROOT}/include")
set(FFMPEG_LIBRARY_DIRS "${VEYRA_FFMPEG_ROOT}/lib")
set(FFMPEG_LIBRARIES "")
foreach(lib avcodec avformat avutil avfilter swscale swresample)
  list(APPEND FFMPEG_LIBRARIES "${FFMPEG_LIBRARY_DIRS}/${lib}.lib")
endforeach()
set(FFMPEG_FOUND TRUE)
```

Two CPU checks linked against the generated MSVC imports. One decoded a mono 48 kHz PCM WAV and recovered all eight signed 16-bit samples exactly. The other decoded a 1920×1080 H.264 frame with 68 IDR slices and recovered all 3,110,400 expected YUV420 samples. The DLLs also registered D3D12 decoding for H.264 and HEVC and the `bwdif` and `deinterlace_d3d12` filters. Those registration checks do not exercise a GPU.
