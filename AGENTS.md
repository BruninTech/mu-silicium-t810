# AGENTS.md — AI Coding Guide for `mu-silicium-t810`

Guide for AI coding assistants working on the **Project Silicium (`Mu-Silicium`)** UEFI port for the **Samsung Galaxy Tab S2 9.7 Wi-Fi (`SM-T810` / `gts210wifi`, Exynos 5433 / `S5E5433`)**.

---

## 1. Repository Architecture & Workflow

- **This repo is a clean overlay** — do **not** commit `Mu-Silicium/`, `Silicium-ACPI/`, `Mu_Basecore/`, `Build/`, `.venv-uefi/`, `out/`, `bnuuyloader-t810/`, `omarchy-tab-s2-t810/`, `Carbon-Hypervisor/`, or `Guides/`. All of those are in `.gitignore`.
- **Tracked port files live in `overlay/`** (45 files total) and map 1:1 into `Mu-Silicium/`:
  - `overlay/Silicon/Samsung/S5E5433Pkg/` — SoC drivers, libs, `.dec`, `.dsc.inc`
  - `overlay/Platforms/Samsung/gts210wifiPkg/` — Device `.dsc`, `.fdf`, `MemoryMapLib`, `KeypadDeviceLib`, `PlatformBootManagerLib` (`DEBUG`-only `FS_PROBE`), `DeviceBuild.py`
  - `overlay/Resources/Configs/gts210wifi.toml` — `BootShim` & `FD_BASE` config
  - `overlay/Silicium-ACPI/Silicon/Samsung/S5E5433/` & `Platforms/Samsung/gts210wifi/` — draft ACPI tables (disabled in `.fdf` for now)
- **Pinned upstream commits:**
  - `Mu-Silicium`: `f00902f74c0e72fd9ecff3392368e757b3bd5b6e`
  - `Silicium-ACPI`: `84da366b2d797b4605c19d61ebd469309c0dec89`
- **Sync workflow:**
  - Before building in a fresh clone: `./tools/sync_overlay.sh apply`
  - After editing files inside `Mu-Silicium/` and verifying builds: `./tools/sync_overlay.sh pull` (excludes `__pycache__/`, `*.pyc`, `*.zip`, `*.log`) before running `git diff` / `git commit`.
- **Keep upstream `Mu-Silicium` clean:** Only edit the 5 SM-T810 port paths above. Do not modify `BootShim/`, `SiliciumPkg/`, `SamsungPkg/`, `Common/`, `Mu_Basecore/`, or other devices.

---

## 2. Verified Hardware Ground Truth (`SM-T810` / `T810XXS2DTK2`)

> **Important:** `bnuuyloader-t810/README.md` contains a stale `"Awaiting physical first boot"` disclaimer and stale summary addresses. Trust `bnuuyloader-t810/t810/docs/`, `PORTING_SPEC.md`, and verified on-device logs below.

- **SoC & Firmware:** Exynos 5433 (4× Cortex-A53 `MPIDR 0x100..0x103`, boot CPU `0x100` + 4× Cortex-A57 `0x000..0x003`). Strictly **ARMv8.0-A** (no LSE/RCPC/VHE/PAN). Stock S-Boot: **`T810XXS2DTK2`** (32-bit, no TF-A / no PSCI).
- **Chainloader:** [bnuuyloader-t810](https://github.com/BruninTech/bnuuyloader-t810) (`kboot-t810` in `PARAM` `mmcblk0p8`, first `7,340,032` bytes / `0x700000`).
- **Entry State (from `kboot-t810`):** AArch64 **EL1h**, DAIF masked, MMU/caches off, `PC = 0x42000000`, `x0 = 0x5F000000` (DTB PA), 20 s WDT armed at `0x10020000`. `BootShim` relocates UEFI FD to **`FD_BASE = 0x44000000`** (`FD_SIZE = 0x300000`).
- **`CACHE` (`mmcblk0p20`) `T8K1` Slots:**
  - Shrunk ext4 `/cache`: `0..64 MiB` (sectors `0..131071`)
  - **Slot A:** sector **`131072`** (`64 MiB`), **Slot B:** sector **`262144`** (`128 MiB`), each 64 MiB max
  - Header: 4 KiB (`0x1000`), magic `0x314B3854` (`"T8K1"`), version `1`, FNV-1a 64 hashes, FDT `>= 0x1000` bytes (`tools/package_t8k1_uefi.py` handles this with `dtc -S 4096`).
- **Key Verified MMIO & On-Device Facts:**
  - `WDT`: `0x10020000` | `CMU_PERIS`: `0x10040000` (`+0x900 |= BIT17` ungates `PCLK_WDT_APOLLO`)
  - `MCT`: `0x101C0000` (**24 MHz**; `GIC_SPI 102` = INTID `134`)
  - **Verified `WOA_PROBE`:** Once MCT starts, **`CNTPCT_EL0` & `CNTVCT_EL0` tick at 24.000 MHz** (not EL3-locked). **`GICD_ITARGETSR0 = 0x10101010`** → boot CPU (`0x100`) is **GIC CPU interface 4**.
  - `PMU`: `0x105C0000` (`SWRESET +0x400`, `AUTO_WDT_RESET_DISABLE +0x408`, `MASK_WDT_RESET_REQUEST +0x40C`, `INFORM2 +0x808`, `INFORM3 +0x80C`, `PS_HOLD_CONTROL +0x330C`)
  - `GICD/GICC/GICH/GICV`: `0x11001000` / `0x11002000` / `0x11004000` / `0x11006000`
  - `DECON`: `0x13800000` (`UPDATE +0x1410 |= 1`, `TRIGGER +0x2040 = 0xE0000003`); framebuffer `0x67000000` (`2048×1536×4` XRGB8888, `0xC00000` bytes)
  - `pinctrl_alive` (`0x10580000`): Vol Up `gpa2-0`, Vol Down `gpa2-1`, Power `gpa2-7`, Home `gpa0-3`, SD CD `gpa2-4` (active-low; `GPA2PUD` bits `[9:8]` cleared)
  - `pinctrl_imem` (`0x11090000`): `gpf0-7` = microSD `vmmc-en` (driven output low, no pull)
  - `pinctrl_fsys` (`0x15690000`, `exynos5433_pin_banks5`): `gph1 +0x00`, `gpr4 +0x20` (`SD2`), `gpr0..3 +0x40..0xA0`
  - `pinctrl_peric` (`0x14CC0000`, `exynos5433_pin_banks8`): `gpv7 +0x00`, `gpb0 +0x20`, `gpc0..3 +0x40..0xA0`, `gpg0 +0xC0`, `gpd0 +0xE0`, `gpd1 +0x100`, **`gpd2 +0x120`**, `gpd4 +0x140`, `gpd8 +0x160`, `gpd6 +0x180`, `gpd7 +0x1A0`, `gpg1..3 +0x1C0..0x200`
  - `HSI2C0` (`0x14E40000`, `gpd2-0` SDA / `gpd2-1` SCL) → `S2MPS13` (`0x66`, verified **`ID = 0x03`**): `LDO2 = 0x37` (`VDDQ_SD`: 3.3 V `0xF2`, 1.8 V `0xD4`), `LDO17 = 0x46` (`VDD_SD_2.8V`: ON `0xE8`, OFF `0x28`).
  - `MSHC0` (eMMC): `0x15540000` (8-bit, verified 22 GPT partitions) | `MSHC2` (SD): `0x15560000` (4-bit, verified `SDR50` @ 100 MHz)
  - `USB DRD`: `0x15400000` | `USB DRD PHY`: `0x15500000` (uninitialized in UEFI so far)
  - `sec_log`: `0x25FFF000` (`"LOGM"` magic at `0x25FFFFF8`, counter `0x25FFFFFC`, 2 MiB ring `0x26000000`; write `"KBOOT: up"` to satisfy `kboot-t810`'s 2-boot ledger)

---

## 3. Non-Negotiable Safety Rules

1. **NEVER** write or generate instructions targeting `BOOTLOADER`, `EFS`, or `BOTA`.
2. **Preserve `t810.paramrescue`** in `BOOT` (`mmcblk0p9`) & `RECOVERY` (`mmcblk0p10`), and keep `PARAM` writes inside the first `7,340,032` bytes (`0x700000`).
3. **Preserve `S2MPS13` write allowlist:** Only ever write `0x37` (`LDO2`) and `0x46` (`LDO17`). **Never** write BUCKs or display/CPU/SoC LDOs (S-Boot maintains ASV-safe operating points).
4. **NEVER** call `SMC 0x82000401` or `0xC2000401` (permanently locks `SMC 0x82000400` until cold boot).
5. **NEVER** map or read `pinctrl_finger` (`0x14CB0000`, TrustZone secure abort) or `pinctrl_aud` (`0x114B0000`, clock-gated).
6. **NEVER** call `GpioDxe->SetPull()` or `GpioDxe->SetDrive()` on Exynos 5433 (`SamsungPkg/Drivers/GpioDxe/Gpio.h` uses 4-bit masks; Exynos 5433 uses 2-bit PUD/DRV). Use direct `MmioAndThenOr32` preserving unrelated bits.
7. **Do NOT pre-map `0x14CC0000` in `MemoryMapLib.c`** — `GpioDxe` maps it via `PcdGpioCtrlAddr` (`MapMemoryRegion`); pre-mapping breaks `mCtrl[3]`.
8. **Always preserve the `Home` (`gpa0-3`) TWRP escape hatch** in `DeconSimpleFb.c` (`CheckRecoveryEscapeHatch()` before `SecLogMarkKbootUp()`).
9. **Always put bounded timeouts** on every MMIO / I2C / busy-wait loop so boot can never hang.
10. **Never fabricate MMIO addresses, IRQs, or register values.** Verify every constant against `bnuuyloader-t810/`, `omarchy-tab-s2-t810/`, or mainline Linux.

---

## 4. Build, Code & Verification Conventions

```bash
# Build & verify DEBUG (on-screen logs + 4 s console hold + 15 s FS_PROBE on boot failure)
./tools/sync_overlay.sh apply
cd Mu-Silicium && ../.venv-uefi/bin/python3 build_uefi.py -d gts210wifi -r DEBUG && cd ..
python3 tools/package_t8k1_uefi.py --uefi Mu-Silicium/Mu-gts210wifi.bin --output out/slot-uefi-debug-gen1.img --verify

# Build & verify RELEASE (always build RELEASE last so Mu-gts210wifi.bin stays RELEASE)
cd Mu-Silicium && ../.venv-uefi/bin/python3 build_uefi.py -d gts210wifi && cd ..
python3 tools/package_t8k1_uefi.py --uefi Mu-Silicium/Mu-gts210wifi.bin --output out/slot-uefi-release-gen1.img --verify
cp out/slot-uefi-release-gen1.img out/slot-uefi-gen1.img

# Sync verified port edits back into overlay/ before committing
./tools/sync_overlay.sh pull
```

- **Compiler gotchas (`CLANGPDB`):** Builds with `-Wall -Werror` and `-march=armv8-a+crypto`. Avoid unused vars/functions, cast MMIO fields explicitly, and **never use `%llu` in EDK2 `BasePrintLib`** (use `%lu`, `%u`, `%08x`, `%02x`, `%r`, `%a`).
- **Don't call `UnloadImage` after `StartImage`** returns for an `EFI_APPLICATION` (`CoreStartImage` handles it).
- **Boot policy gotcha:** `MsBootPolicy` routes `MshcDxe` (`HW_VENDOR_DP`) under `Internal Storage` (`FilterNoUSB`), not `USB Storage`.
- **Keep docs & commits clean:** Never commit logs, IPs, local paths, `.zip`, `__pycache__/`, or binaries in `out/`.

---

## 5. Next Milestones

1. **Linux 6.12.114 EFI stub boot via rEFInd:** Enable `CONFIG_EFI=y`, `CONFIG_EFI_STUB=y`, `CONFIG_DMI=y` in `omarchy-tab-s2-t810` / `bnuuyloader-t810` kernel config; deliver DTB via `--dtb` (`KbootDtbDxe` at `0x5F000000`) or rEFInd `devicetree`.
2. **USB DRD (`0x15400000`) + PHY (`0x15500000`):** Implement Exynos 5433 USB PHY init (verified against mainline `phy-exynos5-usbdrd.c`) to enable `Mass Storage Mode`, `FFU Mode`, and USB OTG keyboard/storage.
3. **Windows on ARM64 (Win10 / Win11 ≤ 23H2):**
   - Update `ErrataPatchesLib` timer freq from 26 MHz to **24 MHz** (`24000000`).
   - Fix `MADT.aslc` boot CPU GIC interface number to **`4`**.
   - Compile `DSDT.asl` → `DSDT.aml` (`iasl`) and uncomment ACPI components in `gts210wifi.dsc`/`.fdf`.
   - Test single-core WinPE first; for SMP, write a custom Exynos 5433 EL2 PSCI shim (`eret` + SMC trap, never `SMC 0xC2000401`, no `USE_HVC`).
4. **Touchscreen:** Add `synaptics,rmi4` I2C touch input driver for `ConIn` / rEFInd navigation.
