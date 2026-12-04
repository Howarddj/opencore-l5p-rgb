/*
 * L5pRgbSetup - keyboard-driven menu for the OpenCore boot picker
 * (Misc -> Tools) that edits the Legion/LOQ keyboard lighting with a live
 * preview and saves it to NVRAM, where L5pRgbDxe picks it up on every boot.
 *
 * Optional Arguments (same syntax as the driver) set the starting values
 * when nothing has been saved yet, e.g. the driver's own Arguments string.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "l5p.h"

/* --------------------------------------------------------------------- */
/* screen helpers                                                        */
/* --------------------------------------------------------------------- */
#define ATTR_NORMAL   EFI_TEXT_ATTR (EFI_LIGHTGRAY, EFI_BLACK)
#define ATTR_TITLE    EFI_TEXT_ATTR (EFI_WHITE, EFI_BLACK)
#define ATTR_DIM      EFI_TEXT_ATTR (EFI_DARKGRAY, EFI_BLACK)
#define ATTR_SELECTED EFI_TEXT_ATTR (EFI_BLACK, EFI_LIGHTGRAY)
#define ATTR_GOOD     EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK)
#define ATTR_BAD      EFI_TEXT_ATTR (EFI_LIGHTRED, EFI_BLACK)
#define ATTR_HINT     EFI_TEXT_ATTR (EFI_LIGHTCYAN, EFI_BLACK)

static EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Out;

static void Attr (UINTN a) { Out->SetAttribute (Out, a); }
static void At (UINTN col, UINTN row) { Out->SetCursorPosition (Out, col, row); }

static void Puts (const char *s)
{
  CHAR16 buf[96];
  UINTN  i = 0;
  while (*s) {
    buf[i++] = (CHAR16)(UINT8)*s++;
    if (i == 95) { buf[i] = 0; Out->OutputString (Out, buf); i = 0; }
  }
  buf[i] = 0;
  Out->OutputString (Out, buf);
}

/* Print s padded with spaces to width w. */
static void PutsPad (const char *s, UINTN w)
{
  char  buf[96];
  UINTN i = 0;
  while (s[i] && i < w && i < 95) { buf[i] = s[i]; i++; }
  while (i < w && i < 95) buf[i++] = ' ';
  buf[i] = 0;
  Puts (buf);
}

static void ClearLine (UINTN row) { At (0, row); Attr (ATTR_NORMAL); PutsPad ("", 79); }

static void HexStr (UINT32 v, int digits, char *out)
{
  int i;
  for (i = digits - 1; i >= 0; i--) { out[i] = "0123456789abcdef"[v & 0xF]; v >>= 4; }
  out[digits] = 0;
}

/* --------------------------------------------------------------------- */
/* colours                                                               */
/* --------------------------------------------------------------------- */
static const struct { const char *Name; UINT32 Rgb; } mPresets[] = {
  { "red",    0xFF0000 }, { "orange", 0xFF4000 }, { "yellow", 0xFFB000 },
  { "green",  0x00FF00 }, { "cyan",   0x00FFFF }, { "blue",   0x0000FF },
  { "purple", 0x8000FF }, { "pink",   0xFF00A0 }, { "white",  0xFFFFFF },
  { "off",    0x000000 },
};
#define PRESET_COUNT (sizeof (mPresets) / sizeof (mPresets[0]))

static int PresetIndex (UINT32 rgb)
{
  UINTN i;
  for (i = 0; i < PRESET_COUNT; i++) if (mPresets[i].Rgb == rgb) return (int)i;
  return -1;
}

static UINT32 NextPreset (UINT32 rgb, int dir)
{
  int i = PresetIndex (rgb);
  if (i < 0) i = dir > 0 ? -1 : 0;
  i = (i + dir + (int)PRESET_COUNT) % (int)PRESET_COUNT;
  return mPresets[i].Rgb;
}

/* Closest of the 16 text-mode colours, for the swatch. */
static UINTN NearestTextColour (UINT32 rgb)
{
  static const UINT32 pal[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF,
  };
  UINTN  best = 15, i;
  UINT64 bestD = (UINT64)-1;
  int    r = (int)(rgb >> 16) & 0xFF, g = (int)(rgb >> 8) & 0xFF, b = (int)rgb & 0xFF;
  for (i = 1; i < 16; i++) { /* skip black: invisible on black */
    int    dr = r - (int)((pal[i] >> 16) & 0xFF), dg = g - (int)((pal[i] >> 8) & 0xFF), db = b - (int)(pal[i] & 0xFF);
    UINT64 d  = (UINT64)(dr * dr + dg * dg + db * db);
    if (d < bestD) { bestD = d; best = i; }
  }
  return best;
}

static void Swatch (UINT32 rgb)
{
  static CHAR16 block[] = { 0x2588, 0x2588, 0x2588, 0x2588, 0 };
  if (rgb == 0) { Attr (ATTR_DIM); Puts ("off "); return; }
  Attr (EFI_TEXT_ATTR (NearestTextColour (rgb), EFI_BLACK));
  Out->OutputString (Out, block);
}

/* --------------------------------------------------------------------- */
/* menu                                                                  */
/* --------------------------------------------------------------------- */
enum {
  ROW_EFFECT, ROW_BRIGHTNESS, ROW_SPEED, ROW_ALL, ROW_Z1, ROW_Z2, ROW_Z3, ROW_Z4,
  ROW_SAVE, ROW_REMOVE, ROW_QUIT, ROW_COUNT
};

static const char *mRowLabels[ROW_COUNT] = {
  "Effect", "Brightness", "Speed", "All zones",
  "Zone 1 (left)", "Zone 2", "Zone 3", "Zone 4 (right)",
  "Save and exit", "Remove saved settings", "Exit without saving",
};

#define MENU_TOP  4
#define LABEL_COL 4
#define VALUE_COL 28
#define STATUS_ROW (MENU_TOP + ROW_COUNT + 6)

static UINTN   mSel;
static BOOLEAN mFound;
static BOOLEAN mSent;
static BOOLEAN mHasSaved;

static BOOLEAN UsesColours (void) { return gCfg.Effect == FX_STATIC || gCfg.Effect == FX_BREATH; }
static BOOLEAN UsesSpeed (void)   { return gCfg.Effect != FX_STATIC && gCfg.Effect != FX_OFF; }

static BOOLEAN RowEnabled (UINTN row)
{
  if (row == ROW_SPEED) return UsesSpeed ();
  if (row >= ROW_ALL && row <= ROW_Z4) return UsesColours ();
  if (row == ROW_REMOVE) return mHasSaved;
  return TRUE;
}

static BOOLEAN AllSame (void)
{
  UINT32 c = L5pGetZone (0);
  return L5pGetZone (1) == c && L5pGetZone (2) == c && L5pGetZone (3) == c;
}

static void Status (UINTN attr, const char *msg)
{
  ClearLine (STATUS_ROW);
  At (2, STATUS_ROW);
  Attr (attr);
  Puts (msg);
}

static void DrawHeader (void)
{
  char buf[64], hex[5], vid[5];
  At (2, 1); Attr (ATTR_TITLE); PutsPad ("L5pRgb Setup - Legion / LOQ keyboard lighting", 77);
  At (2, 2);
  if (mFound) {
    Attr (mSent ? ATTR_GOOD : ATTR_BAD);
    HexStr (gL5pLastPid, 4, hex);
    HexStr (gCfg.Vid, 4, vid);
    memcpy (buf, "Keyboard ", 9); memcpy (buf + 9, vid, 4); buf[13] = ':'; memcpy (buf + 14, hex, 4);
    memcpy (buf + 18, mSent ? " - live preview on" : " - rejected report", 19);
    PutsPad (buf, 40);
  } else {
    Attr (ATTR_BAD);
    PutsPad ("No supported keyboard found - no preview", 40);
  }
  Attr (ATTR_DIM);
  PutsPad (mHasSaved ? "Saved settings: yes" : "Saved settings: none", 37);
}

static void DrawRow (UINTN row)
{
  BOOLEAN sel = (row == mSel), en = RowEnabled (row);
  char    hex[7], num[2];
  UINTN   y = MENU_TOP + row + (row >= ROW_SAVE ? 1 : 0);

  At (2, y);
  Attr (sel ? ATTR_SELECTED : (en ? ATTR_NORMAL : ATTR_DIM));
  Puts (sel ? "> " : "  ");
  PutsPad (mRowLabels[row], VALUE_COL - LABEL_COL);

  At (VALUE_COL, y);
  Attr (en ? ATTR_NORMAL : ATTR_DIM);
  switch (row) {
    case ROW_EFFECT:
      Puts ("< "); PutsPad (L5pEffectName (gCfg.Effect), 10); Puts (" >");
      Attr (ATTR_DIM);
      PutsPad (gCfg.Effect == FX_SMOOTH || gCfg.Effect == FX_WAVE_LEFT || gCfg.Effect == FX_WAVE_RIGHT
               ? "  built-in rainbow" : "", 30);
      break;
    case ROW_BRIGHTNESS:
    case ROW_SPEED:
      num[0] = (char)('0' + (row == ROW_SPEED ? gCfg.Speed : gCfg.Brightness)); num[1] = 0;
      Puts ("< "); Puts (num); Puts (" >");
      Attr (ATTR_DIM);
      PutsPad (row == ROW_SPEED ? (UsesSpeed () ? "  1-4" : "  not used by this effect") : "  1-2", 30);
      break;
    case ROW_ALL:
      if (AllSame ()) {
        int p = PresetIndex (L5pGetZone (0));
        HexStr (L5pGetZone (0), 6, hex);
        Puts ("< "); PutsPad (p >= 0 ? mPresets[p].Name : hex, 6); Puts (" > ");
        if (en) Swatch (L5pGetZone (0)); else PutsPad ("", 4);
      } else {
        Puts ("< "); PutsPad ("mixed", 6); Puts (" >     ");
      }
      Attr (ATTR_NORMAL); PutsPad ("", 20);
      break;
    case ROW_Z1: case ROW_Z2: case ROW_Z3: case ROW_Z4: {
      UINT32 c = L5pGetZone (row - ROW_Z1);
      int    p = PresetIndex (c);
      HexStr (c, 6, hex);
      Puts ("< "); Puts (hex); Puts (" > ");
      if (en) Swatch (c); else PutsPad ("", 4);
      Attr (ATTR_DIM); Puts ("  "); PutsPad (p >= 0 ? mPresets[p].Name : "", 18);
      break;
    }
    default:
      PutsPad ("", 40);
      break;
  }
}

static void DrawHelp (void)
{
  UINTN y = MENU_TOP + ROW_COUNT + 2;
  At (2, y);     Attr (ATTR_HINT); PutsPad ("Up/Down select   Left/Right change   Enter type a hex colour / choose", 77);
  At (2, y + 1); Attr (ATTR_HINT); PutsPad ("S save and exit   Esc exit without saving", 77);
  At (2, y + 2); Attr (ATTR_DIM);  PutsPad ("Smooth and wave use the keyboard's own rainbow, so zone colours are unused.", 77);
}

static void DrawAll (void)
{
  UINTN r;
  DrawHeader ();
  for (r = 0; r < ROW_COUNT; r++) DrawRow (r);
  DrawHelp ();
}

static void Preview (void)
{
  UINTN sent = L5pApply (&mFound);
  mSent = sent > 0;
}

static EFI_INPUT_KEY GetKey (void)
{
  EFI_INPUT_KEY key = { 0, 0 };
  UINTN         idx;
  for (;;) {
    gBS->WaitForEvent (1, &gST->ConIn->WaitForKey, &idx);
    if (!EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &key))) return key;
  }
}

/* Inline hex entry on the status line. Returns FALSE if cancelled. */
static BOOLEAN AskHex (const char *prompt, UINT32 *rgb)
{
  CHAR16 buf[7];
  UINTN  n = 0, i;
  UINT32 v;

  for (;;) {
    char shown[7];
    for (i = 0; i < 6; i++) shown[i] = i < n ? (char)buf[i] : '_';
    shown[6] = 0;
    ClearLine (STATUS_ROW);
    At (2, STATUS_ROW); Attr (ATTR_HINT); Puts (prompt); Puts (" #");
    Attr (ATTR_TITLE); Puts (shown);
    Attr (ATTR_DIM); Puts ("   Enter OK, Esc cancel");

    EFI_INPUT_KEY k = GetKey ();
    if (k.ScanCode == SCAN_ESC) { ClearLine (STATUS_ROW); return FALSE; }
    if (k.UnicodeChar == CHAR_BACKSPACE) { if (n) n--; continue; }
    if (k.UnicodeChar == CHAR_CARRIAGE_RETURN) {
      if (n != 6) continue;
      v = 0;
      for (i = 0; i < 6; i++) {
        CHAR16 c = buf[i];
        v = (v << 4) | (UINT32)(c <= L'9' ? c - L'0' : (c | 0x20) - L'a' + 10);
      }
      *rgb = v;
      ClearLine (STATUS_ROW);
      return TRUE;
    }
    if (n < 6 && ((k.UnicodeChar >= L'0' && k.UnicodeChar <= L'9') ||
                  (k.UnicodeChar >= L'a' && k.UnicodeChar <= L'f') ||
                  (k.UnicodeChar >= L'A' && k.UnicodeChar <= L'F'))) {
      buf[n++] = k.UnicodeChar;
    }
  }
}

static void Change (int dir)
{
  UINTN z;
  switch (mSel) {
    case ROW_EFFECT:
      gCfg.Effect = (UINT8)((gCfg.Effect + FX_COUNT + dir) % FX_COUNT);
      break;
    case ROW_BRIGHTNESS:
      gCfg.Brightness = gCfg.Brightness == 1 ? 2 : 1;
      break;
    case ROW_SPEED:
      gCfg.Speed = (UINT8)(((gCfg.Speed - 1 + 4 + dir) % 4) + 1);
      break;
    case ROW_ALL: {
      UINT32 c = NextPreset (AllSame () ? L5pGetZone (0) : 0x123456, dir);
      for (z = 0; z < 4; z++) L5pSetZone (z, c);
      break;
    }
    case ROW_Z1: case ROW_Z2: case ROW_Z3: case ROW_Z4:
      L5pSetZone (mSel - ROW_Z1, NextPreset (L5pGetZone (mSel - ROW_Z1), dir));
      break;
    default:
      return;
  }
  Preview ();
  DrawAll ();
}

static void MoveSel (int dir)
{
  UINTN old = mSel, tries;
  for (tries = 0; tries < ROW_COUNT; tries++) {
    mSel = (mSel + ROW_COUNT + (UINTN)(INT64)dir) % ROW_COUNT;
    if (RowEnabled (mSel)) break;
  }
  DrawRow (old);
  DrawRow (mSel);
}

EFI_STATUS EFIAPI efi_main (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  L5P_CONFIG original;
  BOOLEAN    running = TRUE;

  L5pInit (SystemTable);
  L5pParseOptions (ImageHandle);
  gVerbose  = FALSE;               /* never let debug text scribble over the menu */
  mHasSaved = L5pLoadNvram ();
  memcpy (&original, &gCfg, sizeof (original));

  Out = gST->ConOut;
  if (gST->ConIn != NULL) gST->ConIn->Reset (gST->ConIn, FALSE);
  Attr (ATTR_NORMAL);
  Out->ClearScreen (Out);
  Out->EnableCursor (Out, FALSE);

  {
    UINTN sent = L5pApplyWithRetry (&mFound, 5);
    mSent = sent > 0;
  }
  mSel = ROW_EFFECT;
  DrawAll ();

  while (running) {
    EFI_INPUT_KEY k = GetKey ();

    if (k.ScanCode == SCAN_UP)         MoveSel (-1);
    else if (k.ScanCode == SCAN_DOWN)  MoveSel (1);
    else if (k.ScanCode == SCAN_LEFT)  Change (-1);
    else if (k.ScanCode == SCAN_RIGHT) Change (1);
    else if (k.ScanCode == SCAN_ESC)   { mSel = ROW_QUIT; k.UnicodeChar = CHAR_CARRIAGE_RETURN; }
    else if (k.UnicodeChar == L's' || k.UnicodeChar == L'S') { mSel = ROW_SAVE; k.UnicodeChar = CHAR_CARRIAGE_RETURN; }

    if (k.UnicodeChar != CHAR_CARRIAGE_RETURN) continue;

    switch (mSel) {
      case ROW_ALL: case ROW_Z1: case ROW_Z2: case ROW_Z3: case ROW_Z4: {
        UINT32 c = mSel == ROW_ALL ? L5pGetZone (0) : L5pGetZone (mSel - ROW_Z1);
        if (AskHex (mSel == ROW_ALL ? "All zones" : mRowLabels[mSel], &c)) {
          if (mSel == ROW_ALL) { L5pSetZone (0, c); L5pSetZone (1, c); L5pSetZone (2, c); L5pSetZone (3, c); }
          else L5pSetZone (mSel - ROW_Z1, c);
          Preview ();
        }
        DrawAll ();
        break;
      }
      case ROW_EFFECT: case ROW_BRIGHTNESS: case ROW_SPEED:
        Change (1);
        break;
      case ROW_SAVE: {
        EFI_STATUS st = L5pSaveNvram ();
        if (EFI_ERROR (st)) {
          char msg[64], hex[17];
          HexStr ((UINT32)(st & 0xFF), 2, hex);
          memcpy (msg, "Saving to NVRAM failed (error 0x", 32); memcpy (msg + 32, hex, 2);
          memcpy (msg + 34, ") - is WriteFlash on?", 22);
          Status (ATTR_BAD, msg);
          break;
        }
        Status (ATTR_GOOD, "Saved. These settings will be used on every boot.");
        gBS->Stall (1200000);
        running = FALSE;
        break;
      }
      case ROW_REMOVE:
        if (!mHasSaved) break;
        if (EFI_ERROR (L5pDeleteNvram ())) { Status (ATTR_BAD, "Could not remove the saved settings."); break; }
        mHasSaved = FALSE;
        /* back to defaults + this tool's Arguments, i.e. what the driver falls back to */
        L5pSetDefaults ();
        L5pParseOptions (ImageHandle);
        gVerbose = FALSE;
        memcpy (&original, &gCfg, sizeof (original));
        Preview ();
        mSel = ROW_EFFECT;
        DrawAll ();
        Status (ATTR_GOOD, "Removed. The driver's config.plist Arguments apply from the next boot.");
        break;
      case ROW_QUIT:
        memcpy (&gCfg, &original, sizeof (gCfg));
        { BOOLEAN f; L5pApply (&f); }  /* put the keyboard back how it boots */
        running = FALSE;
        break;
    }
  }

  Attr (ATTR_NORMAL);
  Out->ClearScreen (Out);
  Out->EnableCursor (Out, TRUE);
  return EFI_SUCCESS;
}
