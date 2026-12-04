# RevenX upstream versions

## Current update target

- RevenX series: **Linux 6.12.119**, Android 16 common LTS
- KuruKurunel reference tip: `64de200c6f9c197302c0e389ebb0c402edc4057f` (6.12.38)
- RevenX base import: `7212e60f413f982b90f3b99e52519c8029a2cce8`
- Xaga merge ancestor: `3c4da6410bcbca1c8cb12e7e65d8b531f7873152` (`ANDROID: Initialize android16-6.12-2025-08`, 6.12.38)
- Android `android16-6.12-lts` source head: `2b5d34ceceb6f9055905f60332e737525ef2bf8d`
- Corresponding Linux stable tag: `v6.12.119`, commit `e2e4b92c2b2a3ae78423cb343951cb5d2241b405`

The Android LTS source archive was downloaded from:

`https://android.googlesource.com/kernel/common/+archive/refs/heads/android16-6.12-lts.tar.gz`

Archive SHA-256:

`ae8df16ae28aa6b550322889655ebd8e0d59998a016d607edc192b531cca0849`

For local three-way merging, the archive was imported as local commit `3887a654aefe6c3c19d99f4d921f7cfeaa6b0d90`. This is an archive-import commit, not an Android upstream commit ID. The generated 6.12.38-to-6.12.119 patch contains 12,695 changed paths, 596,057 insertions, and 191,075 deletions.

## History policy

The full KuruKurunel/Android history remains available in the local source repositories. GitHub rejected the complete upstream pack because it exceeds the 2 GiB pack limit, so RevenX publishes a base import and focused update commits instead of forcing a partial or rewritten upstream history.

RevenX-specific changes remain separate from the upstream update. The update must preserve:

- native xaga DTS, firmware, camera, and module configurations;
- the guarded RGB888 AFBC correction;
- the active legacy Infinity X HWC adapter;
- r54 UK 1.38 and Vulkan 1.3 compatibility;
- dependency-closed normal/recovery module manifests;
- vanilla/rooted variant separation and the no-MGLRU requirement.

## MGLRU policy

`CONFIG_LRU_GEN`, `CONFIG_LRU_GEN_ENABLED`, and `CONFIG_LRU_GEN_WALKS_MMU` are disabled in the xaga configuration. The nine MGLRU-specific vendor-hook exports introduced by the newer Android tree are excluded; unrelated Android and RevenX hooks remain intact. No MGLRU integration will be added to RevenX.

Compilation, symbol checks, package verification, and local Infinity image rehearsal are required before the update branch can replace the validated 6.12.38 test candidate. No device boot claim is implied by an upstream version bump.
