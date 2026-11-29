#!/usr/bin/env python3
"""Stage device modules with the filenames expected by the vendor image."""
from pathlib import Path
import shutil
import os
import sys

root = Path(__file__).resolve().parents[1]
out = Path(sys.argv[1]).resolve()
dest = out / "dist" / "modules"
dest.mkdir(parents=True, exist_ok=True)

def key(name):
    return name.removesuffix(".ko").replace("-", "_")

candidates = {}
for base in (out / "kernel", out / "vendor-modules"):
    for path in base.rglob("*.ko"):
        candidates.setdefault(key(path.name), []).append(path)

profile = os.environ.get("XAGA_VCP_FIRMWARE", "native")
if profile not in ("native", "aristotle"):
    raise SystemExit("XAGA_VCP_FIRMWARE must be native or aristotle")
names = (root / "modules.xaga").read_text().splitlines()
replacements = {
    "vcp_native.ko": ["vcp.ko"],
    "vcp_native_bridge.ko": [],
    "mtk-vcodec-dec-v2.ko": ["mtk-vcodec-dec.ko"],
    "mtk-vcodec-enc-v2.ko": ["mtk-vcodec-enc.ko"],
    "mtk-vcodec-common.ko": ["mtk-vcodec-common.ko", "mtk-vcodec-trace.ko"],
}
if profile == "aristotle":
    names = [item for name in names for item in replacements.get(name, [name])]
staged = []
for name in names:
    found = candidates.get(key(name), [])
    external = [p for p in found if p.is_relative_to(out / "vendor-modules")]
    found = external or found
    if len(found) != 1:
        raise SystemExit(f"Expected one build result for {name}, found {found}")
    staged.append((found[0], dest / name))

image = out / "kernel" / "arch/arm64/boot/Image.gz"
if not image.is_file():
    raise SystemExit(f"Missing kernel image: {image}")
for name in set(replacements) | {n for values in replacements.values() for n in values}:
    if name not in names:
        (dest / name).unlink(missing_ok=True)
for source, target in staged:
    shutil.copyfile(source, target)
shutil.copyfile(image, out / "dist/Image.gz")
(out / "dist/vcp-firmware-profile").write_text(profile + "\n")
print(f"Staged {len(list(dest.glob('*.ko')))} modules in {dest}")
