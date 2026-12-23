#!/bin/sh
# SPDX-License-Identifier: MIT
# Builds libwos_translator.a (wos_translator.h) from a XenosRecomp checkout with
# the WOS patch applied (see build_xenos_hlsl.sh). In an MSYS2 CLANG64 shell.
#   build_translator.sh /path/to/XenosRecomp-checkout output.a
set -eu
here=$(cd "$(dirname "$0")" && pwd)
x=$1
out=$2
tmp=$(mktemp -d)
{ printf 'static const char kCommonText[] = R"WOSHLSL('; cat "$here/wos_xenos_common.hlsli"; printf ')WOSHLSL";\n'; } > "$tmp/wos_common_text.h"
# be, byteSwap: XenonUtils has its own.
flags="-std=c++20 -O2 -w -march=x86-64-v3 -DWOS_RECOMP -DFMT_HEADER_ONLY -DWOS_TRANSLATOR_LIBRARY -Dbe=wos_xr_be -DbyteSwap=wos_xr_byte_swap"
inc="-I$x/XenosRecomp -I$x/thirdparty/fmt/include"
clang++ $flags -include "$here/pch_min.h" $inc -c "$here/xenos_hlsl.cpp" -o "$tmp/a.o"
clang++ $flags -include "$here/pch_min.h" $inc -c "$x/XenosRecomp/shader_recompiler.cpp" -o "$tmp/b.o"
clang++ $flags -I"$tmp" -c "$here/wos_translator.cpp" -o "$tmp/c.o"
rm -f "$out"
llvm-ar rcs "$out" "$tmp/a.o" "$tmp/b.o" "$tmp/c.o"
rm -r "$tmp"
