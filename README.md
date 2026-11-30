# RevenX Kernel for xaga (MT6895)

RevenX is an independent kernel project for the Xiaomi Redmi Note 11T Pro / POCO X4 GT (`xaga`, MediaTek MT6895 / Dimensity 8100), focused on Linux 6.12, r54 graphics, Vulkan 1.3, and practical Infinity X/AOSP compatibility.

## Current source

- Kernel version: **6.12.119** (Android 16 common LTS update)
- Branch: **`17.0-6.12`**
- Base import: `7212e60f413f`
- RGB888 AFBC legacy-pitch correction: `4bf51f0c4bd7`
- Kernel and module build: **316 modules**, with 169 vendor_boot files and 147 vendor_dlkm files; normal boot loads 161 first-stage modules and recovery loads 168
- Variant: **VNL (vanilla, non-rooted)**

The RevenX base uses KuruKurunel 6.12.38 as a reference. RevenX is a separate project with its own builder, package identity, AOSP compatibility work, and validation process.

See [AOSP_COMPATIBILITY.md](AOSP_COMPATIBILITY.md) for the native xaga init/GPUEB/camera profile, the legacy Infinity X HWC adapter, completed local checks, and remaining runtime work. See [UPSTREAM.md](UPSTREAM.md) for exact 6.12.119 Android/Linux LTS provenance and update policy.

## RevenX goals

- Boot and operate correctly on **Infinity X/AOSP**, not only on the reference vendor configuration.
- Preserve the **r54 UK 1.38** Mali userspace ABI and **Vulkan 1.3** support.
- Retain the guarded **RGB888 AFBC legacy pitch** correction without changing mapper capabilities or unrelated formats.
- Keep vanilla and future rooted variants separate.
- Add BakaSU with in-kernel `gki-android16-6.12` SUSFS, LXC, and NoMount only after the vanilla AOSP path is validated.
- Do not reintroduce MGLRU.

## Build and package

Use the dedicated builder and AnyKernel3 repositories:

- <https://github.com/ENGRahsepar/revenx-builder>
- <https://github.com/ENGRahsepar/RevenX-AnyKernel3>

```bash
./build.sh check
./build.sh all
```

The builder uses `JOBS=8`, AOSP Clang, and the isolated `kernel-build-tools` libelf headers/libraries. It creates `out/RevenX-6.12.119-VNL-AnyKernel3.zip` and records its SHA-256 in `out/SHA256SUMS`.

The current AnyKernel3 package includes:

- RevenX recovery ASCII logo
- `Image.zst` and its checksum
- `module.tar.xz` with depmod metadata
- `dt/dtb` containing the 6.12 base
- `dt/dtbo.img` retaining the current stock overlay

## Validation status

Completed locally:

- Kernel and module compilation
- Device-tree compilation
- Module splitting and depmod generation
- AnyKernel3 package creation and archive-integrity verification
- Normal-boot and recovery symbol/order checks with zero unresolved or ordering errors
- Stock DTBO extraction and successful merge with the 6.12 base
- Local boot, vendor_boot, and vendor_dlkm repack rehearsal using Infinity X images

Still required:

- Optional PQ feature compatibility and runtime DisplayFeature validation
- Infinity X boot and hardware validation, including native GPUEB, display, GPU, charging, touch, camera, and IMS
- Separate rooted-variant integration and validation

**Do not treat a successful build as proof of AOSP boot compatibility.** No OTA or flashable release is published automatically, and nothing should be flashed without explicit user confirmation.

## Credits and attribution

RevenX retains the applicable upstream licenses and copyright notices.

- Linux and Android Common Kernel contributors
- KuruKurunel / LordKryzen for the 6.12.38 reference implementation
- BkaNeko and ESK-Project for xaga bring-up, DT, packaging, and AOSP references
- MediaTek and Xiaomi for platform and vendor sources
- osm0sis, cyberknight777, and bachnxuan for AnyKernel3 work

RevenX-specific changes are maintained by **ENGRahsepar**.
