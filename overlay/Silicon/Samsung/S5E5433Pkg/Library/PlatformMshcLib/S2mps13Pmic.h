/**
  Copyright (c) 2026, Project Silicium Contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef _S2MPS13_PMIC_H_
#define _S2MPS13_PMIC_H_

#include <Uefi.h>

//
// Exynos 5433 HSI2C0 (i2c@14e40000) -> S2MPS13 PMIC (slave 0x66)
//
#define EXYNOS5433_HSI2C0_BASE  0x14E40000ULL
#define S2MPS13_I2C_ADDR        0x66U

#define S2MPS13_REG_ID          0x00U
#define S2MPS13_REG_L2CTRL      0x37U // VDDQ_SD (1.8 V - 3.3 V)
#define S2MPS13_REG_L17CTRL     0x46U // VDD_SD_2.8V

//
// S2MPS13 LDO control register encoding (drivers/regulator/s2mps11.c):
//   bits [7:6] = 0b11 (always ON), 0b00 (OFF)
//   bits [5:0] = selector (MIN_1400_MV, STEP_50_MV, min_sel = 0x0C)
//     0x32 -> 1400 + (50 - 12) * 50 = 3300 mV
//     0x28 -> 1400 + (40 - 12) * 50 = 2800 mV
//     0x14 -> 1400 + (20 - 12) * 50 = 1800 mV
//
#define S2MPS13_L2_3V3_ON       0xF2U
#define S2MPS13_L2_1V8_ON       0xD4U
#define S2MPS13_L2_3V3_OFF      0x32U

#define S2MPS13_L17_2V8_ON      0xE8U
#define S2MPS13_L17_2V8_OFF     0x28U

EFI_STATUS
S2mps13ReadReg (
  IN  UINT8  Reg,
  OUT UINT8 *Value
  );

EFI_STATUS
S2mps13WriteReg (
  IN UINT8 Reg,
  IN UINT8 Value
  );

#endif /* _S2MPS13_PMIC_H_ */
