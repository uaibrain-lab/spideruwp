#!/usr/bin/env bash
# Build the pinned XenonRecomp toolchain (XenonAnalyse, XenonRecomp) and this
# repository's wos_config_gen, OUTSIDE the repository.
#
#   scripts/build_xenon_toolchain.sh <work-dir>
#
# <work-dir>/xenonrecomp  pinned upstream checkout with submodules
# <work-dir>/build        XenonAnalyse, XenonRecomp, wos_config_gen
#
# Requires git, cmake >= 3.20, ninja and clang/clang++ 18+ (upstream needs
# Clang; GCC is not supported by XenonRecomp). Verified on Ubuntu 24.04 with
# clang 18.1.3 on 2026-12-20. Nothing downloaded here is committed to Git.
set -euo pipefail

if [[ $# -ne 1 ]]; then
  echo "usage: $0 <work-dir outside the repository>" >&2
  exit 2
fi

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
work="$(realpath -m "$1")"
case "$work/" in
  "$repo_root"/*) echo "ERROR: work dir must be outside the repository" >&2; exit 2 ;;
esac
mkdir -p "$work"
work="$(cd "$work" && pwd -P)"

# Pin: same upstream commit as the OldestBen/WOSRECOMP gitlink audited in
# docs/arquivo/OLDESTBEN_BUILD_AUDIT.md. Submodule commits are what that tree records.
XENONRECOMP_URL="https://github.com/hedge-dev/XenonRecomp"
XENONRECOMP_COMMIT="ddd128bcca99fe8bfbb99bea583c972351fa6ace"
declare -A SUBMODULES=(
  [thirdparty/fmt]=873670ba3f9e7bc77ec2c1c94b04f1f8bef77e9f
  [thirdparty/libmspack]=305907723a4e7ab2018e58040059ffb5e77db837
  [thirdparty/simde]=a532a12ca9bbdc5e6547eb602e6256b71a5377d4
  [thirdparty/tiny-AES-c]=23856752fbd139da0b8ca6e471a13d5bcc99a08d
  [thirdparty/tomlplusplus]=c4369ae1d8955cae20c4ab40b9813ef4b60e48be
  [thirdparty/xxHash]=2bf8313b934633b2a5b7e8fd239645b85e10c852
)

src="$work/xenonrecomp"
if [[ ! -d "$src/.git" ]]; then
  git init -q "$src"
  git -C "$src" remote add origin "$XENONRECOMP_URL"
fi
if [[ "$(git -C "$src" rev-parse -q --verify HEAD 2>/dev/null || true)" != "$XENONRECOMP_COMMIT" ]]; then
  git -C "$src" fetch -q --depth 1 origin "$XENONRECOMP_COMMIT"
  git -C "$src" checkout -q --detach FETCH_HEAD
fi
git -C "$src" submodule update --init --depth 1 >/dev/null

status=0
for path in "${!SUBMODULES[@]}"; do
  actual="$(git -C "$src/$path" rev-parse HEAD)"
  if [[ "$actual" != "${SUBMODULES[$path]}" ]]; then
    echo "ERROR: $path at $actual, expected ${SUBMODULES[$path]}" >&2
    status=1
  fi
done
[[ "$(git -C "$src" rev-parse HEAD)" == "$XENONRECOMP_COMMIT" ]] || status=1
if [[ $status -ne 0 ]]; then
  echo "ERROR: toolchain checkout does not match the pin" >&2
  exit 1
fi

cc="${CC:-clang}"
cxx="${CXX:-clang++}"
cmake -S "$repo_root/tools/xenon_config" -B "$work/build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER="$cc" -DCMAKE_CXX_COMPILER="$cxx" \
  -DWOS_XENONRECOMP_ROOT="$src" >/dev/null
cmake --build "$work/build" --parallel

for tool in xenonrecomp/XenonAnalyse/XenonAnalyse xenonrecomp/XenonRecomp/XenonRecomp wos_config_gen; do
  [[ -x "$work/build/$tool" ]] || { echo "ERROR: missing $tool" >&2; exit 1; }
done
echo "XENON_TOOLCHAIN_OK $work/build (XenonRecomp $XENONRECOMP_COMMIT)"
