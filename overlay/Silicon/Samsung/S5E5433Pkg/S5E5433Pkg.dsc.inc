##
#  Copyright (c) 2011 - 2022, ARM Limited. All rights reserved.
#  Copyright (c) 2014, Linaro Limited. All rights reserved.
#  Copyright (c) 2015 - 2020, Intel Corporation. All rights reserved.
#  Copyright (c) 2018, Bingxing Wang. All rights reserved.
#  Copyright (c) Microsoft Corporation.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##

[Defines]
  #
  # Timer
  #
  USE_PHYSICAL_TIMER                         = 0

  #
  # KEP
  #
  HAS_CNTFRQ_EL0_EMPTY_ERRATA                = 0

!include SamsungPkg/SamsungPkg.dsc.inc

[BuildOptions]
  # Exynos 5433 (Cortex-A53 + Cortex-A57) is ARMv8.0-A (no +rcpc / LSE).
  *_*_AARCH64_CC_FLAGS = -march=armv8-a+crypto

[PcdsFixedAtBuild]
  #
  # ACPI
  #
  gEfiMdeModulePkgTokenSpaceGuid.PcdAcpiDefaultOemTableId|0x2033333435453553
  gEfiMdeModulePkgTokenSpaceGuid.PcdAcpiDefaultOemRevision|0x5433

  #
  # CPU
  #
  gArmPlatformTokenSpaceGuid.PcdCoreCount|8
  gArmPlatformTokenSpaceGuid.PcdClusterCount|2

  #
  # GICv2 (GIC-400)
  #
  gArmTokenSpaceGuid.PcdGicDistributorBase|0x11001000
  gArmTokenSpaceGuid.PcdGicInterruptInterfaceBase|0x11002000

  #
  # Timer (Exynos MCT 24 MHz XXTI oscillator)
  #
  gSiliciumPkgTokenSpaceGuid.PcdTimerFreqOverwrite|24000000

  #
  # GPIO (pinctrl_alive, pinctrl_imem, pinctrl_fsys, pinctrl_peric)
  # Excludes pinctrl_finger (0x14CB0000, TZ-secure) and pinctrl_aud (0x114B0000, clock-gated).
  #
  gSamsungPkgTokenSpaceGuid.PcdGpioCtrlAddr|{ 0x00, 0x00, 0x58, 0x10, 0x00, 0x00, 0x09, 0x11, 0x00, 0x00, 0x69, 0x15, 0x00, 0x00, 0xCC, 0x14 }

  #
  # SMBIOS
  #
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosProcessorModel|"Exynos (TM) 5433 @ 1.90 GHz"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosProcessorPartNumber|"S5E5433"

[LibraryClasses]
  #
  # SEC Libraries
  #
  PlatformSecLib|S5E5433Pkg/Library/PlatformSecLib/PlatformSecLib.inf

  #
  # Timer Libraries (Exynos MCT replaces stopped ARM Generic Timer)
  #
  TimerLib|S5E5433Pkg/Library/ExynosMctTimerLib/ExynosMctTimerLib.inf

  #
  # Memory Libraries
  #
  IoMmuLib|MdeModulePkg/Library/IoMmuLibNull/IoMmuLibNull.inf
  RamManagerLib|S5E5433Pkg/Library/RamManagerLib/RamManagerLib.inf

  #
  # Reset Libraries (Exynos PMU SWRESET + PS_HOLD_CONTROL)
  #
  HwResetSystemLib|S5E5433Pkg/Library/ResetSystemLib/ResetSystemLib.inf
  ResetSystemLib|S5E5433Pkg/Library/ResetSystemLib/ResetSystemLib.inf

  #
  # IO Libraries
  #
  GpioBankLib|S5E5433Pkg/Library/GpioBankLib/GpioBankLib.inf

  #
  # Storage Libraries
  #
  PlatformMshcLib|S5E5433Pkg/Library/PlatformMshcLib/PlatformMshcLib.inf

[Components]
  S5E5433Pkg/Drivers/ExynosMctTimerDxe/ExynosMctTimerDxe.inf
  S5E5433Pkg/Drivers/DeconSimpleFbDxe/DeconSimpleFbDxe.inf
  S5E5433Pkg/Drivers/KbootDtbDxe/KbootDtbDxe.inf
