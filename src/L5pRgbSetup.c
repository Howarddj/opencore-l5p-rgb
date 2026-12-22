/*
 * L5pRgbSetup - graphical setup tool for the OpenCore boot picker (Misc -> Tools). Pick the effect and the colour of
 * each keyboard zone with a live preview on the keys, then save to NVRAM, where L5pRgbDxe picks it up on every boot.
 * Looks can also be kept as named profiles: text files in EFI/OC/RgbProfiles on the EFI partition.
 * Looks like Howarddj/opencore-partmgr: dark or light, rounded panels, DejaVu text, 2x on HiDPI screens.
 *
 * Arguments (all optional, same syntax as the driver; they set the starting values when nothing is saved yet):
 *   theme=dark|light   colour scheme (T switches it while running)
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "profiles.h"
#include "fx.h"
#include "gfx.h"

#define S GS

/* keys a click produces (see GHit); the value rides in UnicodeChar */
#define UI_SET    0xF001   /* row << 8 | value: click a pill */
#define UI_SWATCH 0xF002   /* palette index */
#define UI_ZONE   0xF003   /* 1..4: click a zone preview block */
#define UI_FOCUS  0xF004   /* row: click anywhere else on a row */
#define UI_HEX    0xF005   /* the hex pill: type a colour */

enum { R_EFFECT, R_SOFT, R_REACT, R_BRIGHT, R_SPEED, R_ZONE, R_COLOUR, R_PROFILE, R_COUNT };

static const CHAR16 *mEffects[FX_OFF + 1] = { L"Static", L"Breath", L"Smooth", L"Wave left", L"Wave right", L"Off" };
static const CHAR16 *mSoft[FX_KEYFADE - FX_RAINBOW] = { L"Rainbow", L"Heartbeat", L"Fire", L"Lightning", L"Disco", L"Christmas" };
static const CHAR16 *mReact[FX_COUNT - FX_KEYFADE]  = { L"Key fade", L"Ripple", L"Raindrop" };
static const CHAR16 *mLevels[2]         = { L"Low", L"High" };
static const CHAR16 *mSpeeds[4]         = { L"1", L"2", L"3", L"4" };
static const CHAR16 *mZones[5]          = { L"All", L"Zone 1", L"Zone 2", L"Zone 3", L"Zone 4" };
static const CHAR16 *mTitles[5]         = { L"All zones", L"Zone 1 (left)", L"Zone 2", L"Zone 3", L"Zone 4 (right)" };
static const CHAR16 *mRowLabels[R_COUNT] = { L"Effect", L"Animated", L"Reactive", L"Brightness", L"Speed", L"Zone", L"Colour", L"Profile" };

#define PAL_N 10
static const UINT32 mPalette[PAL_N] = {
  0xFF0000, 0xFF4000, 0xFFB000, 0x00FF00, 0x00FFFF, 0x0000FF, 0x8000FF, 0xFF00A0, 0xFFFFFF, 0x000000,
};

static UINT32        mTheme;
static UINTN         mRow, mZone;      /* focused row; colour target: 0 = all zones, 1..4 */
static INTN          mPal;             /* palette entry matching the target colour, or -1 */
static BOOLEAN       mFound, mSent, mHasSaved;
static CHAR16       mNames[L5P_PROFILE_MAX][L5P_NAME_MAX + 1];
static UINTN        mCount, mFirst;   /* profiles on disk; first one shown in the row */
static INTN         mProf = -1;       /* last profile loaded and not changed since, or -1 */
static INTN         mConfirm = -1;    /* profile waiting for a second D to be deleted */
static CHAR16       mMsgBuf[96];
static const CHAR16 *mMsg;
static BOOLEAN       mMsgOk;

/* --------------------------------------------------------------------- */
/* state                                                                 */
/* --------------------------------------------------------------------- */
static BOOLEAN UsesColour (void)
{
  return gCfg.Effect == FX_STATIC || gCfg.Effect == FX_BREATH || gCfg.Effect == FX_HEARTBEAT || gCfg.Effect == FX_LIGHTNING ||
         gCfg.Effect == FX_KEYFADE || gCfg.Effect == FX_RIPPLE;
}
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

static void Preview (void)
{
  static UINT8 last = 0xFF;
  if (gCfg.Effect != last) { last = gCfg.Effect; gL5pTimeMs = 0; L5pFxReset (); }   /* new effect: start it from the top */
  mSent = L5pApply (&mFound) > 0;
}

static void Refresh (void) { mCount = L5pProfileList (mNames, L5P_PROFILE_MAX); if (mProf >= (INTN)mCount) mProf = -1; }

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
      v = gCfg.Effect > FX_OFF ? (dir > 0 ? 0 : FX_OFF) : gCfg.Effect + dir;
      if (v < 0 || v > FX_OFF) return;
      gCfg.Effect = (UINT8)v;
      break;
    case R_SOFT:
      v = gCfg.Effect < FX_RAINBOW || gCfg.Effect >= FX_KEYFADE ? (dir > 0 ? FX_RAINBOW : FX_KEYFADE - 1) : gCfg.Effect + dir;
      if (v < FX_RAINBOW || v >= FX_KEYFADE) return;
      gCfg.Effect = (UINT8)v;
      break;
    case R_REACT:
      v = gCfg.Effect < FX_KEYFADE ? (dir > 0 ? FX_KEYFADE : FX_COUNT - 1) : gCfg.Effect + dir;
      if (v < FX_KEYFADE || v >= FX_COUNT) return;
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
    case R_PROFILE:
      if (mCount == 0) return;
      v = mProf < 0 ? (dir > 0 ? 0 : (INTN)mCount - 1) : mProf + dir;
      if (v < 0 || v >= (INTN)mCount) return;
      if (EFI_ERROR (L5pProfileLoad (mNames[v]))) return;
      Preview ();
      SyncPal ();
      mProf = v;                   /* stays selected: it is what is on the keys now */
      return;
    default:
      return;
  }
  mProf = -1;                      /* edited by hand, no longer exactly the profile */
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

static void Msg (BOOLEAN ok, const CHAR16 *a, const CHAR16 *b, const CHAR16 *c)
{
  mMsgBuf[0] = 0;
  Append (mMsgBuf, a);
  if (b) Append (mMsgBuf, b);
  if (c) Append (mMsgBuf, c);
  mMsg   = mMsgBuf;
  mMsgOk = ok;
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

static void Button (INTN x, INTN y, INTN w, INTN h, const CHAR16 *label, BOOLEAN on, BOOLEAN primary, INTN icon,
                    UINT16 scan, CHAR16 ch)
{
  UINT32 bg = !on ? GP.panel : primary ? GP.accent : GP.panel2;
  UINT32 fg = !on ? GP.dis : primary ? 0xFFFFFF : GP.text;
  GRound (x, y, w, h, 7 * S, bg);
  GHit (x, y, w, h, scan, ch);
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

static void Pills (INTN x, INTN y, const CHAR16 **items, UINTN n, UINTN sel, BOOLEAN en, UINTN row)
{
  INTN  h = GFR->height + 12 * S;
  UINTN i;
  for (i = 0; i < n; i++) {
    INTN w = GTextW (GFR, items[i]) + 28 * S;
    Pill (x, y, w, h, items[i], i == sel, en);
    if (en) GHit (x, y, w, h, UI_SET, (CHAR16)(row << 8 | i));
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
  BOOLEAN soft = L5pIsSoft (gCfg.Effect);
  BOOLEAN rainbow = gCfg.Effect == FX_SMOOTH || gCfg.Effect == FX_WAVE_LEFT || gCfg.Effect == FX_WAVE_RIGHT;
  CHAR16 t[64], hex[16];
  UINTN  z, r;

  if (cw > 900 * S) cw = 900 * S;
  cx = (GW - cw) / 2;
  panelH = 18 * S + bh + 8 * S + lh + 14 * S + S + 6 * S + R_COUNT * rh + 8 * S;
  total  = hh + 16 * S + sh + 14 * S + panelH + 14 * S + tb + 12 * S + lh + 14 * S + lh + lh + 4 * S;
  y = (GH - total) / 2;
  if (y < m) y = m;

  GClear (GP.bg);
  GHitClear ();

  /* title and header buttons */
  GIcon (cx, y + (hh - GICON) / 2, IC_KBD, GP.accent);
  x = cx + GICON + 8 * S;
  x += GText (x, y + (hh - lh) / 2, GFB, L"Keyboard RGB", GP.text, 0) + 10 * S;
  GText (x, y + (hh - lh) / 2, GFR, L"OpenCore tool", GP.dim, 0);
  {
    INTN wq = BtnW (L"Quit", TRUE), wt = BtnW (L"Theme", TRUE);
    Button (cx + cw - wq, y, wq, hh, L"Quit", TRUE, FALSE, IC_QUIT, SCAN_ESC, 0);
    Button (cx + cw - wq - 8 * S - wt, y, wt, hh, L"Theme", TRUE, FALSE, IC_THEME, 0, L't');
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
    UINT32 c  = soft ? ((UINT32)gL5pFrame[z * 3] << 16 | (UINT32)gL5pFrame[z * 3 + 1] << 8 | gL5pFrame[z * 3 + 2]) : L5pGetZone (z);
    if (UsesColour ()) GHit (bx, y, bw, bh, UI_ZONE, (CHAR16)(z + 1));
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
    if (on) GHit (cx + 6 * S, y, cw - 12 * S, rh, UI_FOCUS, (CHAR16)r);
    GText (cx + 20 * S, y + (rh - lh) / 2, GFR, mRowLabels[r], !on ? GP.dis : foc ? GP.text : GP.dim, 0);
    switch (r) {
      case R_EFFECT: Pills (cx0, py, mEffects, FX_OFF + 1, gCfg.Effect, TRUE, r); break;
      case R_SOFT:   Pills (cx0, py, mSoft, FX_KEYFADE - FX_RAINBOW,
                            gCfg.Effect >= FX_RAINBOW && gCfg.Effect < FX_KEYFADE ? (UINTN)gCfg.Effect - FX_RAINBOW : 99, TRUE, r); break;
      case R_REACT:  Pills (cx0, py, mReact, FX_COUNT - FX_KEYFADE, gCfg.Effect >= FX_KEYFADE ? (UINTN)gCfg.Effect - FX_KEYFADE : 99, TRUE, r); break;
      case R_BRIGHT: Pills (cx0, py, mLevels, 2, (UINTN)gCfg.Brightness - 1, TRUE, r); break;
      case R_SPEED:  Pills (cx0, py, mSpeeds, 4, (UINTN)gCfg.Speed - 1, on, r); break;
      case R_ZONE:   Pills (cx0, py, mZones, 5, mZone, on, r); break;
      case R_COLOUR: {
        INTN sw = 26 * S, sx = cx0, sy = y + (rh - sw) / 2;
        for (i = 0; i < PAL_N; i++, sx += sw + 10 * S) {
          UINT32 c = mPalette[i];
          if (on) GHit (sx, sy, sw, sw, UI_SWATCH, (CHAR16)i);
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
        if (on) GHit (sx, py, GTextW (GFR, hex) + 28 * S, ph, UI_HEX, 0);
        break;
      }
      case R_PROFILE: {
        INTN avail = cw - 20 * S - 120 * S - 24 * S - 30 * S, px = cx0, used;
        UINTN k;
        if (mCount == 0) {
          GText (cx0, y + (rh - lh) / 2, GFR, L"None yet - press P to save this look as a profile", GP.dim, avail + 30 * S);
          break;
        }
        if (mProf >= 0 && (UINTN)mProf < mFirst) mFirst = (UINTN)mProf;
        for (;;) {                                   /* scroll so the selected pill is visible */
          used = 0;
          for (k = mFirst; mProf >= 0 && k <= (UINTN)mProf; k++) used += GTextW (GFR, mNames[k]) + 36 * S;
          if (mProf < 0 || used <= avail || mFirst >= (UINTN)mProf) break;
          mFirst++;
        }
        for (k = mFirst; k < mCount; k++) {
          INTN w = GTextW (GFR, mNames[k]) + 28 * S;
          if (px + w - cx0 > avail) { GText (px, y + (rh - lh) / 2, GFR, L"...", GP.dim, 0); break; }
          Pill (px, py, w, ph, mNames[k], (INTN)k == mProf, TRUE);
          GHit (px, py, w, ph, UI_SET, (CHAR16)(R_PROFILE << 8 | k));
          px += w + 8 * S;
        }
        break;
      }
    }
  }
  y = ptop + panelH + 14 * S;

  /* toolbar */
  {
    INTN wr = BtnW (L"Remove saved", TRUE), ws = BtnW (L"Save for boot", TRUE);
    INTN wp = BtnW (L"Save profile", TRUE), wd = BtnW (L"Delete profile", TRUE);
    INTN bx = cx + cw - ws;
    Button (cx, y, wr, tb, L"Remove saved", mHasSaved, FALSE, IC_REMOVE, 0, L'r');
    Button (bx, y, ws, tb, L"Save for boot", TRUE, TRUE, IC_SAVE, 0, L's');
    bx -= 8 * S + wp;
    Button (bx, y, wp, tb, L"Save profile", TRUE, FALSE, IC_SAVE, 0, L'p');
    bx -= 8 * S + wd;
    Button (bx, y, wd, tb, L"Delete profile", mProf >= 0, FALSE, IC_REMOVE, 0, L'd');
  }
  y += tb + 12 * S;

  if (mMsg) {
    GIcon (cx, y + (lh - GICON) / 2, mMsgOk ? IC_OK : IC_WARN, mMsgOk ? GP.green : GP.red);
    GText (cx + GICON + 8 * S, y, GFR, mMsg, mMsgOk ? GP.green : GP.red, cw - GICON - 8 * S);
  }
  y += lh + 14 * S;
  GText (cx, y, GFR, L"Up/Down select   Left/Right change   Enter type hex   T theme   Esc quit", GP.dim, cw);
  GText (cx, y + lh + 4 * S, GFR, L"S save for boot   R remove saved   P save profile   D delete profile", GP.dim, cw);
  {
    CHAR16 pt[48];
    pt[0] = 0;
    Append (pt, GPointerName () ? L"Pointer: " : L"Pointer: none detected (keyboard only)");
    if (GPointerName ()) Append (pt, GPointerName ());
    GTextR (cx + cw, y + lh + 4 * S, GFR, pt, GP.dim);
  }
}

static EFI_INPUT_KEY GetKey (void) { return GKey (); }
#define FRAME_MS 80
/* which of the four zones a key sits over: see the key table in fx.c (the firmware sends characters, so the numpad
   digits look the same as the number row and count as the number row) */
static UINTN KeyZone (EFI_INPUT_KEY k) { return L5pZoneOfEfiKey (k.UnicodeChar, k.ScanCode); }
static BOOLEAN soft_now (void) { return L5pIsSoft (gCfg.Effect); }

/* Text entry in a card over the dimmed screen: six hex digits (hex) or a profile name. FALSE if cancelled. */
static BOOLEAN AskText (BOOLEAN hex, const CHAR16 *title, const CHAR16 *hint, CHAR16 *buf, UINTN max)
{
  UINTN n = 0, i;

  while (buf[n]) n++;
  for (;;) {
    INTN    lh = GFR->height, cw = 520 * S, pad = 22 * S, fh = lh + 14 * S, bh = lh + 16 * S;
    INTN    ch = pad + GFB->height + 8 * S + lh + 14 * S + fh + 20 * S + bh + pad;
    INTN    x = (GW - cw) / 2, y = (GH - ch) / 2, yy = y + pad, fw = cw - 2 * pad;
    INTN    wo = BtnW (L"OK", FALSE), wc = BtnW (L"Cancel", FALSE), tw;
    BOOLEAN ok = hex ? n == 6 : n > 0, exists = FALSE;
    UINT32  v = 0;
    EFI_INPUT_KEY k;

    if (hex) for (i = 0; ok && i < 6; i++) v = (v << 4) | (UINT32)(buf[i] <= L'9' ? buf[i] - L'0' : (buf[i] | 0x20) - L'a' + 10);
    else for (i = 0; i < mCount; i++) {
      UINTN j = 0;
      while (buf[j] && (buf[j] | 0x20) == (mNames[i][j] | 0x20)) j++;
      if (!buf[j] && !mNames[i][j]) exists = TRUE;
    }

    Draw ();
    GDim ();
    GHitClear ();                                  /* only the dialog is clickable */
    GRound (x + 4 * S, y + 6 * S, cw, ch, 14 * S, GP.shadow);
    GRound (x, y, cw, ch, 14 * S, GP.panel);
    GIcon (x + pad, yy + (GFB->height - GICON) / 2, IC_INFO, GP.accent);
    GText (x + pad + GICON + 10 * S, yy, GFB, title, GP.text, fw - GICON - 10 * S);
    yy += GFB->height + 8 * S;
    GText (x + pad, yy, GFR, exists ? L"A profile with this name exists and will be replaced." : hint,
           exists ? GP.red : GP.dim, fw);
    yy += lh + 14 * S;
    GRound (x + pad, yy, fw, fh, 6 * S, GP.field);
    GFrame (x + pad, yy, fw, fh, S, GP.accent);
    tw = hex ? GText (x + pad + 10 * S, yy + 7 * S, GFR, L"#", GP.dim, 0) : 0;
    tw += GText (x + pad + 10 * S + tw, yy + 7 * S, GFR, buf, GP.text, 0);
    GFill (x + pad + 12 * S + tw, yy + 6 * S, 2 * S, lh + 2 * S, GP.accent);
    if (hex && ok) GRound (x + pad + fw - 8 * S - (fh - 10 * S), yy + 5 * S, fh - 10 * S, fh - 10 * S, 5 * S, v);
    yy += fh + 20 * S;
    {
      INTN bx = x + cw - pad - wo;
      if (ok) GHit (bx, yy, wo, bh, 0, CHAR_CARRIAGE_RETURN);
      GRound (bx, yy, wo, bh, 7 * S, ok ? GP.accent : GP.panel2);
      GTextC (bx + wo / 2, yy + (bh - lh) / 2, GFR, L"OK", ok ? 0xFFFFFF : GP.dis);
      bx -= 10 * S + wc;
      GHit (bx, yy, wc, bh, SCAN_ESC, 0);
      GRound (bx, yy, wc, bh, 7 * S, GP.panel2);
      GTextC (bx + wc / 2, yy + (bh - lh) / 2, GFR, L"Cancel", GP.text);
    }
    GPresent ();

    k = GetKey ();
    if (k.ScanCode == SCAN_ESC) return FALSE;
    if (k.UnicodeChar == CHAR_CARRIAGE_RETURN) { if (ok) return TRUE; continue; }
    if (k.UnicodeChar == CHAR_BACKSPACE) { if (n) buf[--n] = 0; continue; }
    if (n < max && (hex ? ((k.UnicodeChar >= L'0' && k.UnicodeChar <= L'9') || (k.UnicodeChar >= L'a' && k.UnicodeChar <= L'f') ||
                           (k.UnicodeChar >= L'A' && k.UnicodeChar <= L'F'))
                        : L5pProfileNameOk (&k.UnicodeChar, 1))) {
      buf[n++] = k.UnicodeChar;
      buf[n]   = 0;
    }
  }
}

static BOOLEAN AskHex (UINT32 *rgb)
{
  CHAR16 buf[8];
  UINTN  i;
  UINT32 v = 0;
  HexW (Target (), 6, buf);
  if (!AskText (TRUE, mTitles[mZone], L"Six hex digits, for example ff4000.", buf, 6)) return FALSE;
  for (i = 0; i < 6; i++) v = (v << 4) | (UINT32)(buf[i] <= L'9' ? buf[i] - L'0' : (buf[i] | 0x20) - L'a' + 10);
  *rgb = v;
  return TRUE;
}

EFI_STATUS EFIAPI efi_main (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  L5P_CONFIG original;
  BOOLEAN    running = TRUE;

  L5pInit (SystemTable);
  L5pParseOptions (ImageHandle);
  L5pProfilesInit (ImageHandle);
  gVerbose  = FALSE;               /* never let debug text scribble over the screen */
  mHasSaved = !EFI_ERROR (L5pProfileLoad (L"boot"));    /* what "Save for boot" wrote: EFI/OC/RgbProfiles/boot.cfg */
  if (!mHasSaved) mHasSaved = L5pLoadNvram ();          /* older versions kept it in a firmware variable; shown here so S moves it to the file */
  memcpy (&original, &gCfg, sizeof (original));
  mTheme = gCfg.Theme ? gCfg.Theme : THEME_DARK;

  if (!GInit (mTheme)) {
    EFI_INPUT_KEY k;
    gST->ConOut->OutputString (gST->ConOut, L"L5pRgbSetup needs a graphics screen of at least 800x700.\r\n");
    gST->ConOut->OutputString (gST->ConOut, L"Use the driver's Arguments in config.plist instead. Press any key.\r\n");
    k = GetKey ();
    (void)k;
    return EFI_SUCCESS;
  }
  if (gST->ConIn != NULL) gST->ConIn->Reset (gST->ConIn, FALSE);

  mSent = L5pApplyWithRetry (&mFound, 5) > 0;
  SyncPal ();
  Refresh ();

  while (running) {
    EFI_INPUT_KEY k;
    Draw ();
    GPresent ();
    k = soft_now () ? GKeyWait (FRAME_MS) : GetKey ();
    if (k.ScanCode == 0xF0FE) {                            /* animation tick */
      gL5pTimeMs += FRAME_MS;
      Preview ();
      continue;
    }
    if (k.ScanCode == 0xF0FF) continue;
    if (k.ScanCode < UI_SET && (k.UnicodeChar || k.ScanCode)) {         /* a real key: reactive effects flash its zone */
      L5pFxKey (gL5pTimeMs, KeyZone (k));
      if (gCfg.Effect >= FX_KEYFADE) Preview ();
    }                     /* pointer seen for the first time: redraw only */
    mMsg = NULL;
    if (k.ScanCode >= UI_SET && k.ScanCode <= UI_HEX) {      /* a click on the screen */
      UINT16 code = k.ScanCode;
      UINTN  val  = k.UnicodeChar;
      mConfirm = -1;
      k.ScanCode = 0; k.UnicodeChar = 0;
      if (code == UI_FOCUS) {
        mRow = val;
      } else if (code == UI_SET) {
        UINTN r = val >> 8, v = val & 255;
        mRow = r;
        if (r == R_EFFECT || r == R_SOFT || r == R_REACT) {
          gCfg.Effect = (UINT8)(r == R_REACT ? FX_KEYFADE + v : r == R_SOFT ? FX_RAINBOW + v : v);
          mProf = -1; Preview ();
        }
        else if (r == R_BRIGHT) Change ((int)v + 1 - (int)gCfg.Brightness);
        else if (r == R_SPEED)  Change ((int)v + 1 - (int)gCfg.Speed);
        else if (r == R_ZONE)   Change ((int)v - (int)mZone);
        else if (r == R_PROFILE && v < mCount && !EFI_ERROR (L5pProfileLoad (mNames[v]))) {
          Preview (); SyncPal (); mProf = (INTN)v;
        }
      } else if (code == UI_SWATCH) {
        mRow = R_COLOUR; mPal = (INTN)val; SetTarget (mPalette[val]); mProf = -1; Preview ();
      } else if (code == UI_ZONE) {
        mRow = R_ZONE; mZone = mZone == val ? 0 : val; SyncPal ();      /* a second click goes back to all zones */
      } else if (code == UI_HEX) {
        mRow = R_COLOUR; k.UnicodeChar = CHAR_CARRIAGE_RETURN;
      }
    }
    if (k.UnicodeChar != L'd' && k.UnicodeChar != L'D') mConfirm = -1;

    if (k.ScanCode == SCAN_UP) MoveRow (-1);
    else if (k.ScanCode == SCAN_DOWN || k.UnicodeChar == 9) MoveRow (1);
    else if (k.ScanCode == SCAN_LEFT) Change (-1);
    else if (k.ScanCode == SCAN_RIGHT) Change (1);
    else if (k.ScanCode == SCAN_ESC || k.UnicodeChar == L'q' || k.UnicodeChar == L'Q') {
      BOOLEAN f;
      memcpy (&gCfg, &original, sizeof (gCfg));    /* put the keyboard back how it boots */
      gL5pTimeMs = 0; L5pFxReset ();               /* an animated effect boots as its first frame */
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
      if (EFI_ERROR (L5pProfileSave (L"boot"))) {
        mMsg   = L"Could not write EFI/OC/RgbProfiles/boot.cfg. Is the EFI partition writable?";
        mMsgOk = FALSE;
      } else {
        L5pDeleteNvram ();                 /* older versions' firmware variable: not used any more, so clear it */
        mHasSaved = TRUE;
        mMsg      = L"Saved. These settings are used on every boot.";
        mMsgOk    = TRUE;
        Draw ();
        GPresent ();
        gBS->Stall (1200000);
        running = FALSE;
      }
    } else if (k.UnicodeChar == L'p' || k.UnicodeChar == L'P') {
      CHAR16 name[L5P_NAME_MAX + 1];
      name[0] = 0;
      if (mProf >= 0) { UINTN i; for (i = 0; mNames[mProf][i]; i++) { name[i] = mNames[mProf][i]; name[i + 1] = 0; } }
      if (AskText (FALSE, L"Save profile", L"Letters, digits, - and _ (up to 24). Saved in EFI/OC/RgbProfiles.", name, L5P_NAME_MAX)) {
        if (EFI_ERROR (L5pProfileSave (name))) {
          Msg (FALSE, L"Could not write EFI/OC/RgbProfiles. Is the EFI partition writable?", NULL, NULL);
        } else {
          UINTN i;
          Refresh ();
          mProf = -1;
          for (i = 0; i < mCount; i++) {
            UINTN j = 0;
            while (name[j] && (name[j] | 0x20) == (mNames[i][j] | 0x20)) j++;
            if (!name[j] && !mNames[i][j]) mProf = (INTN)i;
          }
          Msg (TRUE, L"Saved profile ", name, L".");
        }
      }
    } else if (k.UnicodeChar == L'd' || k.UnicodeChar == L'D') {
      if (mProf >= 0) {
        if (mConfirm != mProf) {
          mConfirm = mProf;
          Msg (FALSE, L"Press D again to delete profile ", mNames[mProf], NULL);
        } else {
          CHAR16 gone[L5P_NAME_MAX + 1];
          UINTN  i;
          for (i = 0; mNames[mProf][i]; i++) { gone[i] = mNames[mProf][i]; gone[i + 1] = 0; }
          mConfirm = -1;
          if (EFI_ERROR (L5pProfileDelete (gone))) {
            Msg (FALSE, L"Could not delete the profile.", NULL, NULL);
          } else {
            mProf = -1;
            Refresh ();
            Msg (TRUE, L"Deleted profile ", gone, L".");
          }
        }
      }
    } else if (k.UnicodeChar == L'r' || k.UnicodeChar == L'R') {
      if (mHasSaved) {
        EFI_STATUS gone = L5pProfileDelete (L"boot");
        if (EFI_ERROR (L5pDeleteNvram ()) && EFI_ERROR (gone)) {
          mMsg   = L"Could not remove the saved settings.";
          mMsgOk = FALSE;
        } else {
          mHasSaved = FALSE;
          Refresh ();
          L5pSetDefaults ();           /* back to what the driver uses without them */
          L5pParseOptions (ImageHandle);
          gVerbose = FALSE;
          memcpy (&original, &gCfg, sizeof (original));
          Preview ();
          SyncPal ();
          mRow   = R_EFFECT;
          mProf  = -1;
          mMsg   = L"Removed. The driver's config.plist Arguments apply from the next boot.";
          mMsgOk = TRUE;
        }
      }
    }
  }

  GDone ();
  L5pProfilesDone ();
  return EFI_SUCCESS;
}
