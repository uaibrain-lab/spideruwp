#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Makes the program from the player's own copy of the game. Run by montar.ps1 in an
# MSYS2 CLANG64 shell:  montar.sh <kit> <work> <default.xex> pc|xbox [cppwinrt folder]
set -euo pipefail
kit=$(cygpath -m "$1"); work=$(cygpath -m "$2"); xex=$(cygpath -m "$3"); target=$4; winrt=${5:-}
export PATH=/clang64/bin:$PATH
src=$kit/fonte
mkdir -p "$work"
step() { printf '\n== %s\n' "$1"; }

step "1/5 Ferramentas de recompilacao"
[ -d "$work/xenonrecomp" ] || cp -r "$kit/xenonrecomp" "$work/xenonrecomp"
cmake -S "$src/tools/xenon_config" -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ "-DCMAKE_CXX_FLAGS=-include cstdlib -include cstring -Wno-error" \
  -DWOS_XENONRECOMP_ROOT="$work/xenonrecomp" > "$work/montar.log" 2>&1
cmake --build "$work/build" --parallel >> "$work/montar.log" 2>&1

step "2/5 Convertendo o seu default.xex"
if [ ! -f "$work/game/.pronto" ]; then
  python "$src/scripts/recompile_pipeline.py" game --toolchain "$work" --xex "$xex" --work "$work/game" >> "$work/montar.log"
  python "$src/scripts/gen_import_stubs.py" "$work/game/ppc/ppc_recomp_shared.h" "$work/game/wos_import_stubs.cpp" \
    --implemented "$src"/tools/boot_probe/kernel_*.cpp >> "$work/montar.log"
  rm -rf "$work/game/ppc-local"
  python "$src/scripts/localise_registers.py" "$work/game/ppc" "$work/game/ppc-local" >> "$work/montar.log"
  touch "$work/game/.pronto"
fi

step "3/5 Preparando a compilacao"
exe=wos_play; [ "$target" = xbox ] && exe=wos_play_uwp
cmake -S "$src/tools/boot_probe" -B "$work/$target" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ "-DCMAKE_CXX_FLAGS=-include cstdlib -include cstring" \
  -DCMAKE_CXX_FLAGS_RELEASE=-O1 -DWOS_LTO=ON -DWOS_XENONRECOMP_ROOT="$work/xenonrecomp" \
  -DWOS_PPC_DIR="$work/game/ppc-local" -DWOS_IMPORT_STUBS="$work/game/wos_import_stubs.cpp" \
  -DWOS_TRANSLATOR_LIBRARY="$kit/lib/libwos_translator.a" -DWOS_XMA_LIBRARY="$kit/lib/libwos_xma.a" \
  "-DWOS_CPPWINRT_DIR=$winrt" >> "$work/montar.log" 2>&1

step "4/5 Compilando (a parte demorada)"
cmake --build "$work/$target" --target "$exe" --parallel
