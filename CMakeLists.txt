cmake_minimum_required(VERSION 3.16)
project(wos_runtime_smoke LANGUAGES CXX)

# Host-only tests for portable runtime primitives. Not a Web of Shadows build.
include(CTest)
if(BUILD_TESTING)
  foreach(name IN ITEMS guest_memory recomp_dispatch)
    add_executable(wos_${name}_test runtime/${name}_test.cpp)
    target_compile_features(wos_${name}_test PRIVATE cxx_std_17)
    if(MSVC)
      target_compile_options(wos_${name}_test PRIVATE /W4 /WX /UNDEBUG)
    else()
      target_compile_options(wos_${name}_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    endif()
    add_test(NAME wos_${name} COMMAND wos_${name}_test)
  endforeach()
endif()

# Explicit opt-in: requires Windows SDK and a Windows hardware runtime.
# Building the probe does not establish UWP/AppContainer compatibility.
option(WOS_BUILD_D3D12_PROBE "Build Windows D3D12 ROV capability probe" OFF)
if(WOS_BUILD_D3D12_PROBE)
  if(NOT WIN32)
    message(FATAL_ERROR "D3D12 probe requires Windows")
  endif()
  add_executable(wos_d3d12_rov_probe runtime/d3d12_rov_probe.cpp)
  target_compile_features(wos_d3d12_rov_probe PRIVATE cxx_std_17)
  target_link_libraries(wos_d3d12_rov_probe PRIVATE d3d12 dxgi)
endif()
