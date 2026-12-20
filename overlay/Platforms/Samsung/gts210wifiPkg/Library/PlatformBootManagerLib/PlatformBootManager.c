/**
  Copyright (c) 2026, Project Silicium Contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DeviceBootManagerLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include <Guid/FileInfo.h>
#include <IndustryStandard/PeImage.h>
#include <Protocol/BlockIo.h>
#include <Protocol/SimpleFileSystem.h>

#ifndef MDEPKG_NDEBUG

STATIC
VOID
ProbeListDir (
  IN EFI_FILE_PROTOCOL  *Root,
  IN CHAR16             *SubPath OPTIONAL,
  IN CONST CHAR8        *Label
  )
{
  EFI_STATUS      Status;
  EFI_FILE_PROTOCOL *Dir = NULL;
  UINTN           BufSize = 512;
  EFI_FILE_INFO  *Info = NULL;
  CHAR8           Line[110];
  UINTN           Pos = 0;
  UINTN           Count = 0;

  if (SubPath == NULL) {
    Dir = Root;
    Dir->SetPosition (Dir, 0);
  } else {
    Status = Root->Open (Root, &Dir, SubPath, EFI_FILE_MODE_READ, 0);
    if (EFI_ERROR (Status) || Dir == NULL) {
      DEBUG ((DEBUG_ERROR, "FS_DIR %a: %r\n", Label, Status));
      return;
    }
  }

  Info = AllocatePool (BufSize);
  if (Info == NULL) {
    DEBUG ((DEBUG_ERROR, "FS_DIR %a: OOM\n", Label));
    if (SubPath != NULL) {
      Dir->Close (Dir);
    }
    return;
  }

  Line[0] = '\0';

  while (Count < 8) {
    UINTN ReadSize = BufSize;

    Status = Dir->Read (Dir, &ReadSize, Info);
    if (Status == EFI_BUFFER_TOO_SMALL && ReadSize <= 4096) {
      EFI_FILE_INFO *NewInfo;

      FreePool (Info);
      BufSize = ReadSize;
      NewInfo = AllocatePool (BufSize);
      if (NewInfo == NULL) {
        break;
      }
      Info = NewInfo;
      Status = Dir->Read (Dir, &ReadSize, Info);
    }

    if (EFI_ERROR (Status) || ReadSize == 0) {
      break;
    }

    if (StrCmp (Info->FileName, L".") == 0 || StrCmp (Info->FileName, L"..") == 0) {
      continue;
    }

    if (Pos > 0 && Pos < sizeof (Line) - 4) {
      Line[Pos++] = ' ';
    }

    for (UINTN j = 0; Info->FileName[j] != L'\0' && Pos < sizeof (Line) - 4; j++) {
      CHAR16 c = Info->FileName[j];
      Line[Pos++] = (c >= 0x20 && c < 0x7F) ? (CHAR8)c : '?';
    }

    if ((Info->Attribute & EFI_FILE_DIRECTORY) != 0 && Pos < sizeof (Line) - 2) {
      Line[Pos++] = '/';
    }

    Line[Pos] = '\0';
    Count++;
  }

  DEBUG ((DEBUG_ERROR, "FS_DIR %a: %a\n", Label, (Count > 0) ? Line : "(empty)"));

  FreePool (Info);
  if (SubPath != NULL) {
    Dir->Close (Dir);
  }
}

STATIC
VOID
ProbeBootFile (
  IN EFI_HANDLE          FsHandle,
  IN UINTN               Index,
  IN EFI_FILE_PROTOCOL  *Root
  )
{
  EFI_STATUS                       OpenSt;
  EFI_STATUS                       InfoSt = EFI_NOT_FOUND;
  EFI_STATUS                       RdSt = EFI_NOT_FOUND;
  EFI_STATUS                       LoadSt;
  EFI_STATUS                       StartSt;
  EFI_FILE_PROTOCOL               *BootFile = NULL;
  EFI_FILE_INFO                   *FileInfo = NULL;
  UINTN                            InfoSize = 0;
  UINTN                            FileSize = 0;
  UINTN                            ReadSize = 0;
  UINT8                           *Buf = NULL;
  EFI_DEVICE_PATH_PROTOCOL        *FileDp = NULL;
  EFI_HANDLE                       Img = NULL;
  UINT8                            Mz0 = 0;
  UINT8                            Mz1 = 0;
  UINT32                           PeSig = 0;
  UINT16                           Machine = 0;
  UINT16                           Subsystem = 0;

  OpenSt = Root->Open (Root, &BootFile, L"\\EFI\\BOOT\\BOOTAA64.EFI", EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (OpenSt) || BootFile == NULL) {
    DEBUG ((DEBUG_ERROR, "FS[%u]: BOOTAA64 open=%r\n", (UINT32)Index, OpenSt));
    return;
  }

  InfoSt = BootFile->GetInfo (BootFile, &gEfiFileInfoGuid, &InfoSize, NULL);
  if (InfoSt == EFI_BUFFER_TOO_SMALL && InfoSize > 0 && InfoSize <= 4096) {
    FileInfo = AllocatePool (InfoSize);
    if (FileInfo != NULL) {
      InfoSt = BootFile->GetInfo (BootFile, &gEfiFileInfoGuid, &InfoSize, FileInfo);
    } else {
      InfoSt = EFI_OUT_OF_RESOURCES;
    }
  }

  if (!EFI_ERROR (InfoSt) && FileInfo != NULL) {
    if (FileInfo->FileSize > 0 && FileInfo->FileSize <= (32U * 1024U * 1024U)) {
      FileSize = (UINTN)FileInfo->FileSize;
      Buf = AllocatePool (FileSize);
      if (Buf != NULL) {
        ReadSize = FileSize;
        RdSt = BootFile->Read (BootFile, &ReadSize, Buf);
      } else {
        RdSt = EFI_OUT_OF_RESOURCES;
      }
    } else {
      RdSt = EFI_BAD_BUFFER_SIZE;
    }
  } else {
    RdSt = InfoSt;
  }

  if (!EFI_ERROR (RdSt) && Buf != NULL && ReadSize >= sizeof (EFI_IMAGE_DOS_HEADER)) {
    EFI_IMAGE_DOS_HEADER DosHdr;

    CopyMem (&DosHdr, Buf, sizeof (DosHdr));
    Mz0 = Buf[0];
    Mz1 = Buf[1];

    if (DosHdr.e_lfanew >= 0 &&
        ((UINTN)DosHdr.e_lfanew + sizeof (EFI_IMAGE_OPTIONAL_HEADER_UNION)) <= ReadSize)
    {
      EFI_IMAGE_OPTIONAL_HEADER_UNION PeHdr;

      CopyMem (&PeHdr, Buf + DosHdr.e_lfanew, sizeof (PeHdr));
      PeSig     = PeHdr.Pe32.Signature;
      Machine   = PeHdr.Pe32.FileHeader.Machine;
      Subsystem = PeHdr.Pe32.OptionalHeader.Subsystem;
    }
  }

  DEBUG ((
    DEBUG_ERROR,
    "FS[%u]: BOOTAA64 sz=%u rd=%r rsz=%u mz=%02x%02x pe=%08x m=%04x sub=%u\n",
    (UINT32)Index,
    (UINT32)FileSize,
    RdSt,
    (UINT32)ReadSize,
    (UINT32)Mz0,
    (UINT32)Mz1,
    PeSig,
    (UINT32)Machine,
    (UINT32)Subsystem
    ));

  if (!EFI_ERROR (RdSt) && ReadSize > 0 && Buf != NULL) {
    FileDp = FileDevicePath (FsHandle, L"\\EFI\\BOOT\\BOOTAA64.EFI");
    LoadSt = gBS->LoadImage (TRUE, gImageHandle, FileDp, Buf, ReadSize, &Img);
    DEBUG ((DEBUG_ERROR, "FS[%u]: BOOTAA64 load=%r\n", (UINT32)Index, LoadSt));

    if (!EFI_ERROR (LoadSt)) {
      StartSt = gBS->StartImage (Img, NULL, NULL);
      DEBUG ((DEBUG_ERROR, "FS[%u]: BOOTAA64 start=%r\n", (UINT32)Index, StartSt));
    }

    if (FileDp != NULL) {
      FreePool (FileDp);
    }
  }

  if (Buf != NULL) {
    FreePool (Buf);
  }
  if (FileInfo != NULL) {
    FreePool (FileInfo);
  }
  BootFile->Close (BootFile);
}

#endif /* !MDEPKG_NDEBUG */

EFI_HANDLE
EFIAPI
DeviceBootManagerBeforeConsole (
  OUT EFI_DEVICE_PATH_PROTOCOL  **DevicePath,
  OUT BDS_CONSOLE_CONNECT_ENTRY **PlatformConsoles
  )
{
  return NULL;
}

EFI_DEVICE_PATH_PROTOCOL **
EFIAPI
DeviceBootManagerAfterConsole (
  VOID
  )
{
  return NULL;
}

EFI_DEVICE_PATH_PROTOCOL **
EFIAPI
DeviceBootManagerOnDemandConInConnect (
  VOID
  )
{
  return NULL;
}

VOID
EFIAPI
DeviceBootManagerProcessBootCompletion (
  OUT EFI_BOOT_MANAGER_LOAD_OPTION *BootOption
  )
{
  return;
}

EFI_STATUS
EFIAPI
DeviceBootManagerPriorityBoot (
  IN OUT EFI_BOOT_MANAGER_LOAD_OPTION *BootOption
  )
{
  return EFI_SUCCESS;
}

VOID
EFIAPI
DeviceBootManagerUnableToBoot (
  VOID
  )
{
#ifndef MDEPKG_NDEBUG
  EFI_HANDLE                      *BlkHandles = NULL;
  UINTN                            BlkIoCount = 0;
  EFI_HANDLE                      *FsHandles = NULL;
  UINTN                            FsCount = 0;
  EFI_STATUS                       FsStatus;

  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &BlkIoCount, &BlkHandles)) &&
      BlkHandles != NULL)
  {
    FreePool (BlkHandles);
  } else {
    BlkIoCount = 0;
  }

  FsStatus = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &FsCount, &FsHandles);
  if (EFI_ERROR (FsStatus)) {
    FsCount = 0;
  }

  DEBUG ((DEBUG_ERROR, "FS_PROBE: BlkIo=%u Fs=%u (%r)\n", (UINT32)BlkIoCount, (UINT32)FsCount, FsStatus));

  for (UINTN i = 0; i < FsCount && i < 4; i++) {
    EFI_DEVICE_PATH_PROTOCOL         *Dp = DevicePathFromHandle (FsHandles[i]);
    CHAR16                           *DpText = NULL;
    CHAR16                            ShortDp[97];
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Volume = NULL;
    EFI_FILE_PROTOCOL                *Root = NULL;
    EFI_STATUS                        Status;

    if (Dp != NULL) {
      DpText = ConvertDevicePathToText (Dp, TRUE, TRUE);
    }

    if (DpText != NULL) {
      UINTN k;

      for (k = 0; k < 96 && DpText[k] != L'\0'; k++) {
        ShortDp[k] = DpText[k];
      }
      ShortDp[k] = L'\0';
      FreePool (DpText);
      DEBUG ((DEBUG_ERROR, "FS[%u]: %s\n", (UINT32)i, ShortDp));
    } else {
      DEBUG ((DEBUG_ERROR, "FS[%u]: NULL\n", (UINT32)i));
    }

    Status = gBS->HandleProtocol (FsHandles[i], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Volume);
    if (EFI_ERROR (Status) || Volume == NULL) {
      DEBUG ((DEBUG_ERROR, "FS[%u]: OpenVol=%r\n", (UINT32)i, Status));
      continue;
    }

    Status = Volume->OpenVolume (Volume, &Root);
    if (EFI_ERROR (Status) || Root == NULL) {
      DEBUG ((DEBUG_ERROR, "FS[%u]: OpenVol=%r\n", (UINT32)i, Status));
      continue;
    }

    ProbeListDir (Root, NULL, "ROOT");
    ProbeListDir (Root, L"EFI", "EFI");
    ProbeListDir (Root, L"EFI\\BOOT", "BOOT");
    ProbeBootFile (FsHandles[i], i, Root);

    Root->Close (Root);
  }

  if (FsHandles != NULL) {
    FreePool (FsHandles);
  }

  DEBUG ((DEBUG_ERROR, "FS_PROBE: holding 15s...\n"));
  for (UINTN s = 0; s < 15; s++) {
    gBS->Stall (1000000);
  }
#endif
}

VOID
EFIAPI
DeviceBootManagerBdsEntry (
  VOID
  )
{
  return;
}
