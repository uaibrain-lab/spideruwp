# Private boot probe. Builds the operator's generated C++ (never committed)
# with logging import stubs and links XenonUtils to load the XEX.
#
#   python scripts/gen_import_stubs.py <work>/ppc/ppc_recomp_shared.h <work>/wos_import_stubs.cpp \
#       --implemented tools/boot_probe/kernel_min.cpp
#   cmake -S tools/boot_probe -B <work>/probe-build -G Ninja \
#         -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
#         -DWOS_XENONRECOMP_ROOT=<toolchain>/xenonrecomp -DWOS_PPC_DIR=<work>/ppc \
#         -DWOS_IMPORT_STUBS=<work>/wos_import_stubs.cpp
cmake_minimum_required(VERSION 3.20)
project(wos_boot_probe LANGUAGES C CXX)

set(WOS_XENONRECOMP_ROOT "" CACHE PATH "Pinned XenonRecomp checkout")
set(WOS_PPC_DIR "" CACHE PATH "Private XenonRecomp output folder")
set(WOS_IMPORT_STUBS "" CACHE FILEPATH "Generated import stub file")
foreach(var WOS_XENONRECOMP_ROOT WOS_PPC_DIR WOS_IMPORT_STUBS)
  if(NOT EXISTS "${${var}}")
    message(FATAL_ERROR "${var} is required")
  endif()
endforeach()
get_filename_component(_repo "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
foreach(path "${WOS_PPC_DIR}" "${WOS_IMPORT_STUBS}")
  get_filename_component(_abs "${path}" ABSOLUTE)
  string(FIND "${_abs}/" "${_repo}/" _inside)
  if(_inside EQUAL 0)
    message(FATAL_ERROR "Generated game code must stay outside the repository: ${_abs}")
  endif()
endforeach()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_subdirectory("${WOS_XENONRECOMP_ROOT}" xenonrecomp EXCLUDE_FROM_ALL)

file(GLOB WOS_PPC_SOURCES "${WOS_PPC_DIR}/ppc_recomp.*.cpp")
add_library(wos_ppc STATIC ${WOS_PPC_SOURCES} "${WOS_PPC_DIR}/ppc_func_mapping.cpp")
target_include_directories(wos_ppc PUBLIC "${WOS_PPC_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}"
                           "${WOS_XENONRECOMP_ROOT}/thirdparty/simde")
# Optimised for the console's processor (Zen 2) whatever the build type says;
# x86-64-v3 keeps other computers working.
set(WOS_OPTIMIZE "-O2" CACHE STRING "Optimisation of the recompiled game and of the host around it")
# Inlining across the 300 generated files.
option(WOS_LTO "Link-time optimisation (ThinLTO; needs lld)" OFF)
if(WOS_LTO)
  target_compile_options(wos_ppc PUBLIC -flto=thin)
  target_link_options(wos_ppc PUBLIC -flto=thin -fuse-ld=lld ${WOS_OPTIMIZE})
endif()
# Profile-guided build: "generate" makes a program that writes how often each
# piece of code runs (LLVM_PROFILE_FILE), a .profdata file made from that by
# llvm-profdata is used. Profiles come from the game: keep them out of Git.
set(WOS_PROFILE "" CACHE STRING "Empty, generate, or the path of a .profdata file")
if(WOS_PROFILE STREQUAL "generate")
  target_compile_options(wos_ppc PUBLIC -fprofile-generate -mllvm -disable-vp)
  target_link_options(wos_ppc PUBLIC -fprofile-generate)
elseif(WOS_PROFILE)
  target_compile_options(wos_ppc PUBLIC "-fprofile-use=${WOS_PROFILE}" -Wno-profile-instr-unprofiled
                         -Wno-profile-instr-out-of-date -Wno-backend-plugin)
endif()
target_compile_options(wos_ppc PUBLIC ${WOS_OPTIMIZE} -mtune=znver2 -march=x86-64-v3 -Wno-unused-label -Wno-unused-variable)
# Route XenonRecomp's MMIO loads/stores to the probe's GPU register model.
target_compile_options(wos_ppc PRIVATE -include "${CMAKE_CURRENT_SOURCE_DIR}/wos_mmio.h")

add_executable(wos_boot_probe boot_probe_main.cpp kernel_min.cpp kernel_variables.cpp reservation.cpp guest_memory.cpp game_waits.cpp kernel_objects.cpp kernel_files.cpp kernel_gpu.cpp kernel_audio.cpp kernel_xma.cpp host_files.cpp kernel_xam.cpp kernel_content.cpp shader_dump.cpp pm4_runner.cpp wos_heap_watch.cpp
               "${WOS_IMPORT_STUBS}")
find_package(Threads REQUIRED)
target_link_libraries(wos_boot_probe PRIVATE wos_ppc XenonUtils Threads::Threads ${CMAKE_DL_LIBS})
# Export symbols so the fault handler can name the recompiled function.
set_target_properties(wos_boot_probe PROPERTIES ENABLE_EXPORTS ON)

# The XMA decoder (tools/audio/build_xma_codec.sh). Without it the game is mute.
set(WOS_XMA_LIBRARY "" CACHE FILEPATH "libwos_xma.a from tools/audio/build_xma_codec.sh")

# wos_play: the game in a window on Windows (tools/host/wos_play_win32.cpp),
# or in the Xbox/UWP app's CoreWindow (tools/host/wos_play_uwp.cpp) when
# configured with CMAKE_SYSTEM_NAME=WindowsStore: the probe's code plus the
# Direct3D 12 renderer. A console program that opens a window, so the probe's
# reports stay on the console (UWP: LocalState/wos_play_log.txt).
set(WOS_PLAY_SOURCES boot_probe_main.cpp kernel_min.cpp kernel_variables.cpp reservation.cpp guest_memory.cpp game_waits.cpp kernel_objects.cpp
    kernel_files.cpp kernel_gpu.cpp kernel_audio.cpp kernel_xma.cpp host_files.cpp kernel_xam.cpp kernel_content.cpp shader_dump.cpp pm4_runner.cpp wos_heap_watch.cpp
    ../render/wos_d3d12_renderer.cpp "${WOS_IMPORT_STUBS}")
if(CMAKE_SYSTEM_NAME STREQUAL "WindowsStore")
  add_executable(wos_play_uwp WIN32 ${WOS_PLAY_SOURCES} ../host/wos_play_uwp.cpp)
  target_compile_definitions(wos_play_uwp PRIVATE WOS_PROBE_NO_MAIN _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(wos_play_uwp PRIVATE wos_ppc XenonUtils Threads::Threads d3d12 dxgi d3dcompiler windowsapp)
elseif(WIN32)
  add_executable(wos_play ${WOS_PLAY_SOURCES} ../host/wos_play_win32.cpp)
  target_compile_definitions(wos_play PRIVATE WOS_PROBE_NO_MAIN _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(wos_play PRIVATE wos_ppc XenonUtils Threads::Threads d3d12 dxgi d3dcompiler xinput user32 gdi32 shell32 ole32 uuid)
  if(MINGW)  # one file, that starts without the compiler's own DLLs beside it
    target_link_options(wos_play PRIVATE -static)
  endif()
  # The Xbox/UWP app without Visual Studio: the same clang (MSYS2 clang64) and
  # the same recompiled library, C++/WinRT headers from the Windows SDK.
  # tools/host/package_uwp.ps1 makes the app folder from it.
  set(WOS_CPPWINRT_DIR "" CACHE PATH "Windows SDK Include/<version>/cppwinrt, to build wos_play_uwp with mingw clang")
  if(MINGW AND WOS_CPPWINRT_DIR)
    add_executable(wos_play_uwp WIN32 ${WOS_PLAY_SOURCES} ../host/wos_play_uwp.cpp)
    target_compile_definitions(wos_play_uwp PRIVATE WOS_PROBE_NO_MAIN _CRT_SECURE_NO_WARNINGS NOMINMAX
      WINAPI_FAMILY=WINAPI_FAMILY_APP)
    target_include_directories(wos_play_uwp SYSTEM PRIVATE "${WOS_CPPWINRT_DIR}")
    target_link_options(wos_play_uwp PRIVATE -municode -static)
    target_link_libraries(wos_play_uwp PRIVATE wos_ppc XenonUtils Threads::Threads d3d12 dxgi windowsapp)
  endif()
endif()
# Translates new shaders while the game runs (tools/render/build_translator.sh);
# needs dxcompiler.dll beside the program. Without it they wait for wos_live.py.
set(WOS_TRANSLATOR_LIBRARY "" CACHE FILEPATH "libwos_translator.a from tools/render/build_translator.sh")
foreach(host wos_play wos_play_uwp)
  if(TARGET ${host} AND WOS_TRANSLATOR_LIBRARY)
    target_compile_definitions(${host} PRIVATE WOS_TRANSLATOR)
    target_link_libraries(${host} PRIVATE "${WOS_TRANSLATOR_LIBRARY}")
  endif()
endforeach()
foreach(host wos_boot_probe wos_play wos_play_uwp)
  if(TARGET ${host} AND WOS_PROFILE STREQUAL "generate")
    target_sources(${host} PRIVATE profile_write.cpp)
  endif()
  if(TARGET ${host} AND WOS_XMA_LIBRARY)
    target_compile_definitions(${host} PRIVATE WOS_XMA)
    target_link_libraries(${host} PRIVATE "${WOS_XMA_LIBRARY}")
  endif()
  if(TARGET ${host} AND WIN32)
    target_link_libraries(${host} PRIVATE xaudio2_9 ole32 bcrypt)
  endif()
endforeach()
