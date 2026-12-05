# RevenX Android 18 / Linux 7.3 porting log

## Status

This branch is a **work in progress**. The exact Android 6.12.119-to-7.3.0 upstream delta has been applied to the stable RevenX 6.12.119 tree with a three-way merge. All 24 merge conflicts are resolved. The 7.3 kernel and 148 in-tree modules now compile with `JOBS=8`; vendor-module adaptation, packaging, and device validation remain separate gates. No 7.3 boot or release claim is made.

The original 5.10.274 R54 branch and the published RevenX 6.12 branch remain unchanged. The source-merge checkpoint is `b590f4f34a8a`; the initial successful kernel build is based on `22a0ed0a21ed`, followed by the Kconfig warning cleanup `38fdad2d3661`.

## Authoritative hardware baseline

**The working 5.10.274/R54 source is authoritative for device behavior and userspace ABI.** RevenX/KuruKurunel 6.12 is unbooted and has known display/GPU failures and repeated Android userspace restarts. It is used only to identify API changes, never as evidence of correct hardware behavior.

Before display/GPU validation, compare and selectively port the working 5.10 implementations for:

- Mali r54, GED, GPUEB, MFG clocks/power domains, and Vulkan/HWC-facing behavior;
- panel/DSI/DRM initialization, LK handoff, AFBC, fences, brightness, and refresh handling;
- native DTS memory reservations and firmware profile;
- first-stage modules, module ordering, dependency providers, and userspace-visible interfaces.

Do not debug Android/zygote failures by changing unrelated userspace or security settings. Establish kernel/display evidence first and keep VNL unchanged. The working 5.10 R54 commits after `03889a9b047f` require explicit review; they were not validated by the unbooted 6.12 tree and must not be assumed present.

The build worktree is `/home/akali/Documents/RevenX-android18-7.3`. Linux 7.3 Kbuild rejects paths containing spaces, so the original `Default Project` worktree path could not be used. The original 5.10 source remains in place and clean.

## Phase 0 — source integration

- [x] Preserve the 5.10.274 R54 baseline in a separate worktree and new branch.
- [x] Import the exact stable RevenX 6.12.119 tree.
- [x] Import and verify Android 6.12.119 and Android 7.3.0 source archives.
- [x] Perform a three-way merge using the exact Android 6.12.119 base.
- [x] Resolve all 24 Android merge conflicts and review the conflict-specific diffs.
- [ ] Remove two inherited camera EEPROM comment-marker remnants in a separate cleanup commit.
- [x] Update RevenX documentation and record the upstream merge checkpoint.

Conflict policy: retain RevenX/xaga changes where they are still required, prefer canonical Android 7.3 implementations for generic code, and review every manually resolved hunk. Do not resolve conflicts by selecting an entire vendor or mainline tree.

## Phase 1 — reproducible VNL build

- [x] Run the builder input check with the verified native firmware profile.
- [x] Generate a fresh xaga configuration and explicitly disable MGLRU after new Android defaults are applied.
- [x] Build the kernel with `JOBS=8`; `kernel-008.log` produced `7.3.0-RevenX`, `Image.gz`, `Module.symvers`, and 148 in-tree modules.
- [ ] Build all vendor modules and the xaga DTB.
- [ ] Restore any required build fixes for out-of-tree `O=` module builds, including `$(src)` path handling and non-recursive DTB rules.
- [ ] Audit the active vendor `tinysys-scmi` and `mtk-mbox-mailbox` Kbuild modules. Do not add duplicate in-tree modules or use a stub. Qualify private SCMI headers, propagate provider errors, clean up protocol registration on remove, and retain OF aliases/module unregister support.

Required API audits identified from the xaga 7.3 reference:

- Convert two-argument trace `__assign_str(field, source)` uses to the new API where required.
- Replace removed GPIO/syscore APIs with descriptor-based GPIO and `struct syscore` registration.
- Update ASoC component DAPM access and deferred card binding, including devres-safe retry cleanup.
- Convert linear IRQ-domain creation to fwnode-based creation where required.
- Use `eth_hw_addr_set()` for gen4m MAC assignment.
- Propagate pre-assigned cfg80211 management-TX/ROC cookies by value and carry the new RX-address argument through gen4m implementation and headers.
- Preserve camera request-format `fmt.pix_mp.reserved[]` data, preferably through the ACK vendor-hook mechanism.
- Review DRM fence declarations and exported dma-buf mmap behavior for 7.3; migrate `drm_atomic_state` users to `drm_atomic_commit` without changing the guarded AFBC/HWC behavior.
- Update removed common helpers used by Xiaomi drivers: `sk_uid()`, `timer_container_of()`, `timer_delete_sync()`, and `netns_immutable`; add shared prototypes required by the 7.3 compiler.

## Phase 2 — boot-critical platform correctness

- [ ] Audit DSI probe ordering: no MMIO access before power/clocks/PHY; check runtime-PM, PHY, and clock errors; unwind in reverse order; do not assume LK left a running display stream.
- [ ] Preserve the validated EoT/pixclk, SPR-compatible, virtual-route, and guarded AFBC behavior.
- [ ] Audit PMIF managed bulk clocks, IRQ properties, optional IRQ registration, and error propagation.
- [ ] Preserve real UFS supplies, reset-supplier defer, UFS clocks, and the UFS0 power domain; do not restore direct-probe or stub workarounds.
- [ ] Qualify and build the real tinysys SCMI provider and mailbox cleanup paths; handle absent providers and negative IRQs correctly.
- [ ] Audit parent PLL ownership and SCPSYS power-domain references before using any `clk_ignore_unused` or always-on workaround.
- [ ] Preserve LK calibration/devinfo handoff and review ramoops/WDT reset evidence capture without changing normal device security settings.

Gate: kernel and DTB build cleanly, UFS/PMIC/SCPSYS/mailbox/SCMI/DSI sources have real probe behavior, and no hidden stub or indefinite-wait workaround is introduced.

## Phase 3 — hardware driver adaptation

- [ ] Display/touch: refresh-rate programming, panel identity, suspend/recovery, explicit in-fences, plane mapping, bounded fence waits, and HWC deadlock fixes.
- [ ] GPU/GPUEB: retain r54 UK 1.38, native memory layout, MFG ownership, DVFS, and Vulkan 1.3 ABI.
- [ ] Connectivity: conninfra bounded handshake, NVRAM/probe ordering, gen4m cfg80211 API, and power-on races.
- [ ] Audio: deferred ASoC card instantiation, TFA98xx control creation, routing, microphone/MTKAIF lifetime.
- [ ] Camera/VCP: bounded GCE waits, native sensor set, request-format preservation, CCD session IOVA, codec buffer semantics, and PDAF paths.
- [ ] Charging, USB, modem/IMS, Bluetooth, sensors, and xaga/xagapro variants.

Apply fixes only after source evidence or captured failures justify them. Mainline Panthor changes are not interchangeable with RevenX's Mali-r54/kbase stack.

## Phase 4 — packaging and controlled validation

- [ ] Regenerate the actual module inventory and update explicit aliases only after filename review.
- [ ] Derive dependency-closed normal-boot and recovery manifests from the complete module graph.
- [ ] Validate both symbol suites using combined in-tree and external-vendor `Module.symvers` data.
- [ ] Package with the existing AnyKernel3 layout and matching native GPUEB/VCP/SSPM images.
- [ ] Run the no-flash Infinity boot, vendor_boot, vendor_dlkm, DTBO, and identity rehearsal.
- [ ] Inspect archive contents, hashes, module counts, vermagic, and VNL security flags.
- [ ] Flash only after explicit user confirmation, verified backups, and a rollback path; test recovery before normal Android.
- [ ] Collect read-only device evidence and validate display, GPU, touch, camera, charging, audio, connectivity, IMS, suspend/resume, and recovery.

Rooted, LXC/NoMount, and debug-permissive variants remain separate from the initial VNL candidate.
