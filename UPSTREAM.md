# RevenX upstream versions and references

## Current update target

- RevenX target series: **Linux 7.3.0**, Android 18 common kernel
- Branch: **`revenx-android18-7.3`**
- Google branch: **`android18-7.3`**
- Google branch head inspected on 2026-12-04: `b43d5bddbd59ec6569281ee449aad6478dc33c90`
- Source archive: `https://android.googlesource.com/kernel/common/+archive/refs/heads/android18-7.3.tar.gz`
- Archive SHA-256: `aaf5d2698a3124f33e153648dc0d17991e9c0091a8e3935b5c5115ee04aa776e`
- Local archive-import commit: `7163405b6243b4a472bf4fc7384c31fa85fe9777`

## Three-way merge base

- Android common source head: `2b5d34ceceb6f9055905f60332e737525ef2bf8d`
- Version: **6.12.119**
- Source archive: `https://android.googlesource.com/kernel/common/+archive/2b5d34ceceb6f9055905f60332e737525ef2bf8d.tar.gz`
- Downloaded archive SHA-256: `a530b26651bf9fb6f069a91d3a3d43b773c0debee3acc050266ff6141769b278`
- Local archive-import commit: `0732529997172a3b81f927d2e4e5f48680840909`

The Android 7.3 import has the Android 6.12.119 import as its parent. This provides an exact upstream delta for three-way merging rather than treating the RevenX vendor changes as upstream code. These are archive-import commits, not claims that their local hashes are Android upstream commit IDs.

## Device and RevenX baselines

- Original ESK/RevenX device baseline: **5.10.274 R54**, `9598a04349e6`
- Unbooted API reference: RevenX **6.12.119**, `47607b7e017e` (`17.0-6.12`)
- RevenX base import in that series: `7212e60f413f`
- KuruKurunel reference: `64de200c6f9c197302c0e389ebb0c402edc4057f` (6.12.38)
- RGB888 AFBC legacy-pitch correction: `4bf51f0c4bd7`

The 7.3 branch retains the 5.10 ancestry and merges the Android upstream delta using exact archive bases. The working 5.10.274/R54 tree is authoritative for hardware behavior and userspace ABI. The unbooted 6.12 tree is used only for API adaptation guidance; its display, GPU, HWC, firmware, and module behavior must not be treated as validated or automatically preferred over the working 5.10 implementation.

## Porting references

References are reviewed by subsystem; none is imported wholesale.

1. **RevenX 6.12.119 and KuruKurunel 6.12.38:** Android-oriented xaga vendor drivers, module layout, r54 graphics, and Infinity X compatibility.
2. **MT6895-Mainline `7.3-mt6895-xiaomi-xaga`:** same-device Linux 7.3 API and hardware work. Reference head `c2cae7e902b5`; this is Linux 7.3.6 with additional mainline-oriented patches, not an ACK/GKI replacement.
3. **BkaNeko/ESK xaga 6.12 work:** physical-boot evidence, DSI/PMIF/UFS/SCMI fixes, DTBO and module integration. Physical-boot claims from other trees still require validation on this branch.
4. **X6871 MT6895 Android 6.18 work:** MediaTek ACK migration patterns only. Board DTS, firmware, and drivers must not be copied wholesale.
5. **Xiaomi/ESK/XagaForge 5.10 sources:** original xaga hardware behavior and feature provenance.

## Compatibility policy

The update must preserve:

- native xaga DTS, firmware, camera, and module configurations;
- the guarded RGB888 AFBC correction;
- the active legacy Infinity X HWC adapter;
- r54 UK 1.38 and Vulkan 1.3 compatibility;
- dependency-closed normal/recovery module manifests;
- vanilla/rooted variant separation and the no-MGLRU requirement.

`CONFIG_LRU_GEN`, `CONFIG_LRU_GEN_ENABLED`, and `CONFIG_LRU_GEN_WALKS_MMU` remain disabled in the xaga configuration. MGLRU-specific Android vendor-hook exports are excluded; unrelated Android and RevenX hooks remain intact. New Android 7.3 defaults must not silently re-enable MGLRU.

Compilation, symbol checks, package verification, and local Infinity image rehearsal are required before this branch can be considered a test candidate. No device boot claim is implied by an upstream version bump, and no flash or release is performed without explicit user confirmation.
