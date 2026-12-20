# Standalone build of wos_config_gen against a pinned, out-of-tree XenonRecomp
# checkout (see scripts/build_xenon_toolchain.sh). Never vendor the upstream
# tree into this repository.
#
#   cmake -S tools/xenon_config -B <build> -G Ninja \
#         -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
#         -DWOS_XENONRECOMP_ROOT=<path to XenonRecomp checkout>
cmake_minimum_required(VERSION 3.20)
project(wos_xenon_config LANGUAGES C CXX)

set(WOS_XENONRECOMP_ROOT "" CACHE PATH "Pinned XenonRecomp checkout")
if(NOT EXISTS "${WOS_XENONRECOMP_ROOT}/XenonUtils/image.h")
  message(FATAL_ERROR "Set WOS_XENONRECOMP_ROOT to a XenonRecomp checkout with submodules")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Builds XenonAnalyse, XenonRecomp and XenonUtils from the same pinned tree.
add_subdirectory("${WOS_XENONRECOMP_ROOT}" xenonrecomp)

add_executable(wos_config_gen wos_config_gen.cpp)
target_link_libraries(wos_config_gen PRIVATE XenonUtils)
if(NOT MSVC)
  target_compile_options(wos_config_gen PRIVATE -Wall -Wextra)
endif()
