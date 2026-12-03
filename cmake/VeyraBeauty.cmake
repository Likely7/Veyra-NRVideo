# Beauty node (face restore + skin smoothing + Face ID targeting + liquify): face detector, GPU passes, tests.
# Included from the FFmpeg-gated block of CMakeLists.txt, after veyra_pipeline /
# veyra_sinks / veyra_engine exist.
#
# Sources: YuNet (OpenCV Zoo 47534e27, MIT) and the MediaPipe face landmark model
# (v0.8.9, Apache-2.0) - both load from files at run time and never enter the tree -,
# SkinSoft (yasunari01/obs-filters fd5690f,
# GPL-2.0-or-later) and GPUPixel (pixpark/gpupixel ef552bf, Apache-2.0). Details
# per file: THIRD_PARTY_NOTICES.md.
target_sources(veyra_pipeline PRIVATE
  src/beauty/OnnxLite.cpp
  src/beauty/TfliteLite.cpp
  src/beauty/YuNetGpu.cpp
  src/beauty/FaceMeshGpu.cpp
  src/beauty/FaceTracker.cpp
  src/beauty/BeautyFaceIdStore.cpp
  src/beauty/OrtDmlShared.cpp
  src/beauty/FaceIdMatcher.cpp
  src/beauty/FaceSwapPass.cpp
  src/pipeline/BeautyPass.cpp)
target_link_libraries(veyra_pipeline PRIVATE ole32 windowscodecs)
if(EXISTS "${VEYRA_ORT_DML_ROOT}/ort/build/native/include/dml_provider_factory.h" AND EXISTS "${VEYRA_ORT_DML_ROOT}/dml/include/DirectML.h")
  target_include_directories(veyra_pipeline PRIVATE
    "${VEYRA_ORT_DML_ROOT}/ort/build/native/include"
    "${VEYRA_ORT_DML_ROOT}/dml/include")
  target_compile_definitions(veyra_pipeline PRIVATE VEYRA_HAS_FACE_ID_DML=1)
endif()
foreach(kernel Prep Stem Pointwise Depthwise Pool UpAdd Decode)
  string(TOLOWER "${kernel}" lower)
  veyra_add_compute_shader(veyra_shader_beauty_yunet_${lower} BeautyYuNet${kernel})
  add_dependencies(veyra_pipeline veyra_shader_beauty_yunet_${lower})
endforeach()
# Face mesh: crop, network layers, outlines.
foreach(kernel Crop Conv Depthwise Pointwise Decode)
  string(TOLOWER "${kernel}" lower)
  veyra_add_compute_shader(veyra_shader_beauty_mesh_${lower} BeautyMesh${kernel})
  add_dependencies(veyra_pipeline veyra_shader_beauty_mesh_${lower})
endforeach()
# Face ID crop shader.
veyra_add_compute_shader(veyra_shader_beauty_faceid_crop BeautyFaceIdCrop)
add_dependencies(veyra_pipeline veyra_shader_beauty_faceid_crop)
# Real-time Face Swap shaders (crop, local YCbCr Reinhard stats, feather blend).
foreach(kernel SwapCrop SwapStats SwapBlend)
  string(TOLOWER "${kernel}" lower)
  veyra_add_compute_shader(veyra_shader_beauty_${lower} Beauty${kernel})
  add_dependencies(veyra_pipeline veyra_shader_beauty_${lower})
endforeach()
# Face tracking and the node passes (region, liquify, statistics, blur, apply).
foreach(stage Track Roi Liquify Stats Blur Apply)
  string(TOLOWER "${stage}" lower)
  veyra_add_compute_shader(veyra_shader_beauty_${lower} Beauty${stage})
  add_dependencies(veyra_pipeline veyra_shader_beauty_${lower})
endforeach()

# Detector against OpenCV's reference outputs (scripts/beauty/yunet-reference.py).
add_executable(veyra_beauty_detector_tests tests/integration/BeautyDetectorTests.cpp)
target_compile_features(veyra_beauty_detector_tests PRIVATE cxx_std_20)
target_compile_options(veyra_beauty_detector_tests PRIVATE /utf-8)
target_compile_definitions(veyra_beauty_detector_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(veyra_beauty_detector_tests PRIVATE veyra_pipeline veyra_sinks)

# The beauty node in the real graph: restore / smoothing / HDR / tracking / timing.
add_executable(veyra_beauty_gpu_tests tests/integration/BeautyGpuTests.cpp)
target_compile_features(veyra_beauty_gpu_tests PRIVATE cxx_std_20)
target_compile_options(veyra_beauty_gpu_tests PRIVATE /utf-8)
target_compile_definitions(veyra_beauty_gpu_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(veyra_beauty_gpu_tests PRIVATE veyra_engine)

# Face ID targeting, GPU liquify (skull-top hairline lock), and perceptual makeup tests.
add_executable(veyra_beauty_patch_tests tests/integration/BeautyPatchTests.cpp)
veyra_apply_warnings(veyra_beauty_patch_tests)
target_compile_features(veyra_beauty_patch_tests PRIVATE cxx_std_20)
target_compile_options(veyra_beauty_patch_tests PRIVATE /utf-8)
target_compile_definitions(veyra_beauty_patch_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_link_libraries(veyra_beauty_patch_tests PRIVATE veyra_engine)
