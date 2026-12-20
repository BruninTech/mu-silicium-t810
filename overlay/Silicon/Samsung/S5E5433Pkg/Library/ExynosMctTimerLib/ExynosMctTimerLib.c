/**
  Copyright (c) 2026, Project Silicium Contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Base.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>

#include <ExynosMct.h>

STATIC
UINT64
GetMctFrequency (
  VOID
  )
{
  UINT64 Freq = FixedPcdGet64 (PcdTimerFreqOverwrite);

  return (Freq != 0) ? Freq : 24000000ULL;
}

STATIC
VOID
EnsureMctRunning (
  VOID
  )
{
  UINT32 Tcon = MmioRead32 (EXYNOS5433_MCT_BASE + MCT_G_TCON);

  if ((Tcon & MCT_G_TCON_START) == 0) {
    MctWriteSync (
      EXYNOS5433_MCT_BASE,
      MCT_G_TCON,
      Tcon | MCT_G_TCON_START,
      MCT_G_WSTAT_TCON
      );
  }
}

STATIC
UINTN
MulDivWithRounding (
  IN UINT64  MultA,
  IN UINT64  MultB,
  IN UINT64  Div,
  IN BOOLEAN RoundUp
  )
{
  UINT64 Result;
  UINT64 Remainder;

  ASSERT (Div != 0);

  Result = MultU64x64 (DivU64x64Remainder (MultA, Div, &Remainder), MultB);
  Result += DivU64x64Remainder (MultU64x64 (Remainder, MultB), Div, &Remainder);

  if (RoundUp && (Remainder != 0)) {
    Result += 1;
  }

  return (UINTN)Result;
}

UINTN
EFIAPI
NanoSecondDelay (
  IN UINTN NanoSeconds
  )
{
  UINT64 Ticks;
  UINT64 Start;
  UINT64 Now;

  EnsureMctRunning ();

  Ticks = MulDivWithRounding (NanoSeconds, GetMctFrequency (), 1000000000ULL, TRUE);
  if (Ticks == 0) {
    Ticks = 1;
  }

  Start = MctReadCounter64 (EXYNOS5433_MCT_BASE);
  do {
    Now = MctReadCounter64 (EXYNOS5433_MCT_BASE);
  } while ((Now - Start) < Ticks);

  return NanoSeconds;
}

UINTN
EFIAPI
MicroSecondDelay (
  IN UINTN MicroSeconds
  )
{
  UINTN InputMicroSeconds = MicroSeconds;

  while (MicroSeconds >= 1000000U) {
    MicroSeconds -= 1000000U;
    NanoSecondDelay (1000000000U);
  }

  if (MicroSeconds != 0) {
    NanoSecondDelay (MicroSeconds * 1000U);
  }

  return InputMicroSeconds;
}

UINT64
EFIAPI
GetPerformanceCounter (
  VOID
  )
{
  EnsureMctRunning ();
  return MctReadCounter64 (EXYNOS5433_MCT_BASE);
}

UINT64
EFIAPI
GetPerformanceCounterProperties (
  OUT UINT64 *StartValue OPTIONAL,
  OUT UINT64 *EndValue OPTIONAL
  )
{
  if (StartValue != NULL) {
    *StartValue = 0ULL;
  }

  if (EndValue != NULL) {
    *EndValue = 0xFFFFFFFFFFFFFFFFULL;
  }

  return GetMctFrequency ();
}

UINT64
EFIAPI
GetTimeInNanoSecond (
  IN UINT64 Ticks
  )
{
  return MulDivWithRounding (Ticks, 1000000000ULL, GetMctFrequency (), FALSE);
}
