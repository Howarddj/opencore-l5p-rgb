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
 *          or an animated one: rainbow heartbeat fire lightning disco christmas keyfade ripple raindrop
 *   animate=on|off                      keep an animated effect running until the OS starts (default on)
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
#include "fx.h"

/* An animated effect keeps the driver resident: a periodic timer sends the next frame until ExitBootServices.
 * (The application build, L5pRgbApp.efi, is unloaded on return, so it never does this.) */
#ifndef L5P_APP
#define TICK_MS 80
#ifdef L5P_TEST_ARGS
#define FAIL_LIMIT 100000        /* the test keyboard refuses every report; keep ticking so the test can count frames */
#else
#define FAIL_LIMIT 3
#endif
static EFI_EVENT mTimer, mExit;
static BOOLEAN   mStop;
static UINT32    mFails;

static void EFIAPI OnTick (EFI_EVENT Event, VOID *Context)
{
  BOOLEAN found;
  (void)Event; (void)Context;
  if (mStop) return;
  gL5pTimeMs += TICK_MS;
#ifdef L5P_TEST_ARGS            /* test build: count frames in a volatile variable the Shell can show with dmpstore */
  {
    static CHAR16 name[] = L"L5pTicks";
    static EFI_GUID g = { 0x7C3E5A21, 0x4B8D, 0x4F6A, { 0x9E, 0x2C, 0x3D, 0x1B, 0x5A, 0x6C, 0x8F, 0x43 } };
    UINT32 n = gL5pTimeMs / TICK_MS;
    gST->RuntimeServices->SetVariable (name, &g, 6, sizeof (n), &n);
  }
#endif
#ifdef L5P_NOAPPLY
  found = FALSE;
  (void)mFails; (void)found;
#else
  /* A frame is not worth waiting for: a keyboard that is slow to answer (it is often busy right after a reboot from
   * another OS) must never hold up the boot. Short timeout, and give up after three failures in a row. */
  gL5pTimeoutMs = 100;
  if (L5pApply (&found) > 0) mFails = 0;
  else if (++mFails >= FAIL_LIMIT) { mStop = TRUE; gBS->SetTimer (mTimer, TimerCancel, 0); }
#endif
}

static void EFIAPI OnExit (EFI_EVENT Event, VOID *Context)
{
  (void)Event; (void)Context;
  mStop = TRUE;                      /* the OS (or its RGB service) takes over from here; touch nothing else */
}

static void StartAnimation (void)
{
  if (!gCfg.Animate || !L5pIsAuto (gCfg.Effect)) return;
  if (EFI_ERROR (gBS->CreateEvent (EVT_NOTIFY_SIGNAL | EVT_SIGNAL_EXIT_BOOT_SERVICES, TPL_CALLBACK, (VOID *)OnExit, NULL, &mExit))) return;
  if (EFI_ERROR (gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK, (VOID *)OnTick, NULL, &mTimer))) return;
  if (EFI_ERROR (gBS->SetTimer (mTimer, TimerPeriodic, (UINT64)TICK_MS * 10000))) return;
  Print ("L5pRgb: animating until the OS starts\n");
}
#else
static void StartAnimation (void) {}
#endif

EFI_STATUS EFIAPI efi_main (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  BOOLEAN found = FALSE;
  UINTN   sent;

  L5pInit (SystemTable);
  L5pParseOptions (ImageHandle);
#ifdef L5P_TEST_ARGS            /* test build: the Shell's load command cannot pass arguments */
  {
    static const CHAR16 a[] = L5P_TEST_ARGS;
    UINTN i, st = 0;
    for (i = 0; i <= sizeof (a) / 2 - 1; i++)
      if (a[i] == 0 || a[i] == L' ') { if (i > st) L5pParseToken (a + st, i - st); st = i + 1; }
  }
#endif
  Print ("L5pRgb: starting\n");

  if (gCfg.Profile[0] || gCfg.UseNvram) {
    L5pProfilesInit (ImageHandle);
    if (gCfg.Profile[0]) {
      if (EFI_ERROR (L5pProfileLoad (gCfg.Profile))) Print ("L5pRgb: profile not found\n");
      else Print ("L5pRgb: loaded profile\n");
    }
    /* "Save for boot" in L5pRgbSetup writes EFI/OC/RgbProfiles/boot.cfg. (Older versions kept it in a firmware
     * variable; that is no longer read, because a saved variable was seen to slow down reboots.) */
    if (gCfg.UseNvram && !EFI_ERROR (L5pProfileLoad (L"boot"))) Print ("L5pRgb: using settings saved by L5pRgbSetup\n");
    L5pProfilesDone ();
  }

  L5pPrintSummary ();

  sent = L5pApplyWithRetry (&found, gCfg.Retries);

  if (!found)     Print ("L5pRgb: no supported keyboard found\n");
  else if (!sent) Print ("L5pRgb: keyboard found but it rejected the report\n");
  else            Print ("L5pRgb: done\n");
#ifdef L5P_TEST_ARGS
  if (found) StartAnimation ();
#else
  if (found && sent) StartAnimation ();    /* only when the keyboard answered the first report */
#endif

  /* Always succeed: a missing keyboard must never block booting. */
  return EFI_SUCCESS;
}
