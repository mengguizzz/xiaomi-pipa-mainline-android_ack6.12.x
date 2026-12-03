#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
out=${OUT_DIR:-"$root/out-pipa"}
llvm=${LLVM:-/usr/lib/llvm-20/bin/}
jobs=${JOBS:-8}
case "$out" in /*) ;; *) out="$root/$out" ;; esac
if [[ ! -f "$out/.config" ]]; then
    make -C "$root" O="$out" ARCH=arm64 LLVM="$llvm" pipa_defconfig
fi
make -C "$root" O="$out" ARCH=arm64 LLVM="$llvm" -j"$jobs" Image qcom/sm8250-xiaomi-pipa.dtb
if [[ ${1:-} == --camera ]]; then
    camera=${CAMERA_SOURCE_DIR:?Set CAMERA_SOURCE_DIR to the external driver archive camera directory}
    make -C "$root" O="$out" ARCH=arm64 LLVM="$llvm" -j"$jobs" \
        M="$camera" CAMERA_KERNEL_ROOT="$camera" \
        KERNEL_ROOT="$root" CONFIG_ARCH_KONA=y CONFIG_SPECTRA_CAMERA=m modules
fi
