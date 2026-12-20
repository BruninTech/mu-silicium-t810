/**
  Copyright (c) 2026, Project Silicium Contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/RamManagerLib.h>

//
// SM-T810 / Exynos 5433 DTS usable DRAM span: 0x20000000 .. 0xDE980000
// (6 banks totaling 3,197,107,712 bytes below the TZSW/EL3 carveout at 0xDEC80000).
//
#define EXYNOS5433_DRAM_BASE   0x20000000ULL
#define EXYNOS5433_DRAM_LENGTH 0xBE980000ULL

EFI_STATUS
GetUsableMemoryRanges (
  OUT EFI_MEMORY_RANGE **Range,
  OUT UINT8             *RangeCount
  )
{
  EFI_MEMORY_RANGE *Ranges;

  if (Range == NULL || RangeCount == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Ranges = AllocatePool (sizeof (EFI_MEMORY_RANGE));
  if (Ranges == NULL) {
    DEBUG ((EFI_D_ERROR, "%a: Failed to allocate memory range descriptor.\n", __FUNCTION__));
    return EFI_OUT_OF_RESOURCES;
  }

  Ranges[0].Address = EXYNOS5433_DRAM_BASE;
  Ranges[0].Length  = EXYNOS5433_DRAM_LENGTH;

  *Range      = Ranges;
  *RangeCount = 1;

  return EFI_SUCCESS;
}
