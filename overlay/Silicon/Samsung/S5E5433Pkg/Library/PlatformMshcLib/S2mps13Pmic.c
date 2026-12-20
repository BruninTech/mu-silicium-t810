/**
  Copyright (c) 2026, Project Silicium Contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include <Protocol/EFIGpio.h>

#include "S2mps13Pmic.h"

//
// Exynos 5433 pinctrl_peric GPD2 registers (hs_i2c0_bus: gpd2-0 = SDA, gpd2-1 = SCL)
// Mapped by GpioDxe via PcdGpioCtrlAddr (0x14CC0000, size 0x1000).
//
#define GPD2_CON_ADDR               0x14CC0120U
#define GPD2_DAT_ADDR               0x14CC0124U
#define GPD2_PUD_ADDR               0x14CC0128U

//
// Exynos HSI2C register offsets (matches SamsungPkg/Drivers/HsI2cDxe/HsI2c.h)
//
#define HSI2C_CTL                   0x00U
#define HSI2C_FIFO_CTL              0x04U
#define HSI2C_TRAIL_CTL             0x08U
#define HSI2C_INT_EN                0x20U
#define HSI2C_INT_STAT              0x24U
#define HSI2C_FIFO_STAT             0x30U
#define HSI2C_TXDATA                0x34U
#define HSI2C_RXDATA                0x38U
#define HSI2C_CONF                  0x40U
#define HSI2C_AUTO_CONF             0x44U
#define HSI2C_TIMEOUT               0x48U
#define HSI2C_TRANS_STATUS          0x50U
#define HSI2C_TIMING_HS1            0x54U
#define HSI2C_TIMING_HS2            0x58U
#define HSI2C_TIMING_HS3            0x5CU
#define HSI2C_TIMING_FS1            0x60U
#define HSI2C_TIMING_FS2            0x64U
#define HSI2C_TIMING_FS3            0x68U
#define HSI2C_TIMING_SLA            0x6CU
#define HSI2C_ADDR                  0x70U

//
// HSI2C register bitfields
//
#define HSI2C_FUNC_MODE_I2C         BIT0
#define HSI2C_MASTER                BIT3
#define HSI2C_RXCHON                BIT6
#define HSI2C_TXCHON                BIT7
#define HSI2C_SW_RST                BIT31

#define HSI2C_TRAILING_COUNT        0x0FU

#define HSI2C_RXFIFO_EN             BIT0
#define HSI2C_TXFIFO_EN             BIT1
#define HSI2C_RXFIFO_TRIG(x)        (((UINT32)(x)) << 4)
#define HSI2C_TXFIFO_TRIG(x)        (((UINT32)(x)) << 16)

#define HSI2C_INT_TRANSFER_DONE     BIT7
#define HSI2C_INT_CHK_TRANS_STATE   (0xFU << 8)
#define HSI2C_INT_NO_DEV            BIT10

#define HSI2C_TX_FIFO_LVL_MASK      0x7FU
#define HSI2C_TX_FIFO_EMPTY         BIT8
#define HSI2C_RX_FIFO_EMPTY         BIT24
#define EXYNOS_FIFO_SIZE            16U

#define HSI2C_HS_MODE               BIT29
#define HSI2C_10BIT_ADDR_MODE       BIT30
#define HSI2C_AUTO_MODE             BIT31
#define HSI2C_TIMEOUT_EN            BIT31

#define HSI2C_MASTER_BUSY           BIT17

#define HSI2C_READ_WRITE            BIT16
#define HSI2C_STOP_AFTER_TRANS      BIT17
#define HSI2C_MASTER_RUN            BIT31

#define HSI2C_TIMEOUT_US            10000U
#define HSI2C_IDLE_TIMEOUT_US       1000U
#define BB_HALF_PERIOD_US           5U
#define BB_SCL_TIMEOUT_US           1000U

//
// Standard-mode 100 kHz timing parameters assuming aclk_peric_66 (~66.6 MHz).
//
#define EXYNOS5433_HSI2C_IPCLK_HZ   66600000U
#define EXYNOS5433_HSI2C_OPCLK_HZ   100000U

typedef enum {
  S2MPS13_BUS_UNINIT,
  S2MPS13_BUS_HSI2C,
  S2MPS13_BUS_BITBANG,
  S2MPS13_BUS_FAILED
} S2MPS13_BUS_MODE;

STATIC UINTN            mHsI2c0Base   = 0;
STATIC S2MPS13_BUS_MODE mBusMode      = S2MPS13_BUS_UNINIT;
STATIC UINT8            mSavedGpd2Con = 0;
STATIC UINT8            mSavedGpd2Pud = 0;
STATIC UINT32           mLastIntStat  = 0;
STATIC UINT32           mLastTrans    = 0;

STATIC
UINTN
GetHsI2c0Base (
  VOID
  )
{
  EFI_MEMORY_REGION_DESCRIPTOR Region;

  if (mHsI2c0Base != 0) {
    return mHsI2c0Base;
  }

  if (!EFI_ERROR (LocateMemoryRegionByName ("HSI2C0", &Region)) && Region.Address != 0) {
    mHsI2c0Base = (UINTN)Region.Address;
  } else {
    mHsI2c0Base = (UINTN)EXYNOS5433_HSI2C0_BASE;
  }

  return mHsI2c0Base;
}

//
// ---- Backend 1: Exynos 5433 HSI2C0 hardware controller (100 kHz Standard Mode) ----
//

STATIC
VOID
S2mps13HsI2cConfigure (
  IN UINTN Base
  )
{
  UINT32 Conf;
  UINT32 FtlCycle;
  UINT32 ClkCycle;
  UINT32 ClkDiv;
  UINT32 Temp;
  UINT32 TSclL;
  UINT32 TSclH;
  UINT32 TDataSu;
  UINT32 TDataHd;
  UINT32 TSrRelease;
  UINT32 Fs1;
  UINT32 Fs2;
  UINT32 Fs3;
  UINT32 Sla;

  MmioOr32 (Base + HSI2C_CTL, HSI2C_SW_RST);
  MicroSecondDelay (5);
  MmioAnd32 (Base + HSI2C_CTL, ~HSI2C_SW_RST);
  MicroSecondDelay (5);

  Conf     = MmioRead32 (Base + HSI2C_CONF);
  FtlCycle = (Conf >> 16) & 0x7U;

  //
  // Standard-mode 100 kHz timing calculation (per Linux i2c-exynos5.c).
  //
  ClkCycle = EXYNOS5433_HSI2C_IPCLK_HZ / EXYNOS5433_HSI2C_OPCLK_HZ;
  ClkDiv   = (ClkCycle / 16U) - 1U;
  if (ClkDiv > 0xFFU) {
    ClkDiv = 0xFFU;
  }

  Temp       = ClkCycle / (ClkDiv + 1U);
  TSclL      = Temp / 2U;
  TSclH      = (TSclL > (FtlCycle + 1U)) ? (TSclL - FtlCycle) : 2U;
  TDataSu    = TSclL / 2U;
  TDataHd    = TSclL / 2U;
  TSrRelease = Temp;

  Fs1 = (TSclL << 24) | (TSclL << 16) | (TSclL << 8);
  Fs2 = (TDataSu << 24) | (TSclL << 8) | TSclH;
  Fs3 = (ClkDiv << 16) | TSrRelease;
  Sla = TDataHd & 0xFFFFU;

  MmioWrite32 (Base + HSI2C_TIMING_FS1, Fs1);
  MmioWrite32 (Base + HSI2C_TIMING_FS2, Fs2);
  MmioWrite32 (Base + HSI2C_TIMING_FS3, Fs3);
  MmioWrite32 (Base + HSI2C_TIMING_SLA, Sla);

  MmioWrite32 (Base + HSI2C_CTL, HSI2C_FUNC_MODE_I2C | HSI2C_MASTER);
  MmioWrite32 (Base + HSI2C_TRAIL_CTL, HSI2C_TRAILING_COUNT);
  MmioWrite32 (
    Base + HSI2C_CONF,
    (Conf & ~(HSI2C_HS_MODE | HSI2C_10BIT_ADDR_MODE)) | HSI2C_AUTO_MODE
    );

  MmioAnd32 (Base + HSI2C_TIMEOUT, ~HSI2C_TIMEOUT_EN);
  MmioWrite32 (Base + HSI2C_INT_EN, 0);
  MmioWrite32 (Base + HSI2C_INT_STAT, MmioRead32 (Base + HSI2C_INT_STAT));
}

STATIC
EFI_STATUS
S2mps13HsI2cXfer (
  IN     UINTN    Base,
  IN     UINT8    SlaveAddr,
  IN OUT UINT8   *Buffer,
  IN     UINTN    BufferLen,
  IN     BOOLEAN  IsRead,
  IN     BOOLEAN  Stop,
  IN     BOOLEAN  WaitIdle,
  IN     BOOLEAN  Verbose
  )
{
  UINT32     Ctl;
  UINT32     FifoCtl;
  UINT32     AutoConf;
  UINT32     IntStat;
  UINT32     FifoStat;
  UINT32     TransStat;
  UINTN      MsgPtr = 0;
  EFI_STATUS Status = EFI_TIMEOUT;

  if (Buffer == NULL || BufferLen == 0) {
    return EFI_INVALID_PARAMETER;
  }

  if (WaitIdle) {
    UINT32 IdleTimeout;

    for (IdleTimeout = HSI2C_IDLE_TIMEOUT_US; IdleTimeout > 0; IdleTimeout--) {
      if ((MmioRead32 (Base + HSI2C_TRANS_STATUS) & HSI2C_MASTER_BUSY) == 0) {
        break;
      }
      MicroSecondDelay (1);
    }

    if (IdleTimeout == 0) {
      S2mps13HsI2cConfigure (Base);
    }
  }

  Ctl = HSI2C_FUNC_MODE_I2C |
        HSI2C_MASTER |
        (IsRead ? HSI2C_RXCHON : HSI2C_TXCHON);
  MmioWrite32 (Base + HSI2C_CTL, Ctl);

  MmioAnd32 (Base + HSI2C_TIMEOUT, ~HSI2C_TIMEOUT_EN);
  MmioWrite32 (Base + HSI2C_INT_STAT, MmioRead32 (Base + HSI2C_INT_STAT));

  FifoCtl = HSI2C_RXFIFO_EN |
            HSI2C_TXFIFO_EN |
            HSI2C_RXFIFO_TRIG (BufferLen) |
            HSI2C_TXFIFO_TRIG (BufferLen);
  MmioWrite32 (Base + HSI2C_FIFO_CTL, FifoCtl);

  MmioWrite32 (Base + HSI2C_ADDR, ((UINT32)(SlaveAddr & 0x7FU) << 10));

  AutoConf = MmioRead32 (Base + HSI2C_AUTO_CONF);
  AutoConf &= ~(HSI2C_READ_WRITE | HSI2C_STOP_AFTER_TRANS | 0xFFFFU);
  AutoConf |= IsRead ? HSI2C_READ_WRITE : 0U;
  AutoConf |= Stop ? HSI2C_STOP_AFTER_TRANS : 0U;
  AutoConf |= (UINT32)(BufferLen & 0xFFFFU);
  MmioWrite32 (Base + HSI2C_AUTO_CONF, AutoConf);

  MmioWrite32 (Base + HSI2C_INT_EN, HSI2C_INT_TRANSFER_DONE | HSI2C_INT_CHK_TRANS_STATE);
  MmioOr32 (Base + HSI2C_AUTO_CONF, HSI2C_MASTER_RUN);

  if (IsRead) {
    for (UINT32 Timeout = HSI2C_TIMEOUT_US; Timeout > 0; Timeout--) {
      if ((MmioRead32 (Base + HSI2C_FIFO_STAT) & HSI2C_RX_FIFO_EMPTY) == 0 && MsgPtr < BufferLen) {
        Buffer[MsgPtr++] = (UINT8)MmioRead32 (Base + HSI2C_RXDATA);
      }

      IntStat = MmioRead32 (Base + HSI2C_INT_STAT);
      if ((IntStat & HSI2C_INT_CHK_TRANS_STATE) != 0) {
        TransStat    = MmioRead32 (Base + HSI2C_TRANS_STATUS);
        mLastIntStat = IntStat;
        mLastTrans   = TransStat;
        MmioWrite32 (Base + HSI2C_INT_STAT, IntStat);
        Status = ((IntStat & HSI2C_INT_NO_DEV) != 0) ? EFI_NO_RESPONSE : EFI_DEVICE_ERROR;
        goto Failed;
      }

      if (MsgPtr >= BufferLen && (IntStat & HSI2C_INT_TRANSFER_DONE) != 0) {
        MmioWrite32 (Base + HSI2C_INT_STAT, IntStat);
        MmioWrite32 (Base + HSI2C_INT_EN, 0);
        return EFI_SUCCESS;
      }

      MicroSecondDelay (1);
    }
  } else {
    for (UINT32 Timeout = HSI2C_TIMEOUT_US; Timeout > 0 && MsgPtr < BufferLen; Timeout--) {
      if ((MmioRead32 (Base + HSI2C_FIFO_STAT) & HSI2C_TX_FIFO_LVL_MASK) < EXYNOS_FIFO_SIZE) {
        MmioWrite32 (Base + HSI2C_TXDATA, Buffer[MsgPtr++]);
      } else {
        MicroSecondDelay (1);
      }
    }

    if (MsgPtr < BufferLen) {
      mLastIntStat = MmioRead32 (Base + HSI2C_INT_STAT);
      mLastTrans   = MmioRead32 (Base + HSI2C_TRANS_STATUS);
      goto Failed;
    }

    for (UINT32 Timeout = HSI2C_TIMEOUT_US; Timeout > 0; Timeout--) {
      IntStat  = MmioRead32 (Base + HSI2C_INT_STAT);
      FifoStat = MmioRead32 (Base + HSI2C_FIFO_STAT);

      if ((IntStat & HSI2C_INT_CHK_TRANS_STATE) != 0) {
        TransStat    = MmioRead32 (Base + HSI2C_TRANS_STATUS);
        mLastIntStat = IntStat;
        mLastTrans   = TransStat;
        MmioWrite32 (Base + HSI2C_INT_STAT, IntStat);
        Status = ((IntStat & HSI2C_INT_NO_DEV) != 0) ? EFI_NO_RESPONSE : EFI_DEVICE_ERROR;
        goto Failed;
      }

      if ((IntStat & HSI2C_INT_TRANSFER_DONE) != 0 && (FifoStat & HSI2C_TX_FIFO_EMPTY) != 0) {
        MmioWrite32 (Base + HSI2C_INT_STAT, IntStat);
        MmioWrite32 (Base + HSI2C_INT_EN, 0);
        return EFI_SUCCESS;
      }

      MicroSecondDelay (1);
    }
  }

  mLastIntStat = MmioRead32 (Base + HSI2C_INT_STAT);
  mLastTrans   = MmioRead32 (Base + HSI2C_TRANS_STATUS);

Failed:
  if (Verbose) {
    DEBUG ((EFI_D_ERROR,
            "S2MPS13 HSI2C0: %a len=%u addr=0x%02x failed (%r, INT_STAT=0x%08x, TRANS=0x%08x)\n",
            IsRead ? "Read" : "Write",
            (UINT32)BufferLen,
            SlaveAddr,
            Status,
            mLastIntStat,
            mLastTrans));
  }
  S2mps13HsI2cConfigure (Base);
  return Status;
}

STATIC
EFI_STATUS
S2mps13HsI2cReadReg (
  IN  UINTN    Base,
  IN  UINT8    Reg,
  OUT UINT8   *Value,
  IN  BOOLEAN  Verbose
  )
{
  EFI_STATUS Status;
  UINT8      Tx = Reg;
  UINT8      Rx = 0;

  Status = S2mps13HsI2cXfer (Base, S2MPS13_I2C_ADDR, &Tx, 1, FALSE, FALSE, TRUE, Verbose);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = S2mps13HsI2cXfer (Base, S2MPS13_I2C_ADDR, &Rx, 1, TRUE, TRUE, FALSE, Verbose);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  *Value = Rx;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
S2mps13HsI2cWriteReg (
  IN UINTN    Base,
  IN UINT8    Reg,
  IN UINT8    Value,
  IN BOOLEAN  Verbose
  )
{
  UINT8 Buf[2];

  Buf[0] = Reg;
  Buf[1] = Value;

  return S2mps13HsI2cXfer (Base, S2MPS13_I2C_ADDR, Buf, sizeof (Buf), FALSE, TRUE, TRUE, Verbose);
}

//
// ---- Backend 2: Strict open-drain ~100 kHz GPIO bit-bang on gpd2-0 (SDA) / gpd2-1 (SCL) ----
//

STATIC
VOID
BbSdaHigh (
  VOID
  )
{
  MmioAnd32 (GPD2_CON_ADDR, ~0x0FU);
}

STATIC
VOID
BbSdaLow (
  VOID
  )
{
  MmioAndThenOr32 (GPD2_CON_ADDR, ~0x0FU, 0x01U);
}

STATIC
VOID
BbSclLow (
  VOID
  )
{
  MmioAndThenOr32 (GPD2_CON_ADDR, ~0xF0U, 0x10U);
}

STATIC
BOOLEAN
BbSclHigh (
  VOID
  )
{
  MmioAnd32 (GPD2_CON_ADDR, ~0xF0U);

  for (UINT32 Timeout = BB_SCL_TIMEOUT_US; Timeout > 0; Timeout--) {
    if ((MmioRead32 (GPD2_DAT_ADDR) & BIT1) != 0) {
      return TRUE;
    }
    MicroSecondDelay (1);
  }

  return FALSE;
}

STATIC
BOOLEAN
BbReadSda (
  VOID
  )
{
  return (MmioRead32 (GPD2_DAT_ADDR) & BIT0) != 0;
}

STATIC
VOID
BbEnter (
  VOID
  )
{
  MmioAnd32 (GPD2_CON_ADDR, ~0xFFU);
  MmioAnd32 (GPD2_DAT_ADDR, ~0x03U);
  MmioAndThenOr32 (GPD2_PUD_ADDR, ~0x0FU, 0x0FU);
  MicroSecondDelay (10);
}

STATIC
VOID
BbExit (
  VOID
  )
{
  MmioAnd32 (GPD2_CON_ADDR, ~0xFFU);
  MmioAndThenOr32 (GPD2_PUD_ADDR, ~0x0FU, mSavedGpd2Pud);
  MmioAndThenOr32 (GPD2_CON_ADDR, ~0xFFU, mSavedGpd2Con);
}

STATIC
EFI_STATUS
BbStop (
  VOID
  )
{
  BbSdaLow ();
  MicroSecondDelay (BB_HALF_PERIOD_US);
  if (!BbSclHigh ()) {
    BbSdaHigh ();
    return EFI_TIMEOUT;
  }
  MicroSecondDelay (BB_HALF_PERIOD_US);
  BbSdaHigh ();
  MicroSecondDelay (BB_HALF_PERIOD_US);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
BbStart (
  VOID
  )
{
  BbSdaHigh ();
  if (!BbSclHigh ()) {
    return EFI_TIMEOUT;
  }
  MicroSecondDelay (BB_HALF_PERIOD_US);
  BbSdaLow ();
  MicroSecondDelay (BB_HALF_PERIOD_US);
  BbSclLow ();
  MicroSecondDelay (BB_HALF_PERIOD_US);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
BbRestart (
  VOID
  )
{
  BbSdaHigh ();
  MicroSecondDelay (BB_HALF_PERIOD_US);
  if (!BbSclHigh ()) {
    return EFI_TIMEOUT;
  }
  MicroSecondDelay (BB_HALF_PERIOD_US);
  BbSdaLow ();
  MicroSecondDelay (BB_HALF_PERIOD_US);
  BbSclLow ();
  MicroSecondDelay (BB_HALF_PERIOD_US);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
BbBusReady (
  VOID
  )
{
  UINT32 Lines = MmioRead32 (GPD2_DAT_ADDR) & 0x03U;

  if ((Lines & BIT1) == 0) {
    // SCL stuck low: do not toggle.
    return EFI_DEVICE_ERROR;
  }

  if ((Lines & BIT0) == 0) {
    for (UINTN Pulse = 0; Pulse < 9; Pulse++) {
      BbSclLow ();
      MicroSecondDelay (BB_HALF_PERIOD_US);
      if (!BbSclHigh ()) {
        return EFI_TIMEOUT;
      }
      MicroSecondDelay (BB_HALF_PERIOD_US);
      if (BbReadSda ()) {
        break;
      }
    }

    if (EFI_ERROR (BbStop ())) {
      return EFI_TIMEOUT;
    }
  }

  Lines = MmioRead32 (GPD2_DAT_ADDR) & 0x03U;
  return (Lines == 0x03U) ? EFI_SUCCESS : EFI_DEVICE_ERROR;
}

STATIC
EFI_STATUS
BbWriteByte (
  IN UINT8 Byte
  )
{
  BOOLEAN Ack;

  for (INTN Bit = 7; Bit >= 0; Bit--) {
    if (((Byte >> Bit) & 1U) != 0) {
      BbSdaHigh ();
    } else {
      BbSdaLow ();
    }
    MicroSecondDelay (BB_HALF_PERIOD_US);
    if (!BbSclHigh ()) {
      return EFI_TIMEOUT;
    }
    MicroSecondDelay (BB_HALF_PERIOD_US);
    BbSclLow ();
    MicroSecondDelay (BB_HALF_PERIOD_US);
  }

  // Release SDA to sample ACK.
  BbSdaHigh ();
  MicroSecondDelay (BB_HALF_PERIOD_US);
  if (!BbSclHigh ()) {
    return EFI_TIMEOUT;
  }
  MicroSecondDelay (BB_HALF_PERIOD_US);
  Ack = !BbReadSda ();
  BbSclLow ();
  MicroSecondDelay (BB_HALF_PERIOD_US);

  return Ack ? EFI_SUCCESS : EFI_NO_RESPONSE;
}

STATIC
EFI_STATUS
BbReadByte (
  IN  BOOLEAN  SendAck,
  OUT UINT8   *Byte
  )
{
  UINT8 Val = 0;

  BbSdaHigh ();
  for (INTN Bit = 7; Bit >= 0; Bit--) {
    MicroSecondDelay (BB_HALF_PERIOD_US);
    if (!BbSclHigh ()) {
      return EFI_TIMEOUT;
    }
    MicroSecondDelay (BB_HALF_PERIOD_US);
    if (BbReadSda ()) {
      Val |= (UINT8)(1U << Bit);
    }
    BbSclLow ();
    MicroSecondDelay (BB_HALF_PERIOD_US);
  }

  if (SendAck) {
    BbSdaLow ();
  } else {
    BbSdaHigh ();
  }
  MicroSecondDelay (BB_HALF_PERIOD_US);
  if (!BbSclHigh ()) {
    return EFI_TIMEOUT;
  }
  MicroSecondDelay (BB_HALF_PERIOD_US);
  BbSclLow ();
  BbSdaHigh ();
  MicroSecondDelay (BB_HALF_PERIOD_US);

  *Byte = Val;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
S2mps13BbReadReg (
  IN  UINT8  Reg,
  OUT UINT8 *Value
  )
{
  EFI_STATUS Status;

  BbEnter ();

  Status = BbBusReady ();
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  Status = BbStart ();
  if (EFI_ERROR (Status)) {
    goto Stop;
  }

  Status = BbWriteByte ((UINT8)((S2MPS13_I2C_ADDR << 1) | 0U));
  if (EFI_ERROR (Status)) {
    goto Stop;
  }

  Status = BbWriteByte (Reg);
  if (EFI_ERROR (Status)) {
    goto Stop;
  }

  Status = BbRestart ();
  if (EFI_ERROR (Status)) {
    goto Stop;
  }

  Status = BbWriteByte ((UINT8)((S2MPS13_I2C_ADDR << 1) | 1U));
  if (EFI_ERROR (Status)) {
    goto Stop;
  }

  Status = BbReadByte (FALSE, Value);

Stop:
  BbStop ();
Done:
  BbExit ();
  return Status;
}

STATIC
EFI_STATUS
S2mps13BbWriteReg (
  IN UINT8 Reg,
  IN UINT8 Value
  )
{
  EFI_STATUS Status;

  BbEnter ();

  Status = BbBusReady ();
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  Status = BbStart ();
  if (EFI_ERROR (Status)) {
    goto Stop;
  }

  Status = BbWriteByte ((UINT8)((S2MPS13_I2C_ADDR << 1) | 0U));
  if (EFI_ERROR (Status)) {
    goto Stop;
  }

  Status = BbWriteByte (Reg);
  if (EFI_ERROR (Status)) {
    goto Stop;
  }

  Status = BbWriteByte (Value);

Stop:
  BbStop ();
Done:
  BbExit ();
  return Status;
}

//
// ---- One-time initialization & backend selection ----
//

STATIC
EFI_STATUS
S2mps13Init (
  IN UINTN Base
  )
{
  EFI_GPIO_PROTOCOL *Gpio = NULL;
  EFI_STATUS         Status;
  EFI_STATUS         HsStatus;
  EFI_STATUS         BbStatus;
  UINT8              HsId = 0;
  UINT8              BbId = 0;

  //
  // Ensure GpioDxe has mapped pinctrl_peric (0x14CC0000) before touching GPD2.
  //
  Status = gBS->LocateProtocol (&gEfiGpioProtocolGuid, NULL, (VOID **)&Gpio);
  if (EFI_ERROR (Status) || Gpio == NULL) {
    DEBUG ((EFI_D_ERROR, "S2MPS13: GpioProtocol unavailable (%r)\n", Status));
    mBusMode = S2MPS13_BUS_FAILED;
    return EFI_NOT_READY;
  }

  //
  // 2-line read-only initial snapshot before modifying any register.
  //
  DEBUG ((EFI_D_ERROR,
          "S2MPS13 INIT: GPD2 CON=%08x DAT=%02x PUD=%04x CTL=%08x CONF=%08x TRANS=%08x ADDR=%08x\n",
          MmioRead32 (GPD2_CON_ADDR),
          MmioRead32 (GPD2_DAT_ADDR) & 0xFFU,
          MmioRead32 (GPD2_PUD_ADDR) & 0xFFFFU,
          MmioRead32 (Base + HSI2C_CTL),
          MmioRead32 (Base + HSI2C_CONF),
          MmioRead32 (Base + HSI2C_TRANS_STATUS),
          MmioRead32 (Base + HSI2C_ADDR)));
  DEBUG ((EFI_D_ERROR,
          "S2MPS13 INIT: HS=%08x,%08x,%08x FS=%08x,%08x,%08x SLA=%08x\n",
          MmioRead32 (Base + HSI2C_TIMING_HS1),
          MmioRead32 (Base + HSI2C_TIMING_HS2),
          MmioRead32 (Base + HSI2C_TIMING_HS3),
          MmioRead32 (Base + HSI2C_TIMING_FS1),
          MmioRead32 (Base + HSI2C_TIMING_FS2),
          MmioRead32 (Base + HSI2C_TIMING_FS3),
          MmioRead32 (Base + HSI2C_TIMING_SLA)));

  //
  // Save original gpd2-0/1 CON and 2-bit PUD fields once before touching pins.
  //
  mSavedGpd2Con = (UINT8)(MmioRead32 (GPD2_CON_ADDR) & 0xFFU);
  mSavedGpd2Pud = (UINT8)(MmioRead32 (GPD2_PUD_ADDR) & 0x0FU);

  //
  // Backend 1: Mux gpd2-0 (SDA) / gpd2-1 (SCL) to FUNCTION_2 (HS_I2C0) + 2-bit PULL_UP.
  //
  MmioAndThenOr32 (GPD2_CON_ADDR, ~0xFFU, 0x22U);
  MmioAndThenOr32 (GPD2_PUD_ADDR, ~0x0FU, 0x0FU);
  MicroSecondDelay (5);

  S2mps13HsI2cConfigure (Base);
  HsStatus = S2mps13HsI2cReadReg (Base, S2MPS13_REG_ID, &HsId, FALSE);
  if (!EFI_ERROR (HsStatus) && HsId != 0x00U && HsId != 0xFFU) {
    mBusMode = S2MPS13_BUS_HSI2C;
    DEBUG ((EFI_D_ERROR, "S2MPS13: HSI2C0 OK (ID=0x%02x)\n", HsId));
    return EFI_SUCCESS;
  }

  //
  // Reset HSI2C0 idle before trying the open-drain GPIO bit-bang backend.
  //
  S2mps13HsI2cConfigure (Base);

  //
  // Backend 2: Strict open-drain ~100 kHz bit-bang on gpd2-0 (SDA) / gpd2-1 (SCL).
  //
  BbStatus = S2mps13BbReadReg (S2MPS13_REG_ID, &BbId);
  if (!EFI_ERROR (BbStatus) && BbId != 0x00U && BbId != 0xFFU) {
    mBusMode = S2MPS13_BUS_BITBANG;
    DEBUG ((EFI_D_ERROR,
            "S2MPS13: HSI2C0 failed (%r, ID=0x%02x, INT=%08x, TR=%08x); using bit-bang (ID=0x%02x)\n",
            HsStatus, HsId, mLastIntStat, mLastTrans, BbId));
    return EFI_SUCCESS;
  }

  mBusMode = S2MPS13_BUS_FAILED;
  DEBUG ((EFI_D_ERROR,
          "S2MPS13: HSI2C0=(%r,ID=%02x,INT=%08x,TR=%08x) BB=(%r,ID=%02x,DAT=%02x)\n",
          HsStatus, HsId, mLastIntStat, mLastTrans,
          BbStatus, BbId, MmioRead32 (GPD2_DAT_ADDR) & 0xFFU));
  return EFI_DEVICE_ERROR;
}

EFI_STATUS
S2mps13ReadReg (
  IN  UINT8  Reg,
  OUT UINT8 *Value
  )
{
  EFI_STATUS Status;
  UINTN      Base;

  if (Value == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Base = GetHsI2c0Base ();
  if (mBusMode == S2MPS13_BUS_UNINIT) {
    Status = S2mps13Init (Base);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  switch (mBusMode) {
    case S2MPS13_BUS_HSI2C:
      return S2mps13HsI2cReadReg (Base, Reg, Value, TRUE);
    case S2MPS13_BUS_BITBANG:
      return S2mps13BbReadReg (Reg, Value);
    default:
      return EFI_DEVICE_ERROR;
  }
}

EFI_STATUS
S2mps13WriteReg (
  IN UINT8 Reg,
  IN UINT8 Value
  )
{
  EFI_STATUS Status;
  UINTN      Base;

  //
  // Strict safety allowlist: never touch any BUCK or non-microSD LDO register.
  //
  if (Reg != S2MPS13_REG_L2CTRL && Reg != S2MPS13_REG_L17CTRL) {
    return EFI_ACCESS_DENIED;
  }

  Base = GetHsI2c0Base ();
  if (mBusMode == S2MPS13_BUS_UNINIT) {
    Status = S2mps13Init (Base);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  switch (mBusMode) {
    case S2MPS13_BUS_HSI2C:
      return S2mps13HsI2cWriteReg (Base, Reg, Value, TRUE);
    case S2MPS13_BUS_BITBANG:
      return S2mps13BbWriteReg (Reg, Value);
    default:
      return EFI_DEVICE_ERROR;
  }
}
