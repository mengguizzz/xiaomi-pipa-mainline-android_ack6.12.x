# Build the pipa checkpoint

## Recorded baseline

- Android ACK kernel version6.12.119, `pipa_defconfig`.
- Build202 used Ubuntu Clang/LLD20.1.8, LLVM path convention
  `/usr/lib/llvm-20/bin/`, native Linux/WSL2 ext4 source and output directories.
- The source sets generic build identity `kleaf@build-host`. The pinned
  `CONFIG_LOCALVERSION` retains the tested Android release string; it is
  not the hash of the exported GitHub commit.
- KernelSU source is included in `drivers/kernelsu`, pinned v3.3.1/version32680.
  Original notices and its separate license are preserved.
- No git submodules or binary module downloads are required for the kernel.
  External camera source lives in the separate driver archive below.

Install the usual kernel prerequisites (make, a C toolchain, LLVM/Clang/LLD,
bc, bison, flex, pkg-config, OpenSSL/ELF development headers and other
dependencies requested by the enabled configuration). Match Clang and
libclang if Rust/bindgen is used. An existing local libclang21/Clang20
mismatch warning did not prevent build202, but is not a recommended setup.

## Kernel

```sh
make O=out-pipa ARCH=arm64 LLVM=/usr/lib/llvm-20/bin/ pipa_defconfig
make O=out-pipa ARCH=arm64 LLVM=/usr/lib/llvm-20/bin/ -j8 Image qcom/sm8250-xiaomi-pipa.dtb
```

`scripts/pipa/build-checkpoint.sh` wraps these commands. It uses the existing
output config if present, supporting incremental builds; for the initial
config verification use a fresh output directory. `OUT_DIR` and `JOBS`
can override defaults. This checkpoint's regenerated config matched
`docs/pipa/build202.config` byte-for-byte before publishing.

After a build, expect `out-pipa/arch/arm64/boot/Image` and
`out-pipa/arch/arm64/boot/dts/qcom/sm8250-xiaomi-pipa.dtb`.
Boot image packing, vendor layout, module deployment and device partition
pairing are separate tasks. Rebuilding does not promise a byte-identical
Image: build number/timestamp, toolchain and environment affect it.

## External camera module

The runtime camera driver is a separate module. Its complete tracked source,
43-commit history and two latest fixes are archived in
https://github.com/mengguizzz/xiaomi-pipa-external-drivers-ack6.12.x under
`camera/`. Build after building/preparing the same kernel output. Substitute
the actual external archive checkout path below:

```sh
make O=out-pipa ARCH=arm64 LLVM=/usr/lib/llvm-20/bin/ -j8 \
  M="/path/to/external-drivers/camera" CAMERA_KERNEL_ROOT="/path/to/external-drivers/camera" \
  KERNEL_ROOT="$PWD" CONFIG_ARCH_KONA=y CONFIG_SPECTRA_CAMERA=m modules
```

Do not reuse a camera.ko from another config/ABI without checking vermagic
and symbol CRCs. Camera HAL, proprietary firmware and the adapted vendor
image are not distributed here. This is a source archive, not a declaration
that a new clean build has passed all hardware validation.
