# RevenX Android 18 / 7.3 port instructions

- Use `JOBS=8` for kernel and vendor-module builds.
- Keep the vanilla `VNL` variant separate from rooted and `BOOT_DEBUG=1` variants.
- Do not enable or reintroduce MGLRU; keep its Android vendor-hook exports disabled as in the stable RevenX baseline.
- Preserve r54 UK 1.38 and Vulkan 1.3 userspace compatibility.
- Preserve the guarded RGB888 AFBC legacy-pitch correction and the narrow Infinity X HWC adapter; do not replace them with global format, mapper, or ioctl changes.
- Keep Google ACK `android18-7.3` as the core. Use MT6895-Mainline, BkaNeko, X6871, and other trees as subsystem references only; never replace the ACK core or xaga vendor configuration wholesale.
- Treat the working 5.10.274/R54 branch as the authoritative hardware and userspace-ABI baseline. RevenX/KuruKurunel 6.12 is an unbooted API reference only, not a validated hardware baseline. Do not carry its display, GPU, HWC, firmware, DTS, clock/power, or module-loading experiments forward without direct comparison against the working 5.10 implementation.
- Preserve native xaga GPUEB/VCP/SSPM firmware selection. Do not mix native and Aristotle DTS, modules, memory reservations, or firmware payloads.
- Retain real clock, regulator, IRQ, mailbox, SCMI, and firmware probe errors. Do not turn missing providers into successful probes or use indefinite waits to hide ordering bugs.
- Keep normal-boot and recovery module lists separate and dependency-closed. Preserve explicit module aliases and audited non-symbol dependencies.
- Run `./build.sh check` before builds. After packaging, inspect artifacts and run `./build.sh validate` with combined in-tree and external-vendor symbol data.
- Keep the existing AnyKernel3 layout. Do not flash packages, change device partitions/properties/services/SELinux, or publish releases without explicit user confirmation.
- Device evidence collection must remain read-only. A successful build or local image rehearsal is not proof of device boot or hardware compatibility.
- Keep changes narrow and documented. Update `README.md`, `UPSTREAM.md`, `PORTING.md`, `AOSP_COMPATIBILITY.md`, this file, and the corresponding builder documentation whenever behavior or validation status changes.
