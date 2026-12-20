/**
  Copyright (c) 2026, Project Silicium Contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef _MSHC_EXYNOS_H_
#define _MSHC_EXYNOS_H_

#define MSHC_CLKSEL_DIV           (3)

//
// eMMC (mshc_0 @ 0x15540000): sdr-timing = <0 3> (sample=0, drive=3)
//
#define MSHC_EMMC_CIU_CLOCK_HZ    (800000000U)
#define MSHC_EMMC_TIMING_SDR      CLKSEL_TIMING (MSHC_CLKSEL_DIV, 0, 3, 0)

//
// microSD (mshc_2 @ 0x15560000): sdr-timing = <1 2> (sample=1, drive=2)
//
#define MSHC_SD_CIU_CLOCK_HZ      (400000000U)
#define MSHC_SD_TIMING_SDR        CLKSEL_TIMING (MSHC_CLKSEL_DIV, 0, 2, 1)
#define MSHC_SD_TIMING_SDR50      CLKSEL_TIMING (MSHC_CLKSEL_DIV, 0, 2, 1)
#define MSHC_SD_TIMING_SDR104     CLKSEL_TIMING (MSHC_CLKSEL_DIV, 0, 2, 1)

//
// Exynos 5433 HS400 / delay-line reset offsets (dw_mmc-exynos5433)
//
#define MSHCI_PHASE_SHIFT_CTRL    (0x110)
#define MSHCI_HS400_DQS_EN        (0x180)
#define MSHCI_HS400_DLINE_CTRL    (0x188)

#endif /* _MSHC_EXYNOS_H_ */
