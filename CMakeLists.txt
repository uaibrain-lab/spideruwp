cmake_minimum_required(VERSION 3.16)
project(wos_runtime_smoke LANGUAGES CXX)

# Every target uses C++17 (MSVC defaults to C++14, which lacks string_view).
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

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

# Hardware GPU submission test: opt-in, no game content required.
option(WOS_BUILD_D3D12_EXECUTION_SMOKE "Build D3D12 GPU command submission smoke" OFF)
if(WOS_BUILD_D3D12_EXECUTION_SMOKE)
  if(NOT WIN32)
    message(FATAL_ERROR "D3D12 execution smoke requires Windows")
  endif()
  add_executable(wos_d3d12_execution_smoke runtime/d3d12_execution_smoke.cpp)
  target_compile_features(wos_d3d12_execution_smoke PRIVATE cxx_std_17)
  target_link_libraries(wos_d3d12_execution_smoke PRIVATE d3d12 dxgi)
endif()

# Direct3D 12 replay of WCAP1 frame captures (tools/render/wcap_replay_d3d12.cpp):
# the Xenos -> Direct3D 12 translation the Xbox host uses. No game content.
option(WOS_BUILD_REPLAY_D3D12 "Build the Direct3D 12 WCAP1 frame replay" OFF)
if(WOS_BUILD_REPLAY_D3D12)
  if(NOT WIN32)
    message(FATAL_ERROR "The Direct3D 12 replay requires Windows")
  endif()
  add_library(wos_d3d12_renderer STATIC tools/render/wos_d3d12_renderer.cpp)
  target_compile_features(wos_d3d12_renderer PUBLIC cxx_std_17)
  target_link_libraries(wos_d3d12_renderer PUBLIC d3d12 dxgi d3dcompiler)
  target_compile_definitions(wos_d3d12_renderer PUBLIC _CRT_SECURE_NO_WARNINGS)
  add_executable(wcap_replay_d3d12 tools/render/wcap_replay_d3d12.cpp)
  target_link_libraries(wcap_replay_d3d12 PRIVATE wos_d3d12_renderer)
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "WindowsStore")
    # The game window's drawing path without the game: a capture fed as the
    # GPU thread would (tools/host/wos_play_win32.cpp, WOS_PLAY_NO_GAME).
    add_executable(wos_play_test tools/host/wos_play_win32.cpp)
    target_compile_definitions(wos_play_test PRIVATE WOS_PLAY_NO_GAME)
    target_link_libraries(wos_play_test PRIVATE wos_d3d12_renderer xinput user32 gdi32)
  else()
    # The Xbox host (CoreWindow, C++/WinRT) without the game: compiled, not packaged.
    add_executable(wos_play_uwp_test WIN32 tools/host/wos_play_uwp.cpp tools/boot_probe/host_files.cpp)
    target_compile_definitions(wos_play_uwp_test PRIVATE WOS_PLAY_NO_GAME)
    target_link_libraries(wos_play_uwp_test PRIVATE wos_d3d12_renderer windowsapp)
  endif()
endif()

# Experimental Windows Store/UWP host. Requires Windows 10 SDK and MSVC C++/CX.
# Configure separately with -DCMAKE_SYSTEM_NAME=WindowsStore and x64.
# Does not package or execute the game.
option(WOS_BUILD_UWP_PROBE_HOST "Build experimental UWP CoreApplication D3D12 host" OFF)
if(WOS_BUILD_UWP_PROBE_HOST)
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "WindowsStore" OR NOT MSVC)
    message(FATAL_ERROR "UWP probe requires MSVC and CMAKE_SYSTEM_NAME=WindowsStore")
  endif()
  add_executable(wos_uwp_probe WIN32
    uwp/WosProbeApp.cpp runtime/d3d12_execution_smoke.cpp)
  target_sources(wos_uwp_probe PRIVATE src/uwp/files/windows_stage_compile.cpp)
  target_compile_features(wos_uwp_probe PRIVATE cxx_std_17)
  set_source_files_properties(uwp/WosProbeApp.cpp PROPERTIES COMPILE_OPTIONS "/ZW")
  target_compile_definitions(wos_uwp_probe PRIVATE WOS_D3D12_NO_DESKTOP_MAIN)
  target_link_libraries(wos_uwp_probe PRIVATE d3d12 dxgi windowsapp)
endif()


# Experimental *visible* UWP launcher. Builds separately from the headless probe.
# XAML controller-navigable UI, app-local file browser + persisted game location;
# "Play" remains disabled until a real game runtime exists.
option(WOS_BUILD_UWP_LAUNCHER "Build experimental UWP XAML game launcher" OFF)
if(WOS_BUILD_UWP_LAUNCHER)
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "WindowsStore" OR NOT MSVC)
    message(FATAL_ERROR "UWP launcher requires MSVC and CMAKE_SYSTEM_NAME=WindowsStore")
  endif()
  add_executable(wos_uwp_launcher WIN32
    uwp/WosLauncherApp.cpp runtime/d3d12_execution_smoke.cpp)
  target_sources(wos_uwp_launcher PRIVATE src/uwp/files/windows_stage_compile.cpp)
  target_include_directories(wos_uwp_launcher PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_compile_features(wos_uwp_launcher PRIVATE cxx_std_17)
  set_source_files_properties(uwp/WosLauncherApp.cpp PROPERTIES COMPILE_OPTIONS "/ZW")
  target_compile_definitions(wos_uwp_launcher PRIVATE WOS_D3D12_NO_DESKTOP_MAIN)
  target_link_libraries(wos_uwp_launcher PRIVATE d3d12 dxgi windowsapp)
  if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "WOS_BUILD_UWP_LAUNCHER requires WindowsStore x64")
  endif()
  find_package(Python3 COMPONENTS Interpreter REQUIRED)
  set(WOS_LAUNCHER_LAYOUT "${CMAKE_CURRENT_BINARY_DIR}/wos-uwp-launcher-layout")
  add_custom_command(TARGET wos_uwp_launcher POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${WOS_LAUNCHER_LAYOUT}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:wos_uwp_launcher>" "${WOS_LAUNCHER_LAYOUT}/wos_uwp_launcher.exe"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/uwp/LauncherAppxManifest.xml"
            "${WOS_LAUNCHER_LAYOUT}/AppxManifest.xml"
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_launcher_assets.py"
            "${WOS_LAUNCHER_LAYOUT}/Assets"
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/verify_launcher_layout.py"
            "${WOS_LAUNCHER_LAYOUT}"
    VERBATIM)
endif()

# Offline synthetic APPX allowlist test for the separate XAML launcher.
# No commercial payloads, Windows SDK, signing certificate or Xbox required.
if(BUILD_TESTING)
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME spideruwp_launcher_layout_synthetic
      COMMAND "${Python3_EXECUTABLE}" -m unittest discover
              -s "${CMAKE_CURRENT_SOURCE_DIR}/tests" -p "test_uwp_launcher_layout.py" -v)
  endif()
endif()

# Standalone portable LAN filename security regression (no UWP SDK needed).
if(BUILD_TESTING)
  add_executable(wos_guest_space_test tools/boot_probe/guest_memory_test.cpp tools/boot_probe/guest_memory.cpp)
  target_compile_features(wos_guest_space_test PRIVATE cxx_std_17)
  if(WIN32)
    target_link_libraries(wos_guest_space_test PRIVATE onecore)  # VirtualAlloc2, MapViewOfFile3
  endif()
  add_test(NAME wos_guest_space COMMAND wos_guest_space_test)
endif()

if(BUILD_TESTING)
  add_executable(wos_safe_filename_test uwp/files/safe_filename_test.cpp)
  target_include_directories(wos_safe_filename_test PRIVATE uwp/files)
  target_compile_features(wos_safe_filename_test PRIVATE cxx_std_17)
  add_test(NAME wos_safe_filename_test COMMAND wos_safe_filename_test)
endif()

# Portable resumable upload session state regression (no Xbox SDK or game assets).
if(BUILD_TESTING)
  add_executable(wos_upload_session_test uwp/files/upload_session_test.cpp)
  target_include_directories(wos_upload_session_test PRIVATE uwp/files)
  target_compile_features(wos_upload_session_test PRIVATE cxx_std_17)
  add_test(NAME wos_upload_session_test COMMAND wos_upload_session_test)
endif()

# Fail-closed Xbox 360 import dispatch primitive; no commercial game code.
if(BUILD_TESTING)
  add_executable(wos_import_resolver_test runtime/import_resolver_test.cpp)
  target_compile_features(wos_import_resolver_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_import_resolver_test PRIVATE /W4 /WX /UNDEBUG)
  else()
    target_compile_options(wos_import_resolver_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  endif()
  add_test(NAME wos_import_resolver COMMAND wos_import_resolver_test)
endif()


# Portable staging I/O prototype: NOT a secure UWP/LAN adapter.
if(BUILD_TESTING)
  add_executable(wos_staging_file_test uwp/files/staging_file_test.cpp)
  target_include_directories(wos_staging_file_test PRIVATE uwp/files)
  target_compile_features(wos_staging_file_test PRIVATE cxx_std_17)
  add_test(NAME wos_staging_file_test COMMAND wos_staging_file_test)
endif()

# Transport-independent LAN pairing gate; no HTTP listener or UWP dependency.
if(BUILD_TESTING)
  add_executable(wos_pairing_gate_test uwp/files/pairing_gate_test.cpp)
  target_compile_features(wos_pairing_gate_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_pairing_gate_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_pairing_gate_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_pairing_gate COMMAND wos_pairing_gate_test)
endif()

# Strict bounded HTTP upload header preflight; no socket listener or authentication.
if(BUILD_TESTING)
  add_executable(wos_http_upload_preflight_test uwp/files/http_upload_preflight_test.cpp)
  target_compile_features(wos_http_upload_preflight_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_http_upload_preflight_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_http_upload_preflight_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_http_upload_preflight COMMAND wos_http_upload_preflight_test)
endif()

# Portable fail-closed upload promotion evidence policy (not filesystem I/O).
if(BUILD_TESTING)
  add_executable(wos_upload_commit_gate_test src/uwp/files/upload_commit_gate_test.cpp)
  target_compile_features(wos_upload_commit_gate_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_upload_commit_gate_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_upload_commit_gate_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME spideruwp_upload_commit_gate COMMAND wos_upload_commit_gate_test)
endif()

# Streaming SHA-256 integrity primitive, portable C++17, no game content.
if(BUILD_TESTING)
  add_executable(wos_sha256_stream_test src/uwp/files/sha256_stream_test.cpp)
  target_compile_features(wos_sha256_stream_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_sha256_stream_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_sha256_stream_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_sha256_stream COMMAND wos_sha256_stream_test)
endif()

# Bounded SHA-256 verification of closed synthetic staging files; no UWP SDK.
if(BUILD_TESTING)
  add_executable(wos_verify_staged_file_test src/uwp/files/verify_staged_file_test.cpp)
  target_compile_features(wos_verify_staged_file_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_verify_staged_file_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_verify_staged_file_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_verify_staged_file_test COMMAND wos_verify_staged_file_test)
endif()

# Portable sequential upload offset policy; no UWP or network runtime implied.
if(BUILD_TESTING)
  add_executable(test_upload_offset_guard tests/upload_offset_guard_test.cpp)
  add_test(NAME upload_offset_guard COMMAND test_upload_offset_guard)
endif()

# Pure C++17 LAN path lexical gate (not filesystem containment).
if(BUILD_TESTING)
  add_executable(test_upload_path_guard tests/test_upload_path_guard.cpp)
  add_test(NAME upload_path_guard COMMAND test_upload_path_guard)
endif()


# Verify SHA-256 from a pre-opened stream, with real temp-file regression fixtures.
# Linux, Windows desktop and Debug/Release; no game content required.
if(BUILD_TESTING)
  add_executable(wos_verify_open_stage_test src/uwp/files/verify_open_stage_test.cpp)
  target_compile_features(wos_verify_open_stage_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_verify_open_stage_test PRIVATE /W4 /WX /UNDEBUG)
    # std::tmpfile is fine for this host-only test; MSVC flags it as C4996.
    target_compile_definitions(wos_verify_open_stage_test PRIVATE _CRT_SECURE_NO_WARNINGS)
  else()
    target_compile_options(wos_verify_open_stage_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  endif()
  add_test(NAME wos_verify_open_stage COMMAND wos_verify_open_stage_test)
endif()

# Windows SDK integration: real CreateFile2/ReadFile/FlushFileBuffers on a test temp path.
# Desktop only. UWP compatibility and Xbox behavior still require separate validation.
if(BUILD_TESTING AND WIN32 AND NOT CMAKE_SYSTEM_NAME STREQUAL "WindowsStore")
  add_executable(wos_windows_durable_stage_test src/uwp/files/windows_durable_stage_test.cpp)
  target_compile_features(wos_windows_durable_stage_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_windows_durable_stage_test PRIVATE /W4 /WX /UNDEBUG)
  else()
    target_compile_options(wos_windows_durable_stage_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  endif()
  add_test(NAME wos_windows_durable_stage COMMAND wos_windows_durable_stage_test)
endif()

# Standalone file manager action policy; lexical preflight only.
if(BUILD_TESTING)
  add_executable(wos_file_action_gate_test src/uwp/files/file_action_gate_test.cpp)
  target_compile_features(wos_file_action_gate_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_file_action_gate_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_file_action_gate_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_file_action_gate COMMAND wos_file_action_gate_test)
endif()


# Files agent: concurrent upload quota accounting, independent of networking.
if(BUILD_TESTING)
  add_executable(wos_upload_quota_test src/uwp/files/upload_quota_test.cpp)
  target_compile_features(wos_upload_quota_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_upload_quota_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_upload_quota_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_upload_quota_test COMMAND wos_upload_quota_test)
endif()

# Files: scoped quota reservation releases on cancellation/error/destruction.
if(BUILD_TESTING)
  add_executable(wos_upload_quota_lease_test src/uwp/files/upload_quota_lease_test.cpp)
  target_compile_features(wos_upload_quota_lease_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_upload_quota_lease_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_upload_quota_lease_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_upload_quota_lease_test COMMAND wos_upload_quota_lease_test)
endif()

# Files: thread-safe per-process reservation with move-only lifetime-safe leases.
if(BUILD_TESTING)
  find_package(Threads REQUIRED)
  add_executable(wos_concurrent_upload_budget_test src/uwp/files/concurrent_upload_budget_test.cpp)
  target_compile_features(wos_concurrent_upload_budget_test PRIVATE cxx_std_17)
  target_link_libraries(wos_concurrent_upload_budget_test PRIVATE Threads::Threads)
  if(MSVC)
    target_compile_options(wos_concurrent_upload_budget_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_concurrent_upload_budget_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_concurrent_upload_budget COMMAND wos_concurrent_upload_budget_test)
endif()

# Files: trusted-volume free-space policy (no disk reservation performed).
if(BUILD_TESTING)
  add_executable(wos_disk_budget_policy_test src/uwp/files/disk_budget_policy_test.cpp)
  target_compile_features(wos_disk_budget_policy_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_disk_budget_policy_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_disk_budget_policy_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_disk_budget_policy COMMAND wos_disk_budget_policy_test)
endif()

# Files: query actual free capacity on an explicitly authorized staging volume.
if(BUILD_TESTING)
  add_executable(wos_volume_budget_probe_test src/uwp/files/volume_budget_probe_test.cpp)
  target_compile_features(wos_volume_budget_probe_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_volume_budget_probe_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_volume_budget_probe_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_volume_budget_probe COMMAND wos_volume_budget_probe_test)
endif()

# Files: volume-aware in-process upload admission; not a physical disk reservation.
if(BUILD_TESTING)
  add_executable(wos_upload_admission_test src/uwp/files/upload_admission_test.cpp)
  target_compile_features(wos_upload_admission_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_upload_admission_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_upload_admission_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_upload_admission COMMAND wos_upload_admission_test)
endif()

# Files: quota decreases only for bytes confirmed durable by trusted storage.
if(BUILD_TESTING)
  add_executable(wos_upload_durable_progress_test src/uwp/files/upload_durable_progress_test.cpp)
  target_compile_features(wos_upload_durable_progress_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_upload_durable_progress_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_upload_durable_progress_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_upload_durable_progress COMMAND wos_upload_durable_progress_test)
endif()

# Files: portable durable-progress reservation regression (no game assets).
if(BUILD_TESTING)
  add_executable(wos_durable_upload_progress_test tests/durable_upload_progress_test.cpp)
  target_compile_features(wos_durable_upload_progress_test PRIVATE cxx_std_17)
  add_test(NAME wos_durable_upload_progress_test COMMAND wos_durable_upload_progress_test)
endif()


# Files: fail-closed recovery manifest/staging size reconciliation.
if(BUILD_TESTING)
  add_executable(wos_upload_recovery_policy tests/upload_recovery_policy_test.cpp)
  target_compile_features(wos_upload_recovery_policy PRIVATE cxx_std_17)
  add_test(NAME wos_upload_recovery_policy COMMAND wos_upload_recovery_policy)
endif()

# Files: transport-independent, single-use, bounded LAN pairing gate.
if(BUILD_TESTING)
  find_package(Threads REQUIRED)
  add_executable(wos_lan_pairing_gate tests/lan_pairing_gate_test.cpp)
  target_compile_features(wos_lan_pairing_gate PRIVATE cxx_std_17)
  target_link_libraries(wos_lan_pairing_gate PRIVATE Threads::Threads)
  if(MSVC)
    target_compile_options(wos_lan_pairing_gate PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_lan_pairing_gate PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_lan_pairing_gate COMMAND wos_lan_pairing_gate)
endif()

# Files: revocable in-memory LAN session authorization (no HTTP listener).
if(BUILD_TESTING)
  find_package(Threads REQUIRED)
  add_executable(wos_lan_session_gate tests/lan_session_gate_test.cpp)
  target_compile_features(wos_lan_session_gate PRIVATE cxx_std_17)
  target_link_libraries(wos_lan_session_gate PRIVATE Threads::Threads)
  if(MSVC)
    target_compile_options(wos_lan_session_gate PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_lan_session_gate PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_lan_session_gate COMMAND wos_lan_session_gate)
endif()

# Files: strict bearer-token encoding and Windows CNG system RNG (no HTTP listener).
if(BUILD_TESTING)
  find_package(Threads REQUIRED)
  add_executable(wos_lan_token_codec tests/lan_token_codec_test.cpp)
  target_compile_features(wos_lan_token_codec PRIVATE cxx_std_17)
  target_link_libraries(wos_lan_token_codec PRIVATE Threads::Threads)
  if(WIN32)
    target_link_libraries(wos_lan_token_codec PRIVATE bcrypt)
  endif()
  if(MSVC)
    target_compile_options(wos_lan_token_codec PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_lan_token_codec PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_lan_token_codec COMMAND wos_lan_token_codec)
endif()

# Frontend/files: bounded per-process in-flight transfer budget; no listener.
if(BUILD_TESTING)
  find_package(Threads REQUIRED)
  add_executable(wos_inflight_budget_test src/uwp/files/inflight_budget_test.cpp)
  target_compile_features(wos_inflight_budget_test PRIVATE cxx_std_17)
  target_link_libraries(wos_inflight_budget_test PRIVATE Threads::Threads)
  if(MSVC)
    target_compile_options(wos_inflight_budget_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_inflight_budget_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_inflight_budget COMMAND wos_inflight_budget_test)
endif()


# Files: synchronized in-process upload admission, independent of game runtime.
if(BUILD_TESTING)
  find_package(Threads REQUIRED)
  add_executable(wos_upload_reservations_test tests/upload_reservations_test.cpp)
  target_compile_features(wos_upload_reservations_test PRIVATE cxx_std_17)
  target_link_libraries(wos_upload_reservations_test PRIVATE Threads::Threads)
  add_test(NAME wos_upload_reservations COMMAND wos_upload_reservations_test)
endif()

# Files agent: portable crash-recovery decision policy; not a disk adapter.
if(BUILD_TESTING)
  add_executable(wos_recovery_plan_test src/uwp/files/recovery_plan_test.cpp)
  target_compile_features(wos_recovery_plan_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_recovery_plan_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_recovery_plan_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_recovery_plan COMMAND wos_recovery_plan_test)
endif()

# Files: strict HTTP Content-Range parser for bounded sequential resumable chunks.
if(BUILD_TESTING)
  add_executable(wos_content_range_test src/uwp/files/content_range_test.cpp)
  target_compile_features(wos_content_range_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_content_range_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_content_range_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_content_range COMMAND wos_content_range_test)
endif()

# Files: composed Content-Length + Content-Range admission (no network listener).
if(BUILD_TESTING)
  add_executable(wos_upload_chunk_gate_test src/uwp/files/upload_chunk_gate_test.cpp)
  target_compile_features(wos_upload_chunk_gate_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_upload_chunk_gate_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_upload_chunk_gate_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_upload_chunk_gate COMMAND wos_upload_chunk_gate_test)
endif()

# Files: bounded transport-independent upload chunk pump regression.
if(BUILD_TESTING)
  add_executable(wos_upload_chunk_pump_test src/uwp/files/upload_chunk_pump_test.cpp)
  target_compile_features(wos_upload_chunk_pump_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_upload_chunk_pump_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_upload_chunk_pump_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_upload_chunk_pump COMMAND wos_upload_chunk_pump_test)
endif()

# Files: chunk-level transactional rollback contract (no storage adapter yet).
if(BUILD_TESTING)
  add_executable(wos_upload_chunk_transaction_test src/uwp/files/upload_chunk_transaction_test.cpp)
  target_compile_features(wos_upload_chunk_transaction_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_upload_chunk_transaction_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_upload_chunk_transaction_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_upload_chunk_transaction COMMAND wos_upload_chunk_transaction_test)
endif()

# Files: Windows borrowed HANDLE durable append/truncate smoke; no path opening.
if(BUILD_TESTING AND WIN32)
  add_executable(wos_win_staging_handle_test src/uwp/files/win_staging_handle_test.cpp)
  target_compile_features(wos_win_staging_handle_test PRIVATE cxx_std_17)
  add_test(NAME wos_win_staging_handle COMMAND wos_win_staging_handle_test)
endif()

# Files: storage-backed transactional upload bridge regression (portable fake storage).
if(BUILD_TESTING)
  add_executable(wos_staging_transaction_bridge_test src/uwp/files/staging_transaction_bridge_test.cpp)
  target_compile_features(wos_staging_transaction_bridge_test PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_staging_transaction_bridge_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_staging_transaction_bridge_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_staging_transaction_bridge COMMAND wos_staging_transaction_bridge_test)
endif()

# Trusted quarantine marker must override matching manifest and file size.
if(BUILD_TESTING)
  add_executable(wos_upload_quarantine_regression src/uwp/files/upload_recovery_policy_test.cpp)
  target_compile_features(wos_upload_quarantine_regression PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_upload_quarantine_regression PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_upload_quarantine_regression PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_upload_quarantine_regression COMMAND wos_upload_quarantine_regression)
endif()

# Windows-only smoke for persistent fail-closed upload quarantine marker.
if(WIN32 AND BUILD_TESTING)
  add_executable(wos_windows_quarantine_marker_test tests/windows_quarantine_marker_test.cpp)
  target_compile_features(wos_windows_quarantine_marker_test PRIVATE cxx_std_17)
  add_test(NAME wos_windows_quarantine_marker COMMAND wos_windows_quarantine_marker_test)
endif()

# Files-only quarantine transaction regression (portable, no game assets).
if(BUILD_TESTING)
  add_executable(wos_quarantined_staging_write src/uwp/files/quarantined_staging_write_test.cpp)
  target_compile_features(wos_quarantined_staging_write PRIVATE cxx_std_17)
  if(MSVC)
    target_compile_options(wos_quarantined_staging_write PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_quarantined_staging_write PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_quarantined_staging_write COMMAND wos_quarantined_staging_write)
endif()

# Portable Windows device-name lexical regression (not a UWP build).
if(BUILD_TESTING)
  add_executable(test_win32_device_alias tests/win32_device_alias_test.cpp)
  target_include_directories(test_win32_device_alias PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/uwp/files")
  add_test(NAME win32_device_alias COMMAND test_win32_device_alias)
endif()

# XenonRecomp configuration helpers (portable, synthetic data only).
if(BUILD_TESTING)
  foreach(name IN ITEMS ppc_helper_scan xenon_toml)
    add_executable(wos_${name}_test tools/xenon_config/${name}_test.cpp)
    target_compile_features(wos_${name}_test PRIVATE cxx_std_17)
    if(MSVC)
      target_compile_options(wos_${name}_test PRIVATE /W4 /WX)
    else()
      target_compile_options(wos_${name}_test PRIVATE -Wall -Wextra -Werror)
    endif()
    add_test(NAME wos_${name} COMMAND wos_${name}_test)
  endforeach()
endif()

# Boot probe's PM4 interpreter (portable, synthetic packets only).
if(BUILD_TESTING)
  add_executable(wos_pm4_test tools/boot_probe/pm4_test.cpp)
  if(MSVC)
    target_compile_options(wos_pm4_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_pm4_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_pm4 COMMAND wos_pm4_test)
  add_executable(wos_wcap_test tools/boot_probe/wcap_test.cpp)
  if(MSVC)
    target_compile_options(wos_wcap_test PRIVATE /W4 /WX)
  else()
    target_compile_options(wos_wcap_test PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME wos_wcap COMMAND wos_wcap_test)
endif()

# Optional end-to-end proof of the recompilation toolchain on synthetic code.
# Point it at the work dir of scripts/build_xenon_toolchain.sh.
set(WOS_XENON_TOOLCHAIN_DIR "" CACHE PATH "Work dir of build_xenon_toolchain.sh")
if(BUILD_TESTING AND WOS_XENON_TOOLCHAIN_DIR)
  find_package(Python3 COMPONENTS Interpreter REQUIRED)
  add_test(NAME wos_synthetic_recomp_e2e
           COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/recompile_pipeline.py
                   synthetic --toolchain ${WOS_XENON_TOOLCHAIN_DIR})
  set_tests_properties(wos_synthetic_recomp_e2e PROPERTIES PASS_REGULAR_EXPRESSION "PIPELINE_OK")
endif()
