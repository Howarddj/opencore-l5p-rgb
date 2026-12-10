/*
 * Software renderer for the setup tool (see gfx.h). Primitives follow Howarddj/opencore-partmgr's gui.c.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#define ICON_DATA
#include "l5p.h"
#include "gfx.h"
#include "font.h"

INTN        GW, GH, GS = 1;
const FONT *GFR, *GFB;
PAL         GP;

static EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;
static UINT32 *Fb;                 /* back buffer, 0x00RRGGBB */
static BOOLEAN GradOn;
static INTN    GradX0, GradW = 1;

static EFI_SIMPLE_POINTER_PROTOCOL   *Sp;
static EFI_ABSOLUTE_POINTER_PROTOCOL *Ap;
static INTN    Mx = -1, My = -1;     /* cursor position, -1 while there is no pointer */
static BOOLEAN Btn;
static BOOLEAN Reported;
static UINT8   Seen;                 /* 0 = no pointer input yet, 1 = relative (mouse, trackpad), 2 = absolute (touch) */

#define MAX_HITS 96
typedef struct { INTN x, y, w, h; UINT16 scan; CHAR16 ch; } HIT;
static HIT   Hits[MAX_HITS];
static UINTN NHits;

static const PAL Dark  = { 0x1C1C1E, 0x2C2C2E, 0x3A3A3C, 0x48484A, 0xF2F2F7, 0x98989D, 0x5C5C60, 0x0A84FF, 0x15406E, 0xFF453A, 0x32D74B, 0x0A0A0B, 0x111113 };
static const PAL Light = { 0xF2F2F7, 0xFFFFFF, 0xE5E5EA, 0xD1D1D6, 0x1C1C1E, 0x6E6E73, 0xB0B0B5, 0x007AFF, 0xD3E5FF, 0xD70015, 0x248A3D, 0xB8B8BF, 0xF7F7F9 };

void GTheme (UINT32 theme) { GP = theme == THEME_LIGHT ? Light : Dark; }

BOOLEAN GInit (UINT32 theme)
{
  EFI_GUID gg = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
  VOID    *mem = NULL;

  GTheme (theme);
  if (EFI_ERROR (gBS->HandleProtocol (gST->ConsoleOutHandle, &gg, (VOID **)&Gop)) &&
      EFI_ERROR (gBS->LocateProtocol (&gg, NULL, (VOID **)&Gop))) return FALSE;
  if (Gop == NULL || Gop->Mode == NULL || Gop->Mode->Info == NULL) return FALSE;

  GW = Gop->Mode->Info->HorizontalResolution;
  GH = Gop->Mode->Info->VerticalResolution;
  if (GW < 800 || GH < 660) return FALSE;

  GS  = (GW >= 1900 && GH >= 1150) ? 2 : 1;
  GFR = GS == 2 ? &Reg30 : &Reg15;
  GFB = GS == 2 ? &Bold30 : &Bold15;

  if (EFI_ERROR (gBS->AllocatePool (EfiBootServicesData, (UINTN)(GW * GH * 4), &mem)) || mem == NULL) return FALSE;
  Fb = mem;

  {
    EFI_GUID ag = EFI_ABSOLUTE_POINTER_PROTOCOL_GUID, sg = EFI_SIMPLE_POINTER_PROTOCOL_GUID;
    if (EFI_ERROR (gBS->HandleProtocol (gST->ConsoleInHandle, &ag, (VOID **)&Ap))) { Ap = NULL; gBS->LocateProtocol (&ag, NULL, (VOID **)&Ap); }
    if (EFI_ERROR (gBS->HandleProtocol (gST->ConsoleInHandle, &sg, (VOID **)&Sp))) { Sp = NULL; gBS->LocateProtocol (&sg, NULL, (VOID **)&Sp); }
    if (Ap != NULL && (Ap->Mode == NULL || Ap->Mode->AbsoluteMaxX <= Ap->Mode->AbsoluteMinX || Ap->Mode->AbsoluteMaxY <= Ap->Mode->AbsoluteMinY)) Ap = NULL;
    if (Sp != NULL && Sp->Mode == NULL) Sp = NULL;
    if (Ap != NULL) Ap->Reset (Ap, FALSE);
    if (Sp != NULL) Sp->Reset (Sp, FALSE);
    if (Ap != NULL || Sp != NULL) { Mx = GW / 2; My = GH / 2; }
  }
  gST->ConOut->EnableCursor (gST->ConOut, FALSE);
  return TRUE;
}

/* ---- cursor ---- */
static const char *const Arrow[19] = {
  "X           ", "XX          ", "X.X         ", "X..X        ", "X...X       ", "X....X      ", "X.....X     ",
  "X......X    ", "X.......X   ", "X........X  ", "X.........X ", "X......XXXXX", "X...X..X    ", "X..XX..X    ",
  "X.X  X..X   ", "XX   X..X   ", "X     X..X  ", "      X..X  ", "       XX   " };

static void Blit (INTN x, INTN y, INTN w, INTN h)
{
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > GW) w = GW - x;
  if (y + h > GH) h = GH - y;
  if (w > 0 && h > 0) Gop->Blt (Gop, Fb, EfiBltBufferToVideo, (UINTN)x, (UINTN)y, (UINTN)x, (UINTN)y, (UINTN)w, (UINTN)h, (UINTN)GW * 4);
}

static void CursorDraw (BOOLEAN on)
{
  INTN   w = 12 * GS, h = 19 * GS, i, j, bw, bh;
  UINT32 buf[24 * 38];

  if (Mx < 0 || !Seen) return;                  /* no arrow until a pointer has really sent something */
  if (!on) { Blit (Mx, My, w, h); return; }
  for (j = 0; j < h; j++) for (i = 0; i < w; i++) {
    INTN   x = Mx + i, y = My + j;
    char   c = Arrow[j / GS][i / GS];
    UINT32 under = (x < GW && y < GH) ? Fb[y * GW + x] : 0;
    buf[j * w + i] = c == 'X' ? 0x000000 : c == '.' ? 0xFFFFFF : under;
  }
  bw = Mx + w > GW ? GW - Mx : w;
  bh = My + h > GH ? GH - My : h;
  if (bw > 0 && bh > 0) Gop->Blt (Gop, buf, EfiBltBufferToVideo, 0, 0, (UINTN)Mx, (UINTN)My, (UINTN)bw, (UINTN)bh, (UINTN)w * 4);
}

void GPresent (void)
{
  Gop->Blt (Gop, Fb, EfiBltBufferToVideo, 0, 0, 0, 0, (UINTN)GW, (UINTN)GH, (UINTN)GW * 4);
  CursorDraw (TRUE);
}

/* The firmware's console splitter offers both pointer protocols even with nothing attached, so only input
 * that has really arrived counts as a pointer. */
const CHAR16 *GPointerName (void)
{
  if (Seen == 1) return L"mouse/trackpad";
  if (Seen == 2) return L"touch";
  return NULL;
}

void GHitClear (void) { NHits = 0; }

void GHit (INTN x, INTN y, INTN w, INTN h, UINT16 scan, CHAR16 ch)
{
  if (NHits >= MAX_HITS) return;
  Hits[NHits].x = x; Hits[NHits].y = y; Hits[NHits].w = w; Hits[NHits].h = h;
  Hits[NHits].scan = scan; Hits[NHits].ch = ch;
  NHits++;
}

/* Read the pointer; returns TRUE with a synthetic key when a click lands on a registered region. */
static BOOLEAN PollPointer (EFI_INPUT_KEY *k)
{
  BOOLEAN click, moved = FALSE, b = Btn;
  INTN    ox = Mx, oy = My;
  UINTN   i;

  if (Ap != NULL) {
    EFI_ABSOLUTE_POINTER_STATE st;
    if (!EFI_ERROR (Ap->GetState (Ap, &st))) {
      EFI_ABSOLUTE_POINTER_MODE *m = Ap->Mode;
      INTN nx = (INTN)((st.CurrentX - m->AbsoluteMinX) * (UINT64)(GW - 1) / (m->AbsoluteMaxX - m->AbsoluteMinX));
      INTN ny = (INTN)((st.CurrentY - m->AbsoluteMinY) * (UINT64)(GH - 1) / (m->AbsoluteMaxY - m->AbsoluteMinY));
      if (nx != Mx || ny != My) { Mx = nx; My = ny; moved = TRUE; Seen = Seen ? Seen : 2; }
      b = (st.ActiveButtons & 1) != 0;
      if (b) Seen = Seen ? Seen : 2;
    }
  }
  if (Sp != NULL) {
    EFI_SIMPLE_POINTER_STATE st;
    if (!EFI_ERROR (Sp->GetState (Sp, &st))) {
      INT64 rx = Sp->Mode->ResolutionX ? (INT64)Sp->Mode->ResolutionX : 8;
      INT64 ry = Sp->Mode->ResolutionY ? (INT64)Sp->Mode->ResolutionY : 8;
      INTN  dx = (INTN)(st.RelativeMovementX * 6 * GS / rx), dy = (INTN)(st.RelativeMovementY * 6 * GS / ry);
      if (!dx && st.RelativeMovementX) dx = st.RelativeMovementX > 0 ? 1 : -1;
      if (!dy && st.RelativeMovementY) dy = st.RelativeMovementY > 0 ? 1 : -1;
      if (dx || dy) {
        Mx += dx; My += dy; moved = TRUE; Seen = Seen ? Seen : 1;
        if (Mx < 0) Mx = 0;
        if (My < 0) My = 0;
        if (Mx >= GW) Mx = GW - 1;
        if (My >= GH) My = GH - 1;
      }
      b = st.LeftButton;
      if (b) Seen = Seen ? Seen : 1;
    }
  }
  click = b && !Btn;
  Btn   = b;
  if (moved && !Reported && !click) { Reported = TRUE; k->ScanCode = 0xF0FF; k->UnicodeChar = 0; return TRUE; }   /* redraw once */
  if (moved) {
    INTN cx = Mx, cy = My;
    Mx = ox; My = oy; CursorDraw (FALSE);
    Mx = cx; My = cy; CursorDraw (TRUE);
  }
  if (!click) return FALSE;
  for (i = NHits; i-- > 0;) {
    if (Mx >= Hits[i].x && Mx < Hits[i].x + Hits[i].w && My >= Hits[i].y && My < Hits[i].y + Hits[i].h) {
      k->ScanCode = Hits[i].scan;
      k->UnicodeChar = Hits[i].ch;
      return TRUE;
    }
  }
  return FALSE;
}

EFI_INPUT_KEY GKeyWait (UINTN ms)
{
  EFI_EVENT     ev[4];
  UINTN         n = 0, idx, i;
  EFI_INPUT_KEY k;

  ev[n++] = gST->ConIn->WaitForKey;
  if (Mx >= 0) {
    if (Sp != NULL) ev[n++] = Sp->WaitForInput;
    if (Ap != NULL) ev[n++] = Ap->WaitForInput;
  }
  for (;;) {
    if (n > 1 || ms) {                 /* some pointer drivers never signal: poll as well; also the animation tick */
      EFI_EVENT tm = NULL, all[4];
      gBS->CreateEvent (EVT_TIMER, 0, NULL, NULL, &tm);
      gBS->SetTimer (tm, TimerRelative, (UINT64)(ms ? ms : 300) * 10000);
      for (i = 0; i < n; i++) all[i] = ev[i];
      all[n] = tm;
      gBS->WaitForEvent (n + 1, all, &idx);
      gBS->CloseEvent (tm);
    } else {
      gBS->WaitForEvent (1, ev, &idx);
    }
    if (!EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &k))) return k;
    k.ScanCode = 0; k.UnicodeChar = 0;
    if (n > 1 && PollPointer (&k)) return k;
    if (ms && idx == n) { k.ScanCode = 0xF0FE; return k; }          /* the tick */
  }
}

EFI_INPUT_KEY GKey (void) { return GKeyWait (0); }

void GDone (void)
{
  if (Fb == NULL) return;
  GClear (0);
  GPresent ();
  gBS->FreePool (Fb);
  Fb = NULL;
  gST->ConOut->EnableCursor (gST->ConOut, TRUE);
}

void GClear (UINT32 c) { INTN i; for (i = 0; i < GW * GH; i++) Fb[i] = c; }

void GDim (void)
{
  INTN i;
  for (i = 0; i < GW * GH; i++) {
    UINT32 c = Fb[i];
    Fb[i] = (((c >> 16) & 255) * 140 / 255 << 16) | (((c >> 8) & 255) * 140 / 255 << 8) | ((c & 255) * 140 / 255);
  }
}

UINT32 GMix (UINT32 a, UINT32 b, UINT32 t)
{
  UINT32 r  = (((a >> 16) & 255) * t + ((b >> 16) & 255) * (255 - t)) / 255;
  UINT32 g  = (((a >> 8) & 255) * t + ((b >> 8) & 255) * (255 - t)) / 255;
  UINT32 bl = ((a & 255) * t + (b & 255) * (255 - t)) / 255;
  return (r << 16) | (g << 8) | bl;
}

/* ---- rainbow: hue 0..1279 runs red -> yellow -> green -> cyan -> blue -> magenta ---- */
void GGradient (INTN x0, INTN w) { GradOn = TRUE; GradX0 = x0; GradW = w > 0 ? w : 1; }
void GGradientOff (void) { GradOn = FALSE; }

static UINT32 Hue (UINT32 h)
{
  UINT32 seg = h / 256, f = h % 256, r, g, b;
  switch (seg) {
    case 0:  r = 255; g = f;       b = 0;       break;
    case 1:  r = 255 - f; g = 255; b = 0;       break;
    case 2:  r = 0;   g = 255;     b = f;       break;
    case 3:  r = 0;   g = 255 - f; b = 255;     break;
    default: r = f;   g = 0;       b = 255;     break;
  }
  return (r << 16) | (g << 8) | b;
}

static UINT32 Col (INTN x, UINT32 c)
{
  INTN t;
  if (!GradOn) return c;
  t = x - GradX0;
  if (t < 0) t = 0;
  if (t >= GradW) t = GradW - 1;
  return Hue ((UINT32)(t * 1279 / GradW));
}

/* ---- shapes ---- */
void GFill (INTN x, INTN y, INTN w, INTN h, UINT32 c)
{
  INTN i, j;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > GW) w = GW - x;
  if (y + h > GH) h = GH - y;
  if (w <= 0 || h <= 0) return;
  for (j = 0; j < h; j++) {
    UINT32 *p = Fb + (y + j) * GW + x;
    for (i = 0; i < w; i++) p[i] = Col (x + i, c);
  }
}

static void Blend (INTN x, INTN y, UINT32 c, UINT32 t)
{
  if (x >= 0 && y >= 0 && x < GW && y < GH) Fb[y * GW + x] = GMix (c, Fb[y * GW + x], t);
}

void GRound (INTN x, INTN y, INTN w, INTN h, INTN r, UINT32 c)
{
  INTN i, j, si, sj;
  if (r * 2 > h) r = h / 2;
  if (r * 2 > w) r = w / 2;
  GFill (x + r, y, w - 2 * r, h, c);
  GFill (x, y + r, r, h - 2 * r, c);
  GFill (x + w - r, y + r, r, h - 2 * r, c);
  for (j = 0; j < r; j++) for (i = 0; i < r; i++) {
    UINT32 in = 0, t;   /* coverage of this pixel by a quarter circle, 4x4 supersampled */
    for (sj = 0; sj < 4; sj++) for (si = 0; si < 4; si++) {
      INTN dx = (r - i) * 8 - si * 2 - 1, dy = (r - j) * 8 - sj * 2 - 1;
      if (dx * dx + dy * dy <= r * r * 64) in++;
    }
    if (!in) continue;
    t = in * 255 / 16;
    Blend (x + i, y + j, Col (x + i, c), t);
    Blend (x + w - 1 - i, y + j, Col (x + w - 1 - i, c), t);
    Blend (x + i, y + h - 1 - j, Col (x + i, c), t);
    Blend (x + w - 1 - i, y + h - 1 - j, Col (x + w - 1 - i, c), t);
  }
}

void GFrame (INTN x, INTN y, INTN w, INTN h, INTN t, UINT32 c)
{
  GFill (x, y, w, t, c); GFill (x, y + h - t, w, t, c); GFill (x, y, t, h, c); GFill (x + w - t, y, t, h, c);
}

/* ---- text and icons ---- */
static const GLYPH *Glyph (const FONT *f, CHAR16 ch) { return &f->g[(ch >= 32 && ch < 127 ? ch : '?') - 32]; }

INTN GTextW (const FONT *f, const CHAR16 *s)
{
  INTN w = 0;
  for (; *s; s++) w += Glyph (f, *s)->adv;
  return w;
}

INTN GText (INTN x, INTN y, const FONT *f, const CHAR16 *s, UINT32 c, INTN maxw)
{
  INTN x0 = x, dots = (maxw > 0 && GTextW (f, s) > maxw) ? GTextW (f, L"...") : 0;
  for (; *s; s++) {
    const GLYPH         *g = Glyph (f, *s);
    const unsigned char *b = f->bits + g->off;
    INTN                 i, j;
    if (dots && x - x0 + g->adv > maxw - dots) { GText (x, y, f, L"...", c, 0); return x - x0 + dots; }
    for (j = 0; j < g->h; j++) for (i = 0; i < g->w; i++) {
      UINTN  k = (UINTN)(j * g->w + i);
      UINT32 a = (b[k >> 1] >> ((k & 1) * 4)) & 15;
      if (a) Blend (x + g->x + i, y + g->y + j, c, a * 17);
    }
    x += g->adv;
  }
  return x - x0;
}

void GTextC (INTN cx, INTN y, const FONT *f, const CHAR16 *s, UINT32 c) { GText (cx - GTextW (f, s) / 2, y, f, s, c, 0); }
void GTextR (INTN right, INTN y, const FONT *f, const CHAR16 *s, UINT32 c) { GText (right - GTextW (f, s), y, f, s, c, 0); }

void GIcon (INTN x, INTN y, UINTN id, UINT32 c)
{
  const ICONIMG *im = &(GS == 2 ? Icons36 : Icons18)[id];
  INTN           i, j;
  for (j = 0; j < im->n; j++) for (i = 0; i < im->n; i++) {
    UINTN  k = (UINTN)(j * im->n + i);
    UINT32 a = (im->bits[k >> 1] >> ((k & 1) * 4)) & 15;
    if (a) Blend (x + i, y + j, c, a * 17);
  }
}
