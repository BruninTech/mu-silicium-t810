/**
  Copyright (c) 2026, Project Silicium Contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef _EXYNOS_MCT_H_
#define _EXYNOS_MCT_H_

#include <Library/BaseLib.h>
#include <Library/IoLib.h>

#define EXYNOS5433_MCT_BASE          0x101C0000ULL
#define EXYNOS5433_MCT_G0_SPI        102U
#define EXYNOS5433_MCT_G0_INTID      (32U + EXYNOS5433_MCT_G0_SPI)

#define MCT_G_CNT_L                  0x100U
#define MCT_G_CNT_U                  0x104U
#define MCT_G_CNT_WSTAT              0x110U

#define MCT_G_COMP0_L                0x200U
#define MCT_G_COMP0_U                0x204U
#define MCT_G_COMP0_ADD_INCR         0x208U
#define MCT_G_TCON                   0x240U
#define MCT_G_INT_CSTAT              0x244U
#define MCT_G_INT_ENB                0x248U
#define MCT_G_WSTAT                  0x24CU

#define MCT_G_TCON_COMP0_ENABLE      BIT0
#define MCT_G_TCON_COMP0_AUTO_INC    BIT1
#define MCT_G_TCON_START             BIT8

#define MCT_G_INT_COMP0              BIT0

#define MCT_G_WSTAT_COMP0_L          BIT0
#define MCT_G_WSTAT_COMP0_U          BIT1
#define MCT_G_WSTAT_COMP0_ADD_INCR   BIT2
#define MCT_G_WSTAT_TCON             BIT16

STATIC
inline
VOID
MctWriteSync (
  IN UINTN  MctBase,
  IN UINTN  Offset,
  IN UINT32 Value,
  IN UINT32 WstatMask
  )
{
  MmioWrite32 (MctBase + Offset, Value);
  MemoryFence ();

  if (WstatMask == 0) {
    return;
  }

  for (UINT32 Timeout = 100000; Timeout > 0; Timeout--) {
    if ((MmioRead32 (MctBase + MCT_G_WSTAT) & WstatMask) != 0) {
      MmioWrite32 (MctBase + MCT_G_WSTAT, WstatMask);
      break;
    }
  }
}

STATIC
inline
UINT64
MctReadCounter64 (
  IN UINTN MctBase
  )
{
  UINT32 Hi1;
  UINT32 Lo;
  UINT32 Hi2;

  do {
    Hi1 = MmioRead32 (MctBase + MCT_G_CNT_U);
    Lo  = MmioRead32 (MctBase + MCT_G_CNT_L);
    Hi2 = MmioRead32 (MctBase + MCT_G_CNT_U);
  } while (Hi1 != Hi2);

  return ((UINT64)Hi1 << 32) | (UINT64)Lo;
}

#endif /* _EXYNOS_MCT_H_ */
