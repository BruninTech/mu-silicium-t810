/**
  Copyright (c) 2026, Project Silicium Contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/MshcHostBridge.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include <Device/Gpio.h>
#include <Protocol/EFIGpio.h>

#include "MshcExynos.h"
#include "S2mps13Pmic.h"

#define GPR4_PUD_ADDR  0x15690028U
#define GPR4_DRV_ADDR  0x1569002CU
#define EXYNOS5433_DRV_FAST_SR3  2U

#define MSHC_CTRL_EMMC  0
#define MSHC_CTRL_SD    1
#define MSHC_HOST_COUNT 2

STATIC EFI_GPIO_PROTOCOL *mGpioProtocol = NULL;

UINTN
MshcBoardGetHostCount (
  VOID
  )
{
  return MSHC_HOST_COUNT;
}

EFI_STATUS
MshcBoardInit (
  IN     UINTN      Index,
  IN OUT MSHC_HOST *Host
  )
{
  EFI_MEMORY_REGION_DESCRIPTOR MemRegion;
  EFI_STATUS                   Status;
  CONST CHAR8                 *RegionName;

  if (Index >= MSHC_HOST_COUNT || Host == NULL) {
    return EFI_NOT_FOUND;
  }

  if (mGpioProtocol == NULL) {
    gBS->LocateProtocol (&gEfiGpioProtocolGuid, NULL, (VOID **)&mGpioProtocol);
  }

  RegionName = (Index == MSHC_CTRL_EMMC) ? "MSHC" : "MSHC2";
  Status     = LocateMemoryRegionByName ((CHAR8 *)RegionName, &MemRegion);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_WARN, "%a: Failed to locate %a memory region (%r)\n", __FUNCTION__, RegionName, Status));
    return Status;
  }

  Host->ControllerId  = Index;
  Host->BaseAddress   = MemRegion.Address;
  Host->Coherent      = FALSE;
  Host->ClkSelDivider = MSHC_CLKSEL_DIV;

  if (Index == MSHC_CTRL_EMMC) {
    Host->CiuClockHz         = MSHC_EMMC_CIU_CLOCK_HZ;
    Host->BusWidth           = 8;
    Host->ClkSelTiming       = MSHC_EMMC_TIMING_SDR;
    Host->ClkSelTimingSdr50  = MSHC_EMMC_TIMING_SDR;
    Host->ClkSelTimingSdr104 = MSHC_EMMC_TIMING_SDR;
    return EFI_SUCCESS;
  }

  Host->CiuClockHz         = MSHC_SD_CIU_CLOCK_HZ;
  Host->BusWidth           = 4;
  Host->ClkSelTiming       = MSHC_SD_TIMING_SDR;
  Host->ClkSelTimingSdr50  = MSHC_SD_TIMING_SDR50;
  Host->ClkSelTimingSdr104 = MSHC_SD_TIMING_SDR104;

  //
  // Configure SD2 pins on gpr4 (pinctrl_fsys 0x15690020):
  //   gpr4-0 (CLK), gpr4-1 (CMD), gpr4-3..6 (DATA0..3) — leave gpr4-2 untouched.
  //   Function = 2 (SD2), PUD = NONE (2-bit), DRV = FAST_SR3 (2, 2-bit).
  // Keep SD card detect (gpa2-4) as input and clear its reset pull-down
  // (GPA2PUD bits [9:8] at 0x10580048) since the board pulls it up externally.
  // Drive vmmc-en (gpf0-7) output low with no pull (GPF0PUD bits [15:14]).
  // Note: GpioDxe must NOT be used for pull/drv config because it uses 4-bit masks.
  //
  if (mGpioProtocol != NULL) {
    STATIC CONST UINT8 Sd2Pins[] = { 0, 1, 3, 4, 5, 6 };
    BOOLEAN            Low = FALSE;

    for (UINTN i = 0; i < ARRAY_SIZE (Sd2Pins); i++) {
      UINT8 Pin = Sd2Pins[i];

      mGpioProtocol->SetFunction (BANK_ID_R, 4, Pin, FUNCTION_2);
      MmioAnd32 (GPR4_PUD_ADDR, ~(3U << (Pin * 2U)));
      MmioAndThenOr32 (GPR4_DRV_ADDR, ~(3U << (Pin * 2U)), (EXYNOS5433_DRV_FAST_SR3 << (Pin * 2U)));
    }

    mGpioProtocol->SetFunction (BANK_ID_A, 2, 4, FUNCTION_INPUT);
    MmioAnd32 (0x10580048U, ~(3U << 8));

    mGpioProtocol->SetState (BANK_ID_F, 0, 7, &Low);
    mGpioProtocol->SetFunction (BANK_ID_F, 0, 7, FUNCTION_OUTPUT);
    MmioAnd32 (0x11090008U, ~(3U << 14));
  }

  //
  // Probe S2MPS13 (HSI2C0 @ 0x14E40000, addr 0x66) read-only first; only if
  // the PMIC responds, enable microSD slot power:
  //   LDO17 (0x46) = VDD_SD_2.8V ON
  //   LDO2  (0x37) = VDDQ_SD 3.3V ON
  // Never touch any BUCK or other LDO register.
  //
  {
    UINT8      Id        = 0;
    UINT8      L2Before  = 0;
    UINT8      L17Before = 0;
    UINT8      L2After   = 0;
    UINT8      L17After  = 0;
    EFI_STATUS StId      = S2mps13ReadReg (S2MPS13_REG_ID, &Id);

    if (!EFI_ERROR (StId)) {
      S2mps13ReadReg (S2MPS13_REG_L2CTRL, &L2Before);
      S2mps13ReadReg (S2MPS13_REG_L17CTRL, &L17Before);

      EFI_STATUS StW17 = S2mps13WriteReg (S2MPS13_REG_L17CTRL, S2MPS13_L17_2V8_ON);
      EFI_STATUS StW2  = S2mps13WriteReg (S2MPS13_REG_L2CTRL, S2MPS13_L2_3V3_ON);

      gBS->Stall (20000);

      S2mps13ReadReg (S2MPS13_REG_L2CTRL, &L2After);
      S2mps13ReadReg (S2MPS13_REG_L17CTRL, &L17After);

      DEBUG ((EFI_D_ERROR,
              "S2MPS13: ID=0x%02x LDO2=0x%02x->0x%02x LDO17=0x%02x->0x%02x (w=%r/%r)\n",
              Id, L2Before, L2After, L17Before, L17After, StW17, StW2));
    } else {
      DEBUG ((EFI_D_ERROR,
              "S2MPS13: PMIC probe failed (%r); skipping LDO17/LDO2 enable\n",
              StId));
    }
  }

  return EFI_SUCCESS;
}

EFI_STATUS
MshcBoardSetCiuClock (
  IN OUT MSHC_HOST *Host,
  IN     UINTN      Frequency
  )
{
  (VOID)Frequency;

  if (Host == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Host->CiuClockHz = (Host->ControllerId == MSHC_CTRL_EMMC) ? MSHC_EMMC_CIU_CLOCK_HZ : MSHC_SD_CIU_CLOCK_HZ;
  return EFI_SUCCESS;
}

EFI_STATUS
MshcBoardSetVoltage (
  IN OUT MSHC_HOST *Host,
  IN     UINT32     Millivolts
  )
{
  EFI_STATUS Status;
  UINT8      Val;

  if (Host == NULL || Host->ControllerId != MSHC_CTRL_SD) {
    return EFI_UNSUPPORTED;
  }

  switch (Millivolts) {
    case 3300:
      Val = S2MPS13_L2_3V3_ON;
      break;

    case 1800:
      Val = S2MPS13_L2_1V8_ON;
      break;

    default:
      return EFI_UNSUPPORTED;
  }

  Status = S2mps13WriteReg (S2MPS13_REG_L2CTRL, Val);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "%a: Failed to set LDO2 to %u mV: %r\n", __FUNCTION__, Millivolts, Status));
    return Status;
  }

  gBS->Stall (15000);
  return EFI_SUCCESS;
}

EFI_STATUS
MshcBoardPowerCycle (
  IN OUT MSHC_HOST *Host
  )
{
  EFI_STATUS Status1;
  EFI_STATUS Status2;

  if (Host == NULL || Host->ControllerId != MSHC_CTRL_SD) {
    return EFI_UNSUPPORTED;
  }

  S2mps13WriteReg (S2MPS13_REG_L2CTRL, S2MPS13_L2_3V3_OFF);
  S2mps13WriteReg (S2MPS13_REG_L17CTRL, S2MPS13_L17_2V8_OFF);
  gBS->Stall (30000);

  Status1 = S2mps13WriteReg (S2MPS13_REG_L17CTRL, S2MPS13_L17_2V8_ON);
  Status2 = S2mps13WriteReg (S2MPS13_REG_L2CTRL, S2MPS13_L2_3V3_ON);
  gBS->Stall (20000);

  if (EFI_ERROR (Status1)) {
    return Status1;
  }
  return Status2;
}

VOID
MshcBoardPostReset (
  IN OUT MSHC_HOST *Host
  )
{
  if (Host == NULL || Host->BaseAddress == 0) {
    return;
  }

  if (Host->ControllerId == MSHC_CTRL_EMMC) {
    //
    // S-Boot hands over eMMC in HS400 enhanced strobe mode. Clear the
    // phase-shift bits and reset DQS/DLINE registers to safe vendor defaults.
    //
    MmioAnd32 (Host->BaseAddress + MSHCI_PHASE_SHIFT_CTRL, ~0x3U);
    MmioWrite32 (Host->BaseAddress + MSHCI_HS400_DQS_EN, (0x13U << 16) | (0x15U << 8));
    MmioWrite32 (Host->BaseAddress + MSHCI_HS400_DLINE_CTRL, (0x2U << 16) | 0x40U);
  }
}

BOOLEAN
MshcBoardIsCardPresent (
  IN MSHC_HOST *Host
  )
{
  EFI_STATUS Status;
  BOOLEAN    State = TRUE;

  if (Host == NULL) {
    return FALSE;
  }

  if (Host->ControllerId == MSHC_CTRL_EMMC) {
    return TRUE;
  }

  if (mGpioProtocol == NULL) {
    return FALSE;
  }

  // microSD card-detect is gpa2-4 active low.
  Status = mGpioProtocol->GetState (BANK_ID_A, 2, 4, &State);
  if (EFI_ERROR (Status)) {
    return FALSE;
  }

  return !State;
}

BOOLEAN
MshcBoardIsReadOnly (
  IN MSHC_HOST *Host
  )
{
  (VOID)Host;
  return FALSE;
}
