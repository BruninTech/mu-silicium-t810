/**
  Copyright (c) 2026, Project Silicium Contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/ResetSystemLib.h>

#include "Pmu.h"

STATIC UINTN mPmuBase = EXYNOS5433_PMU_BASE;

VOID
EFIAPI
ResetCold (
  VOID
  )
{
  MmioWrite32 (mPmuBase + PMU_INFORM2, SBOOT_NO_LPM_MAGIC);
  MmioWrite32 (mPmuBase + PMU_INFORM3, SBOOT_REBOOT_NORMAL);
  MemoryFence ();
  MmioWrite32 (mPmuBase + PMU_SWRESET, 1);
  CpuDeadLoop ();
}

VOID
EFIAPI
ResetWarm (
  VOID
  )
{
  ResetCold ();
}

VOID
EFIAPI
ResetShutdown (
  VOID
  )
{
  MmioAnd32 (mPmuBase + PMU_PS_HOLD_CONTROL, ~PS_HOLD_OUTPUT_HIGH);
  CpuDeadLoop ();
}

VOID
EFIAPI
ResetPlatformSpecific (
  IN UINTN DataSize,
  IN VOID *ResetData
  )
{
  ResetCold ();
}

VOID
EFIAPI
ResetSystem (
  IN EFI_RESET_TYPE ResetType,
  IN EFI_STATUS     ResetStatus,
  IN UINTN          DataSize,
  IN VOID          *ResetData
  )
{
  switch (ResetType) {
    case EfiResetWarm:
      ResetWarm ();
      break;

    case EfiResetCold:
      ResetCold ();
      break;

    case EfiResetShutdown:
      ResetShutdown ();
      break;

    case EfiResetPlatformSpecific:
      ResetPlatformSpecific (DataSize, ResetData);
      break;

    default:
      break;
  }
}

EFI_STATUS
EFIAPI
ResetSystemLibConstructor (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  EFI_STATUS                   Status;
  EFI_MEMORY_REGION_DESCRIPTOR PmuRegion;

  Status = LocateMemoryRegionByName ("PMU", &PmuRegion);
  if (!EFI_ERROR (Status) && PmuRegion.Address != 0) {
    mPmuBase = (UINTN)PmuRegion.Address;
  } else {
    DEBUG ((EFI_D_WARN, "%a: Using fallback PMU base 0x%llx (%r)\n", __FUNCTION__, EXYNOS5433_PMU_BASE, Status));
  }

  return EFI_SUCCESS;
}
