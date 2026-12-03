cmake_minimum_required(VERSION 3.24)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(veyra_virtual_camera LANGUAGES C CXX RC)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type")
  set(VCAM_VERSION_MAJOR 2 CACHE STRING "Major version")
  set(VCAM_VERSION_MINOR 2 CACHE STRING "Minor version")
  set(VCAM_VERSION_PATCH 1 CACHE STRING "Patch version")
  set(VCAM_DISPLAY_VERSION "${VCAM_VERSION_MAJOR}.${VCAM_VERSION_MINOR}.${VCAM_VERSION_PATCH}" CACHE STRING "Display version")
else()
  set(VCAM_VERSION_MAJOR "${PROJECT_VERSION_MAJOR}")
  set(VCAM_VERSION_MINOR "${PROJECT_VERSION_MINOR}")
  set(VCAM_VERSION_PATCH "${PROJECT_VERSION_PATCH}")
  set(VCAM_DISPLAY_VERSION "${VEYRA_DISPLAY_VERSION}")
endif()
set(VCAM_VENDOR "${CMAKE_CURRENT_LIST_DIR}/../../third_party/obs_virtualcam")
set(VCAM_LIBDS "${VCAM_VENDOR}/libdshowcapture")
set(VCAM_IPC_SOURCES "${VCAM_VENDOR}/ipc/shared-memory-queue.c" "${VCAM_VENDOR}/ipc/tiny-nv12-scale.c")
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(VCAM_BITS 64)
else()
  set(VCAM_BITS 32)
endif()
set(VCAM_FILETYPE VFT_DLL)
set(VCAM_FILE_DESCRIPTION "Veyra Virtual Camera Module (${VCAM_BITS}-bit)")
set(VCAM_INTERNAL_NAME "veyra-virtualcam${VCAM_BITS}")
set(VCAM_ORIGINAL_FILENAME "veyra-virtualcam${VCAM_BITS}.dll")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/version.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/veyra-virtualcam${VCAM_BITS}-version.rc" @ONLY)
add_library(veyra_virtualcam_module MODULE
  ${VCAM_VENDOR}/module/virtualcam-module.cpp
  ${VCAM_VENDOR}/module/virtualcam-filter.cpp
  ${VCAM_VENDOR}/module/sleepto.c
  ${VCAM_LIBDS}/source/output-filter.cpp
  ${VCAM_LIBDS}/source/dshow-formats.cpp
  ${VCAM_LIBDS}/source/dshow-media-type.cpp
  ${VCAM_LIBDS}/source/log.cpp
  ${VCAM_LIBDS}/source/dshow-error.cpp
  ${VCAM_IPC_SOURCES}
  CameraRegistration.cpp CameraPlaceholder.cpp virtualcam.def
  "${CMAKE_CURRENT_BINARY_DIR}/veyra-virtualcam${VCAM_BITS}-version.rc")
target_include_directories(veyra_virtualcam_module PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${VCAM_VENDOR}" "${VCAM_VENDOR}/ipc" "${VCAM_LIBDS}")
target_compile_definitions(veyra_virtualcam_module PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_features(veyra_virtualcam_module PRIVATE cxx_std_20)
target_compile_options(veyra_virtualcam_module PRIVATE /utf-8 /W3 /WX-)
target_link_libraries(veyra_virtualcam_module PRIVATE strmiids ole32 oleaut32 winmm advapi32 setupapi cfgmgr32)
set_target_properties(veyra_virtualcam_module PROPERTIES OUTPUT_NAME "veyra-virtualcam${VCAM_BITS}" PREFIX ""
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/virtualcam" LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/virtualcam"
  RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/virtualcam" LIBRARY_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/virtualcam"
  MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  add_library(veyra_virtualcam_transport STATIC ${VCAM_IPC_SOURCES})
  target_include_directories(veyra_virtualcam_transport PUBLIC "${VCAM_VENDOR}/ipc")
  target_compile_definitions(veyra_virtualcam_transport PRIVATE UNICODE _UNICODE)
  # DirectShow loads each filter into the client application's process. The
  # setup tool runs natively and installs the Win32 and x64 client filters.
  function(veyra_add_camera_client arch platform bits)
    include(ExternalProject)
    ExternalProject_Add(veyra_virtualcam_${arch}
      SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}"
      BINARY_DIR "${CMAKE_BINARY_DIR}/virtualcam-${arch}"
      DOWNLOAD_COMMAND "" UPDATE_COMMAND ""
      BUILD_ALWAYS TRUE
      CMAKE_GENERATOR "Visual Studio 17 2022"
      CMAKE_GENERATOR_PLATFORM ${platform}
      CMAKE_ARGS
        -DCMAKE_BUILD_TYPE=Release
        "-DVCAM_VERSION_MAJOR=${VCAM_VERSION_MAJOR}"
        "-DVCAM_VERSION_MINOR=${VCAM_VERSION_MINOR}"
        "-DVCAM_VERSION_PATCH=${VCAM_VERSION_PATCH}"
        "-DVCAM_DISPLAY_VERSION=${VCAM_DISPLAY_VERSION}"
      BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --config Release --parallel 1 --target veyra_virtualcam_module
      INSTALL_COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/virtualcam"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        <BINARY_DIR>/virtualcam/veyra-virtualcam${bits}.dll "${CMAKE_BINARY_DIR}/virtualcam/veyra-virtualcam${bits}.dll")
  endfunction()
  set(VEYRA_VIRTUALCAM_CLIENT_DIR "" CACHE PATH "Optional directory of prebuilt Veyra DirectShow filters for other client architectures")
  set(camera64 "$<TARGET_FILE:veyra_virtualcam_module>")
  set(camera_clients veyra_virtualcam_module)
  set(external_bits 32)
  if(VEYRA_WINDOWS_ARM64)
    set_target_properties(veyra_virtualcam_module PROPERTIES EXCLUDE_FROM_ALL TRUE OUTPUT_NAME "veyra-virtualcam-arm64")
    set(camera64 "${CMAKE_BINARY_DIR}/virtualcam/veyra-virtualcam64.dll")
    set(camera_clients "")
    list(APPEND external_bits 64)
  endif()
  if(VEYRA_VIRTUALCAM_CLIENT_DIR)
    foreach(bits IN LISTS external_bits)
      list(APPEND client_sources "${VEYRA_VIRTUALCAM_CLIENT_DIR}/veyra-virtualcam${bits}.dll")
      list(APPEND staged_clients "${CMAKE_BINARY_DIR}/virtualcam/veyra-virtualcam${bits}.dll")
    endforeach()
    add_custom_command(OUTPUT ${staged_clients}
      COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${VEYRA_VIRTUALCAM_CLIENT_DIR}" "-DOUTPUT=${CMAKE_BINARY_DIR}/virtualcam"
        "-DBITS=${external_bits}" -P "${CMAKE_CURRENT_SOURCE_DIR}/StageCameraClients.cmake"
      DEPENDS ${client_sources} "${CMAKE_CURRENT_SOURCE_DIR}/StageCameraClients.cmake" VERBATIM)
    list(APPEND camera_clients ${staged_clients})
  else()
    veyra_add_camera_client(x86 Win32 32)
    list(APPEND camera_clients veyra_virtualcam_x86)
    if(VEYRA_WINDOWS_ARM64)
      veyra_add_camera_client(x64 x64 64)
      list(APPEND camera_clients veyra_virtualcam_x64)
    endif()
  endif()
  set(VCAM_HASH_HEADER "${CMAKE_CURRENT_BINARY_DIR}/CameraPayloadHashes.h")
  add_custom_command(OUTPUT "${VCAM_HASH_HEADER}"
    COMMAND "${CMAKE_COMMAND}" "-DVCAM64=${camera64}"
      "-DVCAM32=${CMAKE_BINARY_DIR}/virtualcam/veyra-virtualcam32.dll" "-DOUTPUT=${VCAM_HASH_HEADER}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/GeneratePayloadHashes.cmake"
    DEPENDS ${camera_clients} "${CMAKE_CURRENT_SOURCE_DIR}/GeneratePayloadHashes.cmake")
  set(VCAM_FILETYPE VFT_APP)
  set(VCAM_FILE_DESCRIPTION "Veyra Virtual Camera Setup")
  set(VCAM_INTERNAL_NAME "veyra-camera-setup")
  set(VCAM_ORIGINAL_FILENAME "veyra-camera-setup.exe")
  configure_file("${CMAKE_CURRENT_SOURCE_DIR}/version.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/veyra-camera-setup-version.rc" @ONLY)
  configure_file("${CMAKE_CURRENT_LIST_DIR}/../../apps/veyra/veyra.manifest" "${CMAKE_BINARY_DIR}/veyra-camera-setup.manifest" COPYONLY)
  add_executable(veyra_virtualcam_setup CameraSetup.cpp CameraRegistration.cpp "${VCAM_HASH_HEADER}"
    "${CMAKE_CURRENT_BINARY_DIR}/veyra-camera-setup-version.rc")
  target_include_directories(veyra_virtualcam_setup PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
  target_compile_features(veyra_virtualcam_setup PRIVATE cxx_std_20)
  target_compile_options(veyra_virtualcam_setup PRIVATE /utf-8)
  target_compile_definitions(veyra_virtualcam_setup PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(veyra_virtualcam_setup PRIVATE advapi32 bcrypt shell32 ole32 oleaut32 uuid user32 strmiids)
  target_link_options(veyra_virtualcam_setup PRIVATE "/MANIFESTUAC:NO" "/MANIFESTINPUT:veyra-camera-setup.manifest")
  set_target_properties(veyra_virtualcam_setup PROPERTIES OUTPUT_NAME "veyra-camera-setup"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/virtualcam" MSVC_RUNTIME_LIBRARY "MultiThreaded")
  add_custom_target(veyra_virtualcam_components DEPENDS veyra_virtualcam_setup)
endif()

foreach(kind probe transport_tests cadence)
  if(kind STREQUAL probe)
    set(VCAM_TEST_SOURCE "${CMAKE_CURRENT_LIST_DIR}/../../tools/virtual_camera_probe/main.cpp")
  elseif(kind STREQUAL cadence)
    # What a DirectShow consumer receives: arrival times and pictures (2026-11-17).
    set(VCAM_TEST_SOURCE "${CMAKE_CURRENT_LIST_DIR}/../../tools/virtual_camera_cadence/main.cpp")
  else()
    set(VCAM_TEST_SOURCE "${CMAKE_CURRENT_LIST_DIR}/../../tests/unit/VirtualCameraTransportTests.cpp")
  endif()
  add_executable(veyra_virtualcam_${kind} EXCLUDE_FROM_ALL ${VCAM_TEST_SOURCE} ${VCAM_IPC_SOURCES} CameraRegistration.cpp)
  target_include_directories(veyra_virtualcam_${kind} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${VCAM_VENDOR}/ipc" "${CMAKE_CURRENT_LIST_DIR}/../../include")
  target_compile_definitions(veyra_virtualcam_${kind} PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_features(veyra_virtualcam_${kind} PRIVATE cxx_std_20)
  target_compile_options(veyra_virtualcam_${kind} PRIVATE /utf-8 /W3 /WX-)
  target_link_libraries(veyra_virtualcam_${kind} PRIVATE strmiids ole32 oleaut32 advapi32)
  set_target_properties(veyra_virtualcam_${kind} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/virtualcam" RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/virtualcam"
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endforeach()
