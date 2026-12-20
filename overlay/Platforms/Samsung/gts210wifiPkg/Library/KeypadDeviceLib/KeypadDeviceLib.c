/**
  Copyright (c) 2026, Project Silicium Contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Library/BaseMemoryLib.h>
#include <Library/BitmapLib.h>
#include <Library/DebugLib.h>
#include <Library/KeypadDeviceLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include <Protocol/EFIGpio.h>

STATIC EFI_GPIO_PROTOCOL *mGpioProtocol = NULL;

typedef struct {
  KEY_CONTEXT EfiKeyContext;
  UINT8       BankNumber;
  UINT8       BankId;
  UINT8       Pin;
} KEY_CONTEXT_PRIVATE;

STATIC UINTN gBitmapScanCodes[BITMAP_NUM_WORDS (0x18)]    = { 0 };
STATIC UINTN gBitmapUnicodeChars[BITMAP_NUM_WORDS (0x7F)] = { 0 };

STATIC EFI_KEY_DATA gKeyDataPowerDown      = { .Key = { .ScanCode = SCAN_RIGHT } };
STATIC EFI_KEY_DATA gKeyDataPowerUp        = { .Key = { .ScanCode = SCAN_LEFT } };
STATIC EFI_KEY_DATA gKeyDataPowerLongpress = { .Key = { .ScanCode = SCAN_ESC } };

#define MS2NS(ms) (((UINT64)(ms)) * 1000000ULL)

STATIC
inline
VOID
KeySetState (
  IN UINT16  ScanCode,
  IN CHAR16  UnicodeChar,
  IN BOOLEAN Value
  )
{
  if (ScanCode != 0 && ScanCode < 0x18) {
    if (Value) {
      BitmapSet (gBitmapScanCodes, ScanCode);
    } else {
      BitmapClear (gBitmapScanCodes, ScanCode);
    }
  }

  if (UnicodeChar != 0 && UnicodeChar < 0x7F) {
    if (Value) {
      BitmapSet (gBitmapUnicodeChars, UnicodeChar);
    } else {
      BitmapClear (gBitmapUnicodeChars, UnicodeChar);
    }
  }
}

STATIC
inline
BOOLEAN
KeyGetState (
  IN UINT16 ScanCode,
  IN CHAR16 UnicodeChar
  )
{
  if (ScanCode != 0 && ScanCode < 0x18) {
    if (!BitmapTest (gBitmapScanCodes, ScanCode)) {
      return FALSE;
    }
  }

  if (UnicodeChar != 0 && UnicodeChar < 0x7F) {
    if (!BitmapTest (gBitmapUnicodeChars, UnicodeChar)) {
      return FALSE;
    }
  }

  return TRUE;
}

STATIC KEY_CONTEXT_PRIVATE KeyContextVolumeUp;
STATIC KEY_CONTEXT_PRIVATE KeyContextVolumeDown;
STATIC KEY_CONTEXT_PRIVATE KeyContextPower;
STATIC KEY_CONTEXT_PRIVATE KeyContextHome;

STATIC KEY_CONTEXT_PRIVATE *KeyList[] = {
  &KeyContextVolumeUp,
  &KeyContextVolumeDown,
  &KeyContextPower,
  &KeyContextHome
};

STATIC
inline
BOOLEAN
IsAnyEnterPressed (
  VOID
  )
{
  return (BOOLEAN)(
           KeyContextPower.EfiKeyContext.State == KEYSTATE_PRESSED ||
           KeyContextHome.EfiKeyContext.State == KEYSTATE_PRESSED ||
           KeyGetState (0, CHAR_CARRIAGE_RETURN)
           );
}

STATIC
inline
VOID
LibKeyInitializeKeyContext (
  IN OUT KEY_CONTEXT *Context
  )
{
  SetMem (&Context->KeyData, sizeof (Context->KeyData), 0);

  Context->Time      = 0;
  Context->State     = KEYSTATE_RELEASED;
  Context->Repeat    = FALSE;
  Context->Longpress = FALSE;
}

STATIC
inline
VOID
LibKeyUpdateKeyStatus (
  IN OUT KEY_CONTEXT   *Context,
  IN KEYPAD_RETURN_API *KeypadReturnApi,
  IN BOOLEAN            IsPressed,
  IN UINT64             Delta
  )
{
  KeySetState (Context->KeyData.Key.ScanCode, Context->KeyData.Key.UnicodeChar, IsPressed);

  Context->Time += Delta;

  switch (Context->State) {
    case KEYSTATE_RELEASED:
      if (IsPressed) {
        Context->Time  = 0;
        Context->State = KEYSTATE_PRESSED;
      }
      break;

    case KEYSTATE_PRESSED:
      if (IsPressed) {
        if (Context->Repeat && Context->Time >= MS2NS (100)) {
          KeypadReturnApi->PushEfikeyBufTail (KeypadReturnApi, &Context->KeyData);
          Context->Time   = 0;
          Context->Repeat = TRUE;
        } else if (!Context->Longpress && Context->Time >= MS2NS (800)) {
          if (Context->KeyData.Key.UnicodeChar == CHAR_CARRIAGE_RETURN) {
            if (Context == &KeyContextPower.EfiKeyContext && KeyGetState (SCAN_DOWN, 0)) {
              KeypadReturnApi->PushEfikeyBufTail (KeypadReturnApi, &gKeyDataPowerDown);
            } else if (Context == &KeyContextPower.EfiKeyContext && KeyGetState (SCAN_UP, 0)) {
              KeypadReturnApi->PushEfikeyBufTail (KeypadReturnApi, &gKeyDataPowerUp);
            } else {
              KeypadReturnApi->PushEfikeyBufTail (KeypadReturnApi, &gKeyDataPowerLongpress);
            }
          } else {
            if (!IsAnyEnterPressed ()) {
              KeypadReturnApi->PushEfikeyBufTail (KeypadReturnApi, &Context->KeyData);
              Context->Time   = 0;
              Context->Repeat = TRUE;
            }
          }

          Context->Longpress = TRUE;
        }
      } else {
        if (!Context->Longpress) {
          KeypadReturnApi->PushEfikeyBufTail (KeypadReturnApi, &Context->KeyData);
          Context->State = KEYSTATE_LONGPRESS_RELEASE;
        } else if (Context->Time >= MS2NS (10)) {
          Context->Time      = 0;
          Context->Repeat    = FALSE;
          Context->Longpress = FALSE;
          Context->State     = KEYSTATE_RELEASED;
        }
      }
      break;

    case KEYSTATE_LONGPRESS_RELEASE:
      Context->Time      = 0;
      Context->Repeat    = FALSE;
      Context->Longpress = FALSE;
      Context->State     = KEYSTATE_RELEASED;
      break;

    default:
      ASSERT (FALSE);
      break;
  }
}

STATIC
VOID
KeypadInitializeKeyContextPrivate (
  IN OUT KEY_CONTEXT_PRIVATE *Context
  )
{
  Context->BankNumber = 0;
  Context->BankId     = 0;
  Context->Pin        = 0;
}

RETURN_STATUS
EFIAPI
KeypadDeviceConstructor (
  VOID
  )
{
  EFI_STATUS Status;

  for (UINTN Index = 0; Index < ARRAY_SIZE (KeyList); Index++) {
    KeypadInitializeKeyContextPrivate (KeyList[Index]);
  }

  Status = gBS->LocateProtocol (&gEfiGpioProtocolGuid, NULL, (VOID **)&mGpioProtocol);
  if (!EFI_ERROR (Status)) {
    // SM-T810 (gts210wifi) hardware buttons (all active-low on pinctrl_alive):
    //   Volume Up:   gpa2-0
    //   Volume Down: gpa2-1
    //   Power:       gpa2-7
    //   Home:        gpa0-3
    KeyContextVolumeUp.BankId     = BANK_ID_A;
    KeyContextVolumeUp.BankNumber = 2;
    KeyContextVolumeUp.Pin        = 0;

    KeyContextVolumeDown.BankId     = BANK_ID_A;
    KeyContextVolumeDown.BankNumber = 2;
    KeyContextVolumeDown.Pin        = 1;

    KeyContextPower.BankId     = BANK_ID_A;
    KeyContextPower.BankNumber = 2;
    KeyContextPower.Pin        = 7;

    KeyContextHome.BankId     = BANK_ID_A;
    KeyContextHome.BankNumber = 0;
    KeyContextHome.Pin        = 3;
  } else {
    DEBUG ((EFI_D_ERROR, "%a: Failed to Locate GPIO Protocol! Status = %r\n", __FUNCTION__, Status));
  }

  return RETURN_SUCCESS;
}

EFI_STATUS
EFIAPI
KeypadDeviceReset (
  IN KEYPAD_DEVICE_PROTOCOL *This
  )
{
  LibKeyInitializeKeyContext (&KeyContextVolumeUp.EfiKeyContext);
  KeyContextVolumeUp.EfiKeyContext.KeyData.Key.ScanCode = SCAN_UP;

  LibKeyInitializeKeyContext (&KeyContextVolumeDown.EfiKeyContext);
  KeyContextVolumeDown.EfiKeyContext.KeyData.Key.ScanCode = SCAN_DOWN;

  LibKeyInitializeKeyContext (&KeyContextPower.EfiKeyContext);
  KeyContextPower.EfiKeyContext.KeyData.Key.UnicodeChar = CHAR_CARRIAGE_RETURN;

  LibKeyInitializeKeyContext (&KeyContextHome.EfiKeyContext);
  KeyContextHome.EfiKeyContext.KeyData.Key.UnicodeChar = CHAR_CARRIAGE_RETURN;

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
KeypadDeviceGetKeys (
  IN KEYPAD_DEVICE_PROTOCOL *This,
  IN KEYPAD_RETURN_API      *KeypadReturnApi,
  IN UINT64                  Delta
  )
{
  EFI_STATUS Status;
  BOOLEAN    IsPressed = FALSE;

  if (mGpioProtocol == NULL) {
    return EFI_SUCCESS;
  }

  for (UINTN Index = 0; Index < ARRAY_SIZE (KeyList); Index++) {
    KEY_CONTEXT_PRIVATE *Context = KeyList[Index];

    Status = mGpioProtocol->GetState (Context->BankId, Context->BankNumber, Context->Pin, &IsPressed);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    LibKeyUpdateKeyStatus (&Context->EfiKeyContext, KeypadReturnApi, !IsPressed, Delta);
  }

  return EFI_SUCCESS;
}
