# RevenX Kernel for xaga (MT6895)

RevenX is an independent kernel project for the Xiaomi Redmi Note 11T Pro / POCO X4 GT (`xaga`, MediaTek MT6895 / Dimensity 8100). This development branch forward-ports RevenX to **Android 18 / Linux 7.3** while retaining r54 graphics, Vulkan 1.3, and practical Infinity X/AOSP compatibility.

## Current source

- Target kernel: **7.3.0**, Google `android18-7.3`
- Branch: **`revenx-android18-7.3`**
- Original device baseline: **5.10.274 R54**, commit `9598a04349e6`
- API reference only, **unbooted**: RevenX **6.12.119**, commit `47607b7e017e`
- Android 6.12.119 archive base: `073252999717`
- Android 7.3.0 archive import: `7163405b6243`
- Variant: **VNL (vanilla, non-rooted)**

The branch preserves the 5.10 development ancestry and applies Android's 6.12.119-to-7.3.0 delta with a three-way merge. The unbooted 6.12 port is used only to identify API changes. The working 5.10.274/R54 source is authoritative for drivers, hardware behavior, userspace interfaces, firmware, and validation; no 6.12 display/GPU behavior is presumed correct.

**This is an unvalidated development branch.** Source merging and driver adaptation do not constitute a successful build, boot, or hardware validation. Do not treat the inherited 6.12 validation results as evidence for 7.3.

## RevenX goals

- Boot and operate correctly on **Infinity X/AOSP**, not only on a reference vendor configuration.
- Preserve the **r54 UK 1.38** Mali userspace ABI and **Vulkan 1.3** support.
- Retain the guarded **RGB888 AFBC legacy pitch** correction without changing mapper capabilities or unrelated formats.
- Preserve native xaga GPUEB/VCP/SSPM firmware selection, camera sensors, DTS properties, and module dependency behavior.
- Keep vanilla and future rooted variants separate.
- Add BakaSU/SUSFS, LXC, and NoMount only after the vanilla AOSP path is validated.
- Do not reintroduce MGLRU.

See [AOSP_COMPATIBILITY.md](AOSP_COMPATIBILITY.md) for the xaga compatibility design and [UPSTREAM.md](UPSTREAM.md) for exact source provenance and update policy.

## Build and package

Use the dedicated builder and AnyKernel3 repositories:

- <https://github.com/ENGRahsepar/revenx-builder>
- <https://github.com/ENGRahsepar/RevenX-AnyKernel3>

The required build sequence remains:

```bash
JOBS=8 ./build.sh check
JOBS=8 ./build.sh all
JOBS=8 ./build.sh validate
```

The builder uses AOSP Clang and isolated `kernel-build-tools` libelf headers/libraries. The existing xaga AnyKernel3 layout is retained, including `Image.zst`, dependency-ordered module archives, the xaga DTB, the stock Infinity DTBO, and the matching native firmware profile. Package names, module counts, and validation results for 7.3 will be recorded only after a successful 7.3 build.

No package is flashed and no release is published automatically.

## Validation status

Established for 7.3 on 2026-12-05:

- Fresh xaga configuration with MGLRU and VNL serial-debug options disabled
- Kernel and 148 in-tree modules compiled with `JOBS=8`
- `7.3.0-RevenX` `Image.gz` (17,381,453 bytes) and `Module.symvers` generated successfully

Inherited from the 6.12 baseline, but **not yet established for 7.3**:

- Kernel and 316-module compilation
- Device-tree compilation and stock DTBO merge
- Dependency-closed normal-boot and recovery module manifests
- AnyKernel3 package creation and archive-integrity verification
- Normal-boot and recovery symbol/order checks
- Local boot, vendor_boot, and vendor_dlkm repack rehearsal

Still required for this branch:

- Complete remaining vendor-driver API adaptation, vendor-module builds, and DTB generation
- Updated module inventory, aliases, dependency graph, and symbol validation
- Local Infinity X image rehearsal with 7.3 artifacts
- Controlled device boot and hardware validation, including display, GPU, charging, touch, camera, audio, modem/IMS, Wi-Fi, Bluetooth, and recovery
- Separate rooted-variant integration and validation only after VNL is stable

**Do not treat a successful build as proof of AOSP boot compatibility.** Nothing should be flashed without explicit user confirmation and a verified rollback path.

## Credits and attribution

RevenX retains the applicable upstream licenses and copyright notices.

- Linux and Android Common Kernel contributors
- KuruKurunel / LordKryzen for the 6.12.38 reference implementation
- BkaNeko and ESK-Project for xaga bring-up, DT, packaging, and AOSP references
- MT6895-Mainline contributors for same-device 7.3 API and driver references
- MediaTek and Xiaomi for platform and vendor sources
- osm0sis, cyberknight777, and bachnxuan for AnyKernel3 work

RevenX-specific changes are maintained by **ENGRahsepar**.
