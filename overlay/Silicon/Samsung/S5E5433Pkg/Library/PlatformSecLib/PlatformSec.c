/**
  Copyright (c) 2011-2012, ARM Limited. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/BaseLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/PlatformSecLib.h>

#include "PlatformRegisters.h"

STATIC
VOID
DisarmBootWatchdog (
  VOID
  )
{
  EFI_STATUS                   Status;
  EFI_MEMORY_REGION_DESCRIPTOR WdtRegion;
  UINTN                        WdtBase;

  Status = LocateMemoryRegionByName ("WDT", &WdtRegion);
  WdtBase = EFI_ERROR (Status) ? EXYNOS5433_WDT_BASE : (UINTN)WdtRegion.Address;

  //
  // kboot-t810 arms the SoC watchdog (20s timeout) before jumping to 0x42000000.
  // Ungate PCLK_WDT_APOLLO so WTCON/WTCLRINT cannot fault, clear ENABLE/INTEN/RSTEN,
  // clear any pending interrupt, and mask WDT reset requests in PMU (A53 + A57).
  //
  MmioOr32 (EXYNOS5433_CMU_PERIS_PCLK_EN, CMU_PERIS_PCLK_WDT_APOLLO);
  MmioAnd32 (WdtBase + WDT_WTCON, ~WDT_WTCON_DISARM_MASK);
  MmioWrite32 (WdtBase + WDT_WTCLRINT, 1U);
  MmioOr32 (EXYNOS5433_PMU_WDT_DISABLE, PMU_WDT_CLUSTER_MASK);
  MmioOr32 (EXYNOS5433_PMU_WDT_MASK, PMU_WDT_CLUSTER_MASK);
  MemoryFence ();
}

STATIC
VOID
StartExynosMctCounter (
  VOID
  )
{
  EFI_STATUS                   Status;
  EFI_MEMORY_REGION_DESCRIPTOR MctRegion;
  UINTN                        MctBase;
  UINT32                       Tcon;

  Status = LocateMemoryRegionByName ("MCT", &MctRegion);
  MctBase = EFI_ERROR (Status) ? EXYNOS5433_MCT_BASE : (UINTN)MctRegion.Address;

  Tcon = MmioRead32 (MctBase + MCT_G_TCON);
  if ((Tcon & MCT_G_TCON_START) == 0) {
    MmioWrite32 (MctBase + MCT_G_TCON, Tcon | MCT_G_TCON_START);
    for (UINT32 Timeout = 100000; Timeout > 0; Timeout--) {
      if ((MmioRead32 (MctBase + MCT_G_WSTAT) & MCT_G_WSTAT_TCON) != 0) {
        MmioWrite32 (MctBase + MCT_G_WSTAT, MCT_G_WSTAT_TCON);
        break;
      }
    }
  }
}

STATIC
VOID
EnableFrameBufferWrites (
  VOID
  )
{
  EFI_STATUS                   Status;
  EFI_MEMORY_REGION_DESCRIPTOR DeconRegion;

  Status = LocateMemoryRegionByName ("Decon", &DeconRegion);
  if (EFI_ERROR (Status)) {
    return;
  }

  MmioOr32 (DeconRegion.Address + DECON_UPDATE, BIT0);
  MemoryFence ();
  MmioWrite32 (DeconRegion.Address + DECON_TRIGGER, DECON_TRIGGER_CMD_START);
  MemoryFence ();
}

VOID
PlatformInitialize (
  VOID
  )
{
  DisarmBootWatchdog ();
  StartExynosMctCounter ();
  EnableFrameBufferWrites ();
}
