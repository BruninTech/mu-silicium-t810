#!/usr/bin/env python3
"""Package Mu-Silicium UEFI (Mu-gts210wifi.bin) into a T8K1 CACHE slot image for bnuuyloader-t810.

Replicates the exact T8K1 v1 format, FNV-1a 64 hashes, ARM64 Image header checks,
and FDT checks enforced by:
  - bnuuyloader-t810/t810/loader/scripts/build_slot.py
  - bnuuyloader-t810/t810/loader/scripts/split_source.py (header_ok)
  - bnuuyloader-t810/t810/loader/stage2/stage2.c (record_refused, kernel_ready)
"""

from __future__ import annotations

import argparse
import hashlib
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SLOT_SECTORS = 131072
SLOT_BYTES = SLOT_SECTORS * 512  # 64 MiB (0x4000000)
SLOT_HEADER_BYTES = 0x1000
SLOT_MAGIC = 0x314B3854  # "T8K1"
SLOT_VERSION = 1

KERNEL_AT = 0x42000000
DTB_AT = 0x5F000000
ARM64_IMAGE_MAGIC = 0x644D5241  # "ARM\x64"
FDT_MAGIC_BE = 0xD00DFEED
MIN_FDT_SIZE = 0x1000  # enforced by stage2.c:179

FNV1A_OFFSET = 0xCBF29CE484222325
FNV1A_PRIME = 0x100000001B3

MINIMAL_DTS = """/dts-v1/;

/ {
\tmodel = "Samsung Galaxy Tab S2 9.7 Wi-Fi (SM-T810 UEFI)";
\tcompatible = "samsung,gts210wifi", "samsung,exynos5433";
\t#address-cells = <2>;
\t#size-cells = <2>;

\tchosen {
\t\tbootargs = "";
\t};
};
"""


def fnv1a(data: bytes) -> tuple[int, int]:
    """Return (low_u32, high_u32) of FNV-1a 64 over data."""
    h = FNV1A_OFFSET
    for byte in data:
        h = ((h ^ byte) * FNV1A_PRIME) & 0xFFFFFFFFFFFFFFFF
    return h & 0xFFFFFFFF, h >> 32


def build_minimal_dtb() -> bytes:
    """Compile a minimal 4 KiB-aligned FDT using dtc so stage2.c accepts it."""
    dtc = shutil.which("dtc")
    if not dtc:
        raise SystemExit("dtc not found in PATH; pass --dtb <path> explicitly")

    with tempfile.TemporaryDirectory() as tmpdir:
        dts_path = Path(tmpdir) / "uefi-minimal.dts"
        dtb_path = Path(tmpdir) / "uefi-minimal.dtb"
        dts_path.write_text(MINIMAL_DTS, encoding="utf-8")
        subprocess.run(
            [dtc, "-I", "dts", "-O", "dtb", "-S", str(MIN_FDT_SIZE), "-o", str(dtb_path), str(dts_path)],
            check=True,
        )
        return dtb_path.read_bytes()


def patch_bootshim_header(uefi_bin: bytes, padded_len: int) -> bytes:
    """Patch ARM64 Image header fields text_offset=0 and image_size=padded_len."""
    if len(uefi_bin) < 0x40:
        raise SystemExit(f"UEFI image too small ({len(uefi_bin)} bytes) to contain BootShim ARM64 header")

    magic = struct.unpack_from("<I", uefi_bin, 0x38)[0]
    if magic != ARM64_IMAGE_MAGIC:
        raise SystemExit(
            f"Missing ARM64 Image magic 'ARM\\x64' at 0x38 (got 0x{magic:08X}); "
            "ensure [boot_shim] requires_kernel_header = true"
        )

    patched = bytearray(uefi_bin)
    # BootShim._Head jumps past +0x08..+0x3F and loads FD_BASE/FD_SIZE from its literal pool,
    # so zeroing text_offset (+0x08) and setting image_size (+0x10) satisfies kboot-t810
    # without altering BootShim relocation behavior.
    struct.pack_into("<Q", patched, 0x08, 0)
    struct.pack_into("<Q", patched, 0x10, padded_len)
    return bytes(patched)


def make_t8k1_slot(uefi_bin: bytes, dtb: bytes, generation: int) -> bytes:
    if generation == 0:
        raise SystemExit("--generation must be >= 1")

    image_pad_len = len(uefi_bin) + (-len(uefi_bin) % 512)
    patched_uefi = patch_bootshim_header(uefi_bin, image_pad_len)
    image_pad = patched_uefi + bytes(-len(patched_uefi) % 512)

    if len(dtb) < 8 or struct.unpack_from(">I", dtb, 0)[0] != FDT_MAGIC_BE:
        raise SystemExit("Invalid DTB: missing big-endian FDT magic 0xD00DFEED")
    fdt_totalsize = struct.unpack_from(">I", dtb, 4)[0]
    if fdt_totalsize < MIN_FDT_SIZE:
        raise SystemExit(f"DTB totalsize (0x{fdt_totalsize:x}) is below kboot stage2 minimum 0x{MIN_FDT_SIZE:x}")

    dtb_pad = dtb + bytes(-len(dtb) % 512)

    if SLOT_HEADER_BYTES + len(image_pad) + len(dtb_pad) > SLOT_BYTES:
        raise SystemExit(
            f"Combined image ({len(image_pad)} B) + DTB ({len(dtb_pad)} B) exceeds 64 MiB slot"
        )
    if KERNEL_AT + len(image_pad) > DTB_AT:
        raise SystemExit(f"Image footprint exceeds DTB load address 0x{DTB_AT:08X}")

    header = struct.pack(
        "<12I",
        SLOT_MAGIC,
        SLOT_VERSION,
        generation & 0xFFFFFFFF,
        0,
        len(image_pad),
        KERNEL_AT,
        len(dtb_pad),
        DTB_AT,
        *fnv1a(image_pad),
        *fnv1a(dtb_pad),
    )
    header += struct.pack("<II", *fnv1a(header))
    header += bytes(SLOT_HEADER_BYTES - len(header))
    return header + image_pad + dtb_pad


def verify_t8k1_slot(slot: bytes) -> list[str]:
    """Verify every header, alignment, bound, magic, and FNV-1a 64 check enforced by kboot-t810."""
    errors: list[str] = []
    if len(slot) < SLOT_HEADER_BYTES:
        return [f"Slot shorter than 4 KiB header ({len(slot)} bytes)"]

    words = struct.unpack_from("<14I", slot)
    magic, version, generation, _flags = words[0:4]
    image_bytes, image_at, dtb_bytes, dtb_at = words[4:8]
    image_fnv = (words[9] << 32) | words[8]
    dtb_fnv = (words[11] << 32) | words[10]
    hdr_fnv_lo, hdr_fnv_hi = words[12], words[13]

    if magic != SLOT_MAGIC:
        errors.append(f"Bad slot magic 0x{magic:08X} (expected 0x{SLOT_MAGIC:08X})")
    if version != SLOT_VERSION:
        errors.append(f"Bad slot version {version} (expected {SLOT_VERSION})")
    if generation == 0:
        errors.append("Generation must be != 0")
    if image_bytes == 0 or (image_bytes % 512) != 0:
        errors.append(f"Invalid image_bytes {image_bytes}")
    if dtb_bytes == 0 or (dtb_bytes % 512) != 0:
        errors.append(f"Invalid dtb_bytes {dtb_bytes}")
    if SLOT_HEADER_BYTES + image_bytes + dtb_bytes > SLOT_BYTES:
        errors.append("Payload + DTB + header exceeds 64 MiB slot capacity")
    if image_at != KERNEL_AT:
        errors.append(f"Bad image_at 0x{image_at:08X} (expected 0x{KERNEL_AT:08X})")
    if dtb_at != DTB_AT:
        errors.append(f"Bad dtb_at 0x{dtb_at:08X} (expected 0x{DTB_AT:08X})")
    if KERNEL_AT + image_bytes > DTB_AT:
        errors.append("Image read range overlaps DTB_AT")
    if fnv1a(slot[:0x30]) != (hdr_fnv_lo, hdr_fnv_hi):
        errors.append("Header FNV-1a 64 mismatch")
    if any(b != 0 for b in slot[0x38:SLOT_HEADER_BYTES]):
        errors.append("Header zero-padding bytes 0x38..0xFFF are non-zero")

    expected_len = SLOT_HEADER_BYTES + image_bytes + dtb_bytes
    if len(slot) < expected_len:
        errors.append(f"Truncated slot file ({len(slot)} < {expected_len})")
        return errors

    img = slot[SLOT_HEADER_BYTES : SLOT_HEADER_BYTES + image_bytes]
    dtb = slot[SLOT_HEADER_BYTES + image_bytes : expected_len]

    got_img_lo, got_img_hi = fnv1a(img)
    if ((got_img_hi << 32) | got_img_lo) != image_fnv:
        errors.append("Image FNV-1a 64 mismatch")

    got_dtb_lo, got_dtb_hi = fnv1a(dtb)
    if ((got_dtb_hi << 32) | got_dtb_lo) != dtb_fnv:
        errors.append("DTB FNV-1a 64 mismatch")

    img_magic = struct.unpack_from("<I", img, 0x38)[0]
    text_offset = struct.unpack_from("<Q", img, 0x08)[0]
    image_size = struct.unpack_from("<I", img, 0x10)[0]
    if img_magic != ARM64_IMAGE_MAGIC:
        errors.append(f"ARM64 Image magic mismatch at 0x38: 0x{img_magic:08X}")
    if text_offset != 0:
        errors.append(f"ARM64 Image text_offset must be 0 (got 0x{text_offset:X})")
    if not (image_bytes - 511 <= image_size <= 0x8000000 and KERNEL_AT + image_size <= DTB_AT):
        errors.append(f"ARM64 Image image_size 0x{image_size:X} out of bounds")

    fdt_magic, fdt_size = struct.unpack_from(">II", dtb, 0)
    if fdt_magic != FDT_MAGIC_BE:
        errors.append(f"FDT magic mismatch: 0x{fdt_magic:08X}")
    if not (MIN_FDT_SIZE <= fdt_size <= dtb_bytes):
        errors.append(f"FDT totalsize 0x{fdt_size:X} out of bounds [0x{MIN_FDT_SIZE:X}, 0x{dtb_bytes:X}]")

    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description="Package Mu-Silicium UEFI into a T8K1 CACHE slot image.")
    parser.add_argument("--uefi", type=Path, required=True, help="Path to Mu-gts210wifi.bin")
    parser.add_argument("--dtb", type=Path, default=None, help="Optional DTB path (defaults to minimal UEFI FDT)")
    parser.add_argument("--generation", type=int, default=1, help="Slot generation number (>= 1, default 1)")
    parser.add_argument("--output", type=Path, required=True, help="Output T8K1 slot image path")
    parser.add_argument("--verify", action="store_true", help="Verify generated slot against kboot-t810 rules")
    args = parser.parse_args()

    uefi_bytes = args.uefi.read_bytes()
    dtb_bytes = args.dtb.read_bytes() if args.dtb else build_minimal_dtb()

    slot = make_t8k1_slot(uefi_bytes, dtb_bytes, args.generation)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(slot)

    if args.verify:
        errors = verify_t8k1_slot(slot)
        if errors:
            for err in errors:
                print(f"VERIFY ERROR: {err}", file=sys.stderr)
            return 1

    print(
        f"{args.output}: {len(slot)} bytes (gen {args.generation}), "
        f"uefi={len(uefi_bytes)} B, dtb={len(dtb_bytes)} B, "
        f"sha256={hashlib.sha256(slot).hexdigest()[:16]}"
        + (" [VERIFIED]" if args.verify else "")
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
