#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Makes the two kits of a release (Git Bash or MSYS2). Only what is named here goes in,
# and the last step refuses anything made from the game.
#   fazer_kit.sh <version> <xenonrecomp checkout> <libs folder> <licences folder> <out>
# libs: libwos_translator.a libwos_xma.a rectlist_gs.dxil dxcompiler.dll
set -euo pipefail
version=$1; xenon=$2; libs=$3; licences=$4; out=$5
repo=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$out"
for target in pc xbox; do
  name=SpiderUWP-$version-kit-$target; k=$out/$name
  [ ! -e "$k" ] || { echo "$k is there already" >&2; exit 1; }
  mkdir -p "$k/fonte" "$k/xenonrecomp" "$k/lib"
  git -C "$repo" archive HEAD tools scripts uwp | tar -x -C "$k/fonte"
  git -C "$xenon" archive HEAD | tar -x -C "$k/xenonrecomp"
  git -C "$xenon" submodule --quiet foreach 'echo $sm_path' | tr -d '\r' | while read -r m; do
    git -C "$xenon/$m" archive HEAD | tar -x -C "$k/xenonrecomp/$m"
  done
  rm -rf "$k/xenonrecomp/XenonTests" "$k"/xenonrecomp/thirdparty/simde/test "$k"/xenonrecomp/thirdparty/tomlplusplus/docs
  for f in libwos_translator.a libwos_xma.a rectlist_gs.dxil; do cp "$libs/$f" "$k/lib/"; done
  [ $target = xbox ] || cp "$libs/dxcompiler.dll" "$k/lib/"
  cp -r "$licences" "$k/licencas"
  cp "$repo/tools/kit/montar.ps1" "$k/"
  sed 's/\r*$/\r/' "$repo/tools/kit/MONTAR.bat" > "$k/MONTAR.bat"
  echo $target > "$k/alvo.txt"
  if [ $target = xbox ]; then n="Xbox Series em modo desenvolvedor"; x="- SDK do Windows 10/11.\n- Xbox Series em modo desenvolvedor, e a pasta do jogo em um pendrive.\n"; else n="Windows"; x=""; fi
  sed "s/@ALVO@/$n/; s/@XBOX@/$x/; s/\r*$/\r/" "$repo/tools/kit/LEIA-ME.txt" > "$k/LEIA-ME.txt"
  python "$repo/tools/kit/confere_kit.py" "$k"
done
