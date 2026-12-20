# Project Silicium (`Mu-Silicium`) Porting Specification — Samsung Galaxy Tab S2 9.7 Wi-Fi (`SM-T810` / `gts210wifi`)

**Target Hardware:** Samsung Galaxy Tab S2 9.7 Wi-Fi (`SM-T810`, codename `gts210wifi`, rev 6, Wi-Fi-only SKU)  
**SoC:** Samsung Exynos 5433 (`S5E5433`) — 4× Cortex-A53 (`MPIDR 0x100..0x103`, boot CPU `0x100`) + 4× Cortex-A57 (`MPIDR 0x000..0x003`), ARMv8.0-A (no LSE, no RCPC, no VHE, no PAN)  
**Stock Bootloader:** S-Boot `T810XXS2DTK2` (`0x23DE2000`, AArch32 SVC mode) + EL3 Monitor (`0x02024000`, no PSCI / no SMCCC / no TF-A)  
**Chainloader:** `bnuuyloader-t810` (`kboot-t810` / `kboot-t810-splash` via `PARAM` CVE-2026-21155 → `CACHE` `T8K1` slots) — verified working on physical hardware.

> **Repository Discrepancy Note:** Top-level `bnuuyloader-t810/README.md:55,135` and `CHANGELOG.md:7` list stale summary addresses (`0x0204c7f0`, `0x4601b000`, `0x0206008c`, `0x0206ba78`), and `bnuuyloader-t810/README.md` contains a stale `"Awaiting physical first boot"` disclaimer. Authoritative verified addresses come from `bnuuyloader-t810/t810/docs/FINDINGS.md`, `t810/docs/SMP-MONITOR.md`, `t810/loader/scripts/`, `t810/loader/stage2/`, and `omarchy-tab-s2-t810/kernel/patches/`.

---

## 1. Boot Chain & Payload Handoff (`kboot-t810` → `Mu-Silicium`)

1. **S-Boot & `PARAM` (`mmcblk0p8`, sector `92160`, 8 MiB):**
   - `T810XXS2DTK2` decodes `logo.jpg` from `PARAM`. CVE-2026-21155 triggers in `FILE_BUFFER` (`0x24200000`), jumping to ARM32 `kboot` at `0x24220100` (`bnuuyloader-t810/t810/docs/FINDINGS.md:30,48,203-211`).
   - **7 MiB Extent Rule:** S-Boot overwrites `PARAM` environment data at `>= 0x700000` (`7,340,032` bytes). Only the first `7,340,032` bytes belong to the loader (`bnuuyloader-t810/t810/docs/FINDINGS.md:350-358`, `t810/tools/t810-arm64-install:37`).
   - **Rescue Guard:** `BOOT` (`mmcblk0p9`) and `RECOVERY` (`mmcblk0p10`) hold `t810.paramrescue` to restore `PARAM` (`t810/rescue/0001-the-loader-s-rescue.patch`). Never write to `BOOTLOADER`, `EFS`, or `BOTA`.
2. **Two-Boot Watchdog Ledger (`sec_log`):**
   - `kboot` writes `"KBOOT: try: the arm64 kernel of CACHE is tried this boot\n"` into `sec_log` (`0x26000000`, header magic `"LOGM"` at `0x25FFFFF8`, 32-bit write counter at `0x25FFFFFC`, 2 MiB ring `0x200000`) (`t810/loader/scripts/split_source.py:516-595`).
   - Unless the payload writes `"KBOOT: up"` into `sec_log`, the next two boots fall back to S-Boot (`split_source.py:552-586`). **`DeconSimpleFbDxe` writes `"KBOOT: up"` automatically once GOP is up.**
3. **`CACHE` Partition (`mmcblk0p20`, sector `6553600`, 200 MiB = `409600` sectors):**
   - First 64 MiB (`131072` sectors): shrunk ext4 `/cache` (`build_ffree.py:89-90`).
   - **Slot A:** rel sector `131072` (abs `6684672`), `64 MiB` (`0x4000000` B) (`build_ffree.py:91-92`).
   - **Slot B:** rel sector `262144` (abs `6815744`), `64 MiB` (`0x4000000` B) (`build_ffree.py:91-92`).
   - **Header (`0x1000` bytes = 4 KiB, 14 × `uint32_t` LE, zero-padded to `0xFFF`):**
     - `0x00`: `magic = 0x314B3854` (`"T8K1"`)
     - `0x04`: `version = 1`
     - `0x08`: `generation` (`!= 0`, higher wins)
     - `0x0C`: `flags = 0`
     - `0x10`: `image_bytes` (`> 0`, `% 512 == 0`)
     - `0x14`: `image_at = 0x42000000` (`KERNEL_AT`)
     - `0x18`: `dtb_bytes` (`> 0`, `% 512 == 0`)
     - `0x1C`: `dtb_at = 0x5F000000` (`DTB_AT`)
     - `0x20`: `image_fnv` (`uint64_t` FNV-1a 64 over padded image)
     - `0x28`: `dtb_fnv` (`uint64_t` FNV-1a 64 over padded DTB)
     - `0x30`: `header_fnv` (`uint64_t` FNV-1a 64 over `0x00..0x2F`)
     - FNV-1a 64 parameters: offset basis `0xCBF29CE484222325`, prime `0x100000001B3` (`t810/loader/scripts/build_slot.py:44-88`, `t810/loader/stage2/stage2.c:88-94,213-266`).
     - Capacity constraint: `0x1000 + image_bytes + dtb_bytes <= 0x4000000` and `0x42000000 + image_size <= 0x5F000000`.
4. **ARM64 Entry State (`t810/loader/stage2/boot_el1.S:17-73`):**
   - `kboot` switches via `SMC 0x82000400` to EL2 (`a64_sreset.S` `0x24222000` → `stage2` `0x24224000`), sets `INFORM2 (0x105C0808) = 0x12345678`, `INFORM3 (0x105C080C) = 0x12345670`, arms a **20-second WDT (`0x10020000`, `WTCON = 0xFF39`, `WTDAT = WTCNT = 40680`)**, cleans/invalidates L1/L2 D-caches, disables MMU/D$/I$ in `SCTLR_EL1`, and `eret`s to **AArch64 EL1h** (`SPSR = 0x3C5`, DAIF masked):
     - `PC = 0x42000000` (payload MUST have ARM64 `Image` header: `magic = "ARM\x64"` at `+0x38`, `text_offset = 0` at `+0x08`, valid `image_size` at `+0x10`; note `BootShim` relocates `FD` from `_Payload` to `FD_BASE = 0x44000000` and branches to `0x44000000`)
     - `x0 = 0x5F000000` (DTB PA loaded by `kboot`), `x1 = x2 = x3 = 0`
     - `SP_EL1`: uninitialized (`SiliciumPkg/Sec` initializes stack at `PcdCPUCoresStackBase = 0x44300000`)
     - **`PlatformSecLib` MUST disarm `0x10020000` WDT immediately** (otherwise SoC resets after 20 s).
   - **Critical EL3 Lockout Rule:** Never invoke `SMC 0x82000401` or `0xC2000401` — it permanently locks `SMC 0x82000400` until cold boot (`t810/docs/FINDINGS.md:737,745`, `t810/docs/SMP-MONITOR.md:451-455`). `SCR_EL3.HCE == 0`, so `HVC` is UNDEFINED from EL1.

---

## 2. Physical Memory Map (3 GiB LPDDR3: `0x20000000..0xE0000000`)

- **Usable OS DRAM Range (`0x20000000..0xDE980000`, `0xBE980000` B = `3,197,107,712` B):**
  6 DTS banks: `0x20000000 + 0x20000000`, `0x40000000 + 0x20000000`, `0x60000000 + 0x20000000`, `0x80000000 + 0x20000000`, `0xA0000000 + 0x20000000`, `0xC0000000 + 0x1E980000` (`omarchy-tab-s2-t810/kernel/patches/t810-bringup/0006-*.patch:1396-1404`, `bnuuyloader-t810/t810/docs/KERNEL-CONFIG.md:350-352`).
- **TZSW / EL3 Secure Carveout (`0xDEC80000..0xDFFFFFFF`, 19.5 MiB):** Above `0xDE980000` (`t810/docs/SMP-MONITOR.md:359-364`).

| Region Name | Base | Length | Type / Cache | Source Citation |
|---|---|---|---|---|
| `SBoot Runtime` | `0x23DE2000` | `0x0131E000` | `Reserv`, `WB` | Covers S-Boot (`0x23DE2000..0x241B0000`), `FILE_BUFFER` (`0x24200000`), `DECODE_BUFFER` (`0x24300000`), `DRAM_HEAP` (`0x24F00000..0x250FFFFF`) (`FINDINGS.md:30,48-49`) |
| `SecLog` | `0x25FFF000` | `0x00201000` | `Reserv`, `UC` | `sec_log` header `0x25FFFFF8` (`"LOGM"`), counter `0x25FFFFFC`, 2 MiB ring `0x26000000` (`0006` patch:1470-1473, `FINDINGS.md:74-76`) |
| `SecTimaLog` | `0x26202000` | `0x00200000` | `Reserv`, `WB` | `0006` patch:1499-1502 |
| `SecAvcLog` | `0x26404000` | `0x00040000` | `Reserv`, `WB` | `0006` patch:1504-1507 |
| `Ramoops` | `0x26446000` | `0x00100000` | `Reserv`, `WB` | `0006` patch:1487-1495 |
| `kboot Handoff` | `0x40000000` | `0x00004000` | `Reserv`, `WB` | `0x40000000..0x4000303F` staging & `T8KR` (`split_source.py:667-807`) |
| `UEFI FD` | `0x44000000` | `0x00300000` | `BsData`, `WB` | Above `kboot` `Image` load at `0x42000000` (allows up to 32 MiB image without overlap) |
| `UEFI Stack` | `0x44300000` | `0x00040000` | `BsData`, `WB` | `PcdCPUCoresStackBase = 0x44300000`, `256 KiB` |
| `DXE Heap` | `0x44340000` | `0x05CC0000` | `Conv`, `WB` | ~92.75 MiB DXE pool (`0x44340000..0x49FFFFFF`) |
| `kboot DTB` | `0x5F000000` | `0x00100000` | `Reserv`, `WB` | Preserves `kboot` DTB (`DTB_AT = 0x5F000000`) until `KbootDtbDxe` copies it |
| `Display Reserved` | `0x67000000` | `0x00C00000` | `MEM_RES/Reserv`, `WT` | `ANA38401` `2048×1536×4` framebuffer (`0006` patch:1419-1426, `FINDINGS.md:53`) |
| `kboot EL2` | `0x90000000` | `0x00020000` | `Reserv`, `WB` | `kboot` EL2 page tables & stack (`a64_sreset.S:77-83,278-280`) |
| `ION Carveout 0` | `0xCF900000` | `0x0E700000` | `Reserv`, `WB` | `0006` patch:1515-1523 |
| `ION Carveout 1` | `0xDE800000` | `0x00120000` | `Reserv`, `WB` | `0006` patch:1515-1523 |

---

## 3. Verified Exynos 5433 / `gts210wifi` MMIO, IRQs, Display & GPIO Map

| Block | Base | Size | Key Registers / IRQs / Notes | Citation |
|---|---|---|---|---|
| `SYSRAM_NS` | `0x0207B000` | `0x1000` | `+0x1C` secondary boot PA; `+0x28..0x44` boot flags | `SMP-MONITOR.md:31,277-293`, `0006` patch:1600-1603 |
| `Chip Info` | `0x10000000` | `0x1000` | `EXYNOS5433_SOC_ID = 0xE5433000`; ASV fuses `0x10004000` | `HARDWARE_MAP.md:66`, `0019` patch:193-196 |
| `WDT` | `0x10020000` | `0x1000` | `WTCON +0x0`, `WTDAT +0x4`, `WTCNT +0x8`, `WTCLRINT +0xC`; `GIC_SPI 101` | `0006` patch:1634-1642, `stage2.c:334-343` |
| `CMU_PERIS` | `0x10040000` | `0x1000` | `ENABLE_PCLK_PERIS +0x900` (`BIT17` = `PCLK_WDT_APOLLO` ungate before touching `0x10020000`) | `HARDWARE_MAP.md:75`, `exynos5433.dtsi` |
| `MCT` | `0x101C0000` | `0x1000` | **24 MHz** (`xxti`); `G_CNT_L +0x100`, `G_CNT_U +0x104`, `G_COMP0_L +0x200`, `G_COMP0_U +0x204`, `G_TCON +0x240` (`BIT8` FRC start, `BIT0` COMP0 en, `BIT1` COMP0 auto-inc), `G_INT_CSTAT +0x244`, `G_INT_ENB +0x248`, `G_WSTAT +0x24C`; `GIC_SPI 102` (G0 = INTID **134**) | `HARDWARE_MAP.md:62`, `WATCHDOG.md:89-90`, `exynos5433.dtsi:805`, `exynos_mct.c` |
| `pinctrl_alive` | `0x10580000` | `0x1000` | `gpa0 +0x00`, `gpa1 +0x20`, `gpa2 +0x40`, `gpa3 +0x60` | `HARDWARE_MAP.md:98`, `pinctrl-exynos-arm64.c` |
| `PMU` | `0x105C0000` | `0x10000` | `SWRESET +0x400`, `RST_STAT +0x404`, `AUTOMATIC_WDT_RESET_DISABLE +0x408`, `MASK_WDT_RESET_REQUEST +0x40C`, `INFORM2 +0x808`, `INFORM3 +0x80C`, `PS_HOLD_CONTROL +0x330C` (`~BIT8` poweroff) | `SMP_BRINGUP.md:55-59`, `stage2.c:273-290`, `0006` patch:2035-2049 |
| `GICD` | `0x11001000` | `0x1000` | GIC-400 (GICv2) Distributor (`GICD_ITARGETSR0` measured `0x10101010` → boot CPU is GIC interface **4**) | `HARDWARE_MAP.md:61`, `exynos5433.dtsi:938`, on-device `WOA_PROBE` |
| `GICC` | `0x11002000` | `0x2000` | GIC-400 CPU Interface | `exynos5433.dtsi:938` |
| `GICH` | `0x11004000` | `0x2000` | GIC-400 Hypervisor Interface | `exynos5433.dtsi:938` |
| `GICV` | `0x11006000` | `0x2000` | GIC-400 Virtual CPU Interface | `exynos5433.dtsi:938` |
| `pinctrl_imem` | `0x11090000` | `0x1000` | `gpf0 +0x00` (`gpf0-7` = microSD `vmmc-en`, driven low, no pull) | `HARDWARE_MAP.md:104`, `t810-sdcard/0001` |
| `Decon` | `0x13800000` | `0x4000` | `DECON_UPDATE +0x1410` (`\|= 1`), `DECON_TRIGGER +0x2040` (`= 0xE0000003`) | `stage2.c:29-30`, `src/fb.c:9-10` |
| `pinctrl_peric` | `0x14CC0000` | `0x1000` | `exynos5433_pin_banks8`: `gpv7 +0x00`, `gpb0 +0x20`, `gpc0..3 +0x40..0xA0`, `gpg0 +0xC0`, `gpd0 +0xE0`, `gpd1 +0x100`, `gpd2 +0x120`, `gpd4 +0x140`, `gpd8 +0x160`, `gpd6 +0x180`, `gpd7 +0x1A0`, `gpg1..3 +0x1C0..0x200` | `HARDWARE_MAP.md:105`, `pinctrl-exynos-arm64.c` |
| `HSI2C0` | `0x14E40000` | `0x1000` | `S2MPS13` PMIC `@ 0x66` (`ID = 0x03`, `LDO2 = 0x37`, `LDO17 = 0x46`); `gpd2-0` = SDA, `gpd2-1` = SCL (`FUNC_2`, pull-up) | `HARDWARE_MAP.md:118,141`, `exynos5433-pinctrl.dtsi`, on-device `S2MPS13` probe |
| `USB DRD` | `0x15400000` | `0x10000` | Synopsys DWC3, `GIC_SPI 231`; PHY `0x15500000`, PMU `0x105C0704` | `HARDWARE_MAP.md:154-158`, `DT_M2.md:151` |
| `MSHC` (eMMC) | `0x15540000` | `0x2000` | `dw_mmc` 8-bit, `sdr-timing = <0 3>`, `ciu-div = <3>`; HS400 reset: `0x110 &= ~3`, `0x180 = 0x00131500`, `0x188 = 0x00020040`, `TMOUT(0x14) = ~0` | `HARDWARE_MAP.md:147`, `t810-bringup/0003` & `0006` |
| `MSHC2` (SD) | `0x15560000` | `0x2000` | `dw_mmc` 4-bit, `sdr-timing = <1 2>`, `ciu-div = <3>`; CD `gpa2-4` active-low, `vmmc-en` `gpf0-7`, `LDO17` 2.8 V + `LDO2` 3.3 V / 1.8 V (`SDR50` 100 MHz verified) | `HARDWARE_MAP.md:148`, `t810-sdcard/0001` |
| `pinctrl_fsys` | `0x15690000` | `0x1000` | `exynos5433_pin_banks5`: `gph1 +0x00`, `gpr4 +0x20` (`SD2`), `gpr0..3 +0x40..0xA0` | `HARDWARE_MAP.md:103`, `pinctrl-exynos-arm64.c` |
| **Forbidden** | `0x14CB0000` | — | `pinctrl_finger` (TrustZone secure: aborts!); `0x114B0000` `pinctrl_aud` (clock-gated) | `t810-sleep/0002` patch:34-56 |

- **Display (`ANA38401`):** `2048×1536` landscape, `32 bpp`, stride `8192` bytes, `PixelBlueGreenRedReserved8BitPerColor` (`0x00RRGGBB` LE / `[B, G, R, 0x00]`), base `0x67000000`, size `0xC00000` (`FINDINGS.md:53`, `0006` patch:1419-1460).
- **Buttons (`pinctrl_alive`, active-low):** Volume Up = `gpa2-0`, Volume Down = `gpa2-1`, Power = `gpa2-7`, Home = `gpa0-3` (`0006` patch:318-356).
- **`GpioDxe` Note:** `SamsungPkg/Drivers/GpioDxe/Gpio.h:45-52` uses 4-bit `PULL`/`DRV` fields, while Exynos 5433 uses 2-bit `PUD`/`DRV`; `GpioGetState()` (`dat` at `+0x04`) and `GpioSetFunction()` (`con` at `+0x00`) are 100% compatible, so never invoke `SetPull`/`SetDrive` on Exynos 5433.

---

## 4. Architecture Decisions & OS Boot Feasibility

1. **UEFI Timer Replacement (`ExynosMctTimerLib` + `ExynosMctTimerDxe`):** Because S-Boot leaves `CNTFRQ_EL0 == 0` and `CNTPCT_EL0` stopped (`FINDINGS.md:447`), `ArmArchTimerLib` and `ArmPkg/Drivers/TimerDxe` hang. `S5E5433Pkg` replaces both with MCT (`0x101C0000`, 24 MHz) Global FRC + Comparator 0 (`GIC_SPI 102` = INTID 134).
2. **Display Refresh (`DeconSimpleFbDxe`):** The `ANA38401` panel runs in MIPI-DSI I80 command mode; `DeconSimpleFbDxe` flushes `FrameBufferGopBlt()` and runs a 30 Hz timer calling `DECON_UPDATE |= 1; DECON_TRIGGER = 0xE0000003` so all GOP/UI and `FrameBufferSerialPortLib` output renders immediately.
3. **Linux Boot (`omarchy-tab-s2-t810` 6.12.114):**
   - `KbootDtbDxe` validates and publishes the live DTB staged by `kboot` at `0x5F000000` under `gFdtTableGuid`, or an EFI bootloader (GRUB2 / `systemd-boot`) can load a `.dtb` from a FAT32 ESP on eMMC/microSD.
   - To boot `omarchy-tab-s2-t810`'s Linux 6.12.114 `Image` directly via UEFI, the kernel config only needs `CONFIG_EFI=y`, `CONFIG_EFI_STUB=y`, `CONFIG_DMI=y` added (keeping `exynos_mct` + `smp_exynos5433` + `syscon` reboot/poweroff).
4. **Windows on ARM64 & `Carbon-Hypervisor` Feasibility (Phase 4 Analysis):**
   - **OS Ceiling:** Strictly ARMv8.0-A → maximum Windows 10 ARM64 or Windows 11 **≤ 23H2** (24H2+ requires ARMv8.1 LSE/LRCPC).
   - **ARM Generic Timer (`CNTPCT_EL0` / `CNTVCT_EL0`) — Verified Ticking at 24 MHz:** Early EL2 handoff left `CNTFRQ_EL0 == 0` and `CNTPCT_EL0` stopped (`FINDINGS.md:447`), but on-device `WOA_PROBE` after `PlatformSecLib` starts MCT (`0x101C0240 |= BIT8`) confirmed **both `CNTPCT_EL0` and `CNTVCT_EL0` tick at 24.000 MHz** (e.g., `d=120113` / `d=120109` over 5 ms — NOT locked by EL3). On-device `GICD_ITARGETSR0 = 0x10101010` also confirmed the boot core (`MPIDR 0x100`) is **GIC CPU interface 4**. Windows on ARM64 (Win10 / Win11 ≤ 23H2) is therefore hardware-feasible once `ErrataPatchesLib` is updated from **26 MHz** (`25952256`/`26000000`) to **24 MHz** (`24000000`), `DSDT.aml` is compiled with `iasl`, and `MADT.aslc` uses GIC CPU interface `4`.
   - **EL2 Hypervisor (`Carbon-Hypervisor`):** Stock `Carbon-Hypervisor` (`arch/arm64/start.S:29-32`, `psci/psci.c`) **cannot** be used unmodified on Exynos 5433 because: (a) it exits EL2 via `SMC 0xC2000401`, which permanently locks `SMC 0x82000400` on Exynos 5433; (b) it delegates `PSCI_CPU_ON` to EL3, which has no PSCI on Exynos 5433. A custom Exynos 5433 EL2 hypervisor must instead drop to EL1 via `eret` (leaving `HCR_EL2 = RW | TSC`), trap PSCI **SMCs** (`FADT.ArmBootArch = ARM_PSCI_COMPLIANT`, no `USE_HVC` because `SCR_EL3.HCE == 0`), and implement `PSCI_CPU_ON` natively via `PMU (0x105C2000 + 0x80*n)` + `SYSRAM_NS+0x1C` + AArch32→`SMC 0x82000400`→EL2→EL1 trampoline.
