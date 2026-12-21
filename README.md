# mu-silicium-t810

**Project Silicium (`Mu-Silicium`) UEFI overlay port for the Samsung Galaxy Tab S2 9.7 Wi-Fi (`SM-T810` / `gts210wifi`, Exynos 5433 / `S5E5433`).**

Verified booting on **real `SM-T810` hardware (`T810XXS2DTK2`)** via [bnuuyloader-t810](https://github.com/BruninTech/bnuuyloader-t810), powering on the microSD slot through the `S2MPS13` PMIC, and launching **`rEFInd 0.14.2`** at native **`2048×1536`**:

```text
rEFInd Version 0.14.2
Firmware: Project Silicium 1.00
EFI Revision 2.70
Platform: ARM (64 bit); Secure Boot inactive (direct)
Screen Output: Graphics Output (UEFI), 2048x1536
```

This repository tracks the clean `overlay/` (45 port files), packaging/sync tools, and hardware documentation without committing upstream `Mu-Silicium` submodules, build outputs, or personal files.

---

## Requirements & Tested Firmware

| Item | Requirement / Tested Version |
| :--- | :--- |
| **Target Device** | Samsung Galaxy Tab S2 9.7 Wi-Fi (`SM-T810`, codename `gts210wifi`, Wi-Fi-only SKU, Exynos 5433) |
| **Stock Firmware / S-Boot** | **`T810XXS2DTK2`** (required by `bnuuyloader-t810` hook offsets & SHA-256 checks) |
| **Chainloader** | **[bnuuyloader-t810](https://github.com/BruninTech/bnuuyloader-t810)** (`kboot-t810` installed in `PARAM`, with `t810.paramrescue` preserved in `BOOT`/`RECOVERY`, and `/cache` shrunk to `64 MiB`) |
| **Hardware / DTS Reference** | [omarchy-tab-s2-t810](https://github.com/BruninTech/omarchy-tab-s2-t810) |
| **Upstream `Mu-Silicium`** | [Project-Silicium/Mu-Silicium](https://github.com/Project-Silicium/Mu-Silicium) pinned at `f00902f74c0e72fd9ecff3392368e757b3bd5b6e` |
| **Upstream `Silicium-ACPI`** | [Project-Silicium/Silicium-ACPI](https://github.com/Project-Silicium/Silicium-ACPI) pinned at `84da366b2d797b4605c19d61ebd469309c0dec89` |
| **Host Build Tools** | Linux x86_64, `clang`, `lld-link`, `llvm-objcopy`, `dtc`, Python 3 (`venv` + `Mu-Silicium/pip-requirements.txt`), `adb` (and `rsync` optional) |

---

## What Works on Hardware vs. What's Next

| Subsystem | Status | Notes |
| :--- | :--- | :--- |
| **Entry & Watchdog (`BootShim` + `PlatformSecLib`)** | **Working** | Disarms `kboot-t810`'s 20 s WDT (`0x10020000`), ungates `PCLK_WDT_APOLLO`, masks PMU WDT resets, starts 24 MHz MCT, preserves S-Boot's ASV-safe clocks. |
| **Timers & Interrupts (`GICv2` + `MCT`)** | **Working** | `ExynosMctTimerLib`/`Dxe` (24 MHz Global FRC + Comparator 0, INTID 134) + `ArmGicDxe`. `WOA_PROBE` confirmed `CNTPCT_EL0`/`CNTVCT_EL0` tick at **24.000 MHz** once MCT starts, and boot core `MPIDR 0x100` = **GIC CPU interface 4** (`GICD_ITARGETSR0 = 0x10101010`). |
| **Display (`DeconSimpleFbDxe`)** | **Working** | `2048×1536` landscape XRGB8888 (`0x67000000`) with 30 Hz DECON I80 command-mode flush (`DECON_UPDATE`/`DECON_TRIGGER`). |
| **Buttons (`KeypadDeviceLib`)** | **Working** | Vol Up (`gpa2-0`) = Up, Vol Down (`gpa2-1`) = Down, **Power (`gpa2-7`) & Home (`gpa0-3`) short press (`< 800 ms`) = Enter**, long press (`>= 800 ms`) = Esc. |
| **Recovery Escape Hatch** | **Working** | Holding **Home** (`gpa0-3`) during UEFI boot skips logging `"KBOOT: up"`, writes a fallback line to `sec_log`, sets `INFORM3 = 0x12345674`, and warm-reboots straight to S-Boot / **TWRP**. |
| **PMIC & microSD (`S2mps13Pmic` + `MSHC2`)** | **Working** | `S2MPS13` (`ID=0x03` at `0x66`) enables `LDO17` (2.8 V) and `LDO2` (3.3 V ↔ 1.8 V) over `HSI2C0` with an open-drain `gpd2` bit-bang fallback. MicroSD initializes in 1.8 V UHS-I **`SDR50` @ 100 MHz** and mounts GPT/FAT32. |
| **Internal eMMC (`MSHC0`)** | **Working** | Detects internal eMMC and all 22 GPT partitions (`BlkIo=23` eMMC only, `25` with microSD + 1 partition). |
| **External UEFI Apps (`rEFInd 0.14.2`)** | **Working** | Auto-boots `\EFI\BOOT\BOOTAA64.EFI` from microSD (also selectable via **Internal Storage**). |
| **DTB Handoff (`KbootDtbDxe`)** | **Implemented** | Publishes FDT staged at `0x5F000000` to `gFdtTableGuid`. |
| **Reset / Poweroff (`ResetSystemLib`)** | **Implemented** | `PMU SWRESET (0x105C0400)` + `PS_HOLD_CONTROL (0x105C330C)`. |
| **USB (`DWC3` / `USB Storage` / `Mass Storage` / `FFU`)** | **Deferred** | `PlatformUsbfnLibNull` is active (needs Exynos 5433 `usbphy@15500000` init). |
| **Touchscreen (`synaptics,rmi4`)** | **Deferred** | Navigate UEFI/rEFInd with physical buttons for now. |
| **Linux 6.12.114 EFI Stub & Windows on ARM64** | **Next** | Linux needs `CONFIG_EFI=y`, `CONFIG_EFI_STUB=y`, `CONFIG_DMI=y`. WoA64 (Win10 / Win11 ≤ 23H2, ARMv8.0-A) is hardware-feasible with 24 MHz `ErrataPatchesLib`, compiled `DSDT.aml`, MADT GIC interface `4`, and a custom Exynos 5433 EL2 PSCI shim for SMP. |
| **Cameras, Sensors, Charging/Battery, Audio, Wi-Fi/BT, Haptics, Everything Else** | **Untested / Not Implemented** | Not tested or implemented in UEFI (including cameras, `SM5703` charging/fuel gauge, `WM1814` audio, `BCM4358` Wi-Fi/Bluetooth, IMU/ALS/magnetometer/Hall sensors, touchkeys, haptics, and RTC). |

> **Testing scope:** Only the **Working** items above (UEFI boot/WDT/MCT/GIC, `2048×1536` screen, physical buttons + Home recovery escape hatch, `S2MPS13` SD rails, internal eMMC detection, microSD `SDR50` + FAT32, and `rEFInd 0.14.2`) have been verified on real `SM-T810` hardware. Everything else (cameras, sensors, charging/battery, audio, Wi-Fi/Bluetooth, haptics, touchscreen, USB, Linux EFI boot, Windows on ARM64) is **untested or not yet implemented**.

---

## Key Fixes & Troubleshooting

- **Tablet resets ~20 s after entering UEFI:** `kboot-t810` arms the Apollo watchdog (`0x10020000`) for 20 s before entering EL1. `PlatformSecLib` ungates `PCLK_WDT_APOLLO` (`0x10040900 |= BIT17`), disables `WTCON` bits `5|2|0`, clears `WTCLRINT` (`+0x0C`), and masks PMU WDT resets (`0x105C0408` and `0x105C040C` bits `24|23`).
- **Stuck booting UEFI / can't enter TWRP:** `kboot-t810` runs on both normal and recovery boots because S-Boot draws `logo.jpg` on both. Hold **Home** (`gpa0-3`) during UEFI startup — `DeconSimpleFbDxe` omits `"KBOOT: up"` and reboots with `INFORM3 = 0x12345674`, dropping back to TWRP.
- **No Enter key in Boot Manager:** Both **Power** (`gpa2-7`) and **Home** (`gpa0-3`) send `ENTER` on short press (`< 800 ms`) and `ESC` on long press (`>= 800 ms`).
- **MicroSD unpowered / `HSI2C0` `MASTER_ST_LOSE` (`TRANS=0x0002000C`):** Fixed by correcting `pinctrl_fsys` (`exynos5433_pin_banks5`) and `pinctrl_peric` (`exynos5433_pin_banks8`, `gpd2 = 0x120`) bank offsets in `GpioBank.c`, adding `[Depex] gEfiGpioProtocolGuid` to `PlatformMshcLib.inf`, setting `HSI2C_FUNC_MODE_I2C` + 100 kHz Standard-mode timings, and adding a strict open-drain `gpd2-0`/`gpd2-1` bit-bang fallback in `S2mps13Pmic.c`. Writes are strictly allowlisted to `LDO2` (`0x37`) and `LDO17` (`0x46`) only.
- **MicroSD doesn't boot under `USB Storage`:** `MsBootPolicy` classifies `MshcDxe` (`HW_VENDOR_DP`) as non-USB, so microSD boots automatically or via **Internal Storage** — not **USB Storage**.
- **MicroSD has 0-byte `BOOTAA64.EFI` / `Failed to Find an Operating System!`:** Always run `sync && umount` after writing to FAT32. The `DEBUG` build includes `FS_PROBE` (`PlatformBootManagerLib`) which holds for 15 s on boot failure and prints mounted handles, directory contents, file size, PE header, `LoadImage`, and `StartImage` statuses.
- **Wrong `CACHE` offset when flashing:** `CACHE` (`mmcblk0p20`) keeps the shrunk 64 MiB ext4 `/cache` at offset `0`. **Slot A** starts at sector **`131072`** (`64 MiB`), **Slot B** starts at sector **`262144`** (`128 MiB`). `tools/package_t8k1_uefi.py` automatically compiles a 4 KiB-minimum FDT (`dtc -S 4096`) and patches `BootShim`'s ARM64 `Image` header (`text_offset=0`, `image_size`).

---

## Build, Package & Flash

### 1. Clone Upstream `Mu-Silicium` & Apply Overlay

```bash
git clone --recursive https://github.com/Project-Silicium/Mu-Silicium.git
git -C Mu-Silicium checkout f00902f74c0e72fd9ecff3392368e757b3bd5b6e
git -C Mu-Silicium/Silicium-ACPI checkout 84da366b2d797b4605c19d61ebd469309c0dec89

./tools/sync_overlay.sh apply

python3 -m venv .venv-uefi
.venv-uefi/bin/pip install -r Mu-Silicium/pip-requirements.txt
```

### 2. Build & Package (`RELEASE` or `DEBUG`)

```bash
cd Mu-Silicium
../.venv-uefi/bin/python3 build_uefi.py -d gts210wifi           # or -r DEBUG
cd ..

python3 tools/package_t8k1_uefi.py \
  --uefi Mu-Silicium/Mu-gts210wifi.bin \
  --output out/slot-uefi-gen1.img \
  --verify
```

### 3. Flash Safely to `CACHE` Slot A (from TWRP)

> **Safety Warning:** **NEVER** write to `BOOTLOADER`, `EFS`, or `BOTA`. Keep `t810.paramrescue` intact in `BOOT` and `RECOVERY`, and keep `PARAM` writes strictly within the first `7,340,032` bytes via `bnuuyloader-t810`.

```bash
adb push out/slot-uefi-gen1.img /tmp/slot-uefi-gen1.img
adb shell "dd if=/tmp/slot-uefi-gen1.img of=/dev/block/platform/15540000.dwmmc0/by-name/CACHE bs=512 seek=131072 conv=notrunc,fsync && sync"
adb reboot
```

*(Use `seek=262144` for Slot B. To copy `rEFInd` onto a GPT FAT32 microSD card, place `refind_aa64.efi` at `/EFI/BOOT/BOOTAA64.EFI`, copy `refind.conf` and `icons/`, and always run `sync && umount` before rebooting.)*

---

## Repository Layout

```text
.
├── AGENTS.md                  # AI / vibecoding instructions, safety rules & hardware ground truth
├── LICENSE                    # BSD-2-Clause-Patent (upstream Project Silicium / Mu / EDK2 + port)
├── LINUX_UEFI_BOOT.md         # On-device testing, rEFInd setup, and Linux EFI stub guide
├── PORTING_SPEC.md            # Verified SM-T810 memory map, MMIO/IRQ table, and architecture notes
├── README.md                  # This file
├── overlay/                   # Exact 45 SM-T810 port files overlaid onto Mu-Silicium/
│   ├── Platforms/Samsung/gts210wifiPkg/
│   ├── Resources/Configs/gts210wifi.toml
│   ├── Silicium-ACPI/
│   └── Silicon/Samsung/S5E5433Pkg/
└── tools/
    ├── package_t8k1_uefi.py   # Packages Mu-gts210wifi.bin into a verified T8K1 CACHE slot image
    └── sync_overlay.sh        # Copies overlay/ <-> Mu-Silicium/ cleanly
```

---

## Licenses & Credits

| Component | License | Notes |
| :--- | :--- | :--- |
| **This repository (`overlay/`, `tools/`, docs)** | **BSD-2-Clause-Patent** | See [`LICENSE`](LICENSE). Matches Project Silicium / Project Mu / EDK2. |
| **[Project-Silicium/Mu-Silicium](https://github.com/Project-Silicium/Mu-Silicium)** | **BSD-2-Clause / BSD-2-Clause-Patent** | Upstream UEFI base (`f00902f74c0e72fd9ecff3392368e757b3bd5b6e`). |
| **[bnuuyloader-t810](https://github.com/BruninTech/bnuuyloader-t810)** | **MIT** | `Copyright (c) 2026 meowybnuuy`. Chainloader / `T8K1` format & `T810XXS2DTK2` hooks. |
| **[omarchy-tab-s2-t810](https://github.com/BruninTech/omarchy-tab-s2-t810)** | **GPL-2.0** | Referenced for DTS, pinmux, and Exynos 5433 hardware documentation (not bundled). |
| **[Project-Silicium/Carbon-Hypervisor](https://github.com/Project-Silicium/Carbon-Hypervisor)** | **GPL-2.0** | Referenced for EL2/WoA64 feasibility analysis only (not bundled). |
| **rEFInd** (optional test bootloader) | **GPL-3.0** | Downloaded separately onto microSD; not bundled in this repository. |
