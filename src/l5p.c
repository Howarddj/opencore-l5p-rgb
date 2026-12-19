/*
 * Shared code: configuration, argument parsing, NVRAM and the HID report.
 *
 * Protocol (one 33-byte HID feature report, ID 0xCC, sent to the ITE
 * 048d:c9xx controller) taken from 4JX/L5P-Keyboard-RGB (GPL-3.0):
 *   https://github.com/4JX/L5P-Keyboard-RGB
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "fx.h"
#include "l5p.h"

#ifndef L5P_HOST   /* the host build (host/l5prgbd.c) uses the C library */
void *memset (void *d, int c, UINTN n) { UINT8 *p = d; while (n--) *p++ = (UINT8)c; return d; }
void *memcpy (void *d, const void *s, UINTN n) { UINT8 *a = d; const UINT8 *b = s; while (n--) *a++ = *b++; return d; }
#endif

EFI_SYSTEM_TABLE  *gST;
EFI_BOOT_SERVICES *gBS;
BOOLEAN            gVerbose;
UINT32             gL5pTimeoutMs = 1000;   /* USB control transfer timeout; the resident animation lowers it */
L5P_CONFIG         gCfg;
UINT16             gL5pLastPid;

static EFI_GUID gLoadedImageGuid = EFI_LOADED_IMAGE_PROTOCOL_GUID;
static EFI_GUID gUsbIoGuid       = EFI_USB_IO_PROTOCOL_GUID;
/* Vendor GUID for our NVRAM variable. */
static EFI_GUID gL5pVendorGuid   = { 0x7C3E5A21, 0x4B8D, 0x4F6A, { 0x9E, 0x2C, 0x3D, 0x1B, 0x5A, 0x6C, 0x8F, 0x42 } };
static CHAR16   gL5pVarName[]    = L"L5pRgbConfig";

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

void L5pSetDefaults (void)
{
  UINTN i;
  gCfg.Effect     = FX_STATIC;
  gCfg.Speed      = 2;
  gCfg.Brightness = 2;
  for (i = 0; i < 12; i++) gCfg.Rgb[i] = 0xFF;
  gCfg.Vid        = ITE_VID;
  gCfg.ExtraPid   = 0;
  gCfg.Retries    = 10;
  gCfg.UseNvram   = TRUE;
  gCfg.Animate    = TRUE;
  gCfg.Theme      = 0;
  gCfg.Profile[0] = 0;
}

void L5pInit (EFI_SYSTEM_TABLE *SystemTable)
{
  gST = SystemTable;
  gBS = SystemTable->BootServices;
  L5pSetDefaults ();
}

/* --------------------------------------------------------------------- */
/* console output (only with "verbose")                                  */
/* --------------------------------------------------------------------- */
void Print (const char *s)
{
  CHAR16 buf[128];
  UINTN  i = 0;
  if (!gVerbose || gST == NULL || gST->ConOut == NULL) return;
  while (*s) {
    if (*s == '\n') buf[i++] = L'\r';
    buf[i++] = (CHAR16)*s++;
    if (i >= 120) { buf[i] = 0; gST->ConOut->OutputString (gST->ConOut, buf); i = 0; }
  }
  buf[i] = 0;
  gST->ConOut->OutputString (gST->ConOut, buf);
}

void PrintHex (UINT64 v, int digits)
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
  if (len == 0 || len > 9) return FALSE;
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

void L5pSetZone (UINTN zone, UINT32 rgb)
{
  gCfg.Rgb[zone * 3 + 0] = (UINT8)(rgb >> 16);
  gCfg.Rgb[zone * 3 + 1] = (UINT8)(rgb >> 8);
  gCfg.Rgb[zone * 3 + 2] = (UINT8)rgb;
}

UINT32 L5pGetZone (UINTN zone)
{
  return ((UINT32)gCfg.Rgb[zone * 3] << 16) | ((UINT32)gCfg.Rgb[zone * 3 + 1] << 8) | gCfg.Rgb[zone * 3 + 2];
}

static BOOLEAN ParseColour (const CHAR16 *v, UINTN len, UINT32 *rgb)
{
  if (len == 7 && v[0] == L'#') { v++; len--; }
  return len == 6 && ParseHex (v, 6, rgb);
}

static const char *mEffectNames[FX_COUNT] = { "static", "breath", "smooth", "wave-left", "wave-right", "off",
                                           "rainbow", "heartbeat", "fire", "lightning", "disco", "christmas",
                                           "keyfade", "ripple", "raindrop" };

BOOLEAN L5pProfileNameOk (const CHAR16 *n, UINTN len)
{
  UINTN i;
  if (len == 0 || len > L5P_NAME_MAX) return FALSE;
  for (i = 0; i < len; i++) {
    CHAR16 c = n[i];
    if (!((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'_' || c == L'-'))
      return FALSE;
  }
  return TRUE;
}

const char *L5pEffectName (UINT8 e) { return e < FX_COUNT ? mEffectNames[e] : "?"; }

void L5pParseToken (const CHAR16 *tok, UINTN len)
{
  UINTN         eq;
  const CHAR16 *val;
  UINTN         vlen;
  UINT32        n;
  UINT8         e;

  for (eq = 0; eq < len && tok[eq] != L'='; eq++);

  if (eq == len) {
    if (KeyIs (tok, len, "verbose")) gVerbose = TRUE;
    return;
  }

  val  = tok + eq + 1;
  vlen = len - eq - 1;

  if (KeyIs (tok, eq, "effect")) {
    if (KeyIs (val, vlen, "wave")) { gCfg.Effect = FX_WAVE_RIGHT; return; }
    for (e = 0; e < FX_COUNT; e++) if (KeyIs (val, vlen, mEffectNames[e])) { gCfg.Effect = e; return; }
  } else if (KeyIs (tok, eq, "color") || KeyIs (tok, eq, "colour")) {
    if (ParseColour (val, vlen, &n)) { L5pSetZone (0, n); L5pSetZone (1, n); L5pSetZone (2, n); L5pSetZone (3, n); }
  } else if (KeyIs (tok, eq, "zones")) {
    UINTN zone = 0, start = 0, i;
    for (i = 0; i <= vlen && zone < 4; i++) {
      if (i == vlen || val[i] == L',') {
        if (ParseColour (val + start, i - start, &n)) L5pSetZone (zone, n);
        zone++;
        start = i + 1;
      }
    }
  } else if (KeyIs (tok, eq, "brightness")) {
    if (ParseDec (val, vlen, &n) && n >= 1 && n <= 2) gCfg.Brightness = (UINT8)n;
  } else if (KeyIs (tok, eq, "speed")) {
    if (ParseDec (val, vlen, &n) && n >= 1 && n <= 4) gCfg.Speed = (UINT8)n;
  } else if (KeyIs (tok, eq, "pid")) {
    if (vlen == 4 && ParseHex (val, 4, &n)) gCfg.ExtraPid = (UINT16)n;
  } else if (KeyIs (tok, eq, "vid")) {
    if (vlen == 4 && ParseHex (val, 4, &n)) gCfg.Vid = (UINT16)n;
  } else if (KeyIs (tok, eq, "retries")) {
    if (ParseDec (val, vlen, &n) && n <= 600) gCfg.Retries = n;
  } else if (KeyIs (tok, eq, "theme")) {
    if (KeyIs (val, vlen, "light")) gCfg.Theme = 2;
    else if (KeyIs (val, vlen, "dark")) gCfg.Theme = 1;
  } else if (KeyIs (tok, eq, "profile")) {
    if (L5pProfileNameOk (val, vlen)) { memcpy (gCfg.Profile, val, vlen * sizeof (CHAR16)); gCfg.Profile[vlen] = 0; }
  } else if (KeyIs (tok, eq, "animate")) {
    if (KeyIs (val, vlen, "off") || KeyIs (val, vlen, "0") || KeyIs (val, vlen, "no")) gCfg.Animate = FALSE;
    else if (KeyIs (val, vlen, "on") || KeyIs (val, vlen, "1") || KeyIs (val, vlen, "yes")) gCfg.Animate = TRUE;
  } else if (KeyIs (tok, eq, "nvram")) {
    if (KeyIs (val, vlen, "off") || KeyIs (val, vlen, "0") || KeyIs (val, vlen, "no")) gCfg.UseNvram = FALSE;
    else if (KeyIs (val, vlen, "on") || KeyIs (val, vlen, "1") || KeyIs (val, vlen, "yes")) gCfg.UseNvram = TRUE;
  }
}

void L5pParseOptions (EFI_HANDLE ImageHandle)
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
      if (i > start) L5pParseToken (s + start, i - start);
      start = i + 1;
    }
  }
}

void L5pPrintSummary (void)
{
  char   num[2];
  UINTN  z;
  Print ("L5pRgb: effect "); Print (L5pEffectName (gCfg.Effect));
  num[1] = 0;
  num[0] = (char)('0' + gCfg.Brightness); Print (" brightness "); Print (num);
  num[0] = (char)('0' + gCfg.Speed);      Print (" speed ");      Print (num);
  Print (" zones ");
  for (z = 0; z < 4; z++) { if (z) Print (","); PrintHex (L5pGetZone (z), 6); }
  Print ("\n");
}

/* --------------------------------------------------------------------- */
/* NVRAM                                                                 */
/* --------------------------------------------------------------------- */
#define L5P_VAR_ATTRS (EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS)

static BOOLEAN ReadSaved (L5P_SAVED *out)
{
  UINTN  size = sizeof (*out);
  UINT32 attrs = 0;
  if (gST->RuntimeServices == NULL) return FALSE;
  if (EFI_ERROR (gST->RuntimeServices->GetVariable (gL5pVarName, &gL5pVendorGuid, &attrs, &size, out))) return FALSE;
  if (size != sizeof (*out) || out->Magic != L5P_NVRAM_MAGIC || out->Version != L5P_NVRAM_VERSION) return FALSE;
  if (out->Effect >= FX_COUNT || out->Speed < 1 || out->Speed > 4 || out->Brightness < 1 || out->Brightness > 2) return FALSE;
  return TRUE;
}

BOOLEAN L5pNvramExists (void)
{
  L5P_SAVED s;
  return ReadSaved (&s);
}

BOOLEAN L5pLoadNvram (void)
{
  L5P_SAVED s;
  if (!ReadSaved (&s)) return FALSE;
  gCfg.Effect     = s.Effect;
  gCfg.Speed      = s.Speed;
  gCfg.Brightness = s.Brightness;
  memcpy (gCfg.Rgb, s.Rgb, 12);
  return TRUE;
}

EFI_STATUS L5pSaveNvram (void)
{
  L5P_SAVED s;
  s.Magic      = L5P_NVRAM_MAGIC;
  s.Version    = L5P_NVRAM_VERSION;
  s.Effect     = gCfg.Effect;
  s.Speed      = gCfg.Speed;
  s.Brightness = gCfg.Brightness;
  memcpy (s.Rgb, gCfg.Rgb, 12);
  return gST->RuntimeServices->SetVariable (gL5pVarName, &gL5pVendorGuid, L5P_VAR_ATTRS, sizeof (s), &s);
}

EFI_STATUS L5pDeleteNvram (void)
{
  return gST->RuntimeServices->SetVariable (gL5pVarName, &gL5pVendorGuid, L5P_VAR_ATTRS, 0, NULL);
}

/* --------------------------------------------------------------------- */
/* keyboard                                                              */
/* --------------------------------------------------------------------- */
void L5pBuildPayload (UINT8 p[33])
{
  memset (p, 0, 33);
  p[0] = 0xCC;
  p[1] = 0x16;
  switch (gCfg.Effect) {
    case FX_BREATH:     p[2] = 0x03; break;
    case FX_SMOOTH:     p[2] = 0x06; break;
    case FX_WAVE_LEFT:  p[2] = 0x04; p[19] = 0x01; break;
    case FX_WAVE_RIGHT: p[2] = 0x04; p[18] = 0x01; break;
    default:            p[2] = 0x01; break; /* static and off */
  }
  p[3] = gCfg.Speed;
  p[4] = gCfg.Brightness;
  if (gCfg.Effect == FX_STATIC || gCfg.Effect == FX_BREATH) memcpy (p + 5, gCfg.Rgb, 12);
  else if (L5pIsSoft (gCfg.Effect)) L5pFxFrame (gL5pTimeMs, p + 5);   /* one frame of an animation, sent as static */
  /* FX_OFF: static with all zones black */
}

static BOOLEAN IsKnownPid (UINT16 pid)
{
  UINTN i;
  if (gCfg.ExtraPid != 0 && pid == gCfg.ExtraPid) return TRUE;
  for (i = 0; i < KNOWN_PID_COUNT; i++) if (mKnownPids[i] == pid) return TRUE;
  return FALSE;
}

BOOLEAN L5pIsKnownPid (UINT16 pid) { return IsKnownPid (pid); }

UINTN L5pApply (BOOLEAN *found)
{
  EFI_HANDLE *handles = NULL;
  UINTN       count = 0, i, sent = 0;
  UINT8       payload[33];

  *found = FALSE;
  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gUsbIoGuid, NULL, &count, &handles))) return 0;

  L5pBuildPayload (payload);

  for (i = 0; i < count; i++) {
    EFI_USB_IO_PROTOCOL          *usb = NULL;
    EFI_USB_DEVICE_DESCRIPTOR     dev;
    EFI_USB_INTERFACE_DESCRIPTOR  ifd;
    EFI_USB_DEVICE_REQUEST        req;
    UINT32                        usbStatus = 0;
    EFI_STATUS                    st;

    if (EFI_ERROR (gBS->HandleProtocol (handles[i], &gUsbIoGuid, (VOID **)&usb)) || usb == NULL) continue;
    if (EFI_ERROR (usb->UsbGetDeviceDescriptor (usb, &dev))) continue;
    if (dev.IdVendor != gCfg.Vid || !IsKnownPid (dev.IdProduct)) continue;
    if (EFI_ERROR (usb->UsbGetInterfaceDescriptor (usb, &ifd))) continue;
    if (ifd.InterfaceClass != 0x03) continue; /* HID interfaces only */

    *found      = TRUE;
    gL5pLastPid = dev.IdProduct;

    req.RequestType = 0x21;                         /* host->device, class, interface */
    req.Request     = 0x09;                         /* HID SET_REPORT */
    req.Value       = (UINT16)((0x03 << 8) | 0xCC); /* feature report, ID 0xCC */
    req.Index       = ifd.InterfaceNumber;
    req.Length      = sizeof (payload);

    st = usb->UsbControlTransfer (usb, &req, EfiUsbDataOut, gL5pTimeoutMs, payload, sizeof (payload), &usbStatus);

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

UINTN L5pApplyWithRetry (BOOLEAN *found, UINT32 retries)
{
  UINTN  sent;
  UINT32 attempt;

  sent = L5pApply (found);
  if (*found) return sent;

  Print ("L5pRgb: keyboard not found yet, connecting controllers\n");
  ConnectAllControllers ();
  for (attempt = 0; attempt <= retries; attempt++) {
    sent = L5pApply (found);
    if (*found) break;
    if (attempt < retries) gBS->Stall (100000);
  }
  return sent;
}
