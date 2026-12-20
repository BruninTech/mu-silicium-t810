/**
  Copyright (c) 2026, Project Silicium Contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Guid/Fdt.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/UefiBootServicesTableLib.h>

#define FDT_MAGIC 0xD00DFEEDU

typedef struct {
  UINT32 Magic;
  UINT32 TotalSize;
} FDT_HEADER_PREFIX;

EFI_STATUS
EFIAPI
KbootDtbInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  EFI_STATUS                   Status;
  EFI_MEMORY_REGION_DESCRIPTOR DtbRegion;
  FDT_HEADER_PREFIX           *Header;
  UINT32                       TotalSize;
  VOID                        *DtbCopy;

  Status = LocateMemoryRegionByName ("kboot DTB", &DtbRegion);
  if (EFI_ERROR (Status) || DtbRegion.Address == 0 || DtbRegion.Length < sizeof (FDT_HEADER_PREFIX)) {
    DEBUG ((EFI_D_WARN, "%a: \"kboot DTB\" region not found.\n", __FUNCTION__));
    return EFI_SUCCESS;
  }

  Header = (FDT_HEADER_PREFIX *)(UINTN)DtbRegion.Address;
  if (SwapBytes32 (Header->Magic) != FDT_MAGIC) {
    DEBUG ((EFI_D_WARN, "%a: No valid FDT magic at 0x%llx.\n", __FUNCTION__, DtbRegion.Address));
    return EFI_SUCCESS;
  }

  TotalSize = SwapBytes32 (Header->TotalSize);
  if (TotalSize < 0x40 || TotalSize > DtbRegion.Length) {
    DEBUG ((EFI_D_WARN, "%a: Invalid FDT size 0x%x (region 0x%llx).\n", __FUNCTION__, TotalSize, DtbRegion.Length));
    return EFI_SUCCESS;
  }

  Status = gBS->AllocatePool (EfiACPIReclaimMemory, TotalSize, &DtbCopy);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "%a: Failed to allocate FDT copy (%u B): %r\n", __FUNCTION__, TotalSize, Status));
    return Status;
  }

  CopyMem (DtbCopy, (VOID *)(UINTN)DtbRegion.Address, TotalSize);

  Status = gBS->InstallConfigurationTable (&gFdtTableGuid, DtbCopy);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "%a: Failed to install FDT configuration table: %r\n", __FUNCTION__, Status));
    gBS->FreePool (DtbCopy);
    return Status;
  }

  DEBUG ((EFI_D_INFO, "%a: Installed kboot DTB (%u B) at %p\n", __FUNCTION__, TotalSize, DtbCopy));
  return EFI_SUCCESS;
}
