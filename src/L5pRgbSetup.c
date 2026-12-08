/*
 * L5pRgbSetup - graphical setup tool for the OpenCore boot picker (Misc -> Tools). Pick the effect and the colour of
 * each keyboard zone with a live preview on the keys, then save to NVRAM, where L5pRgbDxe picks it up on every boot.
 * Looks like Howarddj/opencore-partmgr: dark or light, rounded panels, DejaVu text, 2x on HiDPI screens.
 *
 * Arguments (all optional, same syntax as the driver; they set the starting values when nothing is saved yet):
 *   theme=dark|light   colour scheme (T switches it while running)
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "l5p.h"
#include "gfx.h"

#define S GS

enum { R_EFFECT, R_BRIGHT, R_SPEED, R_ZONE, R_COLOUR, R_COUNT };

static const CHAR16 *mEffects[FX_COUNT] = { L"Static", L"Breath", L"Smooth", L"Wave left", L"Wave right", L"Off" };
static const CHAR16 *mLevels[2]         = { L"Low", L"High" };
static const CHAR16 *mSpeeds[4]         = { L"1", L"2", L"3", L"4" };
static const CHAR16 *mZones[5]          = { L"All", L"Zone 1", L"Zone 2", L"Zone 3", L"Zone 4" };
static const CHAR16 *mTitles[5]         = { L"All zones", L"Zone 1 (left)", L"Zone 2", L"Zone 3", L"Zone 4 (right)" };
static const CHAR16 *mRowLabels[R_COUNT] = { L"Effect", L"Brightness", L"Speed", L"Zone", L"Colour" };

#define PAL_N 10
static const UINT32 mPalette[PAL_N] = {
  0xFF0000, 0xFF4000, 0xFFB000, 0x00FF00, 0x00FFFF, 0x0000FF, 0x8000FF, 0xFF00A0, 0xFFFFFF, 0x000000,
};

static UINT32        mTheme;
static UINTN         mRow, mZone;      /* focused row; colour target: 0 = all zones, 1..4 */
static INTN          mPal;             /* palette entry matching the target colour, or -1 */
static BOOLEAN       mFound, mSent, mHasSaved;
static const CHAR16 *mMsg;
static BOOLEAN       mMsgOk;

/* --------------------------------------------------------------------- */
/* state                                                                 */
/* --------------------------------------------------------------------- */
static BOOLEAN UsesColour (void) { return gCfg.Effect == FX_STATIC || gCfg.Effect == FX_BREATH; }
static BOOLEAN UsesSpeed (void)  { return gCfg.Effect != FX_STATIC && gCfg.Effect != FX_OFF; }

static BOOLEAN RowOn (UINTN r)
{
  if (r == R_SPEED) return UsesSpeed ();
  if (r == R_ZONE || r == R_COLOUR) return UsesColour ();
  return TRUE;
}

static BOOLEAN AllSame (void)
{
  UINT32 c = L5pGetZone (0);
  return L5pGetZone (1) == c && L5pGetZone (2) == c && L5pGetZone (3) == c;
}

static UINT32 Target (void) { return L5pGetZone (mZone ? mZone - 1 : 0); }

static void SetTarget (UINT32 c)
{
  UINTN z;
  for (z = 0; z < 4; z++) if (mZone == 0 || mZone == z + 1) L5pSetZone (z, c);
}

static void SyncPal (void)
{
  UINTN i;
  mPal = -1;
  if (mZone == 0 && !AllSame ()) return;
  for (i = 0; i < PAL_N; i++) if (mPalette[i] == Target ()) mPal = (INTN)i;
}

static void Preview (void) { mSent = L5pApply (&mFound) > 0; }

static void MoveRow (int dir)
{
  INTN r = (INTN)mRow;
  do {
    r += dir;
    if (r < 0 || r >= R_COUNT) return;
  } while (!RowOn ((UINTN)r));
  mRow = (UINTN)r;
}

static void Change (int dir)
{
  INTN v;
  switch (mRow) {
    case R_EFFECT:
      v = gCfg.Effect + dir;
      if (v < 0 || v >= FX_COUNT) return;
      gCfg.Effect = (UINT8)v;
      break;
    case R_BRIGHT:
      v = gCfg.Brightness + dir;
      if (v < 1 || v > 2) return;
      gCfg.Brightness = (UINT8)v;
      break;
    case R_SPEED:
      v = gCfg.Speed + dir;
      if (v < 1 || v > 4) return;
      gCfg.Speed = (UINT8)v;
      break;
    case R_ZONE:
      v = (INTN)mZone + dir;
      if (v < 0 || v > 4) return;
      mZone = (UINTN)v;
      SyncPal ();
      return;                      /* nothing to send: only the target changed */
    case R_COLOUR:
      v = mPal < 0 ? (dir > 0 ? 0 : PAL_N - 1) : mPal + dir;
      if (v < 0 || v >= PAL_N) return;
      SetTarget (mPalette[v]);
      mPal = v;
      break;
    default:
      return;
  }
  Preview ();
}

/* --------------------------------------------------------------------- */
/* small string helpers                                                  */
/* --------------------------------------------------------------------- */
static void HexW (UINT32 v, int digits, CHAR16 *out)
{
  int i;
  for (i = 0; i < digits; i++) out[digits - 1 - i] = L"0123456789abcdef"[(v >> (4 * i)) & 15];
  out[digits] = 0;
}

static void Append (CHAR16 *d, const CHAR16 *s)
{
  while (*d) d++;
  while ((*d++ = *s++) != 0);
}

static void RgbStr (UINT32 rgb, CHAR16 *out)   /* "#rrggbb" */
{
  out[0] = L'#';
  HexW (rgb, 6, out + 1);
}

/* --------------------------------------------------------------------- */
/* widgets                                                               */
/* --------------------------------------------------------------------- */
static INTN BtnW (const CHAR16 *l, BOOLEAN icon) { return GTextW (GFR, l) + 28 * S + (icon ? GICON + 7 * S : 0); }

static void Button (INTN x, INTN y, INTN w, INTN h, const CHAR16 *label, BOOLEAN on, BOOLEAN primary, INTN icon)
{
  UINT32 bg = !on ? GP.panel : primary ? GP.accent : GP.panel2;
  UINT32 fg = !on ? GP.dis : primary ? 0xFFFFFF : GP.text;
  GRound (x, y, w, h, 7 * S, bg);
  if (icon >= 0) {
    INTN cx = x + (w - (GICON + 7 * S + GTextW (GFR, label))) / 2;
    GIcon (cx, y + (h - GICON) / 2, (UINTN)icon, fg);
    GText (cx + GICON + 7 * S, y + (h - GFR->height) / 2, GFR, label, fg, 0);
  } else {
    GTextC (x + w / 2, y + (h - GFR->height) / 2, GFR, label, fg);
  }
}

static void Pill (INTN x, INTN y, INTN w, INTN h, const CHAR16 *t, BOOLEAN sel, BOOLEAN en)
{
  UINT32 bg = sel ? (en ? GP.accent : GP.line) : GP.panel2;
  UINT32 fg = !en ? GP.dis : sel ? 0xFFFFFF : GP.text;
  GRound (x, y, w, h, h / 2, bg);
  GTextC (x + w / 2, y + (h - GFR->height) / 2, GFR, t, fg);
}

static void Pills (INTN x, INTN y, const CHAR16 **items, UINTN n, UINTN sel, BOOLEAN en)
{
  INTN  h = GFR->height + 12 * S;
  UINTN i;
  for (i = 0; i < n; i++) {
    INTN w = GTextW (GFR, items[i]) + 28 * S;
    Pill (x, y, w, h, items[i], i == sel, en);
    x += w + 8 * S;
  }
}

/* --------------------------------------------------------------------- */
/* the screen                                                            */
/* --------------------------------------------------------------------- */
static void Draw (void)
{
  INTN   lh = GFR->height, m = 18 * S;
  INTN   cw = GW - 2 * m, cx, y, x, i;
  INTN   hh = lh + 10 * S, sh = lh + 14 * S, bh = 56 * S, rh = lh + 20 * S, tb = lh + 16 * S, pad = 18 * S;
  INTN   panelH, total, ptop, ix, iw, gap = 10 * S, bw, ph = lh + 12 * S;
  BOOLEAN rainbow = gCfg.Effect == FX_SMOOTH || gCfg.Effect == FX_WAVE_LEFT || gCfg.Effect == FX_WAVE_RIGHT;
  CHAR16 t[64], hex[16];
  UINTN  z, r;

  if (cw > 900 * S) cw = 900 * S;
  cx = (GW - cw) / 2;
  panelH = 18 * S + bh + 8 * S + lh + 14 * S + S + 6 * S + R_COUNT * rh + 8 * S;
  total  = hh + 16 * S + sh + 14 * S + panelH + 14 * S + tb + 12 * S + lh + 14 * S + lh;
  y = (GH - total) / 2;
  if (y < m) y = m;

  GClear (GP.bg);

  /* title and header buttons */
  GIcon (cx, y + (hh - GICON) / 2, IC_KBD, GP.accent);
  x = cx + GICON + 8 * S;
  x += GText (x, y + (hh - lh) / 2, GFB, L"Keyboard RGB", GP.text, 0) + 10 * S;
  GText (x, y + (hh - lh) / 2, GFR, L"OpenCore tool", GP.dim, 0);
  {
    INTN wq = BtnW (L"Quit", TRUE), wt = BtnW (L"Theme", TRUE);
    Button (cx + cw - wq, y, wq, hh, L"Quit", TRUE, FALSE, IC_QUIT);
    Button (cx + cw - wq - 8 * S - wt, y, wt, hh, L"Theme", TRUE, FALSE, IC_THEME);
  }
  y += hh + 16 * S;

  /* keyboard status */
  if (!mFound) {
    t[0] = 0; Append (t, L"No supported keyboard found - no live preview");
  } else if (!mSent) {
    t[0] = 0; Append (t, L"Keyboard found, but it rejected the report");
  } else {
    t[0] = 0; Append (t, L"Keyboard ");
    HexW (gCfg.Vid, 4, hex); Append (t, hex); Append (t, L":");
    HexW (gL5pLastPid, 4, hex); Append (t, hex); Append (t, L" - live preview");
  }
  {
    INTN w = GTextW (GFR, t) + 38 * S + GICON;
    GRound (cx, y, w, sh, sh / 2, GP.panel);
    GIcon (cx + 14 * S, y + (sh - GICON) / 2, mFound && mSent ? IC_OK : IC_WARN, mFound && mSent ? GP.green : GP.red);
    GText (cx + 20 * S + GICON, y + (sh - lh) / 2, GFR, t, GP.text, 0);
    GTextR (cx + cw, y + (sh - lh) / 2, GFR, mHasSaved ? L"Saved settings: yes" : L"Saved settings: none", GP.dim);
  }
  y += sh + 14 * S;

  /* panel: the four zones, then the controls */
  ptop = y;
  GRound (cx, ptop, cw, panelH, 10 * S, GP.panel);
  ix = cx + pad;
  iw = cw - 2 * pad;
  bw = (iw - 3 * gap) / 4;
  y  = ptop + 18 * S;
  for (z = 0; z < 4; z++) {
    INTN   bx = ix + (INTN)z * (bw + gap);
    UINT32 c  = L5pGetZone (z);
    if (UsesColour () && (mZone == 0 || mZone == z + 1)) {   /* ring round the zones being edited */
      GRound (bx - 3 * S, y - 3 * S, bw + 6 * S, bh + 6 * S, 13 * S, GP.accent);
      GRound (bx - S, y - S, bw + 2 * S, bh + 2 * S, 11 * S, GP.panel);
    }
    if (rainbow) {
      GGradient (ix, iw);
      GRound (bx, y, bw, bh, 10 * S, 0);
      GGradientOff ();
    } else if (gCfg.Effect == FX_OFF) {
      GRound (bx, y, bw, bh, 10 * S, GP.panel2);
      GTextC (bx + bw / 2, y + (bh - lh) / 2, GFR, L"off", GP.dim);
    } else {
      UINT32 lum = (((c >> 16) & 255) * 299 + ((c >> 8) & 255) * 587 + (c & 255) * 114) / 1000;
      RgbStr (c, hex);
      GRound (bx, y, bw, bh, 10 * S, c);
      GTextC (bx + bw / 2, y + (bh - lh) / 2, GFR, hex, lum > 140 ? 0x101010 : 0xFFFFFF);
    }
    hex[0] = (CHAR16)(L'1' + z); hex[1] = 0;
    GTextC (bx + bw / 2, y + bh + 8 * S, GFR, hex, GP.dim);
  }
  y += bh + 8 * S + lh + 14 * S;
  GFill (ix, y, iw, S, GP.line);
  y += S + 6 * S;

  for (r = 0; r < R_COUNT; r++, y += rh) {
    BOOLEAN on = RowOn (r), foc = mRow == r;
    INTN    cx0 = cx + 20 * S + 120 * S, py = y + (rh - ph) / 2;
    if (foc) GRound (cx + 6 * S, y, cw - 12 * S, rh, 8 * S, GP.selrow);
    GText (cx + 20 * S, y + (rh - lh) / 2, GFR, mRowLabels[r], !on ? GP.dis : foc ? GP.text : GP.dim, 0);
    switch (r) {
      case R_EFFECT: Pills (cx0, py, mEffects, FX_COUNT, gCfg.Effect, TRUE); break;
      case R_BRIGHT: Pills (cx0, py, mLevels, 2, (UINTN)gCfg.Brightness - 1, TRUE); break;
      case R_SPEED:  Pills (cx0, py, mSpeeds, 4, (UINTN)gCfg.Speed - 1, on); break;
      case R_ZONE:   Pills (cx0, py, mZones, 5, mZone, on); break;
      case R_COLOUR: {
        INTN sw = 26 * S, sx = cx0, sy = y + (rh - sw) / 2;
        for (i = 0; i < PAL_N; i++, sx += sw + 10 * S) {
          UINT32 c = mPalette[i];
          if (on && i == mPal) {                       /* ring round the current colour */
            GRound (sx - 4 * S, sy - 4 * S, sw + 8 * S, sw + 8 * S, 11 * S, GP.text);
            GRound (sx - 2 * S, sy - 2 * S, sw + 4 * S, sw + 4 * S, 9 * S, foc ? GP.selrow : GP.panel);
          }
          if (c == 0) {
            GRound (sx, sy, sw, sw, 7 * S, GP.line);
            GRound (sx + S, sy + S, sw - 2 * S, sw - 2 * S, 6 * S, on ? 0x000000 : GP.panel2);
          } else {
            if (c == 0xFFFFFF) {                 /* keep white visible on the light panel */
              GRound (sx, sy, sw, sw, 7 * S, GP.line);
              GRound (sx + S, sy + S, sw - 2 * S, sw - 2 * S, 6 * S, on ? c : GMix (c, GP.panel, 70));
            } else
            GRound (sx, sy, sw, sw, 7 * S, on ? c : GMix (c, GP.panel, 70));
          }
        }
        if (mZone == 0 && !AllSame ()) { hex[0] = 0; Append (hex, L"Mixed"); } else RgbStr (Target (), hex);
        sx += 4 * S;
        Pill (sx, py, GTextW (GFR, hex) + 28 * S, ph, hex, FALSE, on);
        break;
      }
    }
  }
  y = ptop + panelH + 14 * S;

  /* toolbar */
  {
    INTN wr = BtnW (L"Remove saved", TRUE), ws = BtnW (L"Save", TRUE);
    Button (cx, y, wr, tb, L"Remove saved", mHasSaved, FALSE, IC_REMOVE);
    Button (cx + cw - ws, y, ws, tb, L"Save", TRUE, TRUE, IC_SAVE);
  }
  y += tb + 12 * S;

  if (mMsg) {
    GIcon (cx, y + (lh - GICON) / 2, mMsgOk ? IC_OK : IC_WARN, mMsgOk ? GP.green : GP.red);
    GText (cx + GICON + 8 * S, y, GFR, mMsg, mMsgOk ? GP.green : GP.red, cw - GICON - 8 * S);
  }
  y += lh + 14 * S;
  GText (cx, y, GFR, L"Up/Down select   Left/Right change   Enter type hex   S save   R remove saved   T theme   Esc quit",
         GP.dim, cw);
}

static EFI_INPUT_KEY GetKey (void)
{
  EFI_INPUT_KEY k = { 0, 0 };
  UINTN         idx;
  for (;;) {
    gBS->WaitForEvent (1, &gST->ConIn->WaitForKey, &idx);
    if (!EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &k))) return k;
  }
}

/* Hex colour entry in a card over the dimmed screen. Returns FALSE if cancelled. */
static BOOLEAN AskHex (UINT32 *rgb)
{
  CHAR16 buf[8];
  UINTN  n = 6, i;
  UINT32 cur = Target ();

  HexW (cur, 6, buf);
  for (;;) {
    INTN    lh = GFR->height, cw = 520 * S, pad = 22 * S, fh = lh + 14 * S, bh = lh + 16 * S;
    INTN    ch = pad + GFB->height + 8 * S + lh + 14 * S + fh + 20 * S + bh + pad;
    INTN    x = (GW - cw) / 2, y = (GH - ch) / 2, yy = y + pad, fw = cw - 2 * pad;
    INTN    wo = BtnW (L"OK", FALSE), wc = BtnW (L"Cancel", FALSE), tw;
    BOOLEAN ok = n == 6;
    UINT32  v = 0;
    EFI_INPUT_KEY k;

    for (i = 0; ok && i < 6; i++) v = (v << 4) | (UINT32)(buf[i] <= L'9' ? buf[i] - L'0' : (buf[i] | 0x20) - L'a' + 10);

    Draw ();
    GDim ();
    GRound (x + 4 * S, y + 6 * S, cw, ch, 14 * S, GP.shadow);
    GRound (x, y, cw, ch, 14 * S, GP.panel);
    GIcon (x + pad, yy + (GFB->height - GICON) / 2, IC_INFO, GP.accent);
    GText (x + pad + GICON + 10 * S, yy, GFB, mTitles[mZone], GP.text, fw - GICON - 10 * S);
    yy += GFB->height + 8 * S;
    GText (x + pad, yy, GFR, L"Six hex digits, for example ff4000.", GP.dim, fw);
    yy += lh + 14 * S;
    GRound (x + pad, yy, fw, fh, 6 * S, GP.field);
    GFrame (x + pad, yy, fw, fh, S, GP.accent);
    tw = GText (x + pad + 10 * S, yy + 7 * S, GFR, L"#", GP.dim, 0);
    tw += GText (x + pad + 10 * S + tw, yy + 7 * S, GFR, buf, GP.text, 0);
    GFill (x + pad + 12 * S + tw, yy + 6 * S, 2 * S, lh + 2 * S, GP.accent);
    if (ok) GRound (x + pad + fw - 8 * S - (fh - 10 * S), yy + 5 * S, fh - 10 * S, fh - 10 * S, 5 * S, v);
    yy += fh + 20 * S;
    {
      INTN bx = x + cw - pad - wo;
      GRound (bx, yy, wo, bh, 7 * S, ok ? GP.accent : GP.panel2);
      GTextC (bx + wo / 2, yy + (bh - lh) / 2, GFR, L"OK", ok ? 0xFFFFFF : GP.dis);
      bx -= 10 * S + wc;
      GRound (bx, yy, wc, bh, 7 * S, GP.panel2);
      GTextC (bx + wc / 2, yy + (bh - lh) / 2, GFR, L"Cancel", GP.text);
    }
    GPresent ();

    k = GetKey ();
    if (k.ScanCode == SCAN_ESC) return FALSE;
    if (k.UnicodeChar == CHAR_CARRIAGE_RETURN) { if (ok) { *rgb = v; return TRUE; } continue; }
    if (k.UnicodeChar == CHAR_BACKSPACE) { if (n) buf[--n] = 0; continue; }
    if (n < 6 && ((k.UnicodeChar >= L'0' && k.UnicodeChar <= L'9') || (k.UnicodeChar >= L'a' && k.UnicodeChar <= L'f') ||
                  (k.UnicodeChar >= L'A' && k.UnicodeChar <= L'F'))) {
      buf[n++] = k.UnicodeChar;
      buf[n]   = 0;
    }
  }
}

EFI_STATUS EFIAPI efi_main (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  L5P_CONFIG original;
  BOOLEAN    running = TRUE;

  L5pInit (SystemTable);
  L5pParseOptions (ImageHandle);
  gVerbose  = FALSE;               /* never let debug text scribble over the screen */
  mHasSaved = L5pLoadNvram ();
  memcpy (&original, &gCfg, sizeof (original));
  mTheme = gCfg.Theme ? gCfg.Theme : THEME_DARK;

  if (!GInit (mTheme)) {
    EFI_INPUT_KEY k;
    gST->ConOut->OutputString (gST->ConOut, L"L5pRgbSetup needs a graphics screen of at least 800x560.\r\n");
    gST->ConOut->OutputString (gST->ConOut, L"Use the driver's Arguments in config.plist instead. Press any key.\r\n");
    k = GetKey ();
    (void)k;
    return EFI_SUCCESS;
  }
  if (gST->ConIn != NULL) gST->ConIn->Reset (gST->ConIn, FALSE);

  mSent = L5pApplyWithRetry (&mFound, 5) > 0;
  SyncPal ();

  while (running) {
    EFI_INPUT_KEY k;
    Draw ();
    GPresent ();
    k = GetKey ();
    mMsg = NULL;

    if (k.ScanCode == SCAN_UP) MoveRow (-1);
    else if (k.ScanCode == SCAN_DOWN || k.UnicodeChar == 9) MoveRow (1);
    else if (k.ScanCode == SCAN_LEFT) Change (-1);
    else if (k.ScanCode == SCAN_RIGHT) Change (1);
    else if (k.ScanCode == SCAN_ESC || k.UnicodeChar == L'q' || k.UnicodeChar == L'Q') {
      BOOLEAN f;
      memcpy (&gCfg, &original, sizeof (gCfg));    /* put the keyboard back how it boots */
      L5pApply (&f);
      running = FALSE;
    } else if (k.UnicodeChar == L't' || k.UnicodeChar == L'T') {
      mTheme = mTheme == THEME_DARK ? THEME_LIGHT : THEME_DARK;
      GTheme (mTheme);
    } else if (k.UnicodeChar == CHAR_CARRIAGE_RETURN) {
      UINT32 c;
      if (mRow == R_COLOUR && UsesColour () && AskHex (&c)) {
        SetTarget (c);
        SyncPal ();
        Preview ();
      }
    } else if (k.UnicodeChar == L's' || k.UnicodeChar == L'S') {
      if (EFI_ERROR (L5pSaveNvram ())) {
        mMsg   = L"Saving to NVRAM failed. Is NVRAM > WriteFlash on in config.plist?";
        mMsgOk = FALSE;
      } else {
        mHasSaved = TRUE;
        mMsg      = L"Saved. These settings are used on every boot.";
        mMsgOk    = TRUE;
        Draw ();
        GPresent ();
        gBS->Stall (1200000);
        running = FALSE;
      }
    } else if (k.UnicodeChar == L'r' || k.UnicodeChar == L'R') {
      if (mHasSaved) {
        if (EFI_ERROR (L5pDeleteNvram ())) {
          mMsg   = L"Could not remove the saved settings.";
          mMsgOk = FALSE;
        } else {
          mHasSaved = FALSE;
          L5pSetDefaults ();           /* back to what the driver uses without them */
          L5pParseOptions (ImageHandle);
          gVerbose = FALSE;
          memcpy (&original, &gCfg, sizeof (original));
          Preview ();
          SyncPal ();
          mRow   = R_EFFECT;
          mMsg   = L"Removed. The driver's config.plist Arguments apply from the next boot.";
          mMsgOk = TRUE;
        }
      }
    }
  }

  GDone ();
  return EFI_SUCCESS;
}
