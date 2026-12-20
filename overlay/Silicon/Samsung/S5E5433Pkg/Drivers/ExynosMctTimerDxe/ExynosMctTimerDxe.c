/**
  Copyright (c) 2026, Project Silicium Contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <PiDxe.h>

#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>

#include <Protocol/HardwareInterrupt.h>
#include <Protocol/Timer.h>

#include <ExynosMct.h>

STATIC UINTN                           mMctBase                  = EXYNOS5433_MCT_BASE;
STATIC EFI_TIMER_NOTIFY                mTimerNotifyFunction      = NULL;
STATIC EFI_EVENT                       mExitBootServicesEvent    = NULL;
STATIC UINT64                          mTimerPeriod              = 0;
STATIC UINT64                          mTimerTicks               = 0;
STATIC UINT64                          mCompareValue             = 0;
STATIC UINT64                          mElapsedPeriod            = 1;
STATIC EFI_HARDWARE_INTERRUPT_PROTOCOL *mInterrupt               = NULL;

STATIC
VOID
MctProgramComparator (
  IN UINT64 CompareVal
  )
{
  MctWriteSync (mMctBase, MCT_G_COMP0_L, (UINT32)(CompareVal & 0xFFFFFFFFULL), MCT_G_WSTAT_COMP0_L);
  MctWriteSync (mMctBase, MCT_G_COMP0_U, (UINT32)(CompareVal >> 32), MCT_G_WSTAT_COMP0_U);
}

STATIC
VOID
MctDisableComparator (
  VOID
  )
{
  UINT32 Tcon;

  MmioWrite32 (mMctBase + MCT_G_INT_ENB, 0);
  Tcon = MmioRead32 (mMctBase + MCT_G_TCON);
  Tcon &= ~(MCT_G_TCON_COMP0_ENABLE | MCT_G_TCON_COMP0_AUTO_INC);
  Tcon |= MCT_G_TCON_START;
  MctWriteSync (mMctBase, MCT_G_TCON, Tcon, MCT_G_WSTAT_TCON);
  MmioWrite32 (mMctBase + MCT_G_INT_CSTAT, MCT_G_INT_COMP0);
  MemoryFence ();
}

EFI_STATUS
EFIAPI
TimerDriverRegisterHandler (
  IN EFI_TIMER_ARCH_PROTOCOL *This,
  IN EFI_TIMER_NOTIFY         NotifyFunction
  )
{
  if ((NotifyFunction == NULL) && (mTimerNotifyFunction == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  if ((NotifyFunction != NULL) && (mTimerNotifyFunction != NULL)) {
    return EFI_ALREADY_STARTED;
  }

  mTimerNotifyFunction = NotifyFunction;
  return EFI_SUCCESS;
}

VOID
EFIAPI
ExitBootServicesEvent (
  IN EFI_EVENT Event,
  IN VOID     *Context
  )
{
  MctDisableComparator ();
  if (mInterrupt != NULL) {
    mInterrupt->DisableInterruptSource (mInterrupt, EXYNOS5433_MCT_G0_INTID);
  }
}

EFI_STATUS
EFIAPI
TimerDriverSetTimerPeriod (
  IN EFI_TIMER_ARCH_PROTOCOL *This,
  IN UINT64                   TimerPeriod
  )
{
  EFI_TPL OriginalTPL;
  UINT64  TimerFreq;
  UINT64  TimerTicks;
  UINT64  CurrentValue;
  UINT32  Tcon;

  TimerFreq = FixedPcdGet64 (PcdTimerFreqOverwrite);
  if (TimerFreq == 0) {
    TimerFreq = 24000000ULL;
  }

  MctDisableComparator ();

  if (TimerPeriod != 0) {
    TimerTicks = DivU64x32 (MultU64x64 (TimerPeriod, TimerFreq), 10000000U);
    if (TimerTicks == 0) {
      TimerTicks = 1;
    }

    OriginalTPL = gBS->RaiseTPL (TPL_HIGH_LEVEL);

    mTimerTicks    = TimerTicks;
    mTimerPeriod   = TimerPeriod;
    mElapsedPeriod = 1;

    CurrentValue  = MctReadCounter64 (mMctBase);
    mCompareValue = CurrentValue + mTimerTicks;

    MctProgramComparator (mCompareValue);
    MmioWrite32 (mMctBase + MCT_G_INT_CSTAT, MCT_G_INT_COMP0);
    MmioWrite32 (mMctBase + MCT_G_INT_ENB, MCT_G_INT_COMP0);

    Tcon = MmioRead32 (mMctBase + MCT_G_TCON);
    Tcon &= ~MCT_G_TCON_COMP0_AUTO_INC;
    Tcon |= MCT_G_TCON_START | MCT_G_TCON_COMP0_ENABLE;
    MctWriteSync (mMctBase, MCT_G_TCON, Tcon, MCT_G_WSTAT_TCON);

    gBS->RestoreTPL (OriginalTPL);
  } else {
    mTimerPeriod   = 0;
    mElapsedPeriod = 1;
  }

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
TimerDriverGetTimerPeriod (
  IN  EFI_TIMER_ARCH_PROTOCOL *This,
  OUT UINT64                  *TimerPeriod
  )
{
  if (TimerPeriod == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *TimerPeriod = mTimerPeriod;
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
TimerDriverGenerateSoftInterrupt (
  IN EFI_TIMER_ARCH_PROTOCOL *This
  )
{
  return EFI_UNSUPPORTED;
}

STATIC EFI_TIMER_ARCH_PROTOCOL mTimer = {
  TimerDriverRegisterHandler,
  TimerDriverSetTimerPeriod,
  TimerDriverGetTimerPeriod,
  TimerDriverGenerateSoftInterrupt
};

VOID
EFIAPI
TimerInterruptHandler (
  IN HARDWARE_INTERRUPT_SOURCE Source,
  IN EFI_SYSTEM_CONTEXT        SystemContext
  )
{
  EFI_TPL OriginalTPL;
  UINT64  CurrentValue;
  UINT64  Elapsed;
  UINT32  Tcon;

  OriginalTPL = gBS->RaiseTPL (TPL_HIGH_LEVEL);

  MmioWrite32 (mMctBase + MCT_G_INT_CSTAT, MCT_G_INT_COMP0);
  mInterrupt->EndOfInterrupt (mInterrupt, Source);

  if (mTimerPeriod != 0 && mTimerTicks != 0) {
    CurrentValue = MctReadCounter64 (mMctBase);
    Elapsed      = 0;

    do {
      mCompareValue += mTimerTicks;
      Elapsed++;
    } while (mCompareValue <= CurrentValue);

    mElapsedPeriod = Elapsed;

    //
    // Disable COMP0 briefly while updating the 64-bit compare registers so
    // an intermediate match cannot occur, then re-enable COMP0.
    //
    Tcon = MmioRead32 (mMctBase + MCT_G_TCON);
    Tcon &= ~(MCT_G_TCON_COMP0_ENABLE | MCT_G_TCON_COMP0_AUTO_INC);
    Tcon |= MCT_G_TCON_START;
    MctWriteSync (mMctBase, MCT_G_TCON, Tcon, MCT_G_WSTAT_TCON);

    MctProgramComparator (mCompareValue);
    MmioWrite32 (mMctBase + MCT_G_INT_CSTAT, MCT_G_INT_COMP0);

    Tcon |= MCT_G_TCON_COMP0_ENABLE;
    MctWriteSync (mMctBase, MCT_G_TCON, Tcon, MCT_G_WSTAT_TCON);

    if (mTimerNotifyFunction != NULL) {
      mTimerNotifyFunction (mTimerPeriod * mElapsedPeriod);
    }
  }

  gBS->RestoreTPL (OriginalTPL);
}

EFI_STATUS
EFIAPI
TimerInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  EFI_HANDLE                   Handle;
  EFI_STATUS                   Status;
  EFI_MEMORY_REGION_DESCRIPTOR MctRegion;

  Status = LocateMemoryRegionByName ("MCT", &MctRegion);
  if (!EFI_ERROR (Status) && MctRegion.Address != 0) {
    mMctBase = (UINTN)MctRegion.Address;
  }

  Status = gBS->LocateProtocol (&gHardwareInterruptProtocolGuid, NULL, (VOID **)&mInterrupt);
  ASSERT_EFI_ERROR (Status);

  MctDisableComparator ();

  Status = mInterrupt->RegisterInterruptSource (mInterrupt, EXYNOS5433_MCT_G0_INTID, TimerInterruptHandler);
  ASSERT_EFI_ERROR (Status);

  Status = mInterrupt->EnableInterruptSource (mInterrupt, EXYNOS5433_MCT_G0_INTID);
  ASSERT_EFI_ERROR (Status);

  Status = TimerDriverSetTimerPeriod (&mTimer, FixedPcdGet32 (PcdTimerPeriod));
  ASSERT_EFI_ERROR (Status);

  Handle = NULL;
  Status = gBS->InstallMultipleProtocolInterfaces (
                  &Handle,
                  &gEfiTimerArchProtocolGuid,
                  &mTimer,
                  NULL
                  );
  ASSERT_EFI_ERROR (Status);

  Status = gBS->CreateEvent (
                  EVT_SIGNAL_EXIT_BOOT_SERVICES,
                  TPL_NOTIFY,
                  ExitBootServicesEvent,
                  NULL,
                  &mExitBootServicesEvent
                  );
  ASSERT_EFI_ERROR (Status);

  return Status;
}
