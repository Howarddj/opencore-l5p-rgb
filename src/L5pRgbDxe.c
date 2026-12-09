/*
 * L5pRgbDxe - set the 4-zone RGB keyboard backlight on Lenovo Legion 5 /
 * Legion 5 Pro / LOQ / IdeaPad Gaming 3 laptops from OpenCore, before the OS
 * boots.
 *
 * Settings come from, in increasing priority:
 *   1. built-in defaults (static white, brightness 2)
 *   2. Arguments in config.plist -> UEFI -> Drivers
 *   3. profile=NAME: the file EFI/OC/RgbProfiles/NAME.cfg
 *   4. settings saved with L5pRgbSetup.efi (NVRAM), unless nvram=off
 *
 * Arguments, space separated, all optional:
 *   effect=static|breath|smooth|wave-left|wave-right|off   (default static)
 *   color=RRGGBB                        same colour on all four zones
 *   zones=RRGGBB,RRGGBB,RRGGBB,RRGGBB   left -> right
 *   brightness=1|2                      (default 2)
 *   speed=1..4                          for breath/smooth/wave (default 2)
 *   profile=NAME                        load EFI/OC/RgbProfiles/NAME.cfg
 *   nvram=on|off                        use settings saved by L5pRgbSetup (default on)
 *   pid=XXXX                            also accept this product ID
 *   vid=XXXX                            vendor ID to match (default 048d; testing)
 *   retries=N                           100 ms retries waiting for USB (default 10)
 *   verbose                             print what happens to the console
 *   theme=dark|light                    (setup tool only)
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "profiles.h"

EFI_STATUS EFIAPI efi_main (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  BOOLEAN found = FALSE;
  UINTN   sent;

  L5pInit (SystemTable);
  L5pParseOptions (ImageHandle);
  Print ("L5pRgb: starting\n");

  if (gCfg.Profile[0]) {
    L5pProfilesInit (ImageHandle);
    if (EFI_ERROR (L5pProfileLoad (gCfg.Profile))) Print ("L5pRgb: profile not found\n");
    else Print ("L5pRgb: loaded profile\n");
    L5pProfilesDone ();
  }

  if (gCfg.UseNvram && L5pLoadNvram ()) Print ("L5pRgb: using settings saved by L5pRgbSetup\n");

  L5pPrintSummary ();

  sent = L5pApplyWithRetry (&found, gCfg.Retries);

  if (!found)     Print ("L5pRgb: no supported keyboard found\n");
  else if (!sent) Print ("L5pRgb: keyboard found but it rejected the report\n");
  else            Print ("L5pRgb: done\n");

  /* Always succeed: a missing keyboard must never block booting. */
  return EFI_SUCCESS;
}
