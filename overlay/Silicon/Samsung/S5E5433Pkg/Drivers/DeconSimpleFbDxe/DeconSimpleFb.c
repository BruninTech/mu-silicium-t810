/**
  Copyright (c) 2026, Project Silicium Contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/FrameBufferBltLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include <Configuration/BootDevices.h>
#include <Device/Gpio.h>
#include <Protocol/BlockIo.h>
#include <Protocol/EFIGpio.h>
#include <Protocol/SimpleFileSystem.h>

#define DECON_UPDATE_OFFSET     0x1410U
#define DECON_TRIGGER_OFFSET    0x2040U
#define DECON_TRIGGER_CMD_START 0xE0000003U

#define SECLOG_MAGIC            0x4D474F4CU // "LOGM"
#define SECLOG_RING_SIZE        0x00200000U

#define EXYNOS5433_PMU_BASE     0x105C0000ULL
#define PMU_SWRESET             0x0400U
#define PMU_INFORM2             0x0808U
#define PMU_INFORM3             0x080CU
#define SBOOT_NO_LPM_MAGIC      0x12345678U
#define SBOOT_REBOOT_RECOVERY   0x12345674U

STATIC FRAME_BUFFER_CONFIGURE *mFrameBufferConfiguration = NULL;
STATIC EFI_PHYSICAL_ADDRESS    mDeconBase                = 0;
STATIC EFI_PHYSICAL_ADDRESS    mFbBase                   = 0;
STATIC UINTN                   mFbSize                   = 0;
STATIC EFI_EVENT               mRefreshTimerEvent        = NULL;
STATIC EFI_EVENT               mExitBootServicesEvent    = NULL;

STATIC
VOID
DeconTriggerFlush (
  VOID
  )
{
  if (mFbBase != 0 && mFbSize != 0) {
    WriteBackDataCacheRange ((VOID *)(UINTN)mFbBase, mFbSize);
  }

  if (mDeconBase != 0) {
    MemoryFence ();
    MmioOr32 ((UINTN)(mDeconBase + DECON_UPDATE_OFFSET), BIT0);
    MemoryFence ();
    MmioWrite32 ((UINTN)(mDeconBase + DECON_TRIGGER_OFFSET), DECON_TRIGGER_CMD_START);
    MemoryFence ();
  }
}

STATIC
VOID
SecLogAppend (
  IN OUT UINT32     *Counter,
  IN     volatile UINT8 *Ring,
  IN     CONST CHAR8    *Text
  )
{
  UINT32 Pos = *Counter;

  for (UINTN i = 0; Text[i] != '\0'; i++) {
    Ring[Pos & (SECLOG_RING_SIZE - 1U)] = (UINT8)Text[i];
    Pos++;
  }

  *Counter = Pos;
}

STATIC
VOID
ProbeArchTimer (
  OUT CHAR8 *Buffer,
  IN  UINTN  BufferSize
  )
{
  UINT64                       CurEl = 0;
  UINT64                       CntFrq = 0;
  UINT64                       Pct0 = 0;
  UINT64                       Pct1 = 0;
  UINT64                       Vct0 = 0;
  UINT64                       Vct1 = 0;
  EFI_MEMORY_REGION_DESCRIPTOR GicdRegion;
  EFI_PHYSICAL_ADDRESS         GicdT0Addr;
  UINT32                       GicdT0;

  __asm__ __volatile__ ("mrs %0, CurrentEL" : "=r"(CurEl));
  __asm__ __volatile__ ("mrs %0, cntfrq_el0" : "=r"(CntFrq));
  __asm__ __volatile__ ("isb\n\tmrs %0, cntpct_el0" : "=r"(Pct0) :: "memory");
  __asm__ __volatile__ ("isb\n\tmrs %0, cntvct_el0" : "=r"(Vct0) :: "memory");

  MicroSecondDelay (5000);

  __asm__ __volatile__ ("isb\n\tmrs %0, cntpct_el0" : "=r"(Pct1) :: "memory");
  __asm__ __volatile__ ("isb\n\tmrs %0, cntvct_el0" : "=r"(Vct1) :: "memory");

  GicdT0Addr = 0x11001800ULL;
  ZeroMem (&GicdRegion, sizeof (GicdRegion));
  if (!EFI_ERROR (LocateMemoryRegionByName ("GICD", &GicdRegion)) && GicdRegion.Address != 0) {
    GicdT0Addr = GicdRegion.Address + 0x800ULL;
  }
  GicdT0 = MmioRead32 ((UINTN)GicdT0Addr);

  AsciiSPrint (
    Buffer,
    BufferSize,
    "WOA_PROBE: EL=%u CNTFRQ=%lu CNTPCT=%lu->%lu (d=%lu) CNTVCT=%lu->%lu (d=%lu) GICD_T0=0x%08x\n",
    (UINT32)(CurEl >> 2),
    CntFrq,
    Pct0,
    Pct1,
    Pct1 - Pct0,
    Vct0,
    Vct1,
    Vct1 - Vct0,
    GicdT0
    );

  DEBUG ((EFI_D_ERROR, "%a", Buffer));
}

STATIC
VOID
ProbeStorage (
  OUT CHAR8 *Buffer,
  IN  UINTN  BufferSize
  )
{
  EFI_HANDLE                   *Handles = NULL;
  UINTN                         BlkIoCount = 0;
  UINTN                         FsCount = 0;
  EFI_GPIO_PROTOCOL            *GpioProtocol = NULL;
  UINT32                        Gpa2Dat = 0xFFU;
  EFI_MEMORY_REGION_DESCRIPTOR  Region;
  UINT32                        M0Ver = 0;
  UINT32                        M0Rint = 0;
  UINT32                        M2Ver = 0;
  UINT32                        M2Rint = 0;

  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &BlkIoCount, &Handles)) && Handles != NULL) {
    FreePool (Handles);
    Handles = NULL;
  } else {
    BlkIoCount = 0;
  }

  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &FsCount, &Handles)) && Handles != NULL) {
    FreePool (Handles);
    Handles = NULL;
  } else {
    FsCount = 0;
  }

  if (!EFI_ERROR (gBS->LocateProtocol (&gEfiGpioProtocolGuid, NULL, (VOID **)&GpioProtocol)) && GpioProtocol != NULL) {
    Gpa2Dat = MmioRead32 (0x10580044U) & 0xFFU;
  }

  ZeroMem (&Region, sizeof (Region));
  if (!EFI_ERROR (LocateMemoryRegionByName ("MSHC", &Region)) && Region.Address != 0) {
    M0Ver  = MmioRead32 ((UINTN)(Region.Address + 0x6CU));
    M0Rint = MmioRead32 ((UINTN)(Region.Address + 0x44U));
  }

  ZeroMem (&Region, sizeof (Region));
  if (!EFI_ERROR (LocateMemoryRegionByName ("MSHC2", &Region)) && Region.Address != 0) {
    M2Ver  = MmioRead32 ((UINTN)(Region.Address + 0x6CU));
    M2Rint = MmioRead32 ((UINTN)(Region.Address + 0x44U));
  }

  AsciiSPrint (
    Buffer,
    BufferSize,
    "STORAGE_PROBE: BlkIo=%u Fs=%u GPA2DAT=0x%02x M0(v=%08x,r=%08x) M2(v=%08x,r=%08x)\n",
    (UINT32)BlkIoCount,
    (UINT32)FsCount,
    Gpa2Dat,
    M0Ver,
    M0Rint,
    M2Ver,
    M2Rint
    );

  DEBUG ((EFI_D_ERROR, "%a", Buffer));
}

STATIC
VOID
CheckRecoveryEscapeHatch (
  VOID
  )
{
  EFI_STATUS                   Status;
  EFI_GPIO_PROTOCOL           *GpioProtocol = NULL;
  BOOLEAN                      State = TRUE;
  EFI_MEMORY_REGION_DESCRIPTOR SecLogRegion;
  EFI_MEMORY_REGION_DESCRIPTOR PmuRegion;
  UINTN                        PmuBase;

  Status = gBS->LocateProtocol (&gEfiGpioProtocolGuid, NULL, (VOID **)&GpioProtocol);
  if (EFI_ERROR (Status) || GpioProtocol == NULL) {
    return;
  }

  // Home button is gpa0-3, active-low (FALSE = held down).
  Status = GpioProtocol->GetState (BANK_ID_A, 0, 3, &State);
  if (EFI_ERROR (Status) || State) {
    return;
  }

  //
  // Home is held: deliberately do NOT log "KBOOT: up" so kboot-t810's
  // two-boot ledger hands the next boot back to S-Boot (RECOVERY / TWRP).
  //
  Status = LocateMemoryRegionByName ("SecLog", &SecLogRegion);
  if (!EFI_ERROR (Status) && SecLogRegion.Address != 0 && SecLogRegion.Length >= (0x1000U + SECLOG_RING_SIZE)) {
    volatile UINT32 *MagicPtr   = (volatile UINT32 *)(UINTN)(SecLogRegion.Address + 0xFF8U);
    volatile UINT32 *CounterPtr = (volatile UINT32 *)(UINTN)(SecLogRegion.Address + 0xFFCU);
    volatile UINT8  *Ring       = (volatile UINT8 *)(UINTN)(SecLogRegion.Address + 0x1000U);

    if (*MagicPtr == SECLOG_MAGIC) {
      UINT32 Counter = *CounterPtr;
      SecLogAppend (&Counter, Ring, "\nMu-Silicium UEFI: Home held -> Recovery fallback\n");
      MemoryFence ();
      *CounterPtr = Counter;
      MemoryFence ();
      WriteBackDataCacheRange ((VOID *)(UINTN)SecLogRegion.Address, (UINTN)SecLogRegion.Length);
    }
  }

  PmuBase = (UINTN)EXYNOS5433_PMU_BASE;
  if (!EFI_ERROR (LocateMemoryRegionByName ("PMU", &PmuRegion)) && PmuRegion.Address != 0) {
    PmuBase = (UINTN)PmuRegion.Address;
  }

  MmioWrite32 (PmuBase + PMU_INFORM2, SBOOT_NO_LPM_MAGIC);
  MmioWrite32 (PmuBase + PMU_INFORM3, SBOOT_REBOOT_RECOVERY);
  MemoryFence ();
  MmioWrite32 (PmuBase + PMU_SWRESET, 1U);
  CpuDeadLoop ();
}

STATIC
VOID
SecLogMarkKbootUp (
  VOID
  )
{
  EFI_STATUS                   Status;
  EFI_MEMORY_REGION_DESCRIPTOR SecLogRegion;
  volatile UINT32             *MagicPtr;
  volatile UINT32             *CounterPtr;
  volatile UINT8              *Ring;
  UINT32                       Counter;
  CONST CHAR8                 *Msg = "\nKBOOT: up\nMu-Silicium UEFI: GOP 2048x1536 ready\n";
  CHAR8                        ProbeMsg[192];
  CHAR8                        StorageMsg[160];

  ProbeArchTimer (ProbeMsg, sizeof (ProbeMsg));
  ProbeStorage (StorageMsg, sizeof (StorageMsg));

  Status = LocateMemoryRegionByName ("SecLog", &SecLogRegion);
  if (EFI_ERROR (Status) || SecLogRegion.Address == 0 || SecLogRegion.Length < (0x1000U + SECLOG_RING_SIZE)) {
    return;
  }

  MagicPtr   = (volatile UINT32 *)(UINTN)(SecLogRegion.Address + 0xFF8U);
  CounterPtr = (volatile UINT32 *)(UINTN)(SecLogRegion.Address + 0xFFCU);
  Ring       = (volatile UINT8 *)(UINTN)(SecLogRegion.Address + 0x1000U);

  if (*MagicPtr != SECLOG_MAGIC) {
    return;
  }

  Counter = *CounterPtr;
  SecLogAppend (&Counter, Ring, Msg);
  SecLogAppend (&Counter, Ring, ProbeMsg);
  SecLogAppend (&Counter, Ring, StorageMsg);

  MemoryFence ();
  *CounterPtr = Counter;
  MemoryFence ();
  WriteBackDataCacheRange ((VOID *)(UINTN)SecLogRegion.Address, (UINTN)SecLogRegion.Length);
}

STATIC
VOID
EFIAPI
DeconRefreshTimerCallback (
  IN EFI_EVENT Event,
  IN VOID     *Context
  )
{
  DeconTriggerFlush ();
}

STATIC
VOID
EFIAPI
DeconExitBootServicesCallback (
  IN EFI_EVENT Event,
  IN VOID     *Context
  )
{
  if (mRefreshTimerEvent != NULL) {
    gBS->SetTimer (mRefreshTimerEvent, TimerCancel, 0);
    gBS->CloseEvent (mRefreshTimerEvent);
    mRefreshTimerEvent = NULL;
  }

  DeconTriggerFlush ();
}

EFI_STATUS
EFIAPI
FrameBufferQueryMode (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL          *This,
  IN  UINT32                                 ModeNumber,
  OUT UINTN                                 *SizeOfInfo,
  OUT EFI_GRAPHICS_OUTPUT_MODE_INFORMATION **Info
  )
{
  EFI_STATUS Status;

  if (This == NULL || SizeOfInfo == NULL || Info == NULL || ModeNumber >= This->Mode->MaxMode) {
    return EFI_INVALID_PARAMETER;
  }

  Status = gBS->AllocatePool (EfiBootServicesData, sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION), (VOID **)Info);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  *SizeOfInfo                   = sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION);
  (*Info)->Version              = This->Mode->Info->Version;
  (*Info)->HorizontalResolution = This->Mode->Info->HorizontalResolution;
  (*Info)->VerticalResolution   = This->Mode->Info->VerticalResolution;
  (*Info)->PixelFormat          = This->Mode->Info->PixelFormat;
  (*Info)->PixelsPerScanLine    = This->Mode->Info->PixelsPerScanLine;

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
FrameBufferSetMode (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
  IN UINT32                        ModeNumber
  )
{
  if (This == NULL || ModeNumber >= This->Mode->MaxMode) {
    return EFI_INVALID_PARAMETER;
  }

  DeconTriggerFlush ();
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
FrameBufferGopBlt (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL     *This,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL    *BltBuffer,
  IN EFI_GRAPHICS_OUTPUT_BLT_OPERATION BltOperation OPTIONAL,
  IN UINTN                             SourceX,
  IN UINTN                             SourceY,
  IN UINTN                             DestinationX,
  IN UINTN                             DestinationY,
  IN UINTN                             Width,
  IN UINTN                             Height,
  IN UINTN                             Delta OPTIONAL
  )
{
  EFI_STATUS Status;
  EFI_TPL    Tpl;

  Tpl = gBS->RaiseTPL (TPL_NOTIFY);
  Status = FrameBufferBlt (
             mFrameBufferConfiguration,
             BltBuffer,
             BltOperation,
             SourceX,
             SourceY,
             DestinationX,
             DestinationY,
             Width,
             Height,
             Delta
             );
  gBS->RestoreTPL (Tpl);

  if (!EFI_ERROR (Status) && BltOperation != EfiBltVideoToBltBuffer) {
    DeconTriggerFlush ();
  }

  return Status;
}

STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL mFrameBuffer = {
  FrameBufferQueryMode,
  FrameBufferSetMode,
  FrameBufferGopBlt,
  NULL
};

STATIC
EFI_STATUS
GetFrameBufferInfos (
  OUT EFI_PHYSICAL_ADDRESS *BaseAddress,
  OUT UINT32               *Width,
  OUT UINT32               *Height,
  OUT UINT32               *ColorDepth
  )
{
  EFI_STATUS                   Status;
  EFI_MEMORY_REGION_DESCRIPTOR FrameBufferRegion;
  EFI_MEMORY_REGION_DESCRIPTOR DeconRegion;

  ZeroMem (&FrameBufferRegion, sizeof (FrameBufferRegion));
  Status = LocateMemoryRegionByName ("Display Reserved", &FrameBufferRegion);
  if (EFI_ERROR (Status)) {
    LocateMemoryRegionByName ("Display_Reserved", &FrameBufferRegion);
  }

  if (FrameBufferRegion.Address == 0) {
    DEBUG ((EFI_D_ERROR, "Failed to Locate \"Display Reserved\" Memory Region!\n"));
    return EFI_NOT_FOUND;
  }

  ZeroMem (&DeconRegion, sizeof (DeconRegion));
  if (!EFI_ERROR (LocateMemoryRegionByName ("Decon", &DeconRegion))) {
    mDeconBase = DeconRegion.Address;
  }

  *Width      = FixedPcdGet32 (PcdFrameBufferWidth);
  *Height     = FixedPcdGet32 (PcdFrameBufferHeight);
  *ColorDepth = FixedPcdGet8 (PcdFrameBufferColorDepth);

  if (*Width < 640 || *Height < 475) {
    DEBUG ((EFI_D_ERROR, "Frame Buffer Resolution is too Small!\n"));
    return EFI_UNSUPPORTED;
  }

  *BaseAddress = FrameBufferRegion.Address;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
AllocateGopMemory (
  VOID
  )
{
  EFI_STATUS Status;

  Status = gBS->AllocatePool (EfiBootServicesData, sizeof (EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE), (VOID **)&mFrameBuffer.Mode);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  ZeroMem (mFrameBuffer.Mode, sizeof (EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE));

  Status = gBS->AllocatePool (EfiBootServicesData, sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION), (VOID **)&mFrameBuffer.Mode->Info);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  ZeroMem (mFrameBuffer.Mode->Info, sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION));
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
SetFrameBufferModeDetails (
  IN EFI_PHYSICAL_ADDRESS BaseAddress,
  IN UINT32               Width,
  IN UINT32               Height,
  IN UINT32               ColorDepth
  )
{
  if (ColorDepth != 32) {
    DEBUG ((EFI_D_ERROR, "Color Depth %u is not Supported!\n", ColorDepth));
    return EFI_UNSUPPORTED;
  }

  mFrameBuffer.Mode->SizeOfInfo                 = sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION);
  mFrameBuffer.Mode->MaxMode                    = 1;
  mFrameBuffer.Mode->Mode                       = 0;
  mFrameBuffer.Mode->FrameBufferBase            = BaseAddress;
  mFrameBuffer.Mode->FrameBufferSize            = (UINTN)Width * (UINTN)Height * 4U;
  mFrameBuffer.Mode->Info->Version              = 0;
  mFrameBuffer.Mode->Info->HorizontalResolution = Width;
  mFrameBuffer.Mode->Info->VerticalResolution   = Height;
  mFrameBuffer.Mode->Info->PixelsPerScanLine    = Width;
  mFrameBuffer.Mode->Info->PixelFormat          = PixelBlueGreenRedReserved8BitPerColor;

  mFbBase = BaseAddress;
  mFbSize = mFrameBuffer.Mode->FrameBufferSize;

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
CreateFrameBufferConfig (
  IN EFI_PHYSICAL_ADDRESS BaseAddress
  )
{
  EFI_STATUS   Status;
  STATIC UINTN FrameBufferConfigurationSize = 0;

  FrameBufferBltConfigure (
    (VOID *)(UINTN)BaseAddress,
    mFrameBuffer.Mode->Info,
    mFrameBufferConfiguration,
    &FrameBufferConfigurationSize
    );

  mFrameBufferConfiguration = AllocatePool (FrameBufferConfigurationSize);
  if (mFrameBufferConfiguration == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = FrameBufferBltConfigure (
             (VOID *)(UINTN)BaseAddress,
             mFrameBuffer.Mode->Info,
             mFrameBufferConfiguration,
             &FrameBufferConfigurationSize
             );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  return EFI_SUCCESS;
}

STATIC
VOID
FreeMemoryBuffers (
  VOID
  )
{
  if (mFrameBuffer.Mode != NULL) {
    if (mFrameBuffer.Mode->Info != NULL) {
      gBS->FreePool (mFrameBuffer.Mode->Info);
    }
    gBS->FreePool (mFrameBuffer.Mode);
    mFrameBuffer.Mode = NULL;
  }

  if (mFrameBufferConfiguration != NULL) {
    FreePool (mFrameBufferConfiguration);
    mFrameBufferConfiguration = NULL;
  }
}

EFI_STATUS
EFIAPI
RegisterFrameBuffer (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  EFI_STATUS           Status;
  EFI_PHYSICAL_ADDRESS BaseAddress;
  UINT32               Width;
  UINT32               Height;
  UINT32               ColorDepth;

  Status = GetFrameBufferInfos (&BaseAddress, &Width, &Height, &ColorDepth);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = AllocateGopMemory ();
  if (EFI_ERROR (Status)) {
    goto cleanup;
  }

  Status = SetFrameBufferModeDetails (BaseAddress, Width, Height, ColorDepth);
  if (EFI_ERROR (Status)) {
    goto cleanup;
  }

  Status = CreateFrameBufferConfig (BaseAddress);
  if (EFI_ERROR (Status)) {
    goto cleanup;
  }

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &ImageHandle,
                  &gEfiDevicePathProtocolGuid,
                  &DisplayDevicePath,
                  &gEfiGraphicsOutputProtocolGuid,
                  &mFrameBuffer,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "Failed to Register GOP Protocol! Status = %r\n", Status));
    goto cleanup;
  }

  //
  // Check Home button (Vol Up + Home + Power) before marking "KBOOT: up",
  // then mark healthy boot in kboot-t810's two-boot sec_log ledger and flush
  // DECON periodically at 30 Hz so direct framebuffer draws stay visible.
  //
  CheckRecoveryEscapeHatch ();
  SecLogMarkKbootUp ();
  DeconTriggerFlush ();

#ifndef MDEPKG_NDEBUG
  //
  // Hold the FrameBufferSerialPortLib console on screen in DEBUG builds
  // so MshcDxe / S2MPS13 / WOA_PROBE / STORAGE_PROBE output can be read
  // before BdsDxe clears the screen for the boot logo.
  //
  for (UINTN i = 0; i < 4; i++) {
    DeconTriggerFlush ();
    gBS->Stall (1000000);
  }
#endif

  Status = gBS->CreateEvent (
                  EVT_TIMER | EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  DeconRefreshTimerCallback,
                  NULL,
                  &mRefreshTimerEvent
                  );
  if (!EFI_ERROR (Status)) {
    gBS->SetTimer (mRefreshTimerEvent, TimerPeriodic, 333333ULL);
  }

  gBS->CreateEvent (
         EVT_SIGNAL_EXIT_BOOT_SERVICES,
         TPL_NOTIFY,
         DeconExitBootServicesCallback,
         NULL,
         &mExitBootServicesEvent
         );

  return EFI_SUCCESS;

cleanup:
  FreeMemoryBuffers ();
  return Status;
}
