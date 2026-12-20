/**
  Copyright (c) 2026, Project Silicium Contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/GpioBankLib.h>

//
// Controller indices correspond to PcdGpioCtrlAddr in S5E5433Pkg.dsc.inc:
//   0: pinctrl_alive (0x10580000)
//   1: pinctrl_imem  (0x11090000)
//   2: pinctrl_fsys  (0x15690000)
//   3: pinctrl_peric (0x14CC0000)
//
STATIC
EFI_GPIO_BANK
mGpioBanks[] = {
  // ALIVE (0x10580000)
  { .CtrlNum = 0, .Id = BANK_ID_A, .Number = 0, .Offset = 0x00 },
  { .CtrlNum = 0, .Id = BANK_ID_A, .Number = 1, .Offset = 0x20 },
  { .CtrlNum = 0, .Id = BANK_ID_A, .Number = 2, .Offset = 0x40 },
  { .CtrlNum = 0, .Id = BANK_ID_A, .Number = 3, .Offset = 0x60 },

  // IMEM (0x11090000)
  { .CtrlNum = 1, .Id = BANK_ID_F, .Number = 0, .Offset = 0x00 },

  // FSYS (0x15690000) — exynos5433_pin_banks5
  { .CtrlNum = 2, .Id = BANK_ID_H, .Number = 1, .Offset = 0x00 },
  { .CtrlNum = 2, .Id = BANK_ID_R, .Number = 4, .Offset = 0x20 },
  { .CtrlNum = 2, .Id = BANK_ID_R, .Number = 0, .Offset = 0x40 },
  { .CtrlNum = 2, .Id = BANK_ID_R, .Number = 1, .Offset = 0x60 },
  { .CtrlNum = 2, .Id = BANK_ID_R, .Number = 2, .Offset = 0x80 },
  { .CtrlNum = 2, .Id = BANK_ID_R, .Number = 3, .Offset = 0xA0 },

  // PERIC (0x14CC0000) — exynos5433_pin_banks8
  { .CtrlNum = 3, .Id = BANK_ID_V, .Number = 7, .Offset = 0x00 },
  { .CtrlNum = 3, .Id = BANK_ID_B, .Number = 0, .Offset = 0x20 },
  { .CtrlNum = 3, .Id = BANK_ID_C, .Number = 0, .Offset = 0x40 },
  { .CtrlNum = 3, .Id = BANK_ID_C, .Number = 1, .Offset = 0x60 },
  { .CtrlNum = 3, .Id = BANK_ID_C, .Number = 2, .Offset = 0x80 },
  { .CtrlNum = 3, .Id = BANK_ID_C, .Number = 3, .Offset = 0xA0 },
  { .CtrlNum = 3, .Id = BANK_ID_G, .Number = 0, .Offset = 0xC0 },
  { .CtrlNum = 3, .Id = BANK_ID_D, .Number = 0, .Offset = 0xE0 },
  { .CtrlNum = 3, .Id = BANK_ID_D, .Number = 1, .Offset = 0x100 },
  { .CtrlNum = 3, .Id = BANK_ID_D, .Number = 2, .Offset = 0x120 },
  { .CtrlNum = 3, .Id = BANK_ID_D, .Number = 4, .Offset = 0x140 },
  { .CtrlNum = 3, .Id = BANK_ID_D, .Number = 8, .Offset = 0x160 },
  { .CtrlNum = 3, .Id = BANK_ID_D, .Number = 6, .Offset = 0x180 },
  { .CtrlNum = 3, .Id = BANK_ID_D, .Number = 7, .Offset = 0x1A0 },
  { .CtrlNum = 3, .Id = BANK_ID_G, .Number = 1, .Offset = 0x1C0 },
  { .CtrlNum = 3, .Id = BANK_ID_G, .Number = 2, .Offset = 0x1E0 },
  { .CtrlNum = 3, .Id = BANK_ID_G, .Number = 3, .Offset = 0x200 }
};

VOID
GetGpioBanks (
  OUT EFI_GPIO_BANK **Bank,
  OUT UINT8          *Count
  )
{
  *Bank  = mGpioBanks;
  *Count = ARRAY_SIZE (mGpioBanks);
}
