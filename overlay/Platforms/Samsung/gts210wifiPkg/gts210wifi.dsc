##
#  Copyright (c) 2011 - 2022, ARM Limited. All rights reserved.
#  Copyright (c) 2014, Linaro Limited. All rights reserved.
#  Copyright (c) 2015 - 2020, Intel Corporation. All rights reserved.
#  Copyright (c) 2018, Bingxing Wang. All rights reserved.
#  Copyright (c) Microsoft Corporation.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##

################################################################################
#
# Defines Section - statements that will be processed to create a Makefile.
#
################################################################################
[Defines]
  PLATFORM_NAME                  = gts210wifi
  PLATFORM_GUID                  = 7860303E-5A50-4128-A459-D4FD3957CB31
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/gts210wifiPkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = RELEASE|DEBUG
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = gts210wifiPkg/gts210wifi.fdf
  USE_CUSTOM_DISPLAY_DRIVER      = 1

!include S5E5433Pkg/S5E5433Pkg.dsc.inc

[PcdsFixedAtBuild]
  #
  # DDR Memory
  #
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x20000000

  #
  # UEFI Stack
  #
  gArmPlatformTokenSpaceGuid.PcdCPUCoresStackBase|0x44300000
  gArmPlatformTokenSpaceGuid.PcdCPUCorePrimaryStackSize|0x40000

  #
  # SMBIOS
  #
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemManufacturer|"Samsung"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Galaxy Tab S2 9.7 Wi-Fi"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"SM-T810"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"Galaxy_Tab_S2_9.7_gts210wifi"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemBoardModel|"gts210wifi"

  #
  # Simple Frame Buffer (ANA38401 2048x1536 landscape, XRGB8888)
  #
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|2048
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|1536
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferColorDepth|32

[LibraryClasses]
  #
  # Memory Libraries
  #
  MemoryMapLib|gts210wifiPkg/Library/MemoryMapLib/MemoryMapLib.inf

  #
  # Input Libraries
  #
  KeypadDeviceLib|gts210wifiPkg/Library/KeypadDeviceLib/KeypadDeviceLib.inf

!if $(TARGET) == DEBUG
  #
  # Boot Diagnostics (FS_PROBE on boot failure)
  #
  DeviceBootManagerLib|gts210wifiPkg/Library/PlatformBootManagerLib/PlatformBootManagerLib.inf
!endif

[Components]
  #
  # ACPI Tables (Phase 4 — disabled by default for DTB-first Linux boot)
  #
  #gts210wifi/AcpiTables.inf

  #
  # Input
  #
  SiliciumPkg/Drivers/KeypadDxe/KeypadDxe.inf
  SiliciumPkg/Drivers/KeypadDeviceDxe/KeypadDeviceDxe.inf
