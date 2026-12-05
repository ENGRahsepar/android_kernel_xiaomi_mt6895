# RevenX Infinity X/AOSP compatibility

## Scope

RevenX keeps the Infinity X vendor and its restored camera userspace. The compatibility work is in the kernel, device tree, module manifests, and AnyKernel3 packaging. KuruKurunel's customized vendor is a reference, not an input to copy wholesale.

This document describes source and local-image validation only. RevenX has not yet completed a controlled Infinity X device boot.

## Android 18 / 7.3 port status

The compatibility design below is inherited from the RevenX 6.12.119 baseline. Every reference to completed builds, 316 modules, module counts, symbol checks, DTBO merging, and local image rehearsal is **historical 6.12 build evidence**, not a 7.3 validation result. The 6.12 tree itself is unbooted and has known display/GPU failures and repeated Android userspace restarts; it is not a hardware-behavior reference. The working 5.10.274/R54 implementation is authoritative for hardware and userspace compatibility. These checks must be repeated after the Android 7.3 source merge and driver adaptation. No 7.3 device boot or runtime compatibility is claimed.

The same native-firmware, r54 UK 1.38, Vulkan 1.3, camera, guarded AFBC, legacy HWC, and no-MGLRU requirements remain mandatory for 7.3. The 7.3 kernel and 148 in-tree modules now compile successfully; vendor-module, DTB, package, image, and runtime validation remain pending.

## Native xaga compatibility changes

### Android init

The xaga DTS must not set `androidboot.init_rc=/vendor_dlkm/etc/init.android-headless.rc`. Infinity X does not provide that file, and a nonempty `ro.boot.init_rc` makes Android init parse only the selected script instead of the normal init scripts. Removing the override restores normal AOSP startup without a vendor modification.

### Native GPUEB firmware profile

Infinity X supplies native xaga GPUEB firmware, not KuruKurunel's Aristotle A16 firmware. RevenX therefore uses the legacy GPUEB DT property family and wire tables and does not select `mediatek,mt6895-a16-firmware`.

The native profile retains the firmware-paired `0x1000` GPUFREQ region and `0x180000` log region, with `gpueb_mem_addr = 0x7c600000` and `gpueb_mem_size = 0x200000`. Modern dashed and legacy underscore memory properties must not be mixed: the RevenX GPUEB driver deliberately rejects duplicate families. Runtime probe and r54 behavior still require device validation.

VCP remains in the builder's `native` profile with `vcp_native.ko` and `vcp_native_bridge.ko`. Infinity's GPUEB, VCP, and SSPM partition images are not renamed or replaced. No SSPM incompatibility has been established statically.

### Camera sensors

RevenX selects the six native xaga sensors used by the validated configuration:

- `xagas5khm2_mipi_raw`
- `xagas5k4h7_mipi_raw`
- `xagaov16a1_mipi_raw`
- `xagas5kgw1_mipi_raw`
- `xagagc02m1_mipi_raw`
- `xagaov02b10_mipi_raw`

The HM2 driver comes from the native source shared by the validated 5.10 tree and BkaNeko's 6.12 reference, with only the required fallthrough annotation and 64-bit log-format correction. It is built through the active pinned `vendor/mediatek/kernel_modules/platform/mt6895/imgsensor` module, not merely added to the legacy reference copy. No MiuiCamera APK or vendor camera experiment is part of this work. Camera preview and every sensor variant still require device validation.

### Legacy Composer/HWC ABI

Infinity X retains Composer HIDL 2.3, Allocator HIDL 4.0, and Mapper HIDL 4.0. Its Composer uses the legacy private layering request `0xc0806445`, with three displays and 60-byte layer entries. KuruKurunel's native 6.12 request has a different layout.

RevenX includes a narrow adapter in the active `vendor/mediatek/kernel_modules/platform/mt6895/mediatek-drm` module, based on BkaNeko's xaga work:

- intercept only the 128-byte legacy layering ioctl;
- translate its request into the native 6.12 layering structure;
- allocate and translate native layer entries without exposing the larger native request to legacy HWC;
- leave native DRM ioctls and the existing 32-bit compat path unchanged.

Infinity's Composer is a 64-bit AArch64 blob and no 32-bit Composer is installed. The legacy adapter is intentionally scoped to that 64-bit HWC; a legacy 32-bit HWC would need a separate compat layout and is not claimed as supported.

The guarded RGB888 AFBC legacy-pitch correction in `4bf51f0c4bd7` remains separate and unchanged.

### Mali, GED, and Vulkan

RevenX preserves the r54p1-11eac0 kernel driver with UK version 1.38 and Infinity's matching r54/Vulkan 1.3 userspace. The inspected Mali and GED UAPI files match the validated/reference implementations. An NDK allocator library dependency in the Mali blob is not evidence that Infinity needs an AIDL allocator service.

## Packaging and boot-chain validation

The RevenX builder:

- builds with `JOBS=8` and isolated toolchain/libelf inputs;
- packages all 316 modules with 6.12 vermagic;
- resolves the explicit 5.10-to-6.12 xaga module aliases;
- derives separate normal-boot and recovery first-stage lists from the complete depmod graph;
- includes all shared providers needed by vendor_dlkm;
- preserves audited non-symbol MediaTek probe dependencies;
- currently installs 169 vendor_boot files and 147 vendor_dlkm files.

Both normal and recovery symbol checks pass with zero unresolved or ordering errors using combined in-tree and external-vendor `Module.symvers` data.

The stock Infinity DTBO contains one 78,417-byte overlay at offset 64. It merges successfully with the 6.12 base. Packaging retains the original DTBO bytes and uses the RevenX DTB as the vendor_boot base.

A local no-flash rehearsal successfully repacked Infinity's actual boot, vendor_boot, and vendor_dlkm images. The platform vendor ramdisk contains the shared first-stage modules; the recovery fragment has no `lib/modules` and is correctly left unchanged. The rehearsed vendor_dlkm EROFS image is smaller than the original image. Infinity's top-level vbmeta already sets the hashtree-disabled flag; no broad new AVB-disable step has been added. Boot, vendor_boot, and DTBO hash descriptors and the device's unlocked/verification state must still be checked at the controlled test.

## Open runtime compatibility items

- **PQ:** Infinity's required DRM startup calls (`GET_MASTER_INFO` and `GET_PQ_CAPS`) are native and layout-compatible, and the PQ service can register without legacy feature adapters. Rich color/gamma/C3D/AAL/frame-programming features are not claimed compatible; add only narrowly translated operations if runtime logs prove they are needed. Do not use unsafe aliases or fake success.
- **DisplayFeature:** verify `/dev/mi_display/disp_feature`, `brightness_clone`, `panel_info`, and AVC denials before changing the HAL or sepolicy.
- **GPUEB/SSPM:** verify native firmware probe, IPI, shared-memory, suspend/resume, and frequency behavior.
- **Camera:** verify preview, video, all sensor variants, and restored MiuiCamera behavior.
- **Graphics:** verify stable HWC frame takeover, AFBC/video layers, EGL, Vulkan 1.3, and actual 3D rendering.

## Controlled validation sequence

1. Keep verified backups of Infinity's boot, vendor_boot, vendor_dlkm, DTBO, and current working configuration.
2. Test recovery first: kernel start, UFS, first-stage mounts, module errors, L16 panel, backlight, and touch.
3. Test normal vanilla RevenX only after the required source corrections are built and reviewed.
4. Collect kernel and Android logs before changing anything else. Check init scripts, GPUEB/VCP/SSPM, HRT translation, HWC/SurfaceFlinger, Mali, charging, touch, camera, and IMS.
5. Test EGL/Vulkan, suspend/resume, screen off/on, refresh, charging, and recovery reboot.
6. Address PQ or DisplayFeature only from captured failures and focused source evidence.
7. Keep any future BakaSU/SUSFS/LXC/NoMount variant separate from this vanilla path.

Successful compilation and local repacking are not proof of device boot or hardware compatibility. No OTA or validated release is published by this process.
