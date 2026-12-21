#!/bin/sh
# Exports the shaders of a WCAP1 capture and compiles them for wcap_replay.
#   tools/render/compile_capture_shaders.sh capture.wcap out_dir xenos_hlsl dxc
# out_dir gets the microcode (*.bin), HLSL (*.hlsl), SPIR-V (*.spv) and DXIL
# (*.dxil). Everything in out_dir comes from the game: keep it private.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
cap=$1; out=$2; xenos_hlsl=$3; dxc=$4
python3 "$here/wcap.py" shaders "$cap" "$out"
inc="$out/include.hlsli"
echo '#include "wos_xenos_common.hlsli"' > "$inc"
fail=0
for bin in "$out"/vs_*.bin "$out"/ps_*.bin; do
  [ -e "$bin" ] || continue
  name=$(basename "$bin" .bin)
  kind=${name%%_*}
  id=$(echo "${name#*_}" | sed 's/^0*//'); id=${id:-0}
  if [ "$kind" = vs ]; then
    "$xenos_hlsl" --ucode vs "$bin" "$out/$name.hlsl" "$inc" 16 > /dev/null; profile=vs_6_0
  else
    interp=$(awk -v id="$id" 'NR > 1 && $2 == id { print $3; exit }' "$out/shaders.tsv")
    "$xenos_hlsl" --ucode ps "$bin" "$out/$name.hlsl" "$inc" "${interp:-16}" > /dev/null; profile=ps_6_0
  fi
  if ! "$dxc" -spirv -fspv-target-env=vulkan1.1 -T "$profile" -E main -HV 2021 -I "$here" \
         "$out/$name.hlsl" -Fo "$out/$name.spv" > "$out/$name.log" 2>&1 ||
     ! "$dxc" -T "$profile" -E main -HV 2021 -I "$here" "$out/$name.hlsl" -Fo "$out/$name.dxil" \
         >> "$out/$name.log" 2>&1; then
    echo "failed: $name (see $out/$name.log)"; fail=$((fail + 1))
  fi
done
"$dxc" -spirv -fspv-target-env=vulkan1.1 -T gs_6_0 -E main "$here/wos_rectlist_gs.hlsl" -Fo "$out/rectlist_gs.spv"
echo "shaders compiled, $fail failed"
