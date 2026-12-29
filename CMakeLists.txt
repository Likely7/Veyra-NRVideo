cmake_minimum_required(VERSION 3.24)

project(veyra VERSION 2.2.7 LANGUAGES C CXX)

# The Windows runtime needs the resource compiler; Linux does not have one.
if(WIN32)
  enable_language(RC)
endif()
# Moonlight/Xbox have C sources independently of the optional PS5 backend.
# Shown in the EXE's version resource and in the package name. CMake versions
# must be numeric, so the beta marker lives here instead.
set(VEYRA_DISPLAY_VERSION "${PROJECT_VERSION}" CACHE STRING "Human-readable version string")
# The cache keeps the first value it ever saw, so a release that bumps
# project(VERSION) used to ship an EXE still stamped with the previous display
# string. Re-align it whenever the cached label does not start with the project
# version; an explicit matching label (e.g. "1.4.0beta") is still honoured.
if(NOT VEYRA_DISPLAY_VERSION MATCHES "^${PROJECT_VERSION}")
  message(STATUS "VEYRA_DISPLAY_VERSION ${VEYRA_DISPLAY_VERSION} does not match project ${PROJECT_VERSION}; using ${PROJECT_VERSION}")
  set(VEYRA_DISPLAY_VERSION "${PROJECT_VERSION}" CACHE STRING "Human-readable version string" FORCE)
endif()

# ---------------------------------------------------------------------------
# Linux: the OBS filter module only. Every target below is COM / D3D11 / D3D12
# / Win32 bound, so the portable part of the pipeline lives in linux/ instead
# of growing ifdefs through 100k lines of Windows code. See docs/OBS_FILTER.md.
# ---------------------------------------------------------------------------
if(NOT WIN32)
  add_subdirectory(linux/obs)
  return()
endif()
add_subdirectory(src/virtualcam)

# Ninja matches the localized /showIncludes prefix against the compiler's
# piped output. Keep the bytes as emitted, which may differ from the console
# code page.
if(MSVC AND CMAKE_GENERATOR MATCHES "Ninja")
  set(VEYRA_INCLUDE_PROBE "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/veyra-include-probe")
  file(WRITE "${VEYRA_INCLUDE_PROBE}.h" "// Dependency parser probe\n")
  file(WRITE "${VEYRA_INCLUDE_PROBE}.cpp" "#include \"veyra-include-probe.h\"\n")
  execute_process(COMMAND "${CMAKE_CXX_COMPILER}" /nologo /utf-8 /showIncludes /c /TP "${VEYRA_INCLUDE_PROBE}.cpp" "/Fo${VEYRA_INCLUDE_PROBE}.obj"
    OUTPUT_VARIABLE VEYRA_INCLUDE_OUTPUT ERROR_VARIABLE VEYRA_INCLUDE_OUTPUT
    RESULT_VARIABLE VEYRA_INCLUDE_RESULT ENCODING NONE)
  if(NOT VEYRA_INCLUDE_RESULT EQUAL 0 OR NOT VEYRA_INCLUDE_OUTPUT MATCHES "(^|[\r\n])([^\r\n]*: )[ ]*[A-Za-z]:[^\r\n]*veyra-include-probe.h")
    message(FATAL_ERROR "Unable to verify MSVC/Ninja header dependency prefix")
  endif()
  set(CMAKE_CL_SHOWINCLUDES_PREFIX "${CMAKE_MATCH_2}")
endif()

# ---------------------------------------------------------------------------
# Veyra cache variables and feature switches (Playbook section 5.1).
# Machine-specific absolute paths are resolved by scripts/build.ps1 at
# configure time; CMakePresets.json stays free of local paths.
# ---------------------------------------------------------------------------
set(VEYRA_DLSS_SDK_ROOT "" CACHE PATH "NVIDIA DLSS SDK root")
set(VEYRA_NVOF_SDK_ROOT "" CACHE PATH "NVIDIA Optical Flow SDK root")
if(NOT VEYRA_NVOF_SDK_ROOT)
  set(VEYRA_NVOF_CANDIDATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/nvidia/Optical_Flow_SDK_5.0.7")
  if(EXISTS "${VEYRA_NVOF_CANDIDATE}/NvOFInterface/nvOpticalFlowCommon.h")
    set(VEYRA_NVOF_SDK_ROOT "${VEYRA_NVOF_CANDIDATE}")
  endif()
endif()
set(VEYRA_RUNTIME_ROOT "" CACHE PATH "Local NVIDIA runtime root")
set(VEYRA_FFMPEG_ROOT "" CACHE PATH "vcpkg-installed x64-windows root with FFmpeg (player deps)")
option(VEYRA_ENABLE_DEINTERLACE "Enable optional LGPL FFmpeg deinterlacing module" ON)
set(VEYRA_CLIP_TOOLS_ROOT "" CACHE PATH "vcpkg-installed x64-windows root with openh264-enabled FFmpeg (clip tooling only)")

option(VEYRA_ENABLE_EXPERIMENTAL_DLSSNR
  "Enable local-only experimental Feature 18 adapter" OFF)
option(VEYRA_ENABLE_REMOTEPLAY "Build PS5 Remote Play with pinned Chiaki source" OFF)
option(VEYRA_ENABLE_MOONLIGHT "Build the Moonlight / Sunshine streaming core (pinned moonlight-common-c)" OFF)
option(VEYRA_ENABLE_XBOX "Build Xbox home streaming (unofficial; libdatachannel from the vcpkg tree)" OFF)
option(VEYRA_ENABLE_DLSS_SR "Enable public DLSS SR backend" OFF)
option(VEYRA_ENABLE_DLSS_FG "Enable public DLSSG backend" OFF)
option(VEYRA_ENABLE_NVOF "Enable NVIDIA Optical Flow guidance" OFF)
option(VEYRA_ENABLE_D3D12_DEBUG "Enable D3D12 debug layer" ON)
set(VEYRA_FIDELITYFX_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/amd/FidelityFX-SDK/sdk" CACHE PATH "Local official FidelityFX SDK 1.1.4")
set(VEYRA_XESS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/intel/xess-3.0.2" CACHE PATH "Local Intel XeSS SDK 3.0.2")
set(_veyra_fidelityfx_default "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/amd/FidelityFX-SDK-2.4.0/Kits/FidelityFX")
if(NOT EXISTS "${_veyra_fidelityfx_default}/api/include/ffx_api_loader.h" AND
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/amd/FidelityFX-SDK-2.3.0/Kits/FidelityFX/api/include/ffx_api_loader.h")
  set(_veyra_fidelityfx_default "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/amd/FidelityFX-SDK-2.3.0/Kits/FidelityFX")
endif()
set(VEYRA_FIDELITYFX2_ROOT "${_veyra_fidelityfx_default}" CACHE PATH "Local AMD FidelityFX SDK Kits/FidelityFX tree")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(VeyraWarnings)
include(VeyraShaders)

# NVIDIA's static NGX core shim (nvsdk_ngx_s*.lib) is built against the
# static CRT (MT/MTd); match it for the diagnostic tools that link it.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Moonlight targets come after the runtime setting: they link into the same
# executables as the rest of the engine, so they must use the static CRT too.
if(VEYRA_ENABLE_MOONLIGHT)
  set(VEYRA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
  include(VeyraMoonlight)
  veyra_apply_warnings(veyra_moonlight_protocol)
  add_executable(veyra_moonlight_protocol_tests tests/moonlight/ProtocolTests.cpp)
  target_compile_features(veyra_moonlight_protocol_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_moonlight_protocol_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_moonlight_protocol_tests PRIVATE veyra_moonlight_protocol)
  veyra_apply_warnings(veyra_moonlight_protocol_tests)
  # The same fake host as a process, for the end-to-end UI check (scripts/moonlight/ui-demo.py).
  add_executable(veyra_moonlight_mockhost tests/moonlight/MockHostServer.cpp)
  target_compile_features(veyra_moonlight_mockhost PRIVATE cxx_std_20)
  target_compile_definitions(veyra_moonlight_mockhost PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_moonlight_mockhost PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests/moonlight)
  target_link_libraries(veyra_moonlight_mockhost PRIVATE veyra_moonlight_protocol)
endif()

# ---------------------------------------------------------------------------
# Targets grow phase by phase; only what actually compiles is declared.
# ---------------------------------------------------------------------------
add_library(veyra_base STATIC
  src/base/Log.cpp
  src/base/PrivateFrameTrace.cpp
  src/base/NgxResult.cpp
  src/base/FileIdentity.cpp
  src/base/LauncherInstance.cpp
  src/base/InstanceWindow.cpp
  src/base/RuntimePaths.cpp
  src/base/NetworkHistory.cpp
  src/base/ThunkHook.cpp
  src/media/M3uPlaylist.cpp
  # .cube parsing, the runtime LUT store and named colour looks: low level, no
  # D3D12, shared by the ingest pipeline and the settings/import paths.
  src/engine/ColorLut.cpp
  src/engine/ColorLookStore.cpp
)
veyra_apply_warnings(veyra_base)
target_compile_options(veyra_base PUBLIC /utf-8)
target_compile_features(veyra_base PUBLIC cxx_std_20)
target_compile_definitions(veyra_base PUBLIC
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(veyra_base PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(veyra_base PUBLIC bcrypt wintrust crypt32 version)

add_executable(veyra_logger_tests tests/unit/LoggerTests.cpp)
target_compile_features(veyra_logger_tests PRIVATE cxx_std_20)
target_link_libraries(veyra_logger_tests PRIVATE veyra_base)

add_executable(veyra_m3u_playlist_tests tests/unit/M3uPlaylistTests.cpp)
target_compile_features(veyra_m3u_playlist_tests PRIVATE cxx_std_20)
target_compile_options(veyra_m3u_playlist_tests PRIVATE /utf-8)
target_link_libraries(veyra_m3u_playlist_tests PRIVATE veyra_base)
add_test(NAME veyra_m3u_playlist_tests COMMAND veyra_m3u_playlist_tests)

# EDID peak luminance parsing. DXGI reports MaxLuminance as a full-scale fill while
# HDR is on, so the panel's own CTA-861 declaration is the only truthful source.
# Pure byte parsing: no Windows API, so the samples are real exported EDIDs.
add_executable(veyra_edid_peak_tests tests/unit/EdidPeakTests.cpp)
target_compile_features(veyra_edid_peak_tests PRIVATE cxx_std_20)
target_include_directories(veyra_edid_peak_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(veyra_edid_peak_tests PRIVATE /utf-8)

# Custom: CM v2.9 / v4.0 trim decoding and CB1's Adaptive HDR Mapping table. Both
# are pure arithmetic on values the pipeline already carries, so they can be checked
# offline without a GPU or a Dolby Vision parser.
add_executable(veyra_dovi_cm4_trim_tests tests/unit/DoviCm4TrimTests.cpp)
target_compile_features(veyra_dovi_cm4_trim_tests PRIVATE cxx_std_20)
target_include_directories(veyra_dovi_cm4_trim_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(veyra_dovi_cm4_trim_tests PRIVATE /utf-8)

# Dolby Vision Profile 7 enhancement-layer upsampling (ETSI GS CCM 001 Annex B).
# Pure integer arithmetic, no GPU or FFmpeg needed. The expected values in the test
# are worked out by hand from the spec (weight sums, edge replication, step-wise
# clipping) rather than copied from the implementation.
#
# The test also reads shaders/YuvToLinearRgb.hlsl itself and compares the coefficients
# written there against the spec text - a .dxil cannot run on the GPU offline, so what
# can be verified is that "the .hlsl coefficients equal the spec". The path comes from
# the build system (VEYRA_YUV_SHADER) instead of the test guessing a relative path.
set(VEYRA_YUV_SHADER_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/shaders/YuvToLinearRgb.hlsl")
add_executable(veyra_dovi_el_upsample_tests tests/unit/DoviElUpsampleTests.cpp)
target_compile_features(veyra_dovi_el_upsample_tests PRIVATE cxx_std_20)
target_include_directories(veyra_dovi_el_upsample_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(veyra_dovi_el_upsample_tests PRIVATE /utf-8)
target_compile_definitions(veyra_dovi_el_upsample_tests PRIVATE
  "VEYRA_YUV_SHADER=\"${VEYRA_YUV_SHADER_SOURCE}\"")
# Recompile the test when the shader changes, otherwise it reads stale logic.
set_property(SOURCE tests/unit/DoviElUpsampleTests.cpp APPEND PROPERTY
  OBJECT_DEPENDS "${VEYRA_YUV_SHADER_SOURCE}")

# Content peak detection (mpv's hdr-compute-peak). Header-only arithmetic: the
# detector is fed luminance samples and returns a percentile, so the whole thing is
# checkable offline without a GPU. Assertions are written against the libplacebo
# semantics the implementation mirrors (percentile, smoothing period, black cutoff,
# scene-change window), not against the implementation itself.
add_executable(veyra_content_peak_tests tests/unit/ContentPeakDetectTests.cpp)
target_compile_features(veyra_content_peak_tests PRIVATE cxx_std_20)
target_include_directories(veyra_content_peak_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(veyra_content_peak_tests PRIVATE /utf-8)

add_executable(veyra_dovi_enhanced_curve_tests tests/unit/DoviEnhancedCurveTests.cpp)
target_compile_features(veyra_dovi_enhanced_curve_tests PRIVATE cxx_std_20)
target_include_directories(veyra_dovi_enhanced_curve_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(veyra_dovi_enhanced_curve_tests PRIVATE /utf-8)

add_executable(veyra_instance_recovery_tests tests/unit/InstanceRecoveryTests.cpp)
target_compile_features(veyra_instance_recovery_tests PRIVATE cxx_std_20)
target_link_libraries(veyra_instance_recovery_tests PRIVATE veyra_base user32)
veyra_apply_warnings(veyra_logger_tests)

add_executable(veyra_private_frame_trace_tests tests/unit/PrivateFrameTraceTests.cpp)
target_compile_features(veyra_private_frame_trace_tests PRIVATE cxx_std_20)
target_link_libraries(veyra_private_frame_trace_tests PRIVATE veyra_base)

# 性能诊断 analysis (docs/PERF_DIAGNOSTICS.md): standard C++ only, shipped as
# veyra_frame_analyzer.exe next to the player, which runs it as a child process.
add_library(veyra_frame_analysis STATIC
  src/diagnostics/FrameAnalysis.cpp
  src/diagnostics/FrameReport.cpp
  src/diagnostics/FrameAnalysisInternal.h
  src/diagnostics/MiniJson.h
  include/veyra/diagnostics/FrameAnalysis.h)
target_compile_features(veyra_frame_analysis PUBLIC cxx_std_20)
target_compile_options(veyra_frame_analysis PRIVATE /utf-8)
target_compile_definitions(veyra_frame_analysis PRIVATE UNICODE _UNICODE NOMINMAX)
target_include_directories(veyra_frame_analysis PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_executable(veyra_frame_analyzer apps/frame-analyzer/main.cpp)
target_compile_options(veyra_frame_analyzer PRIVATE /utf-8)
target_compile_definitions(veyra_frame_analyzer PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(veyra_frame_analyzer PRIVATE veyra_frame_analysis)
add_executable(veyra_frame_analysis_tests tests/unit/FrameAnalysisTests.cpp)
target_compile_options(veyra_frame_analysis_tests PRIVATE /utf-8)
target_compile_definitions(veyra_frame_analysis_tests PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(veyra_frame_analysis_tests PRIVATE veyra_frame_analysis)

# On-screen text reading for live translation (OCR passes, cleanup, line timing),
# with a scripted OCR engine: no GPU, no Windows OCR language needed.
add_executable(veyra_screen_text_tests tests/unit/ScreenTextTests.cpp src/engine/ScreenText.cpp)
target_compile_features(veyra_screen_text_tests PRIVATE cxx_std_20)
target_link_libraries(veyra_screen_text_tests PRIVATE veyra_base)

# When each on-screen line's translation is shown (src/ui/CaptionPresenter.h, no Qt).
add_executable(veyra_caption_presenter_tests tests/unit/CaptionPresenterTests.cpp)
target_compile_features(veyra_caption_presenter_tests PRIVATE cxx_std_20)

add_executable(veyra_export_timeline_tests tests/unit/ExportTimelineTests.cpp)
target_compile_features(veyra_export_timeline_tests PRIVATE cxx_std_20)
target_link_libraries(veyra_export_timeline_tests PRIVATE veyra_base)
veyra_apply_warnings(veyra_export_timeline_tests)

add_executable(veyra_area_fg_times_tests tests/unit/AreaFgTimesTests.cpp)
target_compile_features(veyra_area_fg_times_tests PRIVATE cxx_std_20)
target_compile_options(veyra_area_fg_times_tests PRIVATE /utf-8)
target_compile_definitions(veyra_area_fg_times_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_include_directories(veyra_area_fg_times_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
veyra_apply_warnings(veyra_area_fg_times_tests)
add_test(NAME veyra_area_fg_times COMMAND veyra_area_fg_times_tests)
add_executable(veyra_area_fg_masks_tests tests/unit/AreaFgMasksTests.cpp)
target_compile_features(veyra_area_fg_masks_tests PRIVATE cxx_std_20)
target_compile_options(veyra_area_fg_masks_tests PRIVATE /utf-8)
target_compile_definitions(veyra_area_fg_masks_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
veyra_apply_warnings(veyra_area_fg_masks_tests)
add_test(NAME veyra_area_fg_masks COMMAND veyra_area_fg_masks_tests)
add_executable(veyra_area_fg_slide_tests tests/unit/AreaFgSlideTests.cpp)
target_compile_features(veyra_area_fg_slide_tests PRIVATE cxx_std_20)
target_compile_options(veyra_area_fg_slide_tests PRIVATE /utf-8)
target_compile_definitions(veyra_area_fg_slide_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
veyra_apply_warnings(veyra_area_fg_slide_tests)
add_test(NAME veyra_area_fg_slide COMMAND veyra_area_fg_slide_tests)

add_executable(veyra_dlssg_lite_policy_tests tests/unit/DlssgLitePolicyTests.cpp)
target_compile_features(veyra_dlssg_lite_policy_tests PRIVATE cxx_std_20)
target_include_directories(veyra_dlssg_lite_policy_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
veyra_apply_warnings(veyra_dlssg_lite_policy_tests)

add_library(veyra_gfx STATIC
  src/gfx/GpuSchedulingPriority.cpp
  src/gfx/NvidiaVrrProfile.cpp
  src/gfx/D3D12DeviceContext.cpp
  src/gfx/CommandSlotRing.cpp
  src/gfx/PresentSink.cpp
  src/gfx/EdidSource.cpp
  src/gfx/GpuKeepWarm.cpp
  src/gfx/XessPresenter.cpp
  src/gfx/XessMfgUnlock.cpp
  src/gfx/XessPacing.cpp
  src/gfx/FsrFgPresenter.cpp
  src/gfx/AmfFrcBackend.cpp
  src/gfx/RifeDmlBackend.cpp
  src/gfx/AmfVideoSrBackend.cpp
  src/gfx/FsrSrBackend.cpp
  src/gfx/XessSrBackend.cpp
  src/gfx/Fsr4SrBackend.cpp
)
veyra_apply_warnings(veyra_gfx)
target_compile_features(veyra_gfx PUBLIC cxx_std_20)
target_link_libraries(veyra_gfx PUBLIC veyra_base d3d12 dxgi dxguid)

# Isolated driver-profile policy/ABI tests: no NGX, media source or graphics device.
add_executable(veyra_vrr_profile_tests tests/unit/NvidiaVrrProfileTests.cpp src/gfx/NvidiaVrrProfile.cpp)
target_compile_features(veyra_vrr_profile_tests PRIVATE cxx_std_20)
target_include_directories(veyra_vrr_profile_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(veyra_vrr_profile_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
veyra_apply_warnings(veyra_vrr_profile_tests)

add_executable(veyra_nvidia_power_profile_tests tests/unit/NvidiaPowerProfileTests.cpp)
target_compile_features(veyra_nvidia_power_profile_tests PRIVATE cxx_std_20)
target_compile_options(veyra_nvidia_power_profile_tests PRIVATE /utf-8)
target_include_directories(veyra_nvidia_power_profile_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(veyra_nvidia_power_profile_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
veyra_apply_warnings(veyra_nvidia_power_profile_tests)
add_test(NAME veyra_nvidia_power_profile COMMAND veyra_nvidia_power_profile_tests)
if(EXISTS "${VEYRA_XESS_ROOT}/inc/xess_fg/xefg_swapchain_d3d12.h")
  target_include_directories(veyra_gfx PRIVATE "${VEYRA_XESS_ROOT}/inc")
  target_compile_definitions(veyra_gfx PRIVATE VEYRA_HAS_XESS=1)
endif()
if(EXISTS "${VEYRA_XESS_ROOT}/inc/xess/xess_d3d12.h")
  target_include_directories(veyra_gfx PRIVATE "${VEYRA_XESS_ROOT}/inc")
  target_compile_definitions(veyra_gfx PRIVATE VEYRA_HAS_XESS_SR=1)
endif()
# AMD AMF SDK headers (MIT) for AMD FRC; the runtime comes with the AMD driver.
set(VEYRA_AMF_SDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/amd/AMF-SDK-1.5.3" CACHE PATH "AMD AMF SDK (include/core, include/components)")
if(EXISTS "${VEYRA_AMF_SDK_ROOT}/include/components/FRC.h")
  target_include_directories(veyra_gfx PRIVATE "${VEYRA_AMF_SDK_ROOT}/include")
  target_compile_definitions(veyra_gfx PRIVATE VEYRA_HAS_AMF=1)
  if(EXISTS "${VEYRA_AMF_SDK_ROOT}/include/components/HQScaler.h")
    target_compile_definitions(veyra_gfx PRIVATE VEYRA_HAS_AMF_HQ_SCALER=1)
  endif()
  target_link_libraries(veyra_gfx PRIVATE ole32)
else()
  message(STATUS "AMF SDK headers not found at ${VEYRA_AMF_SDK_ROOT}; AMD FRC is unavailable in this build")
endif()
# RIFE frame generation: ONNX Runtime (MIT) and DirectML headers only; the
# runtime DLLs and models are loaded from runtime/rife at run time.
set(VEYRA_ORT_DML_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/deps/ort-dml" CACHE PATH "ONNX Runtime DirectML NuGet (ort/build/native/include) and DirectML NuGet (dml/include)")
if(EXISTS "${VEYRA_ORT_DML_ROOT}/ort/build/native/include/dml_provider_factory.h" AND EXISTS "${VEYRA_ORT_DML_ROOT}/dml/include/DirectML.h")
  target_include_directories(veyra_gfx PRIVATE "${VEYRA_ORT_DML_ROOT}/ort/build/native/include" "${VEYRA_ORT_DML_ROOT}/dml/include")
  target_compile_definitions(veyra_gfx PRIVATE VEYRA_HAS_RIFE_DML=1)
else()
  message(STATUS "ONNX Runtime DirectML headers not found at ${VEYRA_ORT_DML_ROOT}; RIFE is unavailable in this build")
endif()
if(EXISTS "${VEYRA_FIDELITYFX2_ROOT}/framegeneration/include/dx12/ffx_api_framegeneration_dx12.h")
  set(VEYRA_FIDELITYFX2_INCLUDE_DIRS
    "${VEYRA_FIDELITYFX2_ROOT}/api/include"
    "${VEYRA_FIDELITYFX2_ROOT}/framegeneration/include"
    "${VEYRA_FIDELITYFX2_ROOT}/upscalers/include")
  target_include_directories(veyra_gfx PRIVATE ${VEYRA_FIDELITYFX2_INCLUDE_DIRS})
  target_compile_definitions(veyra_gfx PRIVATE VEYRA_HAS_FSR=1)
endif()
if(VEYRA_ENABLE_D3D12_DEBUG)
  target_compile_definitions(veyra_gfx PUBLIC VEYRA_D3D12_DEBUG=1)
endif()

# ---------------------------------------------------------------------------
# veyra_ngx: NGX core host + local experimental DLSSNR adapter.
# Compiled only with the explicit experimental switch; missing SDK paths are
# a configure-time failure, never a runtime surprise (Playbook 5.1/8.1).
# ---------------------------------------------------------------------------
if(VEYRA_ENABLE_EXPERIMENTAL_DLSSNR)
  if(NOT VEYRA_DLSS_SDK_ROOT OR NOT EXISTS "${VEYRA_DLSS_SDK_ROOT}/include/nvsdk_ngx.h")
    message(FATAL_ERROR "VEYRA_ENABLE_EXPERIMENTAL_DLSSNR requires VEYRA_DLSS_SDK_ROOT pointing at a local NVIDIA DLSS SDK (include/nvsdk_ngx.h missing)")
  endif()
add_library(veyra_ngx STATIC
  src/ngx/NgxCoreHost.cpp
  src/ngx/NgxCoreCache.cpp
  src/ngx/DlssNrRuntimeAdapter.cpp
  src/ngx/NrModelWeights.cpp
  src/ngx/NvapiLifetime.cpp
  src/ngx/DlssSrBackend.cpp
    src/ngx/VideoSrBackend.cpp
    src/ngx/TrueHdrBackend.cpp
  src/ngx/AnrProvider.cpp
  src/ngx/DlssFgBackend.cpp
  src/ngx/FgCompatibilitySession.cpp
  src/ngx/compat/hde/hde64.c
  src/ngx/AdaMfgUnlock.cpp
  src/ngx/AmpereMfgUnlock.cpp
  src/ngx/MfgUnlockUtil.cpp
  src/ngx/NvapiArchSpoof.cpp
  src/ngx/DlssgTransfusion.cpp
)
  set_source_files_properties(src/ngx/compat/hde/hde64.c PROPERTIES LANGUAGE CXX)
  veyra_apply_warnings(veyra_ngx)
  target_compile_features(veyra_ngx PUBLIC cxx_std_20)
  target_link_libraries(veyra_ngx PUBLIC veyra_base veyra_gfx d3d11)
  target_include_directories(veyra_ngx PUBLIC
    "${VEYRA_DLSS_SDK_ROOT}/include")
  # NVIDIA ships the static core shim as MT-Release; the _dbg variants match
  # the MDd debug runtime. Pick per configuration to avoid LNK2038.
  target_link_libraries(veyra_ngx PRIVATE
    "$<IF:$<CONFIG:Debug>,${VEYRA_DLSS_SDK_ROOT}/lib/Windows_x86_64/x64/nvsdk_ngx_s_dbg.lib,${VEYRA_DLSS_SDK_ROOT}/lib/Windows_x86_64/x64/nvsdk_ngx_s.lib>")
  target_compile_definitions(veyra_ngx PUBLIC
    VEYRA_EXPERIMENTAL_LOCAL_DLSSNR=1 VEYRA_HAS_NGX_CORE_CACHE=1 VEYRA_HAS_PAUSED_NR_RESIDUAL_REUSE=1)

  # Diagnostic: exercises the Ada multi-frame unlock against the local DLSS-G
  # runtime image without involving NGX (works on any NVIDIA adapter).
  add_executable(veyra_dlssg_unlock_probe tools/dlssg_unlock_probe/main.cpp)
  target_compile_features(veyra_dlssg_unlock_probe PRIVATE cxx_std_20)
  target_compile_options(veyra_dlssg_unlock_probe PRIVATE /utf-8 /WX-)
  target_compile_definitions(veyra_dlssg_unlock_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(veyra_dlssg_unlock_probe PRIVATE veyra_ngx)

  # Diagnostic: exercises the RTX 30 (sm_86) Ampere unlock against the local
  # DLSS-G runtime image without involving NGX (works on any NVIDIA adapter).
  add_executable(veyra_dlssg_ampere_probe tools/dlssg_ampere_probe/main.cpp)
  target_compile_features(veyra_dlssg_ampere_probe PRIVATE cxx_std_20)
  target_compile_options(veyra_dlssg_ampere_probe PRIVATE /utf-8 /WX-)
  target_compile_definitions(veyra_dlssg_ampere_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(veyra_dlssg_ampere_probe PRIVATE veyra_ngx)
endif()

add_executable(veyra_runtime_probe
  tools/runtime_probe/main.cpp
)

# Dolby/DTS endpoint passthrough capability probe (diagnostic, never shipped).
add_executable(veyra_bitstream_probe tools/bitstream_audio_probe/main.cpp)
target_compile_features(veyra_bitstream_probe PRIVATE cxx_std_20)
target_compile_options(veyra_bitstream_probe PRIVATE /utf-8 /WX-)
target_compile_definitions(veyra_bitstream_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_link_libraries(veyra_bitstream_probe PRIVATE ole32)

# Isolated descriptor/Present diagnosis probe (user directive 2026-09-04 s3).
# No NGX/FFmpeg/NVOF/WASAPI. Uses PresentBlit shaders for cases F/G.
add_executable(veyra_descriptor_present_probe
  tools/descriptor_present_probe/main.cpp
)
veyra_apply_warnings(veyra_descriptor_present_probe)
target_compile_features(veyra_descriptor_present_probe PRIVATE cxx_std_20)
target_compile_definitions(veyra_descriptor_present_probe PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  VEYRA_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
target_link_libraries(veyra_descriptor_present_probe PRIVATE d3d12 dxgi)
add_dependencies(veyra_descriptor_present_probe veyra_shader_present_blit)

# Presentation scaler check (2026-11-18): drives PresentBlit offscreen and
# compares the fine path with a CPU model, the old bilinear blit and a
# Lanczos-3 reference, and times each blit. D3D12 only.
add_executable(veyra_present_scaling_tests tests/integration/PresentScalingGpuTests.cpp)
veyra_apply_warnings(veyra_present_scaling_tests)
target_compile_features(veyra_present_scaling_tests PRIVATE cxx_std_20)
target_compile_options(veyra_present_scaling_tests PRIVATE /utf-8)
target_compile_definitions(veyra_present_scaling_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(veyra_present_scaling_tests PRIVATE d3d12 dxgi)
add_dependencies(veyra_present_scaling_tests veyra_shader_present_blit veyra_shader_adaptive_blit)
veyra_apply_warnings(veyra_runtime_probe)
target_compile_features(veyra_runtime_probe PRIVATE cxx_std_20)
target_compile_definitions(veyra_runtime_probe PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(veyra_runtime_probe PRIVATE veyra_gfx)

veyra_add_compute_shader(veyra_shader_parity_encode ParityEncode)
veyra_add_compute_shader(veyra_shader_parity_decode ParityDecode)
veyra_add_compute_shader(veyra_shader_rdna3_nr_decode Rdna3NrDecode)
veyra_add_compute_shader(veyra_shader_hdr_video_sr HdrVideoSrRestore)
veyra_add_compute_shader(veyra_shader_sr_resolve SrResolve)
veyra_add_compute_shader_variant(veyra_shader_sr_resolve_2x SrResolve SrResolve2x VEYRA_RESOLVE_2X)
veyra_add_compute_shader(veyra_shader_hdr_amd_nr_encode HdrAmdNrEncode)
veyra_add_compute_shader(veyra_shader_hdr_amd_nr_restore HdrAmdNrRestore)
if(VEYRA_ENABLE_EXPERIMENTAL_DLSSNR)
  veyra_add_compute_shader(veyra_shader_test_pattern GenerateTestPattern)
  add_executable(veyra_nr_ampere_tests tests/integration/NrAmpereTests.cpp)
  target_compile_features(veyra_nr_ampere_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_nr_ampere_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(veyra_nr_ampere_tests PRIVATE veyra_gfx veyra_ngx)
  add_executable(veyra_nvapi_lifetime_tests tests/integration/NvapiLifetimeTests.cpp)
  target_compile_features(veyra_nvapi_lifetime_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_nvapi_lifetime_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(veyra_nvapi_lifetime_tests PRIVATE veyra_ngx)
  add_executable(veyra_nr_harness
    tools/nr_harness/main.cpp
    tools/nr_harness/frame_loop.cpp
    tools/nr_harness/harness_util.cpp
    tools/nr_harness/parity_compare.cpp
    tools/nr_harness/sr_test.cpp
  )
  veyra_apply_warnings(veyra_nr_harness)
  target_compile_features(veyra_nr_harness PRIVATE cxx_std_20)
  target_compile_definitions(veyra_nr_harness PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    VEYRA_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
  target_link_libraries(veyra_nr_harness PRIVATE veyra_gfx veyra_ngx veyra_parity)
  add_dependencies(veyra_nr_harness veyra_shader_test_pattern
    veyra_shader_parity_encode veyra_shader_parity_decode)

  # NR stacking probe: several Feature-18 handles on one snippet session.
  add_executable(veyra_nr_probe
    tools/nr_probe/main.cpp
    tools/nr_harness/harness_util.cpp
  )
  veyra_apply_warnings(veyra_nr_probe)
  target_compile_features(veyra_nr_probe PRIVATE cxx_std_20)
  target_compile_definitions(veyra_nr_probe PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    VEYRA_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
  target_link_libraries(veyra_nr_probe PRIVATE veyra_gfx veyra_ngx)

  # Phase 6: DLSSG truth harness + WASAPI audio probe.
  add_executable(veyra_fg_harness
    tools/fg_harness/main.cpp
    tools/fg_harness/fg_test.cpp
    tools/fg_harness/audio_test.cpp
    tools/nr_harness/harness_util.cpp
  )
  veyra_apply_warnings(veyra_fg_harness)
  target_compile_features(veyra_fg_harness PRIVATE cxx_std_20)
  target_compile_definitions(veyra_fg_harness PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(veyra_fg_harness PRIVATE veyra_gfx veyra_ngx ole32 mmdevapi avrt)
endif()

# YUV→RGB shader is shared between the media pipeline and the harness.
veyra_add_compute_shader(veyra_shader_yuv_to_rgb YuvToLinearRgb)
veyra_add_compute_shader_variant(veyra_shader_p210_input YuvToLinearRgb P210ToLinearRgb VEYRA_P210)
veyra_add_compute_shader(veyra_shader_rgb_to_linear RgbToLinear)
veyra_add_compute_shader(veyra_shader_color_grade ColorGradePass)
# 纹理 / 清晰度 / 去朦胧: block statistics, blur, apply (ColorDetailPass).
veyra_add_compute_shader(veyra_shader_color_detail_reduce ColorDetailReduce)
veyra_add_compute_shader(veyra_shader_color_detail_blur ColorDetailBlur)
veyra_add_compute_shader(veyra_shader_color_detail_apply ColorDetailApply)
veyra_add_compute_shader(veyra_shader_yuy2_to_linear Yuy2ToLinear)
veyra_add_compute_shader(veyra_shader_packed_capture PackedCaptureToLinear)
veyra_add_compute_shader_variant(veyra_shader_y210_input PackedCaptureToLinear Y210ToLinearRgb VEYRA_Y210)
add_dependencies(veyra_shader_rgb_to_linear veyra_shader_yuy2_to_linear)
# ScaleBlit: working frame -> swapchain backbuffer (Phase 6 present path).
veyra_add_compute_shader(veyra_shader_scale_blit ScaleBlit)
# Smart SR: descale (inverse of a source's own bilinear upscale) and render detection probes.
veyra_add_compute_shader(veyra_shader_smart_sr_reduce SmartSrReduce)
veyra_add_compute_shader(veyra_shader_smart_sr_probe_reduce SmartSrProbeReduce)
veyra_add_compute_shader(veyra_shader_smart_sr_probe_residual SmartSrProbeResidual)
veyra_add_nis_shaders(veyra_shader_nis)
enable_testing()
add_test(NAME veyra_dlssg_lite_policy_tests COMMAND veyra_dlssg_lite_policy_tests)

add_subdirectory(tests/hdmi-bitstream)
add_subdirectory(tests/screenshot-alpha)
veyra_add_compute_shader(veyra_shader_effect_exclusion EffectExclusion)
# Live HUD Lock (ported from PushFPS, GPL-3.0-or-later): per-pixel HUD mask and compose.
veyra_add_compute_shader(veyra_shader_subtitle_hold PushOverlay)
veyra_add_compute_shader(veyra_shader_subtitle_hold_fill PushOverlayFill)
veyra_add_compute_shader(veyra_shader_subtitle_hold_compose PushOverlayCompose)
veyra_add_compute_shader(veyra_shader_hud_lock_update HudLockUpdate)
veyra_add_compute_shader(veyra_shader_hud_lock_mask HudLockMask)
veyra_add_compute_shader(veyra_shader_hud_lock_inpaint HudLockInpaint)
veyra_add_compute_shader(veyra_shader_hud_lock_dynamic HudLockDynamic)
veyra_add_compute_shader(veyra_shader_hud_lock_fill HudLockFill)
veyra_add_compute_shader(veyra_shader_hud_lock_compose HudLockCompose)
veyra_add_compute_shader(veyra_shader_hud_vfg_layout HudLockVfgLayout)
veyra_add_compute_shader(veyra_shader_hud_vfg_compose HudLockVfgCompose)
veyra_add_compute_shader(veyra_shader_hud_protect_motion HudProtectMotion)
veyra_add_compute_shader(veyra_shader_hud_protect_detect HudProtectDetect)
veyra_add_compute_shader(veyra_shader_hud_protect_repair HudProtectRepair)
veyra_add_compute_shader(veyra_shader_hud_protect_flow HudProtectFlow)
veyra_add_compute_shader(veyra_shader_hud_protect_compose HudProtectCompose)
veyra_add_compute_shader(veyra_shader_border_guard_history BorderGuardHistory)
veyra_add_compute_shader(veyra_shader_border_guard_fast_luma BorderGuardFastLuma)
veyra_add_compute_shader(veyra_shader_border_guard_fast_flow BorderGuardFastFlow)
veyra_add_compute_shader(veyra_shader_border_guard_edge_vel BorderGuardEdgeVel)
veyra_add_compute_shader(veyra_shader_border_guard_splat BorderGuardSplat)
veyra_add_compute_shader(veyra_shader_border_guard_resolve BorderGuardResolve)
veyra_add_compute_shader(veyra_shader_fg_anti_flicker_reduce_real FgAntiFlickerReduceReal)
veyra_add_compute_shader(veyra_shader_fg_anti_flicker_usm_reduce FgAntiFlickerUsmReduce)
veyra_add_compute_shader(veyra_shader_fg_anti_flicker_conserve FgAntiFlickerConserve)
# Nv12Upload: byte buffer -> luma/chroma planes (copy-free upload path).
veyra_add_compute_shader(veyra_shader_nv12_upload Nv12Upload)
# PresentBlit: fullscreen-triangle pixel blit onto flip-model back buffers.
veyra_add_graphics_shader_pair(veyra_shader_present_blit PresentBlit)
veyra_add_graphics_shader_pair(veyra_shader_fullscreen_frame_stats FullscreenFrameStats)
veyra_add_graphics_shader_pair(veyra_shader_overlay_composite OverlayComposite)
veyra_add_compute_shader(veyra_shader_present_motion PresentMotion)
veyra_add_pixel_shader_variant(veyra_shader_adaptive_blit PresentBlit PresentAdaptive_ps VEYRA_ADAPTIVE_WIDTH)
veyra_add_compute_shader_variant(veyra_shader_adaptive_motion PresentMotion PresentAdaptiveMotion VEYRA_ADAPTIVE_WIDTH)
veyra_add_compute_shader(veyra_shader_hdr_coverage HdrCurveCoverage)
veyra_add_compute_shader(veyra_shader_console_aim_luma ConsoleAimLuma)
# NvofDensify: SHORT2 S10.5 raw flow -> workingExtent float2 + confidence.
veyra_add_compute_shader(veyra_shader_nvof_densify NvofDensify)
veyra_add_compute_shader(veyra_shader_nr_downsample NrDownsample)
veyra_add_compute_shader(veyra_shader_nr_downsample_encode NrDownsampleEncode)
veyra_add_compute_shader(veyra_shader_nr_downsample_encode_2x NrDownsampleEncode2x)
veyra_add_compute_shader_variant(veyra_shader_nr_downsample_encode_3_to_2 NrDownsampleEncode NrDownsampleEncode3To2 VEYRA_REDUCE_3_TO_2)
veyra_add_compute_shader(veyra_shader_nr_residual NrResidualComposite)
veyra_add_compute_shader(veyra_shader_nr_temporal NrTemporal)
veyra_add_compute_shader(veyra_shader_nr_temporal_reduce NrTemporalReduce)
# Stage-5 output stabiliser (anti-flicker, default off).
veyra_add_compute_shader(veyra_shader_nr_hold NrHold)
# NR inference reuse (realtime preview only, default off).
veyra_add_compute_shader(veyra_shader_nr_reuse_compose NrReuseCompose)
veyra_add_compute_shader(veyra_shader_nr_reuse_warp NrReuseWarp)
veyra_add_compute_shader(veyra_shader_flow_adapt FlowAdapt)
veyra_add_compute_shader(veyra_shader_flow_refine FlowRefine)
veyra_add_compute_shader(veyra_shader_flow_fill FlowFill)
veyra_add_compute_shader(veyra_shader_flow_claim FlowClaim)
# sub-pixel Lucas-Kanade refinement of the refined + filled flow.
veyra_add_compute_shader(veyra_shader_flow_subpixel FlowSubpixel)
veyra_add_compute_shader(veyra_shader_nr_motion_median NrMotionMedian)
# VfgShotChange: per-pair shot-change test for VFG (replaces the SDK's automatic one).
veyra_add_compute_shader(veyra_shader_vfg_shot_change VfgShotChange)
# VFG DirectML + HLSL backend ("性能优化版"; AMD 0x1002 & NVIDIA 0x10DE).
veyra_add_compute_shader(veyra_shader_vfg_amd_preprocess VfgAmdPreprocess)
veyra_add_compute_shader(veyra_shader_vfg_amd_window_cross_attn VfgAmdWindowCrossAttn)
veyra_add_compute_shader(veyra_shader_vfg_amd_flow_mid_warp VfgAmdFlowMidWarp)
veyra_add_compute_shader(veyra_shader_vfg_amd_final_merge VfgAmdFinalMerge)
veyra_add_compute_shader(veyra_shader_vfg_amd_shot_change VfgAmdShotChange)
veyra_add_compute_shader(veyra_shader_vfg_amd_med_preprocess VfgAmdMedPreprocess)
veyra_add_compute_shader(veyra_shader_vfg_amd_med_mid_warp VfgAmdMedMidWarp)
veyra_add_compute_shader(veyra_shader_vfg_amd_med_final_warp VfgAmdMedFinalWarp)
veyra_add_compute_shader(veyra_shader_vfg_amd_med_window_attn VfgAmdMedWindowAttn)
veyra_add_compute_shader(veyra_shader_vfg_amd_med_exact_gelu VfgAmdMedExactGelu)
veyra_add_compute_shader_sm66(veyra_shader_vfg_amd_high_dw_gelu VfgAmdHighDwGelu)
veyra_add_compute_shader_sm66(veyra_shader_vfg_amd_window_cross_attn_compact VfgAmdWindowCrossAttnCompact)
veyra_add_compute_shader_sm66(veyra_shader_vfg_amd_final_merge_direct VfgAmdFinalMergeDirect)
veyra_add_compute_shader_sm66(veyra_shader_vfg_amd_flow_mid_warp_slot VfgAmdFlowMidWarpSlot)
veyra_add_compute_shader_sm66(veyra_shader_vfg_amd_med_window_attn_sm66 VfgAmdMedWindowAttnSm66)
# RIFE (RifeDmlBackend): colour <-> planar model tensors.
veyra_add_compute_shader(veyra_shader_rife_pack RifePack)
veyra_add_compute_shader(veyra_shader_rife_unpack RifeUnpack)
veyra_add_compute_shader(veyra_shader_rife_shot_change RifeShotChange)
veyra_add_compute_shader(veyra_shader_rgb_nv12 RgbToNv12)
veyra_add_compute_shader_variant(veyra_shader_record_hud RgbToNv12 RecordHudNv12 VEYRA_RECORD_HUD)
veyra_add_compute_shader(veyra_shader_virtual_camera_nv12 VirtualCameraNv12)

# ---------------------------------------------------------------------------
# veyra_parity: RenoDX-equivalent codec reference (CPU golden + shaders later).
# The CPU reference has no D3D12 dependency, so it builds unconditionally.
# ---------------------------------------------------------------------------
add_library(veyra_parity STATIC
  src/parity/RenoDxParityCodec.cpp
)
veyra_apply_warnings(veyra_parity)
target_compile_features(veyra_parity PUBLIC cxx_std_20)
target_link_libraries(veyra_parity PUBLIC veyra_base)

add_executable(veyra_parity_tests
  tests/unit/ParityCpuReference.cpp
)
veyra_apply_warnings(veyra_parity_tests)
target_compile_features(veyra_parity_tests PRIVATE cxx_std_20)
target_compile_definitions(veyra_parity_tests PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(veyra_parity_tests PRIVATE veyra_parity)

add_executable(veyra_unified_tests
  tests/unit/UnifiedContractTests.cpp
)
veyra_apply_warnings(veyra_unified_tests)
target_compile_features(veyra_unified_tests PRIVATE cxx_std_20)
target_compile_definitions(veyra_unified_tests PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(veyra_unified_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(veyra_unified_tests PRIVATE d3d12 veyra_gfx veyra_ngx)

# Guidance product library (Playbook R3/R4): providers produce the unified
# GuidanceFrame. First real member: ZeroGuidanceProvider (honest fallback).
# NvofGuidanceProvider moves in from player_probe during R3.2.
add_library(veyra_guidance STATIC
  src/guidance/ZeroGuidanceProvider.cpp
)
veyra_apply_warnings(veyra_guidance)
target_compile_options(veyra_guidance PRIVATE /WX-)
target_compile_features(veyra_guidance PRIVATE cxx_std_20)
target_compile_definitions(veyra_guidance PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(veyra_guidance PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(veyra_guidance PUBLIC veyra_pipeline veyra_gfx veyra_base d3d12 dxgi dxguid)

add_executable(veyra_guidance_tests
  tests/integration/GuidanceProviderTests.cpp
)
veyra_apply_warnings(veyra_guidance_tests)
target_compile_options(veyra_guidance_tests PRIVATE /WX-)
target_compile_features(veyra_guidance_tests PRIVATE cxx_std_20)
target_compile_definitions(veyra_guidance_tests PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(veyra_guidance_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(veyra_guidance_tests PRIVATE veyra_guidance)

# Pipeline product library (Playbook R2/R3): data contracts + reset coordinator.
# Grows in R3 as the real GPU graph migrates out of the probes.
add_library(veyra_pipeline STATIC
  src/pipeline/ResetCoordinator.cpp
  src/pipeline/ColorGradeTables.cpp
  src/pipeline/ColorGradeInstance.cpp
  src/pipeline/ColorDetailPass.cpp
  src/pipeline/AntiAliasPass.cpp
  src/pipeline/SmaaLookupTables.cpp
  src/pipeline/NrInstance.cpp
  src/pipeline/AmdHipPreflight.cpp
  src/pipeline/LmxxfNrBackend.cpp
  src/pipeline/Rdna3NrBackend.cpp
  src/pipeline/VfgBackend.cpp
  src/pipeline/VfgAmdDmlBackend.cpp
  src/pipeline/VfgDmlGraphBuilder.cpp
  src/pipeline/VfgEma32OnnxBuilder.cpp
  src/pipeline/VfgMediumOnnxBuilder.cpp
  src/pipeline/VfgAmpereCompat.cpp
  src/pipeline/VfgFlowScalePatch.cpp
  src/pipeline/VfxSrBackend.cpp
)
veyra_apply_warnings(veyra_pipeline)
# FFmpeg/NVOF headers are third-party: /WX stays off for this target.
target_compile_options(veyra_pipeline PRIVATE /WX-)
target_compile_features(veyra_pipeline PRIVATE cxx_std_20)
target_compile_definitions(veyra_pipeline PUBLIC
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  VEYRA_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
target_include_directories(veyra_pipeline PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
set(VEYRA_CUDA_DRIVER_INCLUDE_DIR "" CACHE PATH "External CUDA driver headers for native VFG (never vendored)")
if(EXISTS "${VEYRA_CUDA_DRIVER_INCLUDE_DIR}/cuda.h")
  target_include_directories(veyra_pipeline PRIVATE "${VEYRA_CUDA_DRIVER_INCLUDE_DIR}")
  target_compile_definitions(veyra_pipeline PRIVATE VEYRA_HAVE_CUDA_DRIVER_HEADERS=1)
endif()
if(EXISTS "${VEYRA_ORT_DML_ROOT}/ort/build/native/include/dml_provider_factory.h" AND EXISTS "${VEYRA_ORT_DML_ROOT}/dml/include/DirectML.h")
  target_include_directories(veyra_pipeline PRIVATE "${VEYRA_ORT_DML_ROOT}/ort/build/native/include" "${VEYRA_ORT_DML_ROOT}/dml/include")
  target_compile_definitions(veyra_pipeline PRIVATE VEYRA_HAS_VFG_AMD_DML=1)
else()
  message(STATUS "ONNX Runtime DirectML headers not found at ${VEYRA_ORT_DML_ROOT}; AMD VFG DirectML is unavailable in this build")
endif()
target_link_libraries(veyra_pipeline PUBLIC veyra_base veyra_gfx d3d12 dxgi dxguid d3dcompiler bcrypt)
add_dependencies(veyra_pipeline veyra_shader_rdna3_nr_decode)

# Optional independent RX7000 network worker. All third-party source and runtime
# assets remain external; only our host and reproducible preparation script live here.
set(VEYRA_RDNA3_NETWORK_SOURCE_DIR "" CACHE PATH "Prepared external RedDuke network source (MIT)")
if(EXISTS "${VEYRA_RDNA3_NETWORK_SOURCE_DIR}/runtime/core/network.cpp")
  add_executable(veyra_amd_nr_worker src/pipeline/Rdna3NrWorker.cpp "${VEYRA_RDNA3_NETWORK_SOURCE_DIR}/runtime/core/network.cpp")
  target_include_directories(veyra_amd_nr_worker PRIVATE include "${VEYRA_RDNA3_NETWORK_SOURCE_DIR}")
  target_compile_features(veyra_amd_nr_worker PRIVATE cxx_std_20)
  target_compile_definitions(veyra_amd_nr_worker PRIVATE NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
  target_compile_options(veyra_amd_nr_worker PRIVATE /utf-8 /WX-)
  target_link_libraries(veyra_amd_nr_worker PRIVATE d3d12 dxgi dxguid version)
endif()
add_executable(veyra_amd_nr_test_worker src/pipeline/Rdna3NrWorker.cpp)
add_executable(veyra_rdna3_worker_diagnostics_tests tests/integration/Rdna3WorkerDiagnosticsTests.cpp)
target_include_directories(veyra_rdna3_worker_diagnostics_tests PRIVATE include)
target_compile_features(veyra_rdna3_worker_diagnostics_tests PRIVATE cxx_std_20)
target_compile_definitions(veyra_rdna3_worker_diagnostics_tests PRIVATE NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
add_executable(veyra_rdna3_hip_devices_tests tests/integration/Rdna3HipDevicesTests.cpp)
target_include_directories(veyra_rdna3_hip_devices_tests PRIVATE include)
target_compile_features(veyra_rdna3_hip_devices_tests PRIVATE cxx_std_20)
target_compile_definitions(veyra_rdna3_hip_devices_tests PRIVATE NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
target_link_libraries(veyra_rdna3_hip_devices_tests PRIVATE dxgi)
target_include_directories(veyra_amd_nr_test_worker PRIVATE include)
target_compile_features(veyra_amd_nr_test_worker PRIVATE cxx_std_20)
target_compile_definitions(veyra_amd_nr_test_worker PRIVATE NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN VEYRA_RDNA3_CONTRACT_WORKER=1)
target_compile_options(veyra_amd_nr_test_worker PRIVATE /utf-8 /WX-)
target_link_libraries(veyra_amd_nr_test_worker PRIVATE d3d12 dxgi dxguid)
add_executable(veyra_rdna3_nr_contract_tests tests/integration/Rdna3NrContractTests.cpp)
target_include_directories(veyra_rdna3_nr_contract_tests PRIVATE include)
target_compile_features(veyra_rdna3_nr_contract_tests PRIVATE cxx_std_20)
target_compile_definitions(veyra_rdna3_nr_contract_tests PRIVATE NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
target_link_libraries(veyra_rdna3_nr_contract_tests PRIVATE veyra_pipeline veyra_parity)
add_dependencies(veyra_rdna3_nr_contract_tests veyra_shader_rdna3_nr_decode)
add_library(veyra_lmxxf_fake_runtime SHARED tests/unit/LmxxfNrFakeRuntime.cpp)
target_compile_features(veyra_lmxxf_fake_runtime PRIVATE cxx_std_20)
target_compile_definitions(veyra_lmxxf_fake_runtime PRIVATE LMXXF_NR_RUNTIME_EXPORTS NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(veyra_lmxxf_fake_runtime PRIVATE d3d12 dxgi dxguid)
set_target_properties(veyra_lmxxf_fake_runtime PROPERTIES OUTPUT_NAME LmxxfNrRuntime RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lmxxf-test-runtime")
add_library(veyra_lmxxf_fake_original_runtime SHARED tests/unit/LmxxfNrFakeRuntime.cpp)
target_compile_features(veyra_lmxxf_fake_original_runtime PRIVATE cxx_std_20)
target_compile_definitions(veyra_lmxxf_fake_original_runtime PRIVATE LMXXF_NR_RUNTIME_EXPORTS NOMINMAX WIN32_LEAN_AND_MEAN VEYRA_TEST_MODEL_MODE=1)
target_link_libraries(veyra_lmxxf_fake_original_runtime PRIVATE d3d12 dxgi dxguid)
set_target_properties(veyra_lmxxf_fake_original_runtime PROPERTIES OUTPUT_NAME LmxxfNrRuntime-Original RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lmxxf-test-runtime")
add_executable(veyra_lmxxf_nr_tests tests/unit/LmxxfNrTests.cpp)
target_compile_features(veyra_lmxxf_nr_tests PRIVATE cxx_std_20)
target_link_libraries(veyra_lmxxf_nr_tests PRIVATE veyra_pipeline)
add_dependencies(veyra_lmxxf_nr_tests veyra_lmxxf_fake_runtime veyra_lmxxf_fake_original_runtime)
# Issue 88: the AMD HIP self-test child, its class ladder and its result lines.
add_executable(veyra_amd_hip_preflight_tests tests/unit/AmdHipPreflightTests.cpp)
target_compile_features(veyra_amd_hip_preflight_tests PRIVATE cxx_std_20)
target_link_libraries(veyra_amd_hip_preflight_tests PRIVATE veyra_pipeline)
add_executable(veyra_lmxxf_runtime_metadata_tests tests/integration/LmxxfNrRuntimeMetadataTests.cpp)
target_compile_features(veyra_lmxxf_runtime_metadata_tests PRIVATE cxx_std_20)
target_link_libraries(veyra_lmxxf_runtime_metadata_tests PRIVATE veyra_pipeline)
add_dependencies(veyra_pipeline veyra_shader_color_grade veyra_shader_color_detail_reduce veyra_shader_color_detail_blur veyra_shader_color_detail_apply)
# Spatial anti-aliasing (#53): FXAA / SMAA / MLAA ported from SAOG0721/Magpie
# d687997 (sources and notices: THIRD_PARTY_NOTICES.md). Quality tiers of one
# source are separate .dxil variants.
veyra_add_compute_shader(veyra_shader_video_denoise VideoDenoise)
add_dependencies(veyra_pipeline veyra_shader_video_denoise)
veyra_add_compute_shader(veyra_shader_aa_luma AaLuma)
veyra_add_compute_shader_variant(veyra_shader_aa_fxaa3 AaFxaa AaFxaa3 FXAA_PRESET=3)
veyra_add_compute_shader_variant(veyra_shader_aa_fxaa4 AaFxaa AaFxaa4 FXAA_PRESET=4)
veyra_add_compute_shader_variant(veyra_shader_aa_fxaa5 AaFxaa AaFxaa5 FXAA_PRESET=5)
veyra_add_compute_shader(veyra_shader_aa_smaa_edges AaSmaaEdges)
veyra_add_compute_shader_variant(veyra_shader_aa_smaa_weights_low AaSmaaWeights AaSmaaWeightsLow SMAA_PRESET_LOW)
veyra_add_compute_shader_variant(veyra_shader_aa_smaa_weights_medium AaSmaaWeights AaSmaaWeightsMedium SMAA_PRESET_MEDIUM)
veyra_add_compute_shader_variant(veyra_shader_aa_smaa_weights_high AaSmaaWeights AaSmaaWeightsHigh SMAA_PRESET_HIGH)
veyra_add_compute_shader_variant(veyra_shader_aa_smaa_weights_ultra AaSmaaWeights AaSmaaWeightsUltra SMAA_PRESET_ULTRA)
veyra_add_compute_shader(veyra_shader_aa_smaa_blend AaSmaaBlend)
veyra_add_compute_shader(veyra_shader_aa_temporal AaTemporalResolve)
veyra_add_compute_shader(veyra_shader_aa_mlaa_edges AaMlaaEdges)
veyra_add_compute_shader(veyra_shader_aa_mlaa_counts AaMlaaCounts)
veyra_add_compute_shader(veyra_shader_aa_mlaa_blend AaMlaaBlend)
# DLAA in HDR: adds the input's out-of-BT.709 part back to the DLSS result.
veyra_add_compute_shader(veyra_shader_dlaa_hdr_restore DlaaHdrRestore)
veyra_add_compute_shader(veyra_shader_amd_pyr_luma AmdPyrLuma)
veyra_add_compute_shader(veyra_shader_amd_pyr_down AmdPyrDown)
veyra_add_compute_shader(veyra_shader_amd_phase_fft AmdPhaseFft)
veyra_add_compute_shader(veyra_shader_amd_phase_cross AmdPhaseCross)
veyra_add_compute_shader(veyra_shader_amd_phase_argmax AmdPhaseArgmax)
veyra_add_compute_shader(veyra_shader_amd_win_search AmdWinSearch)
veyra_add_compute_shader(veyra_shader_amd_flow_final AmdFlowFinal)
veyra_add_compute_shader(veyra_shader_amd_plane_fit AmdPlaneFit)
veyra_add_compute_shader(veyra_shader_amd_plane_expand AmdPlaneExpand)
veyra_add_compute_shader(veyra_shader_amd_object_win_search AmdObjectWinSearch)
veyra_add_compute_shader(veyra_shader_amd_object_flow_final AmdObjectFlowFinal)
veyra_add_compute_shader(veyra_shader_amd_object_plane_fit AmdObjectPlaneFit)
veyra_add_compute_shader(veyra_shader_amd_object_plane_expand AmdObjectPlaneExpand)
veyra_add_compute_shader(veyra_shader_amd_thin_grow AmdThinGrow)
veyra_add_compute_shader(veyra_shader_amd_motion_blur AmdMotionBlur)
veyra_add_compute_shader(veyra_shader_amd_xess_depth AmdXessDepth)
add_dependencies(veyra_pipeline veyra_shader_aa_luma veyra_shader_aa_fxaa3 veyra_shader_aa_fxaa4 veyra_shader_aa_fxaa5
  veyra_shader_aa_smaa_edges veyra_shader_aa_smaa_weights_low veyra_shader_aa_smaa_weights_medium
  veyra_shader_aa_smaa_weights_high veyra_shader_aa_smaa_weights_ultra veyra_shader_aa_smaa_blend veyra_shader_aa_temporal
  veyra_shader_aa_mlaa_edges veyra_shader_aa_mlaa_counts veyra_shader_aa_mlaa_blend veyra_shader_dlaa_hdr_restore)

# Header-only PCM gain checks do not need audio hardware, Qt or GPU runtimes.
add_executable(veyra_audio_gain_tests tests/unit/AudioGainTests.cpp)
target_compile_features(veyra_audio_gain_tests PRIVATE cxx_std_20)
target_include_directories(veyra_audio_gain_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
veyra_apply_warnings(veyra_audio_gain_tests)

add_executable(veyra_pipeline_tests
  tests/unit/PipelineContractTests.cpp
)
veyra_apply_warnings(veyra_pipeline_tests)
target_compile_features(veyra_pipeline_tests PRIVATE cxx_std_20)
target_compile_definitions(veyra_pipeline_tests PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(veyra_pipeline_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(veyra_pipeline_tests PRIVATE veyra_pipeline)
add_executable(veyra_vfg_gpu_tests tests/integration/VfgGpuTests.cpp)
target_compile_features(veyra_vfg_gpu_tests PRIVATE cxx_std_20)
target_link_libraries(veyra_vfg_gpu_tests PRIVATE veyra_pipeline)
add_executable(veyra_vfg_amd_dml_tests tests/integration/VfgAmdDmlTests.cpp src/engine/PresetLibrary.cpp src/engine/EffectChain.cpp src/engine/PresetStore.cpp)
target_compile_features(veyra_vfg_amd_dml_tests PRIVATE cxx_std_20)
target_link_libraries(veyra_vfg_amd_dml_tests PRIVATE veyra_pipeline)
target_link_options(veyra_vfg_amd_dml_tests PRIVATE /STACK:33554432)
target_include_directories(veyra_vfg_amd_dml_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(veyra_vfg_amd_dml_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
add_executable(veyra_vfg_dml_bench tests/integration/VfgDmlBench.cpp)
target_compile_features(veyra_vfg_dml_bench PRIVATE cxx_std_20)
target_link_libraries(veyra_vfg_dml_bench PRIVATE veyra_pipeline)
target_link_options(veyra_vfg_dml_bench PRIVATE /STACK:33554432)
target_include_directories(veyra_vfg_dml_bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(veyra_vfg_dml_bench PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
add_executable(veyra_vfg_ampere_tests tests/unit/VfgAmpereTests.cpp)
target_compile_features(veyra_vfg_ampere_tests PRIVATE cxx_std_20)
target_compile_options(veyra_vfg_ampere_tests PRIVATE /utf-8)
target_link_libraries(veyra_vfg_ampere_tests PRIVATE veyra_pipeline)

add_executable(veyra_scene_tests
  tests/unit/SceneCadenceTests.cpp
  src/core/SceneCadenceAnalyzer.cpp
)
veyra_apply_warnings(veyra_scene_tests)
target_compile_features(veyra_scene_tests PRIVATE cxx_std_20)
target_compile_definitions(veyra_scene_tests PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(veyra_scene_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)

# Standalone scene analyzer tool (phase5 gate expects veyra_scene_analyzer.exe).
if(VEYRA_FFMPEG_ROOT AND EXISTS "${VEYRA_FFMPEG_ROOT}/include/libavformat/avformat.h")
  add_executable(veyra_scene_analyzer
    tools/scene_analyzer/main.cpp
    src/core/SceneCadenceAnalyzer.cpp
  )
  veyra_apply_warnings(veyra_scene_analyzer)
  target_compile_options(veyra_scene_analyzer PRIVATE /WX-)
  target_compile_features(veyra_scene_analyzer PRIVATE cxx_std_20)
  target_compile_definitions(veyra_scene_analyzer PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(veyra_scene_analyzer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_scene_analyzer PRIVATE veyra_media veyra_base)
endif()

# NVOF probe tool (phase5 gate expects veyra_nvof_probe.exe).
set(VEYRA_NVOF_SDK_ROOT "" CACHE PATH "NVIDIA Optical Flow SDK root")
if(VEYRA_NVOF_SDK_ROOT AND EXISTS "${VEYRA_NVOF_SDK_ROOT}/NvOFInterface/nvOpticalFlowCommon.h")
  # Reusable NVOF D3D12 session (Phase 6 motion guidance for DLSSG).
  add_library(veyra_nvof STATIC src/ngx/NvOfSession.cpp)
  veyra_apply_warnings(veyra_nvof)
  target_compile_features(veyra_nvof PUBLIC cxx_std_20)
  target_include_directories(veyra_nvof PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    "${VEYRA_NVOF_SDK_ROOT}/NvOFInterface"
    "${VEYRA_NVOF_SDK_ROOT}/Common/NvOFBase")
  target_link_libraries(veyra_nvof PUBLIC veyra_base veyra_gfx)

  add_executable(veyra_nvof_probe tools/nvof_probe/main.cpp)

  # s9-A3: table-driven null-argument fault injection for NvOfSession.
  add_executable(veyra_nvof_fault_inject tools/nvof_fault_inject/main.cpp)
  veyra_apply_warnings(veyra_nvof_fault_inject)
  target_compile_options(veyra_nvof_fault_inject PRIVATE /WX-)
  target_compile_features(veyra_nvof_fault_inject PRIVATE cxx_std_20)
  target_compile_definitions(veyra_nvof_fault_inject PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(veyra_nvof_fault_inject PRIVATE veyra_gfx veyra_nvof)
  veyra_apply_warnings(veyra_nvof_probe)
  target_compile_options(veyra_nvof_probe PRIVATE /WX-)
  target_compile_features(veyra_nvof_probe PRIVATE cxx_std_20)
  target_compile_definitions(veyra_nvof_probe PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(veyra_nvof_probe PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    "${VEYRA_NVOF_SDK_ROOT}/NvOFInterface"
    "${VEYRA_NVOF_SDK_ROOT}/Common/NvOFBase")
  target_link_libraries(veyra_nvof_probe PRIVATE veyra_gfx veyra_base)
else()
  # Allow AMD / cross-vendor builds without the NVIDIA Optical Flow SDK.
  add_library(veyra_nvof STATIC src/ngx/NvOfSessionStub.cpp)
  veyra_apply_warnings(veyra_nvof)
  target_compile_features(veyra_nvof PUBLIC cxx_std_20)
  target_include_directories(veyra_nvof PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_nvof PUBLIC veyra_base veyra_gfx)
endif()

# Resolve FFmpeg before any consumer, including the shared enhancement graph.
if(VEYRA_FFMPEG_ROOT AND EXISTS "${VEYRA_FFMPEG_ROOT}/include/libavformat/avformat.h")
  list(APPEND CMAKE_MODULE_PATH "${VEYRA_FFMPEG_ROOT}/share/ffmpeg")
  find_package(FFMPEG REQUIRED)
endif()

# EnhanceGraph (the real GPU chain) needs the NGX + NVOF backends; wire it
# into veyra_pipeline only when both exist so bare contract builds still work.
if(TARGET veyra_ngx AND TARGET veyra_nvof AND VEYRA_FFMPEG_ROOT)
  target_sources(veyra_pipeline PRIVATE src/pipeline/EnhanceGraph.cpp src/pipeline/AmdFlowPyramid.cpp src/pipeline/NisScaler.cpp src/pipeline/HudLock.cpp src/pipeline/SubtitleHold.cpp src/pipeline/HudProtect.cpp src/pipeline/BorderGuard.cpp src/pipeline/FgAntiFlicker.cpp src/pipeline/AreaFgGpu.cpp src/pipeline/AreaFgEye.cpp src/pipeline/AreaFgRules.cpp src/pipeline/AreaFg.cpp src/pipeline/NrTemporalPass.cpp src/pipeline/NrHoldPass.cpp src/pipeline/NrReusePass.cpp src/core/SceneCadenceAnalyzer.cpp)
  # Area frame generation: its own network, what it measures, how it puts pictures together.
  foreach(kernel Shrink NetInput ConvSame ConvDown ConvUp MoveMask MoveSearch MovePick Mix)
    string(TOLOWER "${kernel}" lower)
    veyra_add_compute_shader(veyra_shader_areafg_${lower} AreaFg${kernel})
    add_dependencies(veyra_pipeline veyra_shader_areafg_${lower})
  endforeach()
  veyra_add_compute_shader_variant(veyra_shader_areafg_answer0 AreaFgAnswer AreaFgAnswerShares STEP=0)
  veyra_add_compute_shader_variant(veyra_shader_areafg_answer1 AreaFgAnswer AreaFgAnswerAcross STEP=1)
  veyra_add_compute_shader_variant(veyra_shader_areafg_answer2 AreaFgAnswer AreaFgAnswerDown STEP=2)
  veyra_add_compute_shader_variant(veyra_shader_areafg_answer3 AreaFgAnswer AreaFgAnswerPick STEP=3)
  veyra_add_compute_shader_variant(veyra_shader_areafg_clean0 AreaFgClean AreaFgCleanSmall FINAL=0)
  veyra_add_compute_shader_variant(veyra_shader_areafg_clean1 AreaFgClean AreaFgCleanFull FINAL=1)
  veyra_add_compute_shader_variant(veyra_shader_areafg_fill0 AreaFgFill AreaFgFillDown UP=0)
  veyra_add_compute_shader_variant(veyra_shader_areafg_fill1 AreaFgFill AreaFgFillUp UP=1)
  veyra_add_compute_shader_variant(veyra_shader_areafg_stray0 AreaFgStray AreaFgStrayFirst STEP=0)
  veyra_add_compute_shader_variant(veyra_shader_areafg_stray1 AreaFgStray AreaFgStrayAcross STEP=1)
  veyra_add_compute_shader_variant(veyra_shader_areafg_stray2 AreaFgStray AreaFgStrayDown STEP=2)
  veyra_add_compute_shader_variant(veyra_shader_areafg_spot0 AreaFgSpot AreaFgSpotStep FINISHED=0)
  veyra_add_compute_shader_variant(veyra_shader_areafg_spot1 AreaFgSpot AreaFgSpotFinished FINISHED=1)
  veyra_add_compute_shader_variant(veyra_shader_areafg_search0 AreaFgSearch AreaFgSearchNear)
  veyra_add_compute_shader_variant(veyra_shader_areafg_search1 AreaFgSearch AreaFgSearchFar RADIUS=12 BOX=2 RGB)
  add_dependencies(veyra_pipeline veyra_shader_areafg_answer0 veyra_shader_areafg_answer1 veyra_shader_areafg_answer2
    veyra_shader_areafg_answer3 veyra_shader_areafg_search0 veyra_shader_areafg_search1 veyra_shader_areafg_clean0
    veyra_shader_areafg_clean1 veyra_shader_areafg_fill0 veyra_shader_areafg_fill1 veyra_shader_areafg_stray0
    veyra_shader_areafg_stray1 veyra_shader_areafg_stray2 veyra_shader_areafg_spot0 veyra_shader_areafg_spot1)
  target_include_directories(veyra_pipeline PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(veyra_pipeline PRIVATE veyra_ngx veyra_nvof ${FFMPEG_LIBRARIES})
  add_dependencies(veyra_pipeline
    veyra_shader_yuv_to_rgb veyra_shader_rgb_to_linear veyra_shader_parity_encode
    veyra_shader_parity_decode veyra_shader_scale_blit veyra_shader_nis veyra_shader_smart_sr_reduce veyra_shader_smart_sr_probe_reduce veyra_shader_smart_sr_probe_residual
    veyra_shader_hdr_amd_nr_encode veyra_shader_hdr_amd_nr_restore
    veyra_shader_nv12_upload veyra_shader_nvof_densify veyra_shader_packed_capture veyra_shader_p210_input veyra_shader_y210_input
    veyra_shader_amd_pyr_luma veyra_shader_amd_pyr_down veyra_shader_amd_phase_fft veyra_shader_amd_phase_cross
    veyra_shader_amd_phase_argmax veyra_shader_amd_win_search veyra_shader_amd_flow_final veyra_shader_amd_plane_fit veyra_shader_amd_plane_expand
    veyra_shader_amd_object_win_search veyra_shader_amd_object_flow_final
    veyra_shader_amd_object_plane_fit veyra_shader_amd_object_plane_expand
    veyra_shader_amd_thin_grow veyra_shader_amd_motion_blur veyra_shader_amd_xess_depth)
endif()

# ---------------------------------------------------------------------------
# veyra_media: FFmpeg demux/decode (Phase 3). Links only the Playbook 3.4
# dependency set from the pinned vcpkg install.
# ---------------------------------------------------------------------------
if(VEYRA_FFMPEG_ROOT AND EXISTS "${VEYRA_FFMPEG_ROOT}/include/libavformat/avformat.h")
  add_library(veyra_media STATIC
    src/media/FFmpegDemuxer.cpp
    src/media/DemuxSession.cpp
    src/media/FFmpegVideoDecoder.cpp
    src/media/FFmpegDeinterlacer.cpp
    src/media/FfmpegLog.cpp
  )
  veyra_apply_warnings(veyra_media)
  # FFmpeg headers are third-party; /WX stays off for this target
  # (Playbook 5.3: never let third-party headers block the build).
  target_compile_options(veyra_media PRIVATE /WX-)
  target_compile_features(veyra_media PUBLIC cxx_std_20)
  # d3d11: the HEVC hardware path decodes on a private D3D11VA device and shares
  # the surfaces with the D3D12 graph as NT handles.
  target_link_libraries(veyra_media PUBLIC veyra_base veyra_gfx d3d11 bcrypt winhttp)
  if(VEYRA_ENABLE_DEINTERLACE)
    if(NOT EXISTS "${VEYRA_FFMPEG_ROOT}/include/libavfilter/avfilter.h")
      message(FATAL_ERROR "Deinterlacing requires the filter prefix; run scripts/ffmpeg/build-deinterlace-module.py and set VEYRA_FFMPEG_ROOT to its prefix (or explicitly disable VEYRA_ENABLE_DEINTERLACE).")
    endif()
    target_compile_definitions(veyra_media PRIVATE VEYRA_ENABLE_DEINTERLACE=1)
    # A reused build tree may retain FFMPEG_INCLUDE_DIRS from the pre-filter
    # prefix. Compile against the prefix whose filter headers we just checked.
    target_include_directories(veyra_media BEFORE PRIVATE "${VEYRA_FFMPEG_ROOT}/include")
  endif()
  target_include_directories(veyra_media PUBLIC ${FFMPEG_INCLUDE_DIRS})
  target_link_directories(veyra_media PUBLIC ${FFMPEG_LIBRARY_DIRS})
  target_link_libraries(veyra_media PUBLIC ${FFMPEG_LIBRARIES})
  # libdovi (MIT): parses the RPU payload itself, including streams whose RPU sits
  # in the enhancement layer with no dovi_config record for FFmpeg to follow.
  option(VEYRA_ENABLE_LIBDOVI "Parse Dolby Vision RPU carried in enhancement-layer streams" ON)
  set(VEYRA_LIBDOVI_ROOT "" CACHE PATH "External libdovi prefix; binaries/SDK stay outside source Git")
  if(VEYRA_ENABLE_LIBDOVI)
    find_path(VEYRA_LIBDOVI_INCLUDE libdovi/rpu_parser.h HINTS "${VEYRA_LIBDOVI_ROOT}/include")
    find_library(VEYRA_LIBDOVI_LIBRARY NAMES dolby_vision.dll dovi libdovi HINTS "${VEYRA_LIBDOVI_ROOT}/lib")
    find_file(VEYRA_LIBDOVI_RUNTIME NAMES dolby_vision.dll dovi.dll libdovi.dll HINTS "${VEYRA_LIBDOVI_ROOT}/bin")
    if(NOT VEYRA_LIBDOVI_INCLUDE OR NOT VEYRA_LIBDOVI_LIBRARY OR NOT VEYRA_LIBDOVI_RUNTIME)
      message(FATAL_ERROR "libdovi enabled: provide VEYRA_LIBDOVI_ROOT with matching include/lib/bin; see docs/PR_INTEGRATION_PLAN_2026-11-18.md. Explicitly disable VEYRA_ENABLE_LIBDOVI only for a reduced developer build.")
    endif()
    add_library(veyra_libdovi INTERFACE)
    target_include_directories(veyra_libdovi INTERFACE "${VEYRA_LIBDOVI_INCLUDE}")
    # Keep link.exe response files free of non-ANSI dependency paths.
    configure_file("${VEYRA_LIBDOVI_LIBRARY}" "${CMAKE_CURRENT_BINARY_DIR}/veyra-libdovi.lib" COPYONLY)
    target_link_libraries(veyra_libdovi INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/veyra-libdovi.lib")
    target_compile_definitions(veyra_libdovi INTERFACE VEYRA_HAVE_LIBDOVI=1)
    target_link_libraries(veyra_media PUBLIC veyra_libdovi)
    message(STATUS "libdovi external runtime: ${VEYRA_LIBDOVI_RUNTIME}")
  endif()

  add_executable(veyra_media_probe
    tools/media_probe/main.cpp
    tools/nr_harness/harness_util.cpp
  )
  veyra_apply_warnings(veyra_media_probe)
  target_compile_options(veyra_media_probe PRIVATE /WX-)
  target_compile_features(veyra_media_probe PRIVATE cxx_std_20)
  target_compile_definitions(veyra_media_probe PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    VEYRA_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
  target_link_libraries(veyra_media_probe PRIVATE veyra_media veyra_gfx veyra_ngx veyra_parity psapi)
  add_dependencies(veyra_media_probe veyra_shader_yuv_to_rgb)

  # veyra_sinks: product output sinks (Playbook R3). First member is the
  # WASAPI audio sink extracted verbatim from player_probe; D3D12PresentSink
  # currently lives in veyra_gfx and moves here when the migration completes.
  add_library(veyra_sinks STATIC
    src/sink/WasapiAudioSink.cpp
    src/sink/CaptureAudioSession.cpp
    src/sink/CaptureAudioDsp.cpp
    src/sink/BitstreamAudio.cpp
    src/sink/BitstreamAudioSink.cpp
    src/sink/HdmiBitstreamOutput.cpp
    src/sink/Iec61937Burst.cpp
    src/sink/ImageExportSink.cpp
    src/sink/NvencD3D12Encoder.cpp
    src/sink/NvencLiveEncoder.cpp
    src/sink/MfVideoEncoder.cpp
    src/sink/RecordingAudioTap.cpp
    src/sink/VideoEncoderFactory.cpp
    src/engine/MicrophoneCapture.cpp
  )
  veyra_apply_warnings(veyra_sinks)
  target_compile_options(veyra_sinks PRIVATE /WX-)
  target_compile_features(veyra_sinks PRIVATE cxx_std_20)
  target_compile_definitions(veyra_sinks PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  set_source_files_properties(src/sink/HdmiBitstreamOutput.cpp PROPERTIES COMPILE_DEFINITIONS VEYRA_HDMI_BITSTREAM_DIAGNOSTICS)
  target_include_directories(veyra_sinks PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_include_directories(veyra_sinks PRIVATE ${FFMPEG_INCLUDE_DIRS})
  set(VEYRA_NVENC_HEADERS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/nvidia/nv-codec-headers-13.0" CACHE PATH "NVENC 13.0 ABI headers (nv-codec-headers n13.0.19.1)")
  if(NOT EXISTS "${VEYRA_NVENC_HEADERS_ROOT}/include/ffnvcodec/nvEncodeAPI.h")
    message(FATAL_ERROR "Stage nv-codec-headers n13.0.19.1 at VEYRA_NVENC_HEADERS_ROOT; see THIRD_PARTY_NOTICES.md")
  endif()
  target_include_directories(veyra_sinks PRIVATE "${VEYRA_NVENC_HEADERS_ROOT}/include")
  target_compile_definitions(veyra_sinks PRIVATE VEYRA_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
  add_dependencies(veyra_sinks veyra_shader_rgb_nv12 veyra_shader_record_hud)
  # veyra_media: AudioPipeline reads packets from the shared network demux session (#48).
  target_link_libraries(veyra_sinks PUBLIC veyra_base veyra_gfx veyra_media ole32 windowscodecs mmdevapi avrt mfplat mfuuid mf)
  add_subdirectory(third_party/soundtouch EXCLUDE_FROM_ALL)
  target_link_libraries(veyra_sinks PRIVATE ${FFMPEG_LIBRARIES} veyra_soundtouch)
  if(FFMPEG_INCLUDE_DIRS)
    target_include_directories(veyra_sinks PRIVATE ${FFMPEG_INCLUDE_DIRS})
  endif()

  # veyra_sources: product input sources (Playbook R3/R7). MediaFileSource
  # composes veyra_media; no second decode implementation exists.
  add_dependencies(veyra_pipeline veyra_shader_subtitle_hold veyra_shader_subtitle_hold_fill veyra_shader_subtitle_hold_compose veyra_shader_effect_exclusion veyra_shader_hud_lock_update veyra_shader_hud_lock_mask veyra_shader_hud_lock_inpaint veyra_shader_hud_lock_dynamic veyra_shader_hud_lock_fill veyra_shader_hud_lock_compose veyra_shader_hud_protect_motion veyra_shader_hud_protect_detect veyra_shader_hud_protect_repair veyra_shader_hud_protect_flow veyra_shader_hud_protect_compose veyra_shader_border_guard_history veyra_shader_border_guard_fast_luma veyra_shader_border_guard_fast_flow veyra_shader_border_guard_edge_vel veyra_shader_border_guard_splat veyra_shader_border_guard_resolve veyra_shader_fg_anti_flicker_reduce_real veyra_shader_fg_anti_flicker_usm_reduce veyra_shader_fg_anti_flicker_conserve veyra_shader_sr_resolve veyra_shader_sr_resolve_2x veyra_shader_nr_downsample veyra_shader_nr_downsample_encode veyra_shader_nr_downsample_encode_2x veyra_shader_nr_residual veyra_shader_nr_temporal veyra_shader_nr_temporal_reduce veyra_shader_nr_hold veyra_shader_nr_reuse_compose veyra_shader_nr_reuse_warp veyra_shader_flow_adapt veyra_shader_flow_refine veyra_shader_flow_fill veyra_shader_flow_claim veyra_shader_flow_subpixel veyra_shader_nr_motion_median veyra_shader_vfg_shot_change veyra_shader_vfg_amd_preprocess veyra_shader_vfg_amd_window_cross_attn veyra_shader_vfg_amd_flow_mid_warp veyra_shader_vfg_amd_final_merge veyra_shader_vfg_amd_shot_change veyra_shader_vfg_amd_med_preprocess veyra_shader_vfg_amd_med_mid_warp veyra_shader_vfg_amd_med_final_warp veyra_shader_vfg_amd_med_window_attn veyra_shader_vfg_amd_med_exact_gelu veyra_shader_vfg_amd_high_dw_gelu veyra_shader_vfg_amd_window_cross_attn_compact veyra_shader_vfg_amd_final_merge_direct veyra_shader_vfg_amd_flow_mid_warp_slot veyra_shader_vfg_amd_med_window_attn_sm66 veyra_shader_rife_pack veyra_shader_rife_unpack veyra_shader_rife_shot_change)
  add_dependencies(veyra_pipeline veyra_shader_hud_vfg_layout veyra_shader_hud_vfg_compose)
  add_dependencies(veyra_pipeline veyra_shader_nr_downsample_encode_3_to_2)
  add_library(veyra_sources STATIC
    src/source/NativeCaptureSink.cpp
    src/source/MediaFileSource.cpp
    src/source/CaptureCardSource.cpp
    src/source/DeckLinkCapture.cpp
    src/source/DeckLinkDriver.cpp
    src/source/ElgatoHdrControl.cpp
    src/source/ScreenCaptureSource.cpp
    src/source/VirtualDesktop.cpp
    src/source/AverMediaAudioSwitch.cpp
    src/source/AverMediaVendorAudio.cpp
    src/source/AverMediaAudioCarrier.cpp
    src/source/CaptureCompressedDecoder.cpp
    src/source/WasapiAudioInput.cpp
    src/source/MagewellCapture.cpp
  )
  veyra_apply_warnings(veyra_sources)
  # Optional external DeckLink SDK. Generate the official COM ABI outside the
  # source tree; Desktop Video supplies the installed COM server at run time.
  set(VEYRA_DECKLINK_SDK_DIR "" CACHE PATH "External DeckLink SDK Win IDL directory")
  if(VEYRA_DECKLINK_SDK_DIR AND NOT EXISTS "${VEYRA_DECKLINK_SDK_DIR}/DeckLinkAPI.idl")
    message(FATAL_ERROR "VEYRA_DECKLINK_SDK_DIR must contain the external Win DeckLinkAPI.idl")
  endif()
  if(VEYRA_DECKLINK_SDK_DIR AND EXISTS "${VEYRA_DECKLINK_SDK_DIR}/DeckLinkAPI.idl")
    find_program(VEYRA_MIDL_EXECUTABLE midl REQUIRED)
    set(VEYRA_DECKLINK_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/decklink-generated")
    file(MAKE_DIRECTORY "${VEYRA_DECKLINK_GENERATED}")
    file(GLOB VEYRA_DECKLINK_IDL_DEPENDS "${VEYRA_DECKLINK_SDK_DIR}/*.idl")
    add_custom_command(OUTPUT "${VEYRA_DECKLINK_GENERATED}/DeckLinkAPI_h.h"
      COMMAND "${VEYRA_MIDL_EXECUTABLE}" /nologo /env x64 /I "${VEYRA_DECKLINK_SDK_DIR}"
        /out "${VEYRA_DECKLINK_GENERATED}" /h DeckLinkAPI_h.h
        /iid DeckLinkAPI_i.c /tlb DeckLinkAPI.tlb /client none /server none
        "${VEYRA_DECKLINK_SDK_DIR}/DeckLinkAPI.idl"
      DEPENDS ${VEYRA_DECKLINK_IDL_DEPENDS} VERBATIM)
    add_custom_target(veyra_decklink_abi DEPENDS "${VEYRA_DECKLINK_GENERATED}/DeckLinkAPI_h.h")
    add_dependencies(veyra_sources veyra_decklink_abi)
    set_source_files_properties(src/source/DeckLinkDriver.cpp PROPERTIES
      COMPILE_DEFINITIONS VEYRA_HAS_DECKLINK=1 INCLUDE_DIRECTORIES "${VEYRA_DECKLINK_GENERATED}")
    message(STATUS "DeckLink native capture ABI: ${VEYRA_DECKLINK_SDK_DIR}")
  else()
    set_source_files_properties(src/source/DeckLinkDriver.cpp PROPERTIES COMPILE_DEFINITIONS VEYRA_HAS_DECKLINK=0)
    message(STATUS "DeckLink native capture: no SDK configured (DirectShow remains available)")
  endif()
  # Magewell Pro Capture low-latency video: compiled against the vendor SDK headers when
  # VEYRA_MAGEWELL_SDK_DIR points at them (kept outside the source tree); LibMWCapture.dll is
  # loaded at run time. Without the headers the feature reports itself unavailable.
  set(VEYRA_MAGEWELL_SDK_DIR "" CACHE PATH "MWCapture SDK root containing Include/LibMWCapture")
  if(VEYRA_MAGEWELL_SDK_DIR AND EXISTS "${VEYRA_MAGEWELL_SDK_DIR}/Include/LibMWCapture/MWCapture.h")
    set_source_files_properties(src/source/MagewellCapture.cpp PROPERTIES
      COMPILE_DEFINITIONS VEYRA_HAS_MAGEWELL=1
      INCLUDE_DIRECTORIES "${VEYRA_MAGEWELL_SDK_DIR}/Include;${VEYRA_MAGEWELL_SDK_DIR}/Include/LibMWCapture")
    message(STATUS "Magewell SDK headers: ${VEYRA_MAGEWELL_SDK_DIR}")
  endif()
  target_compile_options(veyra_sources PRIVATE /WX-)
  target_compile_features(veyra_sources PRIVATE cxx_std_20)
  target_link_libraries(veyra_sources PUBLIC veyra_sinks)
  target_compile_definitions(veyra_sources PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(veyra_sources PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_sources PUBLIC veyra_pipeline veyra_media veyra_base)
  target_link_libraries(veyra_sources PRIVATE ${FFMPEG_LIBRARIES} strmiids ole32 oleaut32 d3d12 dxgi cfgmgr32)
  # Matching FFmpeg imports and external libdovi propagate through veyra_media.
  target_link_libraries(veyra_sources PRIVATE d3d11 windowsapp dwmapi)

  if(VEYRA_ENABLE_REMOTEPLAY)
    set(VEYRA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
    include(cmake/VeyraRemotePlay.cmake)
    target_compile_definitions(veyra_sources PUBLIC VEYRA_ENABLE_REMOTEPLAY=1)
    target_sources(veyra_sources PRIVATE src/source/RemotePlaySource.cpp src/source/RemotePlaySessionSource.cpp)
    target_link_libraries(veyra_sources PUBLIC veyra_remoteplay_chiaki)
  endif()

  if(VEYRA_ENABLE_MOONLIGHT)
    find_package(Opus CONFIG REQUIRED)
    target_compile_definitions(veyra_sources PUBLIC VEYRA_ENABLE_MOONLIGHT=1)
    target_sources(veyra_sources PRIVATE src/source/MoonlightSessionSource.cpp)
    target_link_libraries(veyra_sources PUBLIC veyra_moonlight_protocol veyra_moonlight_common_c PRIVATE Opus::opus)
  endif()

  if(VEYRA_ENABLE_XBOX)
    set(VEYRA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
    include(VeyraXbox)
    include(cmake/VeyraXboxWeb.cmake)
    find_package(Opus CONFIG REQUIRED)
    target_compile_definitions(veyra_sources PUBLIC VEYRA_ENABLE_XBOX=1)
    target_sources(veyra_sources PRIVATE src/source/XboxSessionSource.cpp src/source/XboxWebSource.cpp)
    target_link_libraries(veyra_sources PUBLIC veyra_xbox_protocol veyra_xbox_web PRIVATE Opus::opus)
  endif()

  add_executable(veyra_source_tests
    tests/integration/MediaFileSourceTests.cpp
  )
  veyra_apply_warnings(veyra_source_tests)
  target_compile_options(veyra_source_tests PRIVATE /WX-)
  target_compile_features(veyra_source_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_source_tests PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(veyra_source_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_source_tests PRIVATE veyra_sources)

  add_executable(veyra_capture_tests tests/integration/CaptureSourceTests.cpp)
  add_executable(veyra_network_interlace_tests tests/integration/NetworkInterlaceTests.cpp)
  target_compile_features(veyra_network_interlace_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_network_interlace_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(veyra_network_interlace_tests PRIVATE veyra_engine)
  # #48: shared demux session, reconnect, buffering, damaged-data tolerance (tests/network).
  add_executable(veyra_network_buffer_tests tests/integration/NetworkBufferTests.cpp)
  target_compile_features(veyra_network_buffer_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_network_buffer_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(veyra_network_buffer_tests PRIVATE veyra_engine)
  add_executable(veyra_decklink_tests tests/unit/DeckLinkCaptureTests.cpp)
  target_compile_features(veyra_decklink_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_decklink_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_decklink_tests PRIVATE veyra_sources)
  add_executable(veyra_screen_capture_tests tests/integration/ScreenCaptureTests.cpp)
  target_compile_features(veyra_screen_capture_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_screen_capture_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(veyra_screen_capture_tests PRIVATE veyra_engine dwmapi dxgi)
  add_executable(veyra_wasapi_input_tests tests/integration/WasapiInputTests.cpp)
  target_compile_features(veyra_wasapi_input_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_wasapi_input_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(veyra_wasapi_input_tests PRIVATE veyra_sources)
  target_compile_features(veyra_capture_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_capture_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(veyra_capture_tests PRIVATE veyra_sources)

  add_executable(veyra_live_timing_tests tests/unit/LivePresentationTimingTests.cpp)
  add_executable(veyra_control_paint_tests tests/integration/ControlPaintTests.cpp)
  target_compile_features(veyra_control_paint_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_control_paint_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(veyra_control_paint_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/apps/veyra/ui)
  target_link_libraries(veyra_control_paint_tests PRIVATE veyra_base comctl32 gdiplus uxtheme gdi32 user32 ole32)
  target_compile_features(veyra_live_timing_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_live_timing_tests PRIVATE /utf-8)
  target_include_directories(veyra_live_timing_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME veyra_live_timing COMMAND veyra_live_timing_tests)
  add_executable(veyra_idle_wake_tests tests/unit/IdleWakeTests.cpp)
  target_compile_features(veyra_idle_wake_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_idle_wake_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME veyra_idle_wake COMMAND veyra_idle_wake_tests)
  add_executable(veyra_gpu_overlay_tests tests/unit/GpuOverlayTests.cpp)
  target_compile_features(veyra_gpu_overlay_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_gpu_overlay_tests PRIVATE /utf-8)
  target_include_directories(veyra_gpu_overlay_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME veyra_gpu_overlay COMMAND veyra_gpu_overlay_tests)

  # Frame pacing repair and the adaptive multiplier (ported from PushFPS): header-only logic.
  add_executable(veyra_frame_pacing_repair_tests tests/unit/FramePacingRepairTests.cpp)
  target_compile_features(veyra_frame_pacing_repair_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_frame_pacing_repair_tests PRIVATE /utf-8)
  target_include_directories(veyra_frame_pacing_repair_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(veyra_adaptive_fg_multiplier_tests tests/unit/AdaptiveFgMultiplierTests.cpp)
  target_compile_features(veyra_adaptive_fg_multiplier_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_adaptive_fg_multiplier_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_adaptive_fg_multiplier_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_adaptive_fg_multiplier_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_adaptive_fg_multiplier_tests PRIVATE veyra_base veyra_engine ${FFMPEG_LIBRARIES})
  add_executable(veyra_adaptive_target_fps_tests tests/unit/AdaptiveTargetFpsTests.cpp)
  target_compile_features(veyra_adaptive_target_fps_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_adaptive_target_fps_tests PRIVATE /utf-8)
  target_include_directories(veyra_adaptive_target_fps_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  # Live HUD Lock on a real D3D12 device (ported from PushFPS).
  add_executable(veyra_hud_lock_gpu_tests tests/integration/HudLockGpuTests.cpp)
  add_dependencies(veyra_hud_lock_gpu_tests veyra_shader_hud_vfg_layout veyra_shader_hud_vfg_compose)
  target_compile_features(veyra_hud_lock_gpu_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_hud_lock_gpu_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_hud_lock_gpu_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(veyra_hud_lock_gpu_tests PRIVATE veyra_pipeline d3d12 dxgi)
  add_dependencies(veyra_hud_lock_gpu_tests veyra_shader_hud_lock_update veyra_shader_hud_lock_mask veyra_shader_hud_lock_inpaint veyra_shader_hud_lock_dynamic veyra_shader_hud_lock_fill veyra_shader_hud_lock_compose)
  # NVENC recording tuning (two-pass, psycho-visual AQ; options from PushFPS).
  add_executable(veyra_nvenc_tuning_tests tests/integration/NvencTuningTests.cpp)
  target_compile_features(veyra_nvenc_tuning_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_nvenc_tuning_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_nvenc_tuning_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(veyra_nvenc_tuning_tests PRIVATE veyra_sinks veyra_base d3d12 dxgi)
  add_executable(veyra_repair_contract_tests tests/unit/RepairContractTests.cpp)
  add_executable(veyra_subtitle_loading_tests tests/integration/SubtitleLoadingTests.cpp)
  add_executable(veyra_subtitle_text_tests tests/integration/SubtitleTextTests.cpp)
  target_compile_features(veyra_subtitle_text_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_subtitle_text_tests PRIVATE /utf-8)
  target_link_libraries(veyra_subtitle_text_tests PRIVATE veyra_engine)
  add_executable(veyra_screenshot_combination_tests tests/integration/ScreenshotCombinationTests.cpp)
  target_link_libraries(veyra_screenshot_combination_tests PRIVATE veyra_engine)
  target_compile_features(veyra_screenshot_combination_tests PRIVATE cxx_std_20)
  add_executable(veyra_bitmap_subtitle_tests tests/integration/BitmapSubtitleTests.cpp)
  add_executable(veyra_subtitle_format_tests tests/integration/SubtitleFormatTests.cpp)
  target_compile_features(veyra_subtitle_format_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_subtitle_format_tests PRIVATE /utf-8)
  target_link_libraries(veyra_subtitle_format_tests PRIVATE veyra_engine)
  target_link_libraries(veyra_bitmap_subtitle_tests PRIVATE veyra_engine)
  target_compile_features(veyra_bitmap_subtitle_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_subtitle_loading_tests PRIVATE veyra_engine)
  target_compile_features(veyra_subtitle_loading_tests PRIVATE cxx_std_20)
  # veyra_engine is linked for the subtitle engine (SRT/ASS/VTT parsing +
  # indexed cue lookup); FFmpeg import libraries come from its public surface.
  target_link_libraries(veyra_repair_contract_tests PRIVATE veyra_base veyra_engine ${FFMPEG_LIBRARIES})
  # This suite keeps many EnhancementSettings copies and P5 RPU blobs alive at once;
  # the default 1 MiB stack overflowed after the 2.0.7 test/struct growth (verified: it
  # completes with a larger stack). Same remedy the other suites already use.
  target_link_options(veyra_repair_contract_tests PRIVATE /STACK:33554432)

  target_compile_features(veyra_repair_contract_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_repair_contract_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_repair_contract_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  # main() holds hundreds of 8 KB EnhancementSettings copies; the 1 MB default stack overflowed partway (2.1.0).
  target_link_options(veyra_repair_contract_tests PRIVATE /STACK:33554432)

  add_executable(veyra_repair_parameter_tests tests/integration/RepairParameterTests.cpp)
  add_executable(veyra_image_dimension_tests tests/integration/ImageDimensionTests.cpp)
  add_executable(veyra_capture_color_probe tools/capture_color_probe/main.cpp)
  add_executable(veyra_capture_copy_bench tools/capture_copy_bench/main.cpp)
  target_compile_features(veyra_capture_copy_bench PRIVATE cxx_std_20)
  target_compile_options(veyra_capture_copy_bench PRIVATE /utf-8 /WX-)
  target_compile_definitions(veyra_capture_copy_bench PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_capture_copy_bench PRIVATE veyra_engine)
  add_executable(veyra_decode_profile_probe tools/decode_profile_probe/main.cpp)
  target_compile_features(veyra_decode_profile_probe PRIVATE cxx_std_20)
  target_compile_options(veyra_decode_profile_probe PRIVATE /utf-8 /WX-)
  target_compile_definitions(veyra_decode_profile_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(veyra_decode_profile_probe PRIVATE d3d12 dxgi dxguid)
  # Custom (Dolby Vision profile 5): runs the shipped YuvToLinearRgb.dxil over a
  # decoded frame with the player's own root constants and dumps the working
  # signal, so the profile-5 colour conversion can be diffed against an
  # independent reference decode instead of being taken on trust.
  add_executable(veyra_dovi_p5_probe tools/dovi_p5_probe/main.cpp)
  target_compile_features(veyra_dovi_p5_probe PRIVATE cxx_std_20)
  target_compile_options(veyra_dovi_p5_probe PRIVATE /utf-8 /WX-)
  target_compile_definitions(veyra_dovi_p5_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE
    VEYRA_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
  target_include_directories(veyra_dovi_p5_probe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(veyra_dovi_p5_probe PRIVATE d3d12 dxgi dxguid ${FFMPEG_LIBRARIES})
  add_dependencies(veyra_dovi_p5_probe veyra_shader_yuv_to_rgb)
  add_executable(veyra_fsr_dispatch_tests tests/integration/FsrFgDispatchTests.cpp)
  target_compile_features(veyra_fsr_dispatch_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_fsr_dispatch_tests PRIVATE veyra_gfx d3d12 dxgi dxguid)
  add_executable(veyra_fsr4_vendor_gate_tests tests/integration/Fsr4VendorGateTests.cpp)
  target_compile_features(veyra_fsr4_vendor_gate_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_fsr4_vendor_gate_tests PRIVATE veyra_gfx d3d12 dxgi dxguid)
# Everything that touches media headers (NetworkInput, Dovi, the audio tests) needs these.
# Upstream relies on its own build environment exporting them; we add them globally.
include_directories(${FFMPEG_INCLUDE_DIRS})

  # The FSR probes include the FidelityFX SDK headers directly, so they cannot be built
  # without the local SDK tree (same guard as the FSR backend above). They are diagnostic
  # tools only; the player and the tests do not need them.
  if(EXISTS "${VEYRA_FIDELITYFX2_ROOT}/api/include/ffx_api_loader.h")
    add_executable(veyra_fsr_probe tools/fsr_probe/main.cpp)
    target_compile_features(veyra_fsr_probe PRIVATE cxx_std_20)
    target_compile_options(veyra_fsr_probe PRIVATE /utf-8 /WX-)
    target_compile_definitions(veyra_fsr_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    target_include_directories(veyra_fsr_probe PRIVATE ${VEYRA_FIDELITYFX2_INCLUDE_DIRS})
    target_compile_definitions(veyra_fsr_probe PRIVATE VEYRA_FFX_LOADER=L"${VEYRA_FIDELITYFX2_ROOT}/signedbin/amd_fidelityfx_loader_dx12.dll")
    target_link_libraries(veyra_fsr_probe PRIVATE d3d12 dxgi dxguid)
    add_executable(veyra_fsr_upscale_probe tools/fsr_upscale_probe/main.cpp)
    target_compile_features(veyra_fsr_upscale_probe PRIVATE cxx_std_20)
    target_compile_options(veyra_fsr_upscale_probe PRIVATE /utf-8 /WX-)
    target_compile_definitions(veyra_fsr_upscale_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    target_include_directories(veyra_fsr_upscale_probe PRIVATE ${VEYRA_FIDELITYFX2_INCLUDE_DIRS})
    target_compile_definitions(veyra_fsr_upscale_probe PRIVATE VEYRA_FFX_LOADER=L"${VEYRA_FIDELITYFX2_ROOT}/signedbin/amd_fidelityfx_loader_dx12.dll")
    target_link_libraries(veyra_fsr_upscale_probe PRIVATE d3d12 dxgi dxguid)
  endif()
  add_executable(veyra_capture_color_tests tests/unit/CaptureColorContractTests.cpp)
  add_executable(veyra_capture_format_selection_tests tests/unit/CaptureFormatSelectionTests.cpp)
  target_compile_features(veyra_capture_format_selection_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_capture_format_selection_tests PRIVATE /utf-8)
  target_include_directories(veyra_capture_format_selection_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_compile_definitions(veyra_capture_format_selection_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_capture_format_selection_tests PRIVATE ole32 strmiids)
  add_executable(veyra_capture_auto_adapt_tests tests/unit/CaptureAutoAdaptTests.cpp)
  target_compile_features(veyra_capture_auto_adapt_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_capture_auto_adapt_tests PRIVATE /utf-8)
  target_include_directories(veyra_capture_auto_adapt_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_compile_definitions(veyra_capture_auto_adapt_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_capture_auto_adapt_tests PRIVATE ole32 strmiids)
  add_executable(veyra_presentation_worker_tests tests/unit/LiveGpuSchedulerTests.cpp)
  add_executable(veyra_async_display_query_tests tests/unit/AsyncDisplayQueryTests.cpp)
  add_executable(veyra_tearing_detector_tests tests/unit/TearingDetectorTests.cpp)
  target_compile_features(veyra_tearing_detector_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_tearing_detector_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_compile_features(veyra_async_display_query_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_async_display_query_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(veyra_async_display_query_tests PRIVATE veyra_engine)
  target_compile_features(veyra_presentation_worker_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_presentation_worker_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_presentation_worker_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(veyra_realtime_preview_tests tests/unit/RealtimePreviewSchedulingTests.cpp)
  target_compile_features(veyra_realtime_preview_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_realtime_preview_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(veyra_realtime_preview_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  # Its headers carry UTF-8 Chinese literals (CaptureBuffer.h, EnhancementSettings.h).
  target_compile_options(veyra_realtime_preview_tests PRIVATE /utf-8)
  add_executable(veyra_live_presentation_tests tests/integration/LivePresentationTests.cpp)
  # wmain holds many PlayerSnapshot locals; the default 1 MiB stack overflowed at entry.
  target_link_options(veyra_live_presentation_tests PRIVATE /STACK:8388608)
  add_executable(veyra_hdr_display_state_tests tests/unit/HdrDisplayStateTests.cpp)
  target_compile_features(veyra_hdr_display_state_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_hdr_display_state_tests PRIVATE /utf-8)
  target_include_directories(veyra_hdr_display_state_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(veyra_nr_runtime_switch_tests tests/integration/NrRuntimeSwitchTests.cpp)
  target_compile_features(veyra_nr_runtime_switch_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_nr_runtime_switch_tests PRIVATE veyra_engine)

  add_executable(veyra_nr_model_settings_tests tests/unit/NrModelSettingsTests.cpp)
  target_compile_features(veyra_nr_model_settings_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_model_settings_tests PRIVATE /utf-8)
  target_link_libraries(veyra_nr_model_settings_tests PRIVATE veyra_engine)
  target_link_options(veyra_nr_model_settings_tests PRIVATE /STACK:33554432)
  add_executable(veyra_nr_lab_recipe_tests tests/unit/NrLabRecipeTests.cpp)
  target_compile_options(veyra_nr_lab_recipe_tests PRIVATE /utf-8)
  target_link_libraries(veyra_nr_lab_recipe_tests PRIVATE veyra_engine)
  if(VEYRA_ENABLE_LIBDOVI)
    add_executable(veyra_libdovi_bridge_tests tests/unit/LibDoviBridgeTests.cpp)
    target_compile_features(veyra_libdovi_bridge_tests PRIVATE cxx_std_20)
    target_include_directories(veyra_libdovi_bridge_tests PRIVATE include ${FFMPEG_INCLUDE_DIRS})
    target_link_libraries(veyra_libdovi_bridge_tests PRIVATE veyra_libdovi ${FFMPEG_LIBRARIES})
  endif()
  add_executable(veyra_buffering_gate_tests tests/unit/BufferingGateTests.cpp)
  target_compile_features(veyra_buffering_gate_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_buffering_gate_tests PRIVATE /utf-8)
  target_include_directories(veyra_buffering_gate_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(veyra_audio_timeline_tests tests/integration/AudioTimelineTests.cpp)
  target_include_directories(veyra_audio_timeline_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_features(veyra_audio_timeline_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_audio_timeline_tests PRIVATE veyra_sinks)
  add_executable(veyra_capture_audio_tests tests/integration/CaptureAudioTests.cpp)
  add_test(NAME veyra_capture_audio_hdmi_branch COMMAND veyra_capture_audio_tests --hdmi-branch)
  add_test(NAME veyra_capture_audio_bitstream_reservation COMMAND veyra_capture_audio_tests --bitstream-reservation)
  add_test(NAME veyra_capture_audio_ps5_startup COMMAND veyra_capture_audio_tests --ps5-audio-startup)
  set_tests_properties(veyra_capture_audio_hdmi_branch veyra_capture_audio_bitstream_reservation
    veyra_capture_audio_ps5_startup PROPERTIES SKIP_RETURN_CODE 77)
  target_include_directories(veyra_capture_audio_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  add_executable(veyra_avermedia_switch_tests tests/unit/AverMediaAudioSwitchTests.cpp)
  target_compile_features(veyra_avermedia_switch_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_avermedia_switch_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(veyra_avermedia_switch_tests PRIVATE veyra_sources)
  add_executable(veyra_avermedia_carrier_tests tests/unit/AverMediaCarrierTests.cpp)
  target_compile_features(veyra_avermedia_carrier_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_avermedia_carrier_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_avermedia_carrier_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_include_directories(veyra_avermedia_carrier_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  add_test(NAME veyra_avermedia_carrier COMMAND veyra_avermedia_carrier_tests)
  target_link_libraries(veyra_avermedia_carrier_tests PRIVATE veyra_sources ${FFMPEG_LIBRARIES})
  add_library(veyra_avermedia_fake_vendor SHARED tests/fixtures/FakeAverMediaVendor.cpp tests/fixtures/FakeAverMediaVendor.def)
  target_compile_features(veyra_avermedia_fake_vendor PRIVATE cxx_std_20)
  target_compile_options(veyra_avermedia_fake_vendor PRIVATE /utf-8)
  target_compile_definitions(veyra_avermedia_fake_vendor PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_include_directories(veyra_avermedia_fake_vendor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_avermedia_fake_vendor PRIVATE ole32)
  add_library(veyra_avermedia_fake_missing SHARED tests/fixtures/FakeAverMediaVendor.cpp tests/fixtures/FakeAverMediaVendorMissing.def)
  target_compile_features(veyra_avermedia_fake_missing PRIVATE cxx_std_20)
  target_compile_options(veyra_avermedia_fake_missing PRIVATE /utf-8)
  target_compile_definitions(veyra_avermedia_fake_missing PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_include_directories(veyra_avermedia_fake_missing PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_avermedia_fake_missing PRIVATE ole32)
  add_executable(veyra_avermedia_vendor_tests tests/unit/AverMediaVendorAudioTests.cpp)
  target_compile_features(veyra_avermedia_vendor_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_avermedia_vendor_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_avermedia_vendor_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(veyra_avermedia_vendor_tests PRIVATE veyra_sources)
  foreach(sdk_variant IN ITEMS Full NoGet NoSet)
    string(TOLOWER ${sdk_variant} sdk_variant_lower)
    set(sdk_target veyra_avermedia_fake_sdk_${sdk_variant_lower})
    add_library(${sdk_target} SHARED tests/fixtures/FakeAverMediaSdk.cpp tests/fixtures/FakeAverMediaSdk${sdk_variant}.def)
    target_compile_features(${sdk_target} PRIVATE cxx_std_20)
    target_compile_definitions(${sdk_target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  endforeach()
  add_executable(veyra_avermedia_passthrough_tests tests/unit/AverMediaPassthroughTests.cpp)
  target_compile_features(veyra_avermedia_passthrough_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_avermedia_passthrough_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_avermedia_passthrough_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(veyra_avermedia_passthrough_tests PRIVATE veyra_sources)
  add_executable(veyra_iec61937_probe_tests tests/unit/Iec61937ProbeTests.cpp)
  target_compile_features(veyra_iec61937_probe_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_iec61937_probe_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(veyra_iec61937_probe_tests PRIVATE veyra_sinks)
  if(VEYRA_FFMPEG_ROOT AND EXISTS "${VEYRA_FFMPEG_ROOT}/include/libavcodec/avcodec.h")
    add_executable(veyra_bitstream_audio_test tools/bitstream_audio_test/main.cpp)
    target_compile_features(veyra_bitstream_audio_test PRIVATE cxx_std_20)
    target_compile_options(veyra_bitstream_audio_test PRIVATE /utf-8 /WX-)
    target_compile_definitions(veyra_bitstream_audio_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    target_include_directories(veyra_bitstream_audio_test PRIVATE ${FFMPEG_INCLUDE_DIRS})
    target_link_libraries(veyra_bitstream_audio_test PRIVATE veyra_sinks veyra_base ${FFMPEG_LIBRARIES})
  endif()
  add_executable(veyra_audio_waveform_tests tests/integration/AudioWaveformTests.cpp)
  target_compile_features(veyra_audio_waveform_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_audio_waveform_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_audio_waveform_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(veyra_audio_waveform_tests PRIVATE veyra_sinks ${FFMPEG_LIBRARIES})
  target_compile_features(veyra_capture_audio_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_capture_audio_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(veyra_capture_audio_tests PRIVATE veyra_sinks)
  target_compile_features(veyra_live_presentation_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_live_presentation_tests PRIVATE veyra_engine)
  add_executable(veyra_fg_admission_tests tests/integration/FgAdmissionTests.cpp)
  target_compile_features(veyra_fg_admission_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_fg_admission_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_fg_admission_tests PRIVATE veyra_engine)
  target_compile_features(veyra_capture_color_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_capture_color_tests PRIVATE veyra_sources)
  add_executable(veyra_capture_startup_tests tests/unit/CaptureStartupTests.cpp)
  target_compile_features(veyra_capture_startup_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_capture_startup_tests PRIVATE /utf-8)
  target_link_libraries(veyra_capture_startup_tests PRIVATE veyra_sources ole32)
  add_executable(veyra_capture_compressed_tests tests/unit/CaptureCompressedDecoderTests.cpp)
  target_compile_features(veyra_capture_compressed_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_capture_compressed_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_capture_compressed_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(veyra_capture_compressed_tests PRIVATE veyra_sources veyra_gfx ${FFMPEG_LIBRARIES})
  add_executable(veyra_magewell_probe tools/magewell_probe/main.cpp)
  target_compile_features(veyra_magewell_probe PRIVATE cxx_std_20)
  target_compile_definitions(veyra_magewell_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(veyra_magewell_probe PRIVATE veyra_sources)
  add_executable(veyra_magewell_frame_pump_tests tests/unit/MagewellFramePumpTests.cpp)
  target_compile_features(veyra_magewell_frame_pump_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_magewell_frame_pump_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/source)
  add_executable(veyra_stream_decode_bench tools/stream_decode_bench/main.cpp)
  target_compile_features(veyra_stream_decode_bench PRIVATE cxx_std_20)
  target_compile_definitions(veyra_stream_decode_bench PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_include_directories(veyra_stream_decode_bench PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(veyra_stream_decode_bench PRIVATE veyra_sources ${FFMPEG_LIBRARIES} d3d12 dxgi)
  add_executable(veyra_yuy2_color_tests tests/integration/Yuy2ColorTests.cpp)
  target_compile_features(veyra_yuy2_color_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_yuy2_color_tests PRIVATE veyra_engine)
  target_compile_features(veyra_capture_color_probe PRIVATE cxx_std_20)
  target_compile_definitions(veyra_capture_color_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_capture_color_probe PRIVATE veyra_engine)
  target_compile_features(veyra_image_dimension_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_image_dimension_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(veyra_image_dimension_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(veyra_image_dimension_tests PRIVATE veyra_engine)
  add_executable(veyra_preview_geometry_tests tests/integration/PreviewGeometryTests.cpp)
  add_executable(veyra_present_sink_lifecycle_tests tests/perf/PresentSinkLifecycleTests.cpp)
  target_compile_features(veyra_present_sink_lifecycle_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_present_sink_lifecycle_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_present_sink_lifecycle_tests PRIVATE veyra_gfx user32)
  add_executable(veyra_settings_transaction_tests tests/integration/SettingsTransactionTests.cpp)
  target_compile_features(veyra_settings_transaction_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_settings_transaction_tests PRIVATE veyra_engine)
  add_executable(veyra_capture_cadence_fg_tests tests/integration/CaptureCadenceFgTests.cpp)
  target_compile_features(veyra_capture_cadence_fg_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_capture_cadence_fg_tests PRIVATE veyra_engine)
  add_executable(veyra_sr_quality_tests tests/integration/SrQualityTests.cpp)
  target_compile_features(veyra_sr_quality_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_sr_quality_tests PRIVATE veyra_engine)
  add_executable(veyra_experimental_backend_tests tests/integration/ExperimentalBackendTests.cpp)
  target_compile_features(veyra_experimental_backend_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_experimental_backend_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(veyra_experimental_backend_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_experimental_backend_tests PRIVATE veyra_engine)
  target_compile_features(veyra_preview_geometry_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_preview_geometry_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(veyra_preview_geometry_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_preview_geometry_tests PRIVATE veyra_engine)
  target_compile_features(veyra_repair_parameter_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_repair_parameter_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(veyra_repair_parameter_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(veyra_repair_parameter_tests PRIVATE veyra_pipeline veyra_sinks veyra_nvof)
  add_executable(veyra_repair_fg_tests tests/integration/RepairFgTests.cpp)
  add_executable(veyra_export_frame_pool_tests tests/integration/ExportFramePoolTests.cpp)
  add_executable(veyra_export_worker_failure_tests tests/integration/ExportWorkerFailureTests.cpp)
  add_executable(veyra_export_workflow_tests tests/integration/ExportWorkflowTests.cpp)
  # Diagnostic-only graph variant: an identity-copy C ABI provider is admitted
  # on the actual test adapter. Production graph and hardware policy are unchanged.
  set(VEYRA_AMD_NR_TEST_GRAPH_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/pipeline/EnhanceGraph.cpp" CACHE FILEPATH "Graph snapshot for AMD identity regression only")
  file(READ "${VEYRA_AMD_NR_TEST_GRAPH_SOURCE}" _amd_nr_graph)
  # A pattern that stops matching must stop the build: the fixture then runs on
  # the real adapter, and every AMD case fails with "requires an AMD adapter".
  set(_amd_nr_open "ring_->queue(),context_.adapter().vendorId,instance->model.performance))return false;")
  string(FIND "${_amd_nr_graph}" "${_amd_nr_open}" _amd_nr_open_at)
  if(_amd_nr_open_at EQUAL -1)
    message(FATAL_ERROR "AMD NR identity fixture: the backend open call in EnhanceGraph.cpp changed; update this pattern")
  endif()
  string(REPLACE "${_amd_nr_open}"
    "ring_->queue(),0x1002 /* identity fixture only */,instance->model.performance))return false;" _amd_nr_graph "${_amd_nr_graph}")
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/amd-nr-graph-test")
  file(WRITE "${CMAKE_BINARY_DIR}/amd-nr-graph-test/EnhanceGraph.cpp" "${_amd_nr_graph}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${VEYRA_AMD_NR_TEST_GRAPH_SOURCE}")
  add_executable(veyra_amd_nr_graph_tests tests/integration/LmxxfNrGraphTests.cpp src/engine/EffectChain.cpp "${CMAKE_BINARY_DIR}/amd-nr-graph-test/EnhanceGraph.cpp")
  target_compile_features(veyra_amd_nr_graph_tests PRIVATE cxx_std_20)
  # The copied graph includes its sibling headers (BorderGuard.h, HudProtect.h) by relative path.
  target_include_directories(veyra_amd_nr_graph_tests PRIVATE $<TARGET_PROPERTY:veyra_pipeline,INCLUDE_DIRECTORIES> "${CMAKE_CURRENT_SOURCE_DIR}/src/pipeline")
  target_compile_definitions(veyra_amd_nr_graph_tests PRIVATE $<TARGET_PROPERTY:veyra_pipeline,COMPILE_DEFINITIONS>)
  target_compile_options(veyra_amd_nr_graph_tests PRIVATE /utf-8 /WX-)
  target_link_libraries(veyra_amd_nr_graph_tests PRIVATE veyra_pipeline veyra_sinks)
  add_dependencies(veyra_amd_nr_graph_tests veyra_lmxxf_fake_runtime veyra_lmxxf_fake_original_runtime)
  target_compile_features(veyra_export_workflow_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_export_workflow_tests PRIVATE /utf-8)
  target_link_libraries(veyra_export_workflow_tests PRIVATE veyra_engine)
  add_executable(veyra_export_queue_tests tests/unit/ExportQueueTests.cpp)
  target_compile_features(veyra_export_queue_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_export_queue_tests PRIVATE /utf-8)
  target_link_libraries(veyra_export_queue_tests PRIVATE veyra_engine)
  target_compile_features(veyra_export_worker_failure_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_export_worker_failure_tests PRIVATE veyra_engine)
  add_executable(veyra_fg_lifecycle_tests tests/integration/FgLifecycleTests.cpp)
  add_executable(veyra_fg_settings_tests tests/integration/FgSettingsTests.cpp)
  add_executable(veyra_fg_sustained_tests tests/integration/FgSustainedTests.cpp)
  target_compile_features(veyra_fg_sustained_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_fg_sustained_tests PRIVATE veyra_engine)
  add_executable(veyra_fg_presentation_tests tests/integration/FgPresentationTests.cpp)
  add_executable(veyra_amf_frc_tests tests/integration/AmfFrcTests.cpp)
  target_compile_features(veyra_amf_frc_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_amf_frc_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(veyra_amf_frc_tests PRIVATE veyra_engine)
  add_executable(veyra_fsr_switch_tests tests/integration/FsrFgSwitchTests.cpp)
  target_compile_features(veyra_fsr_switch_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_fsr_switch_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(veyra_fsr_switch_tests PRIVATE veyra_engine)
  target_compile_features(veyra_fg_presentation_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_fg_presentation_tests PRIVATE VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(veyra_fg_presentation_tests PRIVATE veyra_engine)
  add_executable(veyra_player_tracks_tests tests/integration/PlayerTracksTests.cpp)
  add_executable(veyra_scheduling_chain_tests tests/integration/SchedulingChainTests.cpp)
  add_executable(veyra_capture_latency_tests tests/integration/CaptureLatencyComparisonTests.cpp)
  target_compile_features(veyra_capture_latency_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_capture_latency_tests PRIVATE /utf-8)
  target_link_libraries(veyra_capture_latency_tests PRIVATE veyra_engine)
  add_dependencies(veyra_capture_latency_tests veyra_shader_present_blit)
  add_executable(veyra_presentation_pacing_tests tests/integration/PresentationPacingTests.cpp)
  target_compile_features(veyra_presentation_pacing_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_presentation_pacing_tests PRIVATE /utf-8)
  target_link_libraries(veyra_presentation_pacing_tests PRIVATE veyra_engine)
  target_compile_features(veyra_scheduling_chain_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_scheduling_chain_tests PRIVATE veyra_engine)
  target_compile_features(veyra_player_tracks_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_player_tracks_tests PRIVATE veyra_engine)
  add_executable(veyra_audio_track_output_tests tests/integration/AudioTrackOutputTests.cpp)
  add_executable(veyra_audio_playback_rate_tests tests/integration/AudioPlaybackRateTests.cpp)
  target_compile_features(veyra_audio_playback_rate_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_audio_playback_rate_tests PRIVATE veyra_sinks)
  target_compile_features(veyra_audio_track_output_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_audio_track_output_tests PRIVATE veyra_engine)
  target_compile_features(veyra_fg_settings_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_fg_settings_tests PRIVATE veyra_engine)
  target_compile_features(veyra_fg_lifecycle_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_fg_lifecycle_tests PRIVATE VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(veyra_fg_lifecycle_tests PRIVATE veyra_engine)
  target_compile_features(veyra_export_frame_pool_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_export_frame_pool_tests PRIVATE VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(veyra_export_frame_pool_tests PRIVATE veyra_engine)
  add_executable(veyra_motion_validation_tests tests/integration/MotionValidationTests.cpp)
  add_executable(veyra_depth_response_tests tests/integration/DepthResponseTests.cpp)
  add_executable(veyra_srfg_depth_tests tests/integration/SrFgDepthResponseTests.cpp)
  target_compile_features(veyra_srfg_depth_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_srfg_depth_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(veyra_srfg_depth_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(veyra_srfg_depth_tests PRIVATE veyra_engine)
  add_executable(veyra_fg_motion_boundary_tests tests/integration/FgMotionBoundaryTests.cpp)
  target_compile_features(veyra_fg_motion_boundary_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_fg_motion_boundary_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(veyra_fg_motion_boundary_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(veyra_fg_motion_boundary_tests PRIVATE veyra_engine)
  add_executable(veyra_fg_xess_boundary_tests tests/integration/FgXessBoundaryTests.cpp)
  target_compile_features(veyra_fg_xess_boundary_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_fg_xess_boundary_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(veyra_fg_xess_boundary_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(veyra_fg_xess_boundary_tests PRIVATE veyra_engine d3d11 dxgi)
  add_executable(veyra_xess_motion_contract_tests tests/integration/XessMotionContractTests.cpp)
  target_compile_features(veyra_xess_motion_contract_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_xess_motion_contract_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(veyra_xess_motion_contract_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(veyra_xess_motion_contract_tests PRIVATE veyra_engine)
  add_executable(veyra_xess_motion_quality_tests tests/integration/XessMotionQualityTests.cpp)
  target_compile_features(veyra_xess_motion_quality_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_xess_motion_quality_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(veyra_xess_motion_quality_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(veyra_xess_motion_quality_tests PRIVATE veyra_engine)
  # Qt 6.8.3 is staged under deps/ (the user allowed the latest Qt). The probe is
# opt-in so a normal product build never depends on Qt being present.
option(VEYRA_BUILD_QT_PROBE "Build the Qt + D3D12 host probe" OFF)
option(VEYRA_BUILD_QML_UI "Build the QML front end" OFF)
if(VEYRA_BUILD_QT_PROBE OR VEYRA_BUILD_QML_UI)
  find_package(Qt6 6.8 QUIET COMPONENTS Core Gui Qml Quick QuickControls2 Widgets Network ZlibPrivate)
endif()

# The QML bridge. It is engine code (no QML files), so it compiles into a
# separate small library rather than into veyra_engine: the product build must
# never depend on Qt being installed.
if(VEYRA_BUILD_QML_UI AND Qt6_FOUND)
  if(VEYRA_ENABLE_REMOTEPLAY)
    include(cmake/VeyraPsnService.cmake)
  endif()
  set(VEYRA_UPDATE_PUBLIC_KEY "" CACHE STRING "Ed25519 release verification key as 64 lowercase hex digits")
  set(VEYRA_UPDATE_TEST_PORT "" CACHE STRING "Local HTTP update fixture port (test builds only)")
  string(LENGTH "${VEYRA_UPDATE_PUBLIC_KEY}" veyra_update_key_length)
  if(VEYRA_UPDATE_PUBLIC_KEY AND
     (NOT veyra_update_key_length EQUAL 64 OR NOT VEYRA_UPDATE_PUBLIC_KEY MATCHES "^[0-9a-f]+$"))
    message(FATAL_ERROR "VEYRA_UPDATE_PUBLIC_KEY must be a 32-byte Ed25519 public key in lowercase hex")
  endif()
  find_package(OpenSSL 1.1.1 REQUIRED COMPONENTS Crypto)
  add_library(veyra_portable_manifest STATIC src/base/PortableUpdateManifest.cpp)
  target_compile_features(veyra_portable_manifest PUBLIC cxx_std_20)
  target_compile_definitions(veyra_portable_manifest PRIVATE VEYRA_UPDATE_PUBLIC_KEY="${VEYRA_UPDATE_PUBLIC_KEY}")
  if(VEYRA_UPDATE_TEST_PORT)
    if(NOT VEYRA_UPDATE_TEST_PORT MATCHES "^[1-9][0-9]*$" OR VEYRA_UPDATE_TEST_PORT GREATER 65535
       OR NOT VEYRA_DISPLAY_VERSION MATCHES "-.*test")
      message(FATAL_ERROR "The loopback update server requires a valid port and a test display version")
    endif()
    target_compile_definitions(veyra_portable_manifest PRIVATE VEYRA_UPDATE_TEST_PORT=${VEYRA_UPDATE_TEST_PORT})
  endif()
  if(VEYRA_UPDATE_TEST_PORT)
    set(veyra_update_test_build true)
  else()
    set(veyra_update_test_build false)
  endif()
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/portable-update-trust.json"
    CONTENT "{\"publicKey\":\"${VEYRA_UPDATE_PUBLIC_KEY}\",\"testBuild\":${veyra_update_test_build}}\n")
  target_include_directories(veyra_portable_manifest PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_link_libraries(veyra_portable_manifest PUBLIC Qt6::Core PRIVATE OpenSSL::Crypto ws2_32 crypt32)

  add_executable(veyra_portable_launcher WIN32 apps/veyra-portable/Launcher.cpp src/base/LauncherInstance.cpp)
  target_compile_features(veyra_portable_launcher PRIVATE cxx_std_20)
  target_compile_options(veyra_portable_launcher PRIVATE /utf-8)
  target_compile_definitions(veyra_portable_launcher PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_portable_launcher PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_link_libraries(veyra_portable_launcher PRIVATE shell32 user32 bcrypt advapi32)
  add_executable(veyra_update_worker apps/veyra-portable/UpdateWorker.cpp)
  target_compile_definitions(veyra_update_worker PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_update_worker PRIVATE veyra_portable_manifest ole32 uuid advapi32)
  add_library(veyra_update_checker STATIC src/ui/UpdateChecker.cpp include/veyra/ui/UpdateChecker.h
    src/ui/PortableUpdate.cpp include/veyra/ui/PortableUpdate.h)
  set_target_properties(veyra_update_checker PROPERTIES AUTOMOC ON)
  target_compile_features(veyra_update_checker PUBLIC cxx_std_20)
  target_compile_options(veyra_update_checker PRIVATE /utf-8)
  target_include_directories(veyra_update_checker PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_update_checker
    PUBLIC Qt6::Core Qt6::Gui Qt6::Network veyra_portable_manifest
    PRIVATE OpenSSL::Crypto)
  add_library(veyra_online_stream STATIC
    src/media/OnlineStream.cpp
    include/veyra/media/OnlineStream.h
    src/media/BilibiliStream.cpp
    include/veyra/media/BilibiliStream.h
  )
  set_target_properties(veyra_online_stream PROPERTIES AUTOMOC ON)
  target_compile_features(veyra_online_stream PUBLIC cxx_std_20)
  target_compile_options(veyra_online_stream PRIVATE /utf-8)
  target_compile_definitions(veyra_online_stream PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(veyra_online_stream PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_online_stream PUBLIC veyra_base Qt6::Core Qt6::Gui Qt6::Network PRIVATE Qt6::ZlibPrivate)

  add_library(veyra_qml_bridge STATIC src/ui/QmlExportQueueModel.cpp include/veyra/ui/QmlExportQueueModel.h src/ui/QmlPlayerBridge.cpp src/ui/ThumbnailProvider.cpp
    src/ui/PlaylistModel.cpp include/veyra/ui/PlaylistModel.h
    src/ui/LiveTranslation.cpp src/ui/LiveTranslation.h
    src/ui/LiveSentences.cpp src/ui/LiveSentences.h
    src/ui/LiveAsr.cpp src/ui/LiveAsr.h
    src/ui/AsrAudioTap.cpp src/ui/AsrAudioTap.h
    src/ui/GameSubUpdates.h
    src/ui/GameSubController.cpp src/ui/GameSubController.h src/ui/GameSubSubtitlePolicy.h src/ui/GameSubDatabase.h
    src/ui/AsrModels.cpp src/ui/AsrModels.h
    src/ui/AsrWorker.cpp src/ui/AsrWorker.h
    src/ui/TranslationAssets.cpp src/ui/TranslationAssets.h
    src/ui/WinCaptionReader.cpp src/ui/WinCaptionReader.h
    include/veyra/ui/QmlPlayerBridge.h include/veyra/ui/ThumbnailProvider.h
    # Custom: the start-up format badge, same layered-window construction.
    src/media/FormatBadgeWindow.cpp
    # P4-c: the existing subtitle renderer, reused as-is (no second renderer).
    apps/veyra/ui/SubtitleOverlay.cpp)
  set_source_files_properties(apps/veyra/ui/SubtitleOverlay.cpp PROPERTIES COMPILE_OPTIONS /utf-8)
  # AUTOMOC: QmlPlayerBridge declares Q_OBJECT, so its meta-object has to be
  # generated. Without this the library links but every signal is unresolved.
  # Keep bridge domains explicit: no source glob or duplicate runtime state.
  target_sources(veyra_qml_bridge PRIVATE
    src/ui/NvidiaVrrProfileController.cpp
    include/veyra/ui/NvidiaVrrProfileController.h
    src/ui/bridge/Hardware.cpp
    src/ui/bridge/Status.cpp
    src/ui/bridge/FrameGeneration.cpp
    src/ui/bridge/Colour.cpp
    src/ui/bridge/Preferences.cpp
    src/ui/bridge/AnrDownload.cpp
    src/ui/bridge/RifeDownload.cpp
    src/ui/CaptureProbe.cpp
    src/ui/bridge/Capture.cpp
    src/ui/bridge/VirtualCaptureAudioSetup.cpp
    src/ui/bridge/VirtualCaptureAudioSetup.h
    src/ui/bridge/RemotePlay.cpp
    src/ui/bridge/Export.cpp
    src/ui/bridge/Subtitles.cpp
    src/ui/bridge/Playback.cpp
    src/ui/bridge/OnlineStream.cpp
    src/ui/DanmakuOverlay.cpp
    include/veyra/ui/DanmakuOverlay.h
    src/ui/bridge/M3uImport.cpp
    src/ui/bridge/Enhancement.cpp
    src/ui/bridge/Chain.cpp
    src/ui/bridge/Recording.cpp
    src/ui/RecordingHudRenderer.cpp
    src/ui/bridge/VirtualCamera.cpp
    src/ui/bridge/View.cpp
    src/ui/bridge/Hotkeys.cpp
    # Custom (Chrome bridge): local HTTP endpoint the browser extension posts to.
    src/ui/bridge/PlaybackServer.cpp
    include/veyra/ui/PlaybackServer.h
    # Local NDJSON IPC server (QLocalServer) for CLI single-instance handoff and external control.
    src/ui/bridge/LocalIpcServer.cpp
    include/veyra/ui/LocalIpcServer.h
    # 性能诊断 (设置 → 关于): session, system snapshot and sampler.
    src/ui/bridge/Diagnostics.cpp
    src/ui/PerfDiagnostics.cpp
    include/veyra/ui/PerfDiagnostics.h
    src/ui/PerfDiagnosticsSystem.cpp
    src/ui/PerfDiagnosticsSystem.h
    src/ui/QmlPlayerBridge_p.h)
  target_link_libraries(veyra_qml_bridge PRIVATE pdh powrprof dxgi)
  set_target_properties(veyra_qml_bridge PROPERTIES AUTOMOC ON)
  # Interface language (UiLanguage.h): its own small library so the streaming models,
  # which are tested without the player, translate their messages too.
  add_library(veyra_ui_i18n STATIC src/ui/UiLanguage.cpp include/veyra/ui/UiLanguage.h)
  target_compile_features(veyra_ui_i18n PUBLIC cxx_std_20)
  target_compile_options(veyra_ui_i18n PRIVATE /utf-8)
  target_include_directories(veyra_ui_i18n PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_ui_i18n PUBLIC veyra_base Qt6::Core)
  target_link_libraries(veyra_qml_bridge PUBLIC veyra_ui_i18n veyra_update_checker veyra_online_stream)
  add_executable(veyra_playback_server_tests tests/unit/PlaybackServerTests.cpp src/ui/bridge/PlaybackServer.cpp include/veyra/ui/PlaybackServer.h)
  set_target_properties(veyra_playback_server_tests PROPERTIES AUTOMOC ON)
  target_compile_features(veyra_playback_server_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_playback_server_tests PRIVATE veyra_base Qt6::Core Qt6::Network)
  add_executable(veyra_local_ipc_tests tests/unit/LocalIpcServerTests.cpp src/ui/bridge/LocalIpcServer.cpp include/veyra/ui/LocalIpcServer.h)
  set_target_properties(veyra_local_ipc_tests PROPERTIES AUTOMOC ON)
  target_compile_features(veyra_local_ipc_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_local_ipc_tests PRIVATE /utf-8)
  target_include_directories(veyra_local_ipc_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_local_ipc_tests PRIVATE veyra_base Qt6::Core Qt6::Network)
  add_executable(veyra_ui_i18n_tests tests/unit/UiLanguageTests.cpp)
  target_compile_options(veyra_ui_i18n_tests PRIVATE /utf-8)
  target_link_libraries(veyra_ui_i18n_tests PRIVATE veyra_ui_i18n)
  qt_add_resources(veyra_ui_i18n_tests "veyra_i18n_tests" PREFIX "/i18n" BASE "${CMAKE_CURRENT_SOURCE_DIR}/i18n" FILES i18n/catalog.json)
  if(VEYRA_ENABLE_MOONLIGHT OR VEYRA_ENABLE_REMOTEPLAY OR VEYRA_ENABLE_XBOX)
    target_sources(veyra_qml_bridge PRIVATE src/ui/StreamInputCapture.cpp include/veyra/ui/StreamInputCapture.h)
  endif()
  if(VEYRA_ENABLE_XBOX)
    add_library(veyra_xbox_model STATIC src/ui/XboxModel.cpp include/veyra/ui/XboxModel.h)
    set_target_properties(veyra_xbox_model PROPERTIES AUTOMOC ON)
    target_compile_features(veyra_xbox_model PUBLIC cxx_std_20)
    target_include_directories(veyra_xbox_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include ${FFMPEG_INCLUDE_DIRS})
    target_compile_definitions(veyra_xbox_model PUBLIC VEYRA_ENABLE_XBOX=1 PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(veyra_xbox_model PUBLIC veyra_xbox_protocol veyra_base veyra_ui_i18n Qt6::Core Qt6::Gui)
    target_link_libraries(veyra_qml_bridge PUBLIC veyra_xbox_model)
  endif()
  if(VEYRA_ENABLE_MOONLIGHT)
    # The PC streaming model (hosts, pairing, apps, settings) is its own small library so it can be
    # tested against the mock host without the whole player.
    add_library(veyra_moonlight_model STATIC src/ui/MoonlightModel.cpp include/veyra/ui/MoonlightModel.h)
    set_target_properties(veyra_moonlight_model PROPERTIES AUTOMOC ON)
    target_compile_features(veyra_moonlight_model PUBLIC cxx_std_20)
    target_include_directories(veyra_moonlight_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include ${FFMPEG_INCLUDE_DIRS})
    target_compile_definitions(veyra_moonlight_model PUBLIC VEYRA_ENABLE_MOONLIGHT=1 PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(veyra_moonlight_model PUBLIC veyra_moonlight_protocol veyra_base veyra_ui_i18n Qt6::Core Qt6::Gui)
    target_link_libraries(veyra_qml_bridge PUBLIC veyra_moonlight_model)

    add_executable(veyra_moonlight_model_tests tests/moonlight/ModelTests.cpp)
    target_compile_features(veyra_moonlight_model_tests PRIVATE cxx_std_20)
    target_compile_definitions(veyra_moonlight_model_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_include_directories(veyra_moonlight_model_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests/moonlight)
    target_link_libraries(veyra_moonlight_model_tests PRIVATE veyra_moonlight_model)
  endif()
  target_compile_features(veyra_qml_bridge PRIVATE cxx_std_20)
  target_include_directories(veyra_qml_bridge PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/src ${FFMPEG_INCLUDE_DIRS}
    ${CMAKE_CURRENT_SOURCE_DIR}/apps/veyra/ui)
  # Widgets is needed only for QFileDialog: the native file picker is the one
  # piece of the old shell worth keeping, and its own dialog is what users
  # expect from a desktop app. No QWidget UI is created.
  target_link_libraries(veyra_qml_bridge PUBLIC veyra_engine Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Widgets Qt6::Network PRIVATE Qt6::GuiPrivate shell32 ole32 oleaut32 uiautomationcore iphlpapi ws2_32 ${FFMPEG_LIBRARIES})
  add_executable(veyra_gamesub_host_tests tests/unit/GameSubSubtitlePolicyTests.cpp)
  target_compile_features(veyra_gamesub_host_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_gamesub_host_tests PRIVATE /utf-8)
  target_include_directories(veyra_gamesub_host_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(veyra_gamesub_paths_tests tests/unit/GameSubPathsTests.cpp)
  target_compile_features(veyra_gamesub_paths_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_gamesub_paths_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME veyra_gamesub_paths COMMAND veyra_gamesub_paths_tests "${CMAKE_CURRENT_BINARY_DIR}/gamesub-path-test")
  add_executable(veyra_video_overlay_layout_tests tests/unit/VideoOverlayLayoutTests.cpp)
  target_compile_features(veyra_video_overlay_layout_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_video_overlay_layout_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME veyra_video_overlay_layout COMMAND veyra_video_overlay_layout_tests)
  add_executable(veyra_playlist_tests tests/unit/PlaylistModelTests.cpp src/ui/PlaylistModel.cpp include/veyra/ui/PlaylistModel.h)
  set_target_properties(veyra_playlist_tests PROPERTIES AUTOMOC ON)
  target_compile_features(veyra_playlist_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_playlist_tests PRIVATE /utf-8)
  target_include_directories(veyra_playlist_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_playlist_tests PRIVATE Qt6::Core veyra_base)
  find_package(Qt6 COMPONENTS Test)
  if(TARGET Qt6::Test)
    add_executable(veyra_online_stream_tests
      tests/unit/OnlineStreamTests.cpp
      src/ui/DanmakuOverlay.cpp
      include/veyra/ui/DanmakuOverlay.h
    )
    set_target_properties(veyra_online_stream_tests PROPERTIES AUTOMOC ON)
    target_compile_features(veyra_online_stream_tests PRIVATE cxx_std_20)
    target_compile_options(veyra_online_stream_tests PRIVATE /utf-8)
    target_compile_definitions(veyra_online_stream_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_include_directories(veyra_online_stream_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(veyra_online_stream_tests PRIVATE veyra_online_stream Qt6::Test Qt6::ZlibPrivate)
    add_test(NAME veyra_online_stream COMMAND veyra_online_stream_tests)
    add_executable(veyra_live_translation_tests tests/integration/LiveTranslationTests.cpp)
    target_compile_features(veyra_live_translation_tests PRIVATE cxx_std_20)
    target_compile_options(veyra_live_translation_tests PRIVATE /utf-8)
    target_link_libraries(veyra_live_translation_tests PRIVATE veyra_qml_bridge Qt6::Test)
    add_executable(veyra_audio_volume_bridge_tests tests/integration/AudioVolumeBridgeTests.cpp)
    target_compile_features(veyra_audio_volume_bridge_tests PRIVATE cxx_std_20)
    target_compile_options(veyra_audio_volume_bridge_tests PRIVATE /utf-8)
    target_link_options(veyra_audio_volume_bridge_tests PRIVATE /STACK:8388608)
    target_link_libraries(veyra_audio_volume_bridge_tests PRIVATE veyra_qml_bridge Qt6::Test)
    add_executable(veyra_capture_query_bridge_tests tests/integration/CaptureQueryBridgeTests.cpp)
    target_compile_features(veyra_capture_query_bridge_tests PRIVATE cxx_std_20)
    target_compile_options(veyra_capture_query_bridge_tests PRIVATE /utf-8)
    target_link_options(veyra_capture_query_bridge_tests PRIVATE /STACK:8388608)
    target_include_directories(veyra_capture_query_bridge_tests PRIVATE ${FFMPEG_INCLUDE_DIRS} apps/veyra/ui)
    target_link_libraries(veyra_capture_query_bridge_tests PRIVATE veyra_qml_bridge)
    if(VEYRA_ENABLE_REMOTEPLAY)
      add_executable(veyra_ps5_form_bridge_tests tests/integration/Ps5FormBridgeTests.cpp)
      target_compile_features(veyra_ps5_form_bridge_tests PRIVATE cxx_std_20)
      target_compile_options(veyra_ps5_form_bridge_tests PRIVATE /utf-8)
      target_link_options(veyra_ps5_form_bridge_tests PRIVATE /STACK:8388608)
      target_include_directories(veyra_ps5_form_bridge_tests PRIVATE ${FFMPEG_INCLUDE_DIRS} apps/veyra/ui)
      target_link_libraries(veyra_ps5_form_bridge_tests PRIVATE veyra_qml_bridge)
    endif()
    add_executable(veyra_record_multipass_pref_tests tests/integration/RecordMultipassPreferenceTests.cpp)
    target_compile_features(veyra_record_multipass_pref_tests PRIVATE cxx_std_20)
    target_compile_options(veyra_record_multipass_pref_tests PRIVATE /utf-8)
    target_link_options(veyra_record_multipass_pref_tests PRIVATE /STACK:8388608)
    target_link_libraries(veyra_record_multipass_pref_tests PRIVATE veyra_qml_bridge Qt6::Test)
    add_executable(veyra_qml_rife_availability_tests tests/integration/QmlRifeAvailabilityTests.cpp)
    target_compile_features(veyra_qml_rife_availability_tests PRIVATE cxx_std_20)
    target_compile_options(veyra_qml_rife_availability_tests PRIVATE /utf-8)
    target_link_options(veyra_qml_rife_availability_tests PRIVATE /STACK:8388608)
    target_include_directories(veyra_qml_rife_availability_tests PRIVATE ${FFMPEG_INCLUDE_DIRS} apps/veyra/ui)
    target_link_libraries(veyra_qml_rife_availability_tests PRIVATE veyra_qml_bridge Qt6::Test)
    add_executable(veyra_nr_lab_playback_tests tests/integration/NrLabPlaybackTests.cpp)
    target_compile_features(veyra_nr_lab_playback_tests PRIVATE cxx_std_20)
    target_compile_options(veyra_nr_lab_playback_tests PRIVATE /utf-8)
    target_link_options(veyra_nr_lab_playback_tests PRIVATE /STACK:8388608)
    target_link_libraries(veyra_nr_lab_playback_tests PRIVATE veyra_qml_bridge)
    add_executable(veyra_update_checker_tests tests/unit/UpdateCheckerTests.cpp)
    set_target_properties(veyra_update_checker_tests PROPERTIES AUTOMOC ON)
    target_compile_options(veyra_update_checker_tests PRIVATE /utf-8)
    target_link_libraries(veyra_update_checker_tests PRIVATE veyra_update_checker Qt6::Test)
    add_executable(veyra_playlist_window_tests tests/qml/PlaylistWindowTests.cpp)
    target_compile_features(veyra_playlist_window_tests PRIVATE cxx_std_20)
    target_compile_options(veyra_playlist_window_tests PRIVATE /utf-8)
    target_include_directories(veyra_playlist_window_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_definitions(veyra_playlist_window_tests PRIVATE VEYRA_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
    target_link_libraries(veyra_playlist_window_tests PRIVATE veyra_qml_bridge Qt6::Test)
    # Enhancement hotkeys: bridge actions, persistence and the production shell.
    add_executable(veyra_enhancement_hotkey_tests tests/integration/EnhancementHotkeyTests.cpp)
    target_compile_features(veyra_enhancement_hotkey_tests PRIVATE cxx_std_20)
    target_compile_options(veyra_enhancement_hotkey_tests PRIVATE /utf-8)
    target_link_options(veyra_enhancement_hotkey_tests PRIVATE /STACK:8388608)
    target_include_directories(veyra_enhancement_hotkey_tests PRIVATE ${FFMPEG_INCLUDE_DIRS} apps/veyra/ui)
    target_compile_definitions(veyra_enhancement_hotkey_tests PRIVATE VEYRA_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
    target_link_libraries(veyra_enhancement_hotkey_tests PRIVATE veyra_qml_bridge Qt6::Test)
  endif()
  # Wrap rules of the enhancement hotkeys: header-only, no Qt.
  add_executable(veyra_hotkey_cycle_tests tests/unit/HotkeyCycleTests.cpp)
  target_compile_features(veyra_hotkey_cycle_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_hotkey_cycle_tests PRIVATE /utf-8)
  # VEYRA_DISPLAY_VERSION is the human-readable version the app reports; it is
  # the same value the resource file uses, so the UI cannot drift from it.
  target_compile_definitions(veyra_qml_bridge PRIVATE VEYRA_DISPLAY_VERSION="${VEYRA_DISPLAY_VERSION}")
  # libass (ISC) + FreeType/FriBidi/HarfBuzz, static, for full ASS/SSA effect
  # subtitles. Local prebuilt tree only (vcpkg x64-windows-static-md); never in
  # source Git. Without it ASS tracks fall back to the built-in styled renderer.
  set(VEYRA_LIBASS_ROOT "" CACHE PATH "libass static install prefix (include/ass/ass.h, lib/ass.lib)")
  if(VEYRA_LIBASS_ROOT AND EXISTS "${VEYRA_LIBASS_ROOT}/include/ass/ass.h")
    target_sources(veyra_qml_bridge PRIVATE apps/veyra/ui/AssSubtitleRenderer.cpp apps/veyra/ui/AssSubtitleRenderer.h)
    set_source_files_properties(apps/veyra/ui/AssSubtitleRenderer.cpp PROPERTIES COMPILE_OPTIONS /utf-8)
    target_include_directories(veyra_qml_bridge PRIVATE "${VEYRA_LIBASS_ROOT}/include")
    target_compile_definitions(veyra_qml_bridge PRIVATE VEYRA_HAS_LIBASS=1)
    foreach(lib ass harfbuzz fribidi freetype libpng16 zs bz2 brotlidec brotlicommon)
      target_link_libraries(veyra_qml_bridge PRIVATE "${VEYRA_LIBASS_ROOT}/lib/${lib}.lib")
    endforeach()
    target_link_libraries(veyra_qml_bridge PRIVATE gdi32 dwrite)
    message(STATUS "libass: ${VEYRA_LIBASS_ROOT}")
  else()
    message(STATUS "libass: not configured; ASS effects use the built-in styled renderer")
  endif()

  # The QML module is deployed as plain files next to the executable rather
  # than compiled into a resource: the qmldir-based module keeps the .qml
  # editable in a build tree, which matters while the interface is still being
  # worked on. A packaged release can switch to compiling them in.
  # WIN32: a GUI subsystem binary. Without it a console window follows the app
  # around, which is not what a player should look like. Diagnostics still reach
  # the log file through the logger.
  add_executable(veyra_qml_ui WIN32 apps/veyra-qml/main.cpp apps/veyra-qml/ProfileInstance.cpp apps/veyra-qml/GameSubSelfTest.cpp
    src/ui/QmlDataDirectory.cpp src/ui/QmlDiskCache.cpp)
  target_compile_definitions(veyra_qml_ui PRIVATE VEYRA_GAMESUB_SELFTEST_VERSION="${VEYRA_DISPLAY_VERSION}")
  add_dependencies(veyra_qml_ui veyra_virtualcam_components)
  # The diagnostics dialog runs it from the program folder.
  add_dependencies(veyra_qml_ui veyra_frame_analyzer)
  if(VEYRA_UPDATE_PUBLIC_KEY)
    add_dependencies(veyra_qml_ui veyra_portable_launcher veyra_update_worker)
  endif()
  if(VEYRA_UPDATE_TEST_PORT)
    target_compile_definitions(veyra_qml_ui PRIVATE VEYRA_PORTABLE_UPDATE_TEST=1)
  endif()
  if(VEYRA_ENABLE_LIBDOVI)
    add_custom_target(veyra_libdovi_runtime ALL
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${VEYRA_LIBDOVI_RUNTIME}" "$<TARGET_FILE_DIR:veyra_qml_ui>")
    add_dependencies(veyra_qml_ui veyra_libdovi_runtime)
  endif()
  # The QML copy is its own always-run step rather than a POST_BUILD of the link:
  # its two long E:/项目 paths on the link statement pushed that command past
  # CMake's response-file threshold, and link.exe reads response files in the
  # ANSI code page (the UTF-8 Qt library paths then fail to open).
  add_custom_target(veyra_qml_files ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/qml ${CMAKE_CURRENT_BINARY_DIR}/qml
    COMMENT "Copying QML")
  add_dependencies(veyra_qml_ui veyra_qml_files)
  # Interface translations (设置 → 界面语言): one catalog, compiled in so a package
  # cannot ship without it. scripts/i18n/ builds it from the source strings.
  qt_add_resources(veyra_qml_ui "veyra_i18n" PREFIX "/i18n" BASE "${CMAKE_CURRENT_SOURCE_DIR}/i18n" FILES i18n/catalog.json)
  set(VEYRA_VB_CABLE_PACKAGE "" CACHE FILEPATH "Original VB-Audio Pack46 ZIP to include for optional offline installation")
  if(VEYRA_VB_CABLE_PACKAGE)
    file(SHA256 "${VEYRA_VB_CABLE_PACKAGE}" veyra_vb_cable_sha256)
    if(NOT veyra_vb_cable_sha256 STREQUAL "bc44e8974191a5a2427d6c979e2dab08dbb09925f3f435dfa2f0ba3e45b6eb90")
      message(FATAL_ERROR "VEYRA_VB_CABLE_PACKAGE must be the original VB-Audio Pack46 ZIP")
    endif()
    set_source_files_properties("${VEYRA_VB_CABLE_PACKAGE}" PROPERTIES QT_RESOURCE_ALIAS "VBCABLE_Driver_Pack46.zip")
    qt_add_resources(veyra_qml_ui "veyra_optional_vb_cable" PREFIX "/optional-drivers"
      FILES "${VEYRA_VB_CABLE_PACKAGE}" OPTIONS -no-compress)
  endif()
  target_compile_features(veyra_qml_ui PRIVATE cxx_std_20)
  # Every thread without an explicit size (UI, engine, export worker) reserves the
  # image default. The 32-node EffectChain is 45 KB and the bridge, preset and
  # engine frames hold several (2026-10-18: bridge constructor 400 KB,
  # EngineController::run 385 KB), so 1 MB no longer leaves a safe margin.
  # Reserve only: pages are committed as they are touched.
  target_link_options(veyra_qml_ui PRIVATE /STACK:8388608)
  # Qt6::CorePrivate only for QUnifiedTimer's slow mode behind --slow-animations.
  target_link_libraries(veyra_qml_ui PRIVATE veyra_qml_bridge veyra_engine Qt6::CorePrivate dbghelp ole32)

  add_executable(veyra_qml_data_tests tests/unit/QmlDataDirectoryTests.cpp src/ui/QmlDataDirectory.cpp)
  add_executable(veyra_capture_capability_tests tests/unit/CaptureCapabilityTests.cpp)
  add_executable(veyra_dshow_format_discovery_tests tests/unit/DirectShowFormatDiscoveryTests.cpp)
  target_compile_features(veyra_dshow_format_discovery_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_dshow_format_discovery_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(veyra_dshow_format_discovery_tests PRIVATE /utf-8)
  target_include_directories(veyra_dshow_format_discovery_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_dshow_format_discovery_tests PRIVATE ole32 oleaut32 strmiids uuid)
  target_compile_features(veyra_capture_capability_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_capture_capability_tests PRIVATE /utf-8)
  target_include_directories(veyra_capture_capability_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(veyra_subtitle_cache_tests tests/integration/SubtitleCacheTests.cpp)
  target_compile_features(veyra_subtitle_cache_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_subtitle_cache_tests PRIVATE /utf-8)
  target_link_libraries(veyra_subtitle_cache_tests PRIVATE veyra_engine)
  target_compile_features(veyra_qml_data_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_qml_data_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  # The per-build QML disk cache folder (QmlDiskCache.h).
  add_executable(veyra_qml_cache_tests tests/unit/QmlDiskCacheTests.cpp src/ui/QmlDiskCache.cpp)
  target_compile_features(veyra_qml_cache_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_qml_cache_tests PRIVATE /utf-8)
  target_include_directories(veyra_qml_cache_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_qml_cache_tests PRIVATE Qt6::Core)

  add_executable(veyra_portable_cleanup_tests tests/unit/PortableCleanupTests.cpp src/ui/QmlDiskCache.cpp)
  target_compile_features(veyra_portable_cleanup_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_portable_cleanup_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_portable_cleanup_tests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_portable_cleanup_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_portable_cleanup_tests PRIVATE Qt6::Core bcrypt advapi32)

  # G0.6: Theme easing curves read back through QML against the design's CSS curves.
  # Loads qml/ from the source tree; runs offscreen with the Qt bin directory on PATH.
  add_executable(veyra_qml_easing_tests tests/qml/QmlEasingTests.cpp)
  target_compile_features(veyra_qml_easing_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_qml_easing_tests PRIVATE VEYRA_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
  target_link_libraries(veyra_qml_easing_tests PRIVATE Qt6::Gui Qt6::Qml Qt6::Quick)

  # G1.6: component smoke tests (Qt Quick Test), tests/qml/quick/tst_*.qml.
  find_package(Qt6 COMPONENTS QuickTest)
  if(TARGET Qt6::QuickTest)
    add_executable(veyra_qml_quick_tests tests/qml/QuickSmokeTests.cpp)
    set_target_properties(veyra_qml_quick_tests PROPERTIES AUTOMOC ON)
    target_compile_features(veyra_qml_quick_tests PRIVATE cxx_std_20)
    target_compile_definitions(veyra_qml_quick_tests PRIVATE
      VEYRA_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml"
      QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/qml/quick")
    target_link_libraries(veyra_qml_quick_tests PRIVATE Qt6::Qml Qt6::Quick Qt6::QuickTest)
    # testLanguage (QuickSmokeTests.cpp): real translations for text-fit checks.
    target_compile_options(veyra_qml_quick_tests PRIVATE /utf-8)
    target_link_libraries(veyra_qml_quick_tests PRIVATE veyra_ui_i18n)
    qt_add_resources(veyra_qml_quick_tests "veyra_i18n_quick_tests" PREFIX "/i18n" BASE "${CMAKE_CURRENT_SOURCE_DIR}/i18n" FILES i18n/catalog.json)
  endif()
endif()

# Qt + D3D12 host probe (S3.0): answers whether Qt can host the native video
# swapchain window without costing present latency. Diagnostic only.
if(VEYRA_BUILD_QT_PROBE AND Qt6_FOUND)
  add_executable(veyra_qt_probe tools/qt_probe/main.cpp)
  target_compile_features(veyra_qt_probe PRIVATE cxx_std_20)
  target_link_libraries(veyra_qt_probe PRIVATE veyra_engine Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2)
endif()

add_executable(veyra_sr_reconstruction_tests tests/integration/SrReconstructionTests.cpp)
  target_compile_features(veyra_sr_reconstruction_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_sr_reconstruction_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(veyra_sr_reconstruction_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(veyra_sr_reconstruction_tests PRIVATE veyra_engine)
  target_compile_features(veyra_depth_response_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_depth_response_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(veyra_depth_response_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(veyra_depth_response_tests PRIVATE veyra_engine)
  add_executable(veyra_bidirectional_flow_tests tests/integration/BidirectionalFlowTests.cpp)
  target_compile_features(veyra_bidirectional_flow_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_bidirectional_flow_tests PRIVATE veyra_pipeline veyra_nvof)
  # sub-pixel flow refinement (FlowSubpixel.hlsl).
  add_executable(veyra_flow_subpixel_tests tests/integration/FlowSubpixelTests.cpp)
  target_compile_features(veyra_flow_subpixel_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_flow_subpixel_tests PRIVATE veyra_pipeline)
  add_dependencies(veyra_flow_subpixel_tests veyra_shader_flow_subpixel veyra_shader_nr_motion_median)
  target_compile_features(veyra_motion_validation_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_motion_validation_tests PRIVATE veyra_pipeline)
  add_executable(veyra_repair_shader_tests tests/integration/RepairShaderTests.cpp)
  add_executable(veyra_nr_downsample_encode_gpu_tests tests/integration/NrDownsampleEncodeGpuTests.cpp)
  target_compile_features(veyra_nr_downsample_encode_gpu_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_nr_downsample_encode_gpu_tests PRIVATE veyra_pipeline)
  add_executable(veyra_nr_temporal_gpu_tests tests/integration/NrTemporalGpuTests.cpp)
  add_executable(veyra_nr_correction_gpu_tests tests/integration/NrCorrectionGpuTests.cpp)
  target_compile_features(veyra_nr_correction_gpu_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_correction_gpu_tests PRIVATE /utf-8)
  target_link_libraries(veyra_nr_correction_gpu_tests PRIVATE veyra_pipeline)
  # Stage-4 defect-audit assertions: GPU-free checks on the architecture-spoof
  # scope and the Ampere re-label policy (see docs/NR_FG_OPTIMIZATION_PLAN_2026-09-29.md).
  # Stage-6 anti-flicker tier assertions (GPU-free: enum narrowing, flat/list
  # agreement, validation, chain-node carry).
  add_executable(veyra_nr_antiflicker_tests tests/integration/NrAntiFlickerTests.cpp)
  target_compile_features(veyra_nr_antiflicker_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_nr_antiflicker_tests PRIVATE veyra_engine)
  # Stage-5 output-stabiliser acceptance (anti-flicker, default off).
  add_executable(veyra_nr_hold_gpu_tests tests/integration/NrHoldGpuTests.cpp)
  target_compile_features(veyra_nr_hold_gpu_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_nr_hold_gpu_tests PRIVATE veyra_pipeline)
  # NR inference reuse: frame selection, Auto controller and settings (GPU-free),
  # and the reuse pass on real D3D12 dispatches.
  add_executable(veyra_nr_reuse_tests tests/unit/NrReuseTests.cpp)
  target_compile_features(veyra_nr_reuse_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_nr_reuse_tests PRIVATE veyra_engine)
  add_executable(veyra_nr_reuse_gpu_tests tests/integration/NrReuseGpuTests.cpp)
  target_compile_features(veyra_nr_reuse_gpu_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_nr_reuse_gpu_tests PRIVATE veyra_pipeline)
  add_executable(veyra_nr_runtime_assertion_tests tests/integration/NrRuntimeAssertionTests.cpp)
  target_compile_features(veyra_nr_runtime_assertion_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_nr_runtime_assertion_tests PRIVATE veyra_pipeline)
  add_executable(veyra_nr_video_quality_probe tests/integration/NrVideoQualityProbe.cpp)
  target_compile_features(veyra_nr_video_quality_probe PRIVATE cxx_std_20)
  target_link_libraries(veyra_nr_video_quality_probe PRIVATE veyra_engine)
  # NR inference reuse against full inference on a real video (offline readbacks).
  add_executable(veyra_nr_reuse_quality_probe tests/integration/NrReuseQualityProbe.cpp)
  target_compile_features(veyra_nr_reuse_quality_probe PRIVATE cxx_std_20)
  target_link_libraries(veyra_nr_reuse_quality_probe PRIVATE veyra_engine)
  add_executable(veyra_nr_dynamic_size_experiment tests/perf/NrDynamicSizeExperiment.cpp)
  target_compile_features(veyra_nr_dynamic_size_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_dynamic_size_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_nr_dynamic_size_experiment PRIVATE veyra_ngx)

  add_executable(veyra_nr_model_preset_experiment tests/perf/NrModelPresetExperiment.cpp)
  add_executable(veyra_nr_model_weight_codec_tests EXCLUDE_FROM_ALL tests/integration/NrModelWeightCodecTests.cpp)
  target_compile_options(veyra_nr_model_weight_codec_tests PRIVATE /utf-8)
  target_link_libraries(veyra_nr_model_weight_codec_tests PRIVATE veyra_ngx)
  target_compile_features(veyra_nr_model_preset_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_model_preset_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_nr_model_preset_experiment PRIVATE veyra_ngx)
  add_executable(veyra_nr_concurrent_create_experiment tests/perf/NrConcurrentCreateExperiment.cpp)
  target_compile_features(veyra_nr_concurrent_create_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_concurrent_create_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_nr_concurrent_create_experiment PRIVATE veyra_ngx)
  add_executable(veyra_nr_rebuild_benchmark tests/perf/NrRebuildBenchmark.cpp)
  target_compile_features(veyra_nr_rebuild_benchmark PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_rebuild_benchmark PRIVATE /utf-8)
  target_link_libraries(veyra_nr_rebuild_benchmark PRIVATE veyra_engine)
  add_executable(veyra_nr_static_input_experiment tests/perf/NrStaticInputExperiment.cpp)
  target_compile_features(veyra_nr_static_input_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_static_input_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_nr_static_input_experiment PRIVATE veyra_engine bcrypt)
  add_executable(veyra_duplicate_gpu_experiment tests/perf/DuplicateGpuExperiment.cpp)
  target_compile_features(veyra_duplicate_gpu_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_duplicate_gpu_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_duplicate_gpu_experiment PRIVATE veyra_engine d3dcompiler)
  add_executable(veyra_nr_paused_residual_experiment tests/perf/NrPausedResidualExperiment.cpp)
  target_compile_features(veyra_nr_paused_residual_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_paused_residual_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_nr_paused_residual_experiment PRIVATE veyra_engine bcrypt)
  add_executable(veyra_paused_present_experiment tests/perf/PausedPresentExperiment.cpp)
  target_compile_features(veyra_paused_present_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_paused_present_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_paused_present_experiment PRIVATE veyra_engine)
  add_executable(veyra_nr_gpu_competition_load tests/perf/NrGpuCompetitionLoad.cpp)
  target_compile_features(veyra_nr_gpu_competition_load PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_gpu_competition_load PRIVATE /utf-8)
  target_link_libraries(veyra_nr_gpu_competition_load PRIVATE veyra_engine)
  add_executable(veyra_nr_recent_cache_experiment tests/perf/NrRecentCacheExperiment.cpp)
  add_executable(veyra_nr_prewarm_experiment tests/perf/NrPrewarmExperiment.cpp)
  target_compile_features(veyra_nr_prewarm_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_prewarm_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_nr_prewarm_experiment PRIVATE veyra_engine)
  add_executable(veyra_ngx_compute_queue_experiment tests/perf/NgxComputeQueueExperiment.cpp)
  target_compile_features(veyra_ngx_compute_queue_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_ngx_compute_queue_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_ngx_compute_queue_experiment PRIVATE veyra_engine)
  add_executable(veyra_nr_graph_queue_experiment tests/perf/NrGraphQueueExperiment.cpp)
  target_compile_features(veyra_nr_graph_queue_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_graph_queue_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_nr_graph_queue_experiment PRIVATE veyra_engine)
  add_executable(veyra_nr_mixed_resolution_experiment tests/perf/NrMixedResolutionExperiment.cpp)
  target_compile_features(veyra_nr_mixed_resolution_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_mixed_resolution_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_nr_mixed_resolution_experiment PRIVATE veyra_engine)
  add_executable(veyra_nr_auto_controller_tests tests/perf/AutoNrControllerTests.cpp)
  target_compile_features(veyra_nr_auto_controller_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_nr_auto_controller_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(veyra_nr_auto_pool_experiment tests/perf/NrAutoPoolExperiment.cpp)
  target_compile_features(veyra_nr_auto_pool_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_auto_pool_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_nr_auto_pool_experiment PRIVATE veyra_engine)
  add_executable(veyra_nr_letterbox_experiment tests/perf/NrLetterboxExperiment.cpp)
  target_compile_features(veyra_nr_letterbox_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_letterbox_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_nr_letterbox_experiment PRIVATE veyra_engine)
  add_executable(veyra_nr_queue_migration_experiment tests/perf/NrQueueMigrationExperiment.cpp)
  target_compile_features(veyra_nr_queue_migration_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_queue_migration_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_nr_queue_migration_experiment PRIVATE veyra_engine)
  add_executable(veyra_nr_export_pipeline_experiment tests/perf/NrExportPipelineExperiment.cpp)
  target_compile_features(veyra_nr_export_pipeline_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_export_pipeline_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_nr_export_pipeline_experiment PRIVATE veyra_engine)
  target_compile_features(veyra_nr_recent_cache_experiment PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_recent_cache_experiment PRIVATE /utf-8)
  target_link_libraries(veyra_nr_recent_cache_experiment PRIVATE veyra_engine bcrypt)
  add_executable(veyra_nr_core_cache_contract_tests tests/perf/NrCoreCacheContractTests.cpp)
  target_compile_features(veyra_nr_core_cache_contract_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_core_cache_contract_tests PRIVATE /utf-8)
  target_link_libraries(veyra_nr_core_cache_contract_tests PRIVATE veyra_engine)
  target_compile_features(veyra_nr_temporal_gpu_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_nr_temporal_gpu_tests PRIVATE veyra_pipeline)
  add_executable(veyra_gpu_timing_tests tests/integration/GpuTimingTests.cpp)
  target_compile_features(veyra_gpu_timing_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_gpu_timing_tests PRIVATE veyra_pipeline)
  target_compile_features(veyra_repair_shader_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_repair_shader_tests PRIVATE veyra_pipeline)
  target_include_directories(veyra_repair_fg_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_features(veyra_repair_fg_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_repair_fg_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(veyra_repair_fg_tests PRIVATE veyra_pipeline veyra_sinks veyra_nvof)

  # Headless quality-core runner (Playbook R3.3): the phase5 gate's quality
  add_library(veyra_engine STATIC src/engine/EngineController.cpp src/engine/EngineWatchdog.cpp src/engine/CaptureDriverWorker.cpp src/engine/PreviewGpuSession.cpp src/engine/CaptureGraphPreparation.cpp src/engine/EngineControllerImage.cpp src/engine/PosterFrame.cpp src/engine/EffectChain.cpp src/engine/PresetLibrary.cpp src/ui/PlayerUiFacade.cpp src/engine/TiledImageProcessor.cpp src/engine/PresetStore.cpp src/engine/VideoPresenter.cpp src/engine/DisplayStateService.cpp src/engine/VideoExportJob.cpp src/engine/ExportStreams.cpp src/engine/ExportQueue.cpp src/engine/ExportJobManager.cpp src/engine/Subtitles.cpp src/engine/FgCompatibilityProbe.cpp src/engine/LiveRecorder.cpp src/engine/LiveScreenshot.cpp src/engine/ReplayBuffer.cpp)
  target_sources(veyra_pipeline PRIVATE src/guidance/AmdOpticalFlow.cpp
    src/guidance/GpuDisOpticalFlow.cpp third_party/gpu-dis/src/gpu/native_strict_dis_provider.cpp)
  target_include_directories(veyra_pipeline PRIVATE third_party/gpu-dis/src/gpu)
  include(cmake/VeyraGpuDis.cmake)
  veyra_add_compute_shader(veyra_shader_gpu_dis_luma GpuDisLuma)
  veyra_add_compute_shader(veyra_shader_gpu_dis_validate GpuDisValidate)
  add_dependencies(veyra_pipeline veyra_shader_gpu_dis veyra_shader_gpu_dis_luma veyra_shader_gpu_dis_validate)
  if(EXISTS "${VEYRA_FIDELITYFX_ROOT}/bin/ffx_sdk/ffx_opticalflow_x64.lib")
    target_compile_definitions(veyra_pipeline PRIVATE VEYRA_HAS_AMD_OF=1)
    target_include_directories(veyra_pipeline PRIVATE "${VEYRA_FIDELITYFX_ROOT}/include")
    target_link_libraries(veyra_pipeline PRIVATE
      "${VEYRA_FIDELITYFX_ROOT}/bin/ffx_sdk/ffx_opticalflow_x64.lib"
      "${VEYRA_FIDELITYFX_ROOT}/bin/ffx_sdk/ffx_backend_dx12_x64.lib")
  endif()
  target_compile_features(veyra_engine PUBLIC cxx_std_20)
  target_sources(veyra_engine PRIVATE src/engine/NrLabRecipe.cpp)
  target_sources(veyra_engine PRIVATE src/engine/GpuOverlayPass.cpp)
  target_sources(veyra_engine PRIVATE src/engine/VirtualCamera.cpp src/virtualcam/CameraRegistration.cpp)
  target_link_libraries(veyra_engine PUBLIC veyra_virtualcam_transport advapi32)
  # On-screen text for live translation: OCR reading logic (portable, ported from
  # VI Translator, MIT) and the Windows OCR reader of the presented picture.
  target_sources(veyra_engine PRIVATE src/engine/ScreenText.cpp src/engine/ScreenTextCapture.cpp)
  target_link_libraries(veyra_engine PRIVATE windowsapp)
  add_dependencies(veyra_engine veyra_shader_virtual_camera_nv12)
  target_compile_options(veyra_engine PRIVATE /utf-8)
  target_compile_definitions(veyra_engine PUBLIC VEYRA_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}" VEYRA_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
  target_link_libraries(veyra_engine PUBLIC veyra_pipeline veyra_sources veyra_sinks veyra_ngx veyra_nvof)
  target_sources(veyra_engine PRIVATE src/engine/ConsoleAimReadback.cpp)
  add_executable(veyra_area_fg_probe tests/integration/AreaFgProbe.cpp)
  target_compile_features(veyra_area_fg_probe PRIVATE cxx_std_20)
  target_compile_options(veyra_area_fg_probe PRIVATE /utf-8)
  target_link_libraries(veyra_area_fg_probe PRIVATE veyra_engine)
  add_executable(veyra_vfg_export_probe tests/integration/VfgExportProbe.cpp)
  target_compile_features(veyra_vfg_export_probe PRIVATE cxx_std_20)
  target_compile_options(veyra_vfg_export_probe PRIVATE /utf-8)
  target_link_libraries(veyra_vfg_export_probe PRIVATE veyra_engine)
  add_executable(veyra_video_ai_export_probe tests/integration/VideoAiExportProbe.cpp)
  target_compile_features(veyra_video_ai_export_probe PRIVATE cxx_std_20)
  target_compile_options(veyra_video_ai_export_probe PRIVATE /utf-8)
  target_link_libraries(veyra_video_ai_export_probe PRIVATE veyra_engine)
  add_executable(veyra_preset_library_tests tests/unit/PresetLibraryTests.cpp src/engine/PresetLibrary.cpp src/engine/EffectChain.cpp)
target_link_options(veyra_preset_library_tests PRIVATE /STACK:33554432) # Preset apply recurses over 21 KB ChainConfiguration frames; the default 1 MB stack is too close to the edge.
add_executable(veyra_hdr_tuning_tests tests/unit/HdrOutputTuningTests.cpp src/engine/PresetLibrary.cpp src/engine/EffectChain.cpp)
target_compile_features(veyra_hdr_tuning_tests PRIVATE cxx_std_20)
target_include_directories(veyra_hdr_tuning_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
# veyra_base carries /utf-8 and NOMINMAX (PresetLibrary.cpp has Chinese literals and uses std::max).
target_link_libraries(veyra_hdr_tuning_tests PRIVATE veyra_base)
target_link_options(veyra_hdr_tuning_tests PRIVATE /STACK:33554432)
  target_compile_features(veyra_preset_library_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_preset_library_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_preset_library_tests PRIVATE veyra_base)
  add_executable(veyra_anr_settings_tests tests/unit/AnrSettingsTests.cpp src/engine/PresetLibrary.cpp src/engine/PresetStore.cpp src/engine/EffectChain.cpp)
  target_compile_features(veyra_anr_settings_tests PRIVATE cxx_std_20)
  target_link_libraries(veyra_anr_settings_tests PRIVATE veyra_base)
  target_compile_options(veyra_anr_settings_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_anr_settings_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  add_executable(veyra_vfg_settings_tests tests/unit/VfgSettingsTests.cpp src/engine/PresetLibrary.cpp src/engine/PresetStore.cpp src/engine/EffectChain.cpp)
  target_compile_features(veyra_vfg_settings_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_vfg_settings_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_vfg_settings_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_vfg_settings_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_vfg_settings_tests PRIVATE veyra_base)
  add_executable(veyra_video_ai_settings_tests tests/unit/VideoAiSettingsTests.cpp src/engine/PresetLibrary.cpp src/engine/PresetStore.cpp src/engine/EffectChain.cpp)
  target_compile_features(veyra_video_ai_settings_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_video_ai_settings_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_video_ai_settings_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_video_ai_settings_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_video_ai_settings_tests PRIVATE veyra_base)
  target_link_options(veyra_video_ai_settings_tests PRIVATE /STACK:33554432)
  add_executable(veyra_effect_availability_tests tests/unit/EffectAvailabilityTests.cpp)
  target_compile_features(veyra_effect_availability_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_effect_availability_tests PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
  target_include_directories(veyra_effect_availability_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)

  # FSR SR provider version parsing/match/ranking: header-only and pure std, so it
  # needs neither FFX nor the engine.
  add_executable(veyra_ffx_version_select_tests tests/unit/FfxVersionSelectTests.cpp)
  target_compile_features(veyra_ffx_version_select_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_ffx_version_select_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME veyra_ffx_version_select_tests COMMAND veyra_ffx_version_select_tests)

  add_executable(veyra_effect_chain_tests tests/unit/EffectChainTests.cpp src/engine/EffectChain.cpp)
  target_compile_features(veyra_effect_chain_tests PRIVATE cxx_std_20)
  target_include_directories(veyra_effect_chain_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_effect_chain_tests PRIVATE veyra_base)
  # Large independent settings/descriptor fixtures, like the preset contracts.
  target_link_options(veyra_effect_chain_tests PRIVATE /STACK:33554432)
  add_executable(veyra_nr_export_size_tests tests/integration/NrExportSizeTests.cpp)
  target_compile_features(veyra_nr_export_size_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_nr_export_size_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_nr_export_size_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_options(veyra_nr_export_size_tests PRIVATE /STACK:33554432)
  target_link_libraries(veyra_nr_export_size_tests PRIVATE veyra_engine)

  add_executable(veyra_repair_preset_tests tests/unit/RepairPresetTests.cpp src/engine/PresetStore.cpp)
  # CPU bake of the colour grade: no GPU, no engine link - the tables the ingest
  # shader reads are pure maths and must be verifiable without a device.
  add_executable(veyra_color_grade_tests tests/unit/ColorGradeTableTests.cpp)
  target_compile_features(veyra_color_grade_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_color_grade_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_color_grade_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_color_grade_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_color_grade_tests PRIVATE veyra_pipeline)
  # GPU contract for the v4 colour chain: identity when off/neutral, exposure,
  # curve, saturation and hue, all through a real graph and its ingest pass.
  add_executable(veyra_color_grade_gpu_tests tests/integration/ColorGradeGpuTests.cpp src/engine/EffectChain.cpp)
  target_compile_features(veyra_color_grade_gpu_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_color_grade_gpu_tests PRIVATE /utf-8 /WX-)
  target_compile_definitions(veyra_color_grade_gpu_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_color_grade_gpu_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(veyra_color_grade_gpu_tests PRIVATE veyra_pipeline veyra_sinks)
  # Byte-exact regression for the effect insertion slots (colour today, more
  # effects later): one frame per configuration through the real graph, printed
  # as SHA-256 so a build from before a change can be compared with one after it.
  add_executable(veyra_effect_slot_regression_tests tests/integration/EffectSlotRegressionTests.cpp)
  # GPU quality / HDR / temporal / slot / tiled / timing checks of the anti-aliasing effect (#53).
  add_executable(veyra_anti_alias_gpu_tests tests/integration/AntiAliasGpuTests.cpp)
  target_compile_features(veyra_anti_alias_gpu_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_anti_alias_gpu_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_anti_alias_gpu_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_anti_alias_gpu_tests PRIVATE veyra_engine)
  # Beauty node: face detector, passes and their tests.
  include(cmake/VeyraBeauty.cmake)
  target_compile_features(veyra_effect_slot_regression_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_effect_slot_regression_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_effect_slot_regression_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_effect_slot_regression_tests PRIVATE veyra_engine)
  # Adobe .cube parsing + the runtime LUT store (CPU only).
  add_executable(veyra_color_lut_tests tests/unit/ColorLutTests.cpp src/engine/ColorLut.cpp)
  target_compile_features(veyra_color_lut_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_color_lut_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_color_lut_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_color_lut_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_color_lut_tests PRIVATE veyra_base bcrypt)
  # Named colour looks + .vpcolor export/import (CPU only).
  add_executable(veyra_color_look_tests tests/unit/ColorLookTests.cpp src/engine/ColorLookStore.cpp)
  target_compile_features(veyra_color_look_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_color_look_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_color_look_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_color_look_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_color_look_tests PRIVATE veyra_base)
  target_compile_features(veyra_repair_preset_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_repair_preset_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_repair_preset_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_repair_preset_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(veyra_replay_buffer_tests tests/unit/ReplayBufferTests.cpp src/engine/ReplayBuffer.cpp src/sink/RecordingAudioTap.cpp)
  add_executable(veyra_virtualcam_gpu_tests tests/integration/VirtualCameraGpuTests.cpp)
  target_compile_features(veyra_virtualcam_gpu_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_virtualcam_gpu_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_virtualcam_gpu_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_virtualcam_gpu_tests PRIVATE veyra_engine)

  add_executable(veyra_record_overlay_gpu_tests tests/integration/RecordOverlayGpuTests.cpp)
  target_compile_features(veyra_record_overlay_gpu_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_record_overlay_gpu_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_record_overlay_gpu_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_include_directories(veyra_record_overlay_gpu_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_record_overlay_gpu_tests PRIVATE veyra_pipeline veyra_gfx)
  add_dependencies(veyra_record_overlay_gpu_tests veyra_shader_record_hud)
  target_compile_features(veyra_replay_buffer_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_replay_buffer_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_replay_buffer_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_replay_buffer_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(veyra_ui_contract_tests tests/unit/UiContractTests.cpp src/engine/PresetStore.cpp)
  target_compile_features(veyra_ui_contract_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_ui_contract_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_ui_contract_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(veyra_ui_contract_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_ui_contract_tests PRIVATE advapi32)
  add_executable(veyra_popup_selector_tests tests/integration/PopupSelectorTests.cpp)
  add_executable(veyra_subtitle_panel_tests tests/integration/SubtitlePanelTests.cpp)
  add_executable(veyra_subtitle_overlay_tests tests/integration/SubtitleOverlayTests.cpp)
  target_compile_features(veyra_subtitle_overlay_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_subtitle_overlay_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_subtitle_overlay_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(veyra_subtitle_overlay_tests PRIVATE veyra_engine gdiplus comctl32)
  target_compile_features(veyra_subtitle_panel_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_subtitle_panel_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_subtitle_panel_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(veyra_subtitle_panel_tests PRIVATE veyra_base comctl32)
  target_compile_features(veyra_popup_selector_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_popup_selector_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_popup_selector_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(veyra_popup_selector_tests PRIVATE veyra_base comctl32)
  add_dependencies(veyra_engine veyra_shader_adaptive_blit veyra_shader_adaptive_motion
    veyra_shader_hdr_video_sr veyra_shader_present_motion veyra_shader_present_blit veyra_shader_hdr_coverage veyra_shader_fullscreen_frame_stats veyra_shader_overlay_composite)
  add_dependencies(veyra_engine veyra_shader_console_aim_luma)
  add_executable(veyra_hdr_color_tests tests/integration/HdrColorTests.cpp)
  add_executable(veyra_hdr_output_tuning_gpu_tests tests/integration/HdrOutputTuningGpuTests.cpp)
  target_compile_features(veyra_hdr_output_tuning_gpu_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_hdr_output_tuning_gpu_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_hdr_output_tuning_gpu_tests PRIVATE veyra_engine)
  add_executable(veyra_cpu_yuv_upload_tests tests/integration/CpuYuvUploadTests.cpp)
  target_compile_features(veyra_cpu_yuv_upload_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_cpu_yuv_upload_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_cpu_yuv_upload_tests PRIVATE veyra_engine)
  add_executable(veyra_multichannel_tests tests/integration/MultichannelTests.cpp)
  target_compile_features(veyra_multichannel_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_multichannel_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_multichannel_tests PRIVATE veyra_engine)
  add_executable(veyra_hdr_enhancement_tests tests/integration/HdrEnhancementTests.cpp)
  add_executable(veyra_video_hdr_tests tests/integration/VideoHdrTests.cpp)
  target_compile_features(veyra_video_hdr_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_video_hdr_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_video_hdr_tests PRIVATE veyra_engine)
  target_compile_features(veyra_hdr_enhancement_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_hdr_enhancement_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_hdr_enhancement_tests PRIVATE veyra_engine)
  add_executable(veyra_source_fidelity_tests tests/integration/SourceFidelityTests.cpp)
  add_executable(veyra_file_safety_tests tests/integration/FileSafetyTests.cpp)
  target_compile_features(veyra_file_safety_tests PRIVATE cxx_std_20)
  target_compile_options(veyra_file_safety_tests PRIVATE /utf-8)
  target_compile_definitions(veyra_file_safety_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_file_safety_tests PRIVATE veyra_engine)
  target_compile_features(veyra_source_fidelity_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_source_fidelity_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_source_fidelity_tests PRIVATE veyra_engine)
  add_executable(veyra_hw_import_image_tests tests/integration/HardwareImportImageTests.cpp)
  target_compile_features(veyra_hw_import_image_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_hw_import_image_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_hw_import_image_tests PRIVATE veyra_engine)
  # Headless export harness: verifies the frame-timestamp policy (tail snap,
  # dropped-sample gap fill, hard refusal) without the GUI.
  add_executable(veyra_export_probe tools/export_probe/main.cpp)
  target_compile_features(veyra_export_probe PRIVATE cxx_std_20)
  target_compile_definitions(veyra_export_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_export_probe PRIVATE veyra_engine)
  target_compile_features(veyra_hdr_color_tests PRIVATE cxx_std_20)
  target_compile_definitions(veyra_hdr_color_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(veyra_hdr_color_tests PRIVATE veyra_engine)
  if(VEYRA_ENABLE_REMOTEPLAY)
    add_executable(veyra_ps5_hw_image_tests tests/integration/Ps5HardwareImageTests.cpp)
    add_executable(veyra_ps5_quality_tests tests/integration/Ps5SourceQualityTests.cpp)
    target_compile_features(veyra_ps5_quality_tests PRIVATE cxx_std_20)
    target_compile_definitions(veyra_ps5_quality_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(veyra_ps5_quality_tests PRIVATE veyra_engine)
    target_compile_features(veyra_ps5_hw_image_tests PRIVATE cxx_std_20)
    target_compile_definitions(veyra_ps5_hw_image_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(veyra_ps5_hw_image_tests PRIVATE veyra_engine)
    find_package(SDL3 3.4.14 EXACT CONFIG REQUIRED)
    add_executable(veyra_remoteplay_source_tests tests/remoteplay/SourceTests.cpp)
    target_compile_features(veyra_remoteplay_source_tests PRIVATE cxx_std_20)
    target_compile_options(veyra_remoteplay_source_tests PRIVATE /utf-8)
    target_compile_definitions(veyra_remoteplay_source_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_include_directories(veyra_remoteplay_source_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
    target_link_libraries(veyra_remoteplay_source_tests PRIVATE veyra_sources veyra_gfx ${FFMPEG_LIBRARIES})
    add_executable(veyra_remoteplay_boundary_tests tests/remoteplay/ProductBoundaryTests.cpp src/remoteplay/ControllerInput.cpp)
    target_compile_features(veyra_remoteplay_boundary_tests PRIVATE cxx_std_20)
    target_link_libraries(veyra_remoteplay_boundary_tests PRIVATE veyra_sources SDL3::SDL3)
    add_executable(veyra_remoteplay_trigger_filter_tests tests/remoteplay/TriggerFilterTests.cpp)
    target_compile_features(veyra_remoteplay_trigger_filter_tests PRIVATE cxx_std_20)
    target_include_directories(veyra_remoteplay_trigger_filter_tests PRIVATE include)
    add_executable(veyra_gamepad_button_map_tests tests/remoteplay/GamepadButtonMapTests.cpp)
    target_compile_features(veyra_gamepad_button_map_tests PRIVATE cxx_std_20)
    target_include_directories(veyra_gamepad_button_map_tests PRIVATE include)
    add_test(NAME veyra_gamepad_button_map_tests COMMAND veyra_gamepad_button_map_tests)
    add_executable(veyra_gyro_to_stick_tests tests/remoteplay/GyroToStickTests.cpp)
    target_compile_features(veyra_gyro_to_stick_tests PRIVATE cxx_std_20)
    target_include_directories(veyra_gyro_to_stick_tests PRIVATE include)
    add_test(NAME veyra_gyro_to_stick_tests COMMAND veyra_gyro_to_stick_tests)
    add_executable(veyra_remoteplay_profile_tests tests/remoteplay/ProfileStoreTests.cpp)
    target_compile_features(veyra_remoteplay_profile_tests PRIVATE cxx_std_20)
    target_compile_definitions(veyra_remoteplay_profile_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(veyra_remoteplay_profile_tests PRIVATE veyra_remoteplay_chiaki veyra_base)
  endif()
  if(TARGET veyra_qml_bridge AND (VEYRA_ENABLE_REMOTEPLAY OR VEYRA_ENABLE_XBOX))
    if(NOT TARGET SDL3::SDL3-static)
      find_package(SDL3 3.4.14 EXACT CONFIG REQUIRED)
    endif()
    # Keep the system library pragmas in QmlPlayerBridge_p.h so MSVC does
    # not put Unicode Qt paths in a response file.
    target_sources(veyra_qml_bridge PRIVATE src/remoteplay/ControllerInput.cpp)
    target_link_libraries(veyra_qml_bridge PUBLIC $<TARGET_LINKER_FILE:SDL3::SDL3-static>)
    target_link_libraries(veyra_qml_bridge PRIVATE SDL3::Headers)
    if(VEYRA_ENABLE_REMOTEPLAY)
      target_link_libraries(veyra_qml_bridge PUBLIC veyra_psn_service)
    endif()
  endif()

  # matrix executes through the shared product libraries only.
  add_executable(veyra_quality_probe
    tools/quality_probe/main.cpp
    tools/nr_harness/harness_util.cpp
  )
  veyra_apply_warnings(veyra_quality_probe)
  target_compile_options(veyra_quality_probe PRIVATE /WX-)
  target_compile_features(veyra_quality_probe PRIVATE cxx_std_20)
  target_compile_definitions(veyra_quality_probe PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    VEYRA_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
  target_include_directories(veyra_quality_probe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_quality_probe PRIVATE
    veyra_pipeline veyra_sources veyra_media veyra_ngx veyra_nvof veyra_sinks
    ${FFMPEG_LIBRARIES} psapi dxgi shell32)
  add_dependencies(veyra_quality_probe
    veyra_shader_yuv_to_rgb veyra_shader_parity_encode
    veyra_shader_parity_decode veyra_shader_scale_blit veyra_shader_smart_sr_reduce veyra_shader_smart_sr_probe_reduce veyra_shader_smart_sr_probe_residual
    veyra_shader_nv12_upload veyra_shader_nvof_densify)

  # UI migration guard: per-frame output hashes for fixed stage configurations.
  add_executable(veyra_chain_hash_probe tools/chain_hash_probe/main.cpp)
  target_compile_features(veyra_chain_hash_probe PRIVATE cxx_std_20)
  target_compile_options(veyra_chain_hash_probe PRIVATE /WX-)
  target_compile_definitions(veyra_chain_hash_probe PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(veyra_chain_hash_probe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(veyra_chain_hash_probe PRIVATE
    veyra_pipeline veyra_sources veyra_media veyra_ngx veyra_nvof veyra_sinks
    ${FFMPEG_LIBRARIES} dxgi shell32)
  add_dependencies(veyra_chain_hash_probe veyra_quality_probe)

  # Headless Remote Play probe: drives the product session stack with a saved
  # profile so codec/bitrate variants can be compared without the GUI.
  if(VEYRA_ENABLE_REMOTEPLAY)
    add_executable(veyra_remoteplay_probe tools/remoteplay_probe/main.cpp)
    target_compile_features(veyra_remoteplay_probe PRIVATE cxx_std_20)
    target_compile_options(veyra_remoteplay_probe PRIVATE /WX-)
    target_compile_definitions(veyra_remoteplay_probe PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_include_directories(veyra_remoteplay_probe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(veyra_remoteplay_probe PRIVATE veyra_sources veyra_gfx ${FFMPEG_LIBRARIES})
  endif()

  # Phase 6 realtime engine probe: decode -> SR -> NR -> NVOF -> DLSSG -> present.
  if(VEYRA_ENABLE_EXPERIMENTAL_DLSSNR AND EXISTS "${VEYRA_NVOF_SDK_ROOT}/NvOFInterface/nvOpticalFlowCommon.h")
    add_executable(veyra_player_probe
      tools/player_probe/main.cpp
      tools/nr_harness/harness_util.cpp
    )
    veyra_apply_warnings(veyra_player_probe)
    target_compile_options(veyra_player_probe PRIVATE /WX-)
    target_compile_features(veyra_player_probe PRIVATE cxx_std_20)
    target_compile_definitions(veyra_player_probe PRIVATE
      UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
      VEYRA_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
    target_link_libraries(veyra_player_probe PRIVATE
      veyra_media veyra_gfx veyra_ngx veyra_nvof veyra_parity veyra_sinks veyra_pipeline
      ${FFMPEG_LIBRARIES} psapi ole32 mmdevapi avrt)
    add_dependencies(veyra_player_probe
      veyra_shader_yuv_to_rgb veyra_shader_parity_encode
      veyra_shader_parity_decode veyra_shader_scale_blit veyra_shader_smart_sr_reduce veyra_shader_smart_sr_probe_reduce veyra_shader_smart_sr_probe_residual veyra_shader_nv12_upload
      veyra_shader_present_blit veyra_shader_nvof_densify)
  endif()
endif()

# Clip generator: links the openh264-enabled toolchain FFmpeg ONLY.
if(VEYRA_CLIP_TOOLS_ROOT AND EXISTS "${VEYRA_CLIP_TOOLS_ROOT}/include/libavcodec/avcodec.h")
  add_executable(veyra_clip_gen tools/clip_generator/main.cpp)
  veyra_apply_warnings(veyra_clip_gen)
  target_compile_options(veyra_clip_gen PRIVATE /WX-)
  target_compile_features(veyra_clip_gen PRIVATE cxx_std_20)
  target_compile_definitions(veyra_clip_gen PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(veyra_clip_gen PRIVATE "${VEYRA_CLIP_TOOLS_ROOT}/include")
  target_link_directories(veyra_clip_gen PRIVATE "${VEYRA_CLIP_TOOLS_ROOT}/lib")
  target_link_libraries(veyra_clip_gen PRIVATE
    veyra_base
    "${VEYRA_CLIP_TOOLS_ROOT}/lib/avcodec.lib"
    "${VEYRA_CLIP_TOOLS_ROOT}/lib/avformat.lib"
    "${VEYRA_CLIP_TOOLS_ROOT}/lib/avutil.lib")
endif()

# Layered child subtitle windows require a modern-Windows compatibility manifest.
if(TARGET veyra_qml_ui)
  set(VEYRA_RESOURCE_DESCRIPTION "Veyra Video Player")
  set(VEYRA_RESOURCE_INTERNAL_NAME "veyra_qml_ui")
  set(VEYRA_RESOURCE_FILENAME "veyra_qml_ui.exe")
  configure_file(apps/veyra/version.rc.in ${CMAKE_CURRENT_BINARY_DIR}/veyra-qml-version.rc @ONLY)
  target_sources(veyra_qml_ui PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/veyra-qml-version.rc)
  set(VEYRA_RESOURCE_DESCRIPTION "Veyra Launcher")
  set(VEYRA_RESOURCE_INTERNAL_NAME "Veyra")
  set(VEYRA_RESOURCE_FILENAME "Veyra.exe")
  configure_file(apps/veyra/version.rc.in ${CMAKE_CURRENT_BINARY_DIR}/veyra-portable-version.rc @ONLY)
  target_sources(veyra_portable_launcher PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/veyra-portable-version.rc)
  set(VEYRA_RESOURCE_DESCRIPTION "Veyra Update Worker")
  set(VEYRA_RESOURCE_INTERNAL_NAME "veyra_update_worker")
  set(VEYRA_RESOURCE_FILENAME "veyra_update_worker.exe")
  configure_file(apps/veyra/version.rc.in ${CMAKE_CURRENT_BINARY_DIR}/veyra-updater-version.rc @ONLY)
  target_sources(veyra_update_worker PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/veyra-updater-version.rc)
endif()
configure_file(apps/veyra/resource.h ${CMAKE_CURRENT_BINARY_DIR}/veyra-resource.h COPYONLY)
configure_file(assets/veyra.ico ${CMAKE_CURRENT_BINARY_DIR}/veyra.ico COPYONLY)
if(TARGET veyra_qml_ui)
  set_source_files_properties(
    ${CMAKE_CURRENT_BINARY_DIR}/veyra-qml-version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/veyra-portable-version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/veyra-updater-version.rc
    PROPERTIES
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/veyra.ico;${CMAKE_CURRENT_SOURCE_DIR}/apps/veyra/resource.h")
endif()
# P4-c: the QML front end hosts the same layered child subtitle window.
if(TARGET veyra_qml_ui)
  # Copied next to the link step and named relatively: a short link line keeps
  # link.exe off the (ANSI-decoded) response file.
  configure_file(apps/veyra/veyra.manifest ${CMAKE_CURRENT_BINARY_DIR}/veyra-qml.manifest COPYONLY)
  target_link_options(veyra_qml_ui PRIVATE "/MANIFESTUAC:NO" "/MANIFESTINPUT:veyra-qml.manifest")
  target_link_options(veyra_portable_launcher PRIVATE "/MANIFESTUAC:NO" "/MANIFESTINPUT:veyra-qml.manifest")
  target_link_options(veyra_update_worker PRIVATE "/MANIFESTUAC:NO" "/MANIFESTINPUT:veyra-qml.manifest")
endif()
# Integration tests that run EngineController need the product's 8 MiB stack:
# its run() frame alone is ~850 KiB (2.2.3), so with the 1 MiB default these
# processes overflow the stack at start-up (0xC00000FD) before testing anything.
foreach(engine_test veyra_audio_track_output_tests veyra_capture_latency_tests veyra_fg_admission_tests
        veyra_fg_settings_tests veyra_fg_sustained_tests veyra_file_safety_tests veyra_network_buffer_tests
        veyra_network_interlace_tests veyra_nr_runtime_switch_tests veyra_player_tracks_tests
        veyra_playlist_window_tests veyra_presentation_pacing_tests veyra_scheduling_chain_tests
        veyra_screen_capture_tests veyra_screenshot_combination_tests)
  if(TARGET ${engine_test})
    target_link_options(${engine_test} PRIVATE /STACK:8388608)
  endif()
endforeach()
