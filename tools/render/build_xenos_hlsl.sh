#!/bin/sh
# Builds xenos_hlsl from a XenosRecomp checkout with the WOS patch applied.
#   tools/render/build_xenos_hlsl.sh /path/to/XenosRecomp-checkout out-binary
# XenosRecomp: https://github.com/hedge-dev/XenosRecomp (MIT), tested at
# 70a084c2392378818a4da4086e8e3420b4c3ea8d. Apply first:
#   git -C /path/to/XenosRecomp-checkout apply tools/render/xenosrecomp-wos.patch
set -eu
here=$(cd "$(dirname "$0")" && pwd)
x=$1
out=${2:-xenos_hlsl}
${CXX:-clang++} -std=c++20 -O2 -w -DWOS_RECOMP -DFMT_HEADER_ONLY -include "$here/pch_min.h" \
  -I"$x/XenosRecomp" -I"$x/thirdparty/fmt/include" \
  "$here/xenos_hlsl.cpp" "$x/XenosRecomp/shader_recompiler.cpp" -o "$out"
