# Booting Linux (`omarchy-tab-s2-t810`) & Safe On-Device Testing on SM-T810

## 1. Current Hardware Bring-Up Status in UEFI

| Subsystem | Status | Notes |
|---|---|---|
| **Boot Entry (`BootShim` + `PlatformSecLib`)** | **Verified on Hardware** | Disarms `kboot-t810`'s 20 s WDT (`0x10020000`, ungates `PCLK_WDT_APOLLO` at `0x10040900 |= BIT17`, masks PMU resets `0x105C0408`/`0x105C040C`), starts MCT FRC (`0x101C0000`), triggers DECON (`0x13800000`). Preserves S-Boot's ASV-safe operating points. |
| **Timers & Interrupts (`GICv2` + `MCT`)** | **Verified on Hardware** | `ArmGicDxe` (`0x11001000`/`0x11002000`), `ExynosMctTimerLib` + `ExynosMctTimerDxe` (24 MHz MCT Global FRC + Comparator 0 on `GIC_SPI 102` / INTID 134). On-device `WOA_PROBE` also confirmed `CNTPCT_EL0`/`CNTVCT_EL0` tick at 24.000 MHz once MCT starts, and `GICD_ITARGETSR0 = 0x10101010` (boot core = GIC CPU interface 4). |
| **Display (`DeconSimpleFbDxe`)** | **Verified on Hardware** | `2048×1536` landscape XRGB8888 (`0x67000000`, `0xC00000`) with 30 Hz DECON I80 command-mode flush (`DECON_UPDATE`/`DECON_TRIGGER`), `KBOOT: up` write to `sec_log` (`0x25FFF000`), and **Home** (`gpa0-3`) TWRP recovery escape hatch. |
| **Buttons (`KeypadDeviceLib`)** | **Verified on Hardware** | Active-low `pinctrl_alive` (`0x10580000`): Vol Up (`gpa2-0`) = Up, Vol Down (`gpa2-1`) = Down, Power (`gpa2-7`) & Home (`gpa0-3`) short press (`< 800 ms`) = Enter, long press (`>= 800 ms`) = Esc. |
| **Storage (`MshcDxe` + `PlatformMshcLib` + `S2mps13Pmic`)** | **Verified on Hardware** | Internal eMMC (`0x15540000`, 8-bit, HS400 DQS/DLINE reset; all 22 GPT partitions detected). MicroSD (`0x15560000`, 4-bit, `gpa2-4` CD, `gpf0-7` `vmmc-en`, `S2MPS13` `ID=0x03` enabling `LDO17` 2.8 V + `LDO2` 3.3 V ↔ 1.8 V over `HSI2C0` with open-drain `gpd2` bit-bang fallback) runs in 1.8 V UHS-I `SDR50` at 100 MHz and mounts GPT/FAT32. |
| **External UEFI Apps (`rEFInd 0.14.2`)** | **Verified on Hardware** | Boots `\EFI\BOOT\BOOTAA64.EFI` off microSD automatically (and via **Internal Storage** in Boot Manager). Confirmed **Firmware: Project Silicium 1.00 / EFI Revision 2.70 / ARM (64 bit) / 2048×1536**. |
| **DTB Handoff (`KbootDtbDxe`)** | **Implemented** | Validates FDT staged by `kboot-t810` at `0x5F000000` and installs it into the UEFI Configuration Table (`gFdtTableGuid`). |
| **Reset / Poweroff (`ResetSystemLib`)** | **Implemented** | Cold/Warm reset via `PMU SWRESET (0x105C0400)` with `INFORM2/3`; shutdown via `PS_HOLD_CONTROL (0x105C330C) &= ~BIT8`. |
| **USB Gadget / Host & Touchscreen** | **Deferred** | `PlatformUsbfnLibNull` active (Exynos 5433 `usbphy@15500000` & `CMU_FSYS` register offsets require mainline `phy-exynos5-usbdrd.c` verification). No Exynos xHCI host or `synaptics,rmi4` I2C touch driver exists in `Mu-Silicium`; navigate UEFI UI with Volume Up/Down/Power/Home buttons. |

---

## 2. Making `omarchy-tab-s2-t810` Linux 6.12.114 Bootable via UEFI

Currently, `bnuuyloader-t810/t810/kernel/config/.config` has `# CONFIG_EFI is not set` (line 519) because `kboot-t810` jumps directly to an uncompressed ARM64 `Image`. To boot the same Linux 6.12.114 kernel from UEFI (either directly as an EFI application or via `systemd-boot` / `GRUB2`):

1. **Add EFI Stub support to the kernel config** (on top of `config-arm64.changes` / `config-arm64.local`):
   ```kconfig
   CONFIG_EFI=y
   CONFIG_EFI_STUB=y
   CONFIG_DMI=y
   ```
   *(Keep `CONFIG_ARM64_EXYNOS5433_SMP=y`, `CONFIG_CLKSRC_EXYNOS_MCT=y`, `CONFIG_POWER_RESET_SYSCON=y`, `CONFIG_POWER_RESET_SYSCON_POWEROFF=y`, and `CONFIG_SERIAL_SAMSUNG_CONSOLE=n` unchanged. Note: if booting via UEFI, set `CONFIG_CMDLINE_FROM_BOOTLOADER=y` and pass `/chosen/bootargs` in the DTB staged in the `CACHE` slot, or in `systemd-boot`/`GRUB2`.)*

2. **DTB Delivery (two supported options):**
   - **Automatic (`KbootDtbDxe`, zero ESP config needed):** Pass the real `gts210wifi-daily.dtb` (from `bnuuyloader-t810`) to `--dtb` when packaging the `T8K1` UEFI slot:
     ```bash
     python3 tools/package_t8k1_uefi.py \
       --uefi Mu-Silicium/Mu-gts210wifi.bin \
       --dtb /path/to/gts210wifi-daily.dtb \
       --generation <N> \
       --output out/slot-uefi-gen<N>.img \
       --verify
     ```
     `kboot-t810` loads that DTB to `0x5F000000`, `KbootDtbDxe` validates and publishes it via `gFdtTableGuid`, and Linux's EFI stub automatically inherits it!
   - **Bootloader-loaded DTB (microSD / eMMC FAT32 ESP):** Put `Image` (or `vmlinuz-linux`), `gts210wifi-daily.dtb`, and `BOOTAA64.EFI` (`systemd-boot` or `GRUB2`) on a FAT32 EFI System Partition (`EF00`) on microSD or an added GPT partition, and specify `devicetree /gts210wifi-daily.dtb` in the boot entry.

---

## 3. Safe On-Device Testing Instructions (SM-T810 / `T810XXS2DTK2`)

> **Safety Rules:**
> - **NEVER** flash or write to `BOOTLOADER`, `EFS`, or `BOTA`.
> - **ALWAYS** keep `t810.paramrescue` intact in `BOOT` (`mmcblk0p9`) and `RECOVERY` (`mmcblk0p10`), and only flash `PARAM` (`mmcblk0p8`) via `bnuuyloader-t810/t810/tools/t810-arm64-install` (which enforces the `7,340,032`-byte extent and SHA-256 verification).
> - **NEVER** overwrite both `CACHE` slots at once — keep your working Omarchy Linux `T8K1` image in one slot, and install UEFI into the **other (older/inactive)** slot with generation `max(genA, genB) + 1`.

### Step-by-Step Slot Flash (from running Linux on SM-T810)
1. Build and package UEFI on your host (`RELEASE` for normal boot, or `DEBUG` for on-screen `FrameBufferSerialPortLib` early logs and `FS_PROBE` on boot failure):
   ```bash
   ./tools/sync_overlay.sh apply
   cd Mu-Silicium
   ../.venv-uefi/bin/python3 build_uefi.py -d gts210wifi          # or -r DEBUG
   cd ..
   python3 tools/package_t8k1_uefi.py \
     --uefi Mu-Silicium/Mu-gts210wifi.bin \
     --output out/slot-uefi-gen1.img \
     --verify
   ```
   *(Pass `--dtb /path/to/gts210wifi-daily.dtb` if chainloading Linux from UEFI.)*

2. Inspect current `CACHE` (`/dev/mmcblk0p20`) slot generations before flashing. Two ways are supported:

   - **Option A — via `bnuuyloader-t810/t810/loader/scripts/slot.py` over `tssh` (from your PC):**
     Note that `slot.py write` expects a raw image + `.dtb` (and patches the kernel Image header itself only if needed, whereas `tools/package_t8k1_uefi.py` patches BootShim's header `text_offset=0`/`image_size` inside `out/slot-uefi-gen1.img`). Either pass `gts210wifi-daily.dtb` (or extract the patched image + 4 KiB DTB from `out/slot-uefi-gen1.img`):
     ```bash
     python3 bnuuyloader-t810/t810/loader/scripts/slot.py show
     ```
     For flashing pre-packaged `out/slot-uefi-gen1.img` directly with `BootShim` header patching + minimal DTB already embedded, **Option B (`dd`)** is recommended:
   - **Option B — direct `dd` on the tablet (Linux shell or TWRP `adb shell`) using `out/slot-uefi-gen1.img`:**
     - **Slot A** starts at sector `131072` (`64 MiB`), **Slot B** starts at sector `262144` (`128 MiB`) inside `CACHE` (`/dev/mmcblk0p20`, or `/dev/block/platform/15540000.dwmmc0/by-name/CACHE` in TWRP):
     ```bash
     # Example: write pre-packed slot image to Slot A (use seek=262144 for Slot B!)
     blockdev --setrw /dev/mmcblk0p20
     dd if=/tmp/slot-uefi-gen1.img of=/dev/mmcblk0p20 bs=512 seek=131072 conv=notrunc,fsync
     blockdev --setro /dev/mmcblk0p20
     sync
     ```
3. *(Skip separate write if already flashed via Option A/B above.)* When building with `package_t8k1_uefi.py --generation <N>`, set `<N>` to `max(genA, genB) + 1` so `kboot-t810` picks the new slot while keeping your working Linux slot intact as fallback.
4. Reboot cleanly (`sudo systemctl reboot`).
   - `kboot-t810` loads UEFI into `0x42000000`, `BootShim` relocates `FD` to `0x44000000`, `PlatformSecLib` disarms the 20 s WDT (including `PCLK_WDT_APOLLO` + PMU masks) and starts MCT, and `DeconSimpleFbDxe` displays the Project Mu UEFI UI (or DEBUG serial output) and logs `"KBOOT: up"` plus `WOA_PROBE:` to `sec_log`.
   - Hold **Volume Up** during the 3-second splash countdown to open the **UEFI Boot Manager** (`Volume Up/Down` = move, `Power` or `Home` short press = Enter, long press `>= 800 ms` = Esc).
5. **Automatic Recovery / Fallback:**
   - Note: if no OS is found, BDS intentionally displays `Failed to Find an Operating System!` for 10 seconds and then triggers shutdown/reboot (when USB is plugged in, S-Boot reboots instead of staying powered off). That 10-second reboot is normal BDS behavior, not the watchdog.
   - **Hardware Recovery Escape Hatch:** Hold **Home** (or standard Samsung **Vol Up + Home + Power**) during UEFI startup — `DeconSimpleFbDxe` detects `gpa0-3` held low before logging `"KBOOT: up"`, writes a fallback line to `sec_log`, and warm-reboots with `INFORM3 = 0x12345674` so `kboot-t810`'s ledger hands the next boot straight back to S-Boot / `RECOVERY` (TWRP).
   - If UEFI fails to boot before `DeconSimpleFbDxe` writes `"KBOOT: up"` (or hangs before `PlatformSecLib` disarms the 20 s WDT), the SoC resets after 20 s and `kboot-t810`'s two-boot ledger automatically falls back to the previous slot / S-Boot.
   - To revert `CACHE` back to booting Omarchy Linux directly, erase the UEFI slot header (`slot.py erase <A|B>` or `dd if=/dev/zero of=/dev/mmcblk0p20 bs=512 seek=131072 count=8 conv=notrunc,fsync` for Slot A) or write a higher-generation Linux slot.

---

## 4. Testing rEFInd on a microSD Card

1. Partition a spare microSD card with **GPT** and a **FAT32** EFI System Partition (type `EF00` / `EFI System`, e.g., 256–512 MiB).
2. Download the ARM64 rEFInd binary release (`refind-bin-<ver>.zip`) and copy the `refind/` folder contents onto the FAT32 partition so that:
   - `\EFI\BOOT\BOOTAA64.EFI` is `refind_aa64.efi` (renamed)
   - `\EFI\BOOT\refind.conf` (and `drivers_aa64/` / `icons/` if desired) sits alongside it.
3. Insert the microSD card and boot UEFI — BDS automatically looks for `\EFI\BOOT\BOOTAA64.EFI` on non-USB FAT32 partitions (**Internal Storage** in Boot Manager, not **USB Storage**).
   - **Verified on hardware (`rEFInd 0.14.2`):** `S2mps13Pmic` automatically enables `LDO17` (2.8 V) and `LDO2` (3.3 V ↔ 1.8 V for UHS-I `SDR50` at 100 MHz).
   - **Flush FAT32 writes cleanly:** Always run `sync && umount` after copying `BOOTAA64.EFI` / `refind.conf` to the card; ejecting early can leave 0-byte files (which show up as `sz=0 rd=Bad Buffer Size` in the `DEBUG` build's `FS_PROBE` log).
