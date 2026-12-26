#!/usr/bin/env bash
# Usage: bash vita/tools/build-wave109.sh [output-directory] [ARM-PC]
# Reuse an already configured build-wave1 tree. The PC belongs to the test
# workload only. The VPK accepts any aligned ARM address via hot.txt.
set -euo pipefail

root="$(cd "$(dirname "$0")/../.." && pwd)"
build="$root/build-wave1"
out="${1:-$build/Wave109}"
pc="${2:-700565C4}"
export VITASDK="${VITASDK:-/usr/local/vitasdk}"
export PATH="$VITASDK/bin:$PATH"

if [[ ! $pc =~ ^[[:xdigit:]]{7}[048cC]$ || $pc == 00000000 ]]; then
    echo "Expected eight hex digits for a nonzero, aligned ARM PC" >&2
    exit 2
fi
if [[ ! -f "$build/CMakeCache.txt" ]]; then
    echo "Configure build-wave1 first" >&2
    exit 1
fi
for tool in cmake vita-elf-create vita-make-fself vita-mksfoex vita-pack-vpk; do
    command -v "$tool" >/dev/null || { echo "Missing tool $tool" >&2; exit 1; }
done

mkdir -p "$out"
cmake --build "$build" --target eka_vita_core -j"${JOBS:-$(nproc)}" 2>&1 | tee "$build/wave109-build.log"
name=EKA2L1-Vita-Wave109.vpk
(
    cd "$build"
    vita-elf-create eka_vita_core.elf eka_vita_core.velf
    vita-make-fself -s eka_vita_core.velf eboot.bin
    vita-mksfoex -s TITLE_ID=LKEK00001 -d ATTRIBUTE2=12 "EKA2L1 Vita" param.sfo
    vita-pack-vpk -s param.sfo -b eboot.bin "$name"
    test -s "$name"
)
if [[ ! "$build/$name" -ef "$out/$name" ]]; then
    cp "$build/$name" "$out/$name"
fi
printf '%s\n' "$pc" > "$out/hot.txt"
printf 'VPK and hot.txt ready in %s\nCopy hot.txt to ux0:data/eka2l1/ before starting the emulator.\n' "$out"
