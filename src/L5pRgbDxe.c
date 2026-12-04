/*
 * L5pRgbDxe - set the 4-zone RGB keyboard backlight on Lenovo Legion 5 /
 * Legion 5 Pro / LOQ / IdeaPad Gaming 3 laptops from OpenCore, before the OS
 * boots.
 *
 * Protocol (one 33-byte HID feature report, ID 0xCC, sent to the ITE
 * 048d:c9xx controller) taken from 4JX/L5P-Keyboard-RGB (GPL-3.0):
 *   https://github.com/4JX/L5P-Keyboard-RGB
 *
 * Arguments (OpenCore config.plist -> UEFI -> Drivers -> Arguments),
 * space separated, all optional:
 *   effect=static|breath|smooth|wave-left|wave-right|off   (default static)
 *   color=RRGGBB                        same colour on all four zones
 *   zones=RRGGBB,RRGGBB,RRGGBB,RRGGBB   left -> right
 *   brightness=1|2                      (default 2)
 *   speed=1..4                          for breath/smooth/wave (default 2)
 *   pid=XXXX                            also accept this product ID
 *   vid=XXXX                            vendor ID to match (default 048d; testing)
 *   retries=N                           100 ms retries waiting for USB (default 10)
 *   verbose                             print what happens to the console
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "efi.h"

/* --------------------------------------------------------------------- */
/* freestanding helpers (clang may emit calls to these)                    */
/* --------------------------------------------------------------------- */
void *memset(void *d, int c, UINTN n) { UINT8 *p = d; while (n--) *p++ = (UINT8)c; return d; }
void *memcpy(void *d, const void *s, UINTN n) { UINT8 *a = d; const UINT8 *b = s; while (n--) *a++ = *b++; return d; }

static EFI_SYSTEM_TABLE  *gST;
static EFI_BOOT_SERVICES *gBS;
static BOOLEAN            gVerbose;

static EFI_GUID gLoadedImageGuid = EFI_LOADED_IMAGE_PROTOCOL_GUID;
static EFI_GUID gUsbIoGuid       = EFI_USB_IO_PROTOCOL_GUID;

#define ITE_VID 0x048D

static const UINT16 mKnownPids[] = {
  0xC995, /* 2024 Legion 5 Pro */
  0xC994, /* 2024 Legion 5     */
  0xC993, /* 2024 LOQ          */
  0xC985, /* 2023 Legion 5 Pro */
  0xC984, /* 2023 Legion 5     */
  0xC983, /* 2023 LOQ          */
  0xC975, /* 2022 Legion 5     */
  0xC973, /* 2022 IdeaPad G3   */
  0xC965, /* 2021 Legion 5     */
  0xC963, /* 2021 IdeaPad G3   */
  0xC955, /* 2020 Legion 5     */
};
#define KNOWN_PID_COUNT (sizeof (mKnownPids) / sizeof (mKnownPids[0]))

/* --------------------------------------------------------------------- */
/* configuration                                                         */
/* --------------------------------------------------------------------- */
enum { FX_STATIC, FX_BREATH, FX_SMOOTH, FX_WAVE_LEFT, FX_WAVE_RIGHT, FX_OFF };

static struct {
  UINT8  Effect;
  UINT8  Speed;
  UINT8  Brightness;
  UINT8  Rgb[12];
  UINT16 Vid;
  UINT16 ExtraPid;
  UINT32 Retries;
} mCfg = {
  FX_STATIC, 2, 2,
  { 0xFF,0xFF,0xFF, 0xFF,0xFF,0xFF, 0xFF,0xFF,0xFF, 0xFF,0xFF,0xFF },
  ITE_VID, 0, 10
};

/* --------------------------------------------------------------------- */
/* console output (only with "verbose")                                  */
/* --------------------------------------------------------------------- */
static void Print (const char *s)
{
  CHAR16 buf[128];
  UINTN  i = 0;
  if (!gVerbose || gST->ConOut == NULL) return;
  while (*s) {
    if (*s == '\n') buf[i++] = L'\r';
    buf[i++] = (CHAR16)*s++;
    if (i >= 120) { buf[i] = 0; gST->ConOut->OutputString (gST->ConOut, buf); i = 0; }
  }
  buf[i] = 0;
  gST->ConOut->OutputString (gST->ConOut, buf);
}

static void PrintHex (UINT64 v, int digits)
{
  char b[17];
  int  i;
  for (i = digits - 1; i >= 0; i--) { b[i] = "0123456789abcdef"[v & 0xF]; v >>= 4; }
  b[digits] = 0;
  Print (b);
}

/* --------------------------------------------------------------------- */
/* argument parsing                                                      */
/* --------------------------------------------------------------------- */
static int HexVal (CHAR16 c)
{
  if (c >= L'0' && c <= L'9') return c - L'0';
  if (c >= L'a' && c <= L'f') return c - L'a' + 10;
  if (c >= L'A' && c <= L'F') return c - L'A' + 10;
  return -1;
}

/* Parse exactly n hex digits. Returns FALSE on bad input. */
static BOOLEAN ParseHex (const CHAR16 *s, UINTN n, UINT32 *out)
{
  UINT32 v = 0;
  UINTN  i;
  for (i = 0; i < n; i++) {
    int h = HexVal (s[i]);
    if (h < 0) return FALSE;
    v = (v << 4) | (UINT32)h;
  }
  *out = v;
  return TRUE;
}

static BOOLEAN ParseDec (const CHAR16 *s, UINTN len, UINT32 *out)
{
  UINT32 v = 0;
  UINTN  i;
  if (len == 0) return FALSE;
  for (i = 0; i < len; i++) {
    if (s[i] < L'0' || s[i] > L'9') return FALSE;
    v = v * 10 + (UINT32)(s[i] - L'0');
  }
  *out = v;
  return TRUE;
}

static BOOLEAN KeyIs (const CHAR16 *tok, UINTN keyLen, const char *key)
{
  UINTN i;
  for (i = 0; i < keyLen; i++) {
    CHAR16 c = tok[i];
    if (c >= L'A' && c <= L'Z') c += 32;
    if (key[i] == 0 || c != (CHAR16)key[i]) return FALSE;
  }
  return key[keyLen] == 0;
}

static BOOLEAN ValIs (const CHAR16 *v, UINTN len, const char *s) { return KeyIs (v, len, s); }

static void SetZone (UINTN zone, UINT32 rgb)
{
  mCfg.Rgb[zone * 3 + 0] = (UINT8)(rgb >> 16);
  mCfg.Rgb[zone * 3 + 1] = (UINT8)(rgb >> 8);
  mCfg.Rgb[zone * 3 + 2] = (UINT8)rgb;
}

/* Accept "RRGGBB" or "#RRGGBB". */
static BOOLEAN ParseColour (const CHAR16 *v, UINTN len, UINT32 *rgb)
{
  if (len == 7 && v[0] == L'#') { v++; len--; }
  return len == 6 && ParseHex (v, 6, rgb);
}

static void ParseToken (const CHAR16 *tok, UINTN len)
{
  UINTN         eq;
  const CHAR16 *val;
  UINTN         vlen;
  UINT32        n;

  for (eq = 0; eq < len && tok[eq] != L'='; eq++);

  if (eq == len) {
    if (KeyIs (tok, len, "verbose")) gVerbose = TRUE;
    return;
  }

  val  = tok + eq + 1;
  vlen = len - eq - 1;

  if (KeyIs (tok, eq, "effect")) {
    if      (ValIs (val, vlen, "static"))     mCfg.Effect = FX_STATIC;
    else if (ValIs (val, vlen, "breath"))     mCfg.Effect = FX_BREATH;
    else if (ValIs (val, vlen, "smooth"))     mCfg.Effect = FX_SMOOTH;
    else if (ValIs (val, vlen, "wave-left"))  mCfg.Effect = FX_WAVE_LEFT;
    else if (ValIs (val, vlen, "wave-right")) mCfg.Effect = FX_WAVE_RIGHT;
    else if (ValIs (val, vlen, "wave"))       mCfg.Effect = FX_WAVE_RIGHT;
    else if (ValIs (val, vlen, "off"))        mCfg.Effect = FX_OFF;
  } else if (KeyIs (tok, eq, "color") || KeyIs (tok, eq, "colour")) {
    if (ParseColour (val, vlen, &n)) { SetZone (0, n); SetZone (1, n); SetZone (2, n); SetZone (3, n); }
  } else if (KeyIs (tok, eq, "zones")) {
    UINTN zone = 0, start = 0, i;
    for (i = 0; i <= vlen && zone < 4; i++) {
      if (i == vlen || val[i] == L',') {
        if (ParseColour (val + start, i - start, &n)) SetZone (zone, n);
        zone++;
        start = i + 1;
      }
    }
  } else if (KeyIs (tok, eq, "brightness")) {
    if (ParseDec (val, vlen, &n) && n >= 1 && n <= 2) mCfg.Brightness = (UINT8)n;
  } else if (KeyIs (tok, eq, "speed")) {
    if (ParseDec (val, vlen, &n) && n >= 1 && n <= 4) mCfg.Speed = (UINT8)n;
  } else if (KeyIs (tok, eq, "pid")) {
    if (vlen == 4 && ParseHex (val, 4, &n)) mCfg.ExtraPid = (UINT16)n;
  } else if (KeyIs (tok, eq, "vid")) {
    if (vlen == 4 && ParseHex (val, 4, &n)) mCfg.Vid = (UINT16)n;
  } else if (KeyIs (tok, eq, "retries")) {
    if (ParseDec (val, vlen, &n) && n <= 600) mCfg.Retries = n;
  }
}

static void ParseOptions (EFI_HANDLE ImageHandle)
{
  EFI_LOADED_IMAGE_PROTOCOL *li = NULL;
  const CHAR16              *s;
  UINTN                      len, i, start;

  if (EFI_ERROR (gBS->HandleProtocol (ImageHandle, &gLoadedImageGuid, (VOID **)&li)) || li == NULL) return;
  if (li->LoadOptions == NULL || li->LoadOptionsSize < sizeof (CHAR16)) return;

  s   = (const CHAR16 *)li->LoadOptions;
  len = li->LoadOptionsSize / sizeof (CHAR16);
  for (i = 0; i < len && s[i] != 0; i++);
  len = i;

  start = 0;
  for (i = 0; i <= len; i++) {
    if (i == len || s[i] == L' ' || s[i] == L'\t') {
      if (i > start) ParseToken (s + start, i - start);
      start = i + 1;
    }
  }
}

/* --------------------------------------------------------------------- */
/* keyboard                                                              */
/* --------------------------------------------------------------------- */
static void BuildPayload (UINT8 p[33])
{
  memset (p, 0, 33);
  p[0] = 0xCC;
  p[1] = 0x16;
  switch (mCfg.Effect) {
    case FX_BREATH:     p[2] = 0x03; break;
    case FX_SMOOTH:     p[2] = 0x06; break;
    case FX_WAVE_LEFT:  p[2] = 0x04; p[19] = 0x01; break;
    case FX_WAVE_RIGHT: p[2] = 0x04; p[18] = 0x01; break;
    default:            p[2] = 0x01; break; /* static and off */
  }
  p[3] = mCfg.Speed;
  p[4] = mCfg.Brightness;
  if (mCfg.Effect == FX_STATIC || mCfg.Effect == FX_BREATH) memcpy (p + 5, mCfg.Rgb, 12);
  /* FX_OFF: static with all zones black */
}

static BOOLEAN IsKnownPid (UINT16 pid)
{
  UINTN i;
  if (mCfg.ExtraPid != 0 && pid == mCfg.ExtraPid) return TRUE;
  for (i = 0; i < KNOWN_PID_COUNT; i++) if (mKnownPids[i] == pid) return TRUE;
  return FALSE;
}

/* Returns the number of interfaces the report was accepted by;
 * *found is set if any matching device was seen at all. */
static UINTN ApplyToKeyboards (BOOLEAN *found)
{
  EFI_HANDLE *handles = NULL;
  UINTN       count = 0, i, sent = 0;
  UINT8       payload[33];

  *found = FALSE;
  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gUsbIoGuid, NULL, &count, &handles))) return 0;

  BuildPayload (payload);

  for (i = 0; i < count; i++) {
    EFI_USB_IO_PROTOCOL          *usb = NULL;
    EFI_USB_DEVICE_DESCRIPTOR     dev;
    EFI_USB_INTERFACE_DESCRIPTOR  ifd;
    EFI_USB_DEVICE_REQUEST        req;
    UINT32                        usbStatus = 0;
    EFI_STATUS                    st;

    if (EFI_ERROR (gBS->HandleProtocol (handles[i], &gUsbIoGuid, (VOID **)&usb)) || usb == NULL) continue;
    if (EFI_ERROR (usb->UsbGetDeviceDescriptor (usb, &dev))) continue;
    if (dev.IdVendor != mCfg.Vid || !IsKnownPid (dev.IdProduct)) continue;
    if (EFI_ERROR (usb->UsbGetInterfaceDescriptor (usb, &ifd))) continue;
    if (ifd.InterfaceClass != 0x03) continue; /* HID interfaces only */

    *found = TRUE;

    req.RequestType = 0x21;                  /* host->device, class, interface */
    req.Request     = 0x09;                  /* HID SET_REPORT */
    req.Value       = (UINT16)((0x03 << 8) | 0xCC); /* feature report, ID 0xCC */
    req.Index       = ifd.InterfaceNumber;
    req.Length      = sizeof (payload);

    st = usb->UsbControlTransfer (usb, &req, EfiUsbDataOut, 1000, payload, sizeof (payload), &usbStatus);

    Print ("L5pRgb: "); PrintHex (dev.IdVendor, 4); Print (":"); PrintHex (dev.IdProduct, 4);
    Print (" if "); PrintHex (ifd.InterfaceNumber, 2);
    Print (EFI_ERROR (st) ? " -> failed, status " : " -> ok, status ");
    PrintHex (st, 16); Print (" usb "); PrintHex (usbStatus, 8); Print ("\n");

    if (!EFI_ERROR (st)) sent++;
  }

  if (handles != NULL) gBS->FreePool (handles);
  return sent;
}

/* Ask the firmware to bind USB drivers everywhere, in case the keyboard
 * controller has not been enumerated yet (some fast-boot setups). */
static void ConnectAllControllers (void)
{
  EFI_HANDLE *handles = NULL;
  UINTN       count = 0, i;
  if (EFI_ERROR (gBS->LocateHandleBuffer (AllHandles, NULL, NULL, &count, &handles))) return;
  for (i = 0; i < count; i++) gBS->ConnectController (handles[i], NULL, NULL, TRUE);
  if (handles != NULL) gBS->FreePool (handles);
}

EFI_STATUS EFIAPI efi_main (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  BOOLEAN found = FALSE;
  UINTN   sent;
  UINT32  attempt;

  gST = SystemTable;
  gBS = SystemTable->BootServices;

  ParseOptions (ImageHandle);
  Print ("L5pRgb: starting\n");

  sent = ApplyToKeyboards (&found);
  if (!found) {
    Print ("L5pRgb: keyboard not found yet, connecting controllers\n");
    ConnectAllControllers ();
    for (attempt = 0; attempt <= mCfg.Retries && !found; attempt++) {
      sent = ApplyToKeyboards (&found);
      if (!found && attempt < mCfg.Retries) gBS->Stall (100000);
    }
  }

  if (!found)      Print ("L5pRgb: no supported keyboard found\n");
  else if (!sent)  Print ("L5pRgb: keyboard found but it rejected the report\n");
  else             Print ("L5pRgb: done\n");

  /* Always succeed: a missing keyboard must never block booting. */
  return EFI_SUCCESS;
}
