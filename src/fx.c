/* Animated effects, see fx.h. Integer maths only, nothing allocated. */
#include "fx.h"

UINT32 gL5pTimeMs;
UINT8  gL5pFrame[12];

static BOOLEAN mInit;
static UINT32  mRng, mLvl[4], mTgt[4], mLastStep, mNextFlash, mFlashAt, mFlashMask, mBeat;
static UINT8   mDisco[12];
static UINT32  mPulse[4], mRipT[4], mRipZ[4], mRipN, mNextDrop;
#define NONE 0xFFFFFFFFu

BOOLEAN L5pIsSoft (UINT8 e) { return e >= FX_RAINBOW && e < FX_COUNT; }

static UINT32 Rnd (void)
{
  mRng ^= mRng << 13;
  mRng ^= mRng >> 17;
  mRng ^= mRng << 5;
  return mRng;
}

BOOLEAN L5pIsAuto (UINT8 e) { return L5pIsSoft (e) && e != FX_KEYFADE && e != FX_RIPPLE; }

void L5pFxReset (void)
{
  UINTN i;
  mInit      = TRUE;
  mRng       = 0x2545F491u;
  mLastStep  = 0;
  mNextFlash = 800;
  mFlashAt   = 0xFFFFFFFFu;
  mFlashMask = 0;
  mBeat      = 0xFFFFFFFFu;
  for (i = 0; i < 4; i++) { mLvl[i] = mTgt[i] = 150 + 25 * (UINT32)i; }
  memset (mDisco, 0, sizeof (mDisco));
  for (i = 0; i < 4; i++) { mPulse[i] = NONE; mRipT[i] = NONE; mRipZ[i] = 0; }
  mRipN = 0;
  mNextDrop = 600;
}

static void Ripple (UINT32 t, UINTN zone)
{
  mRipT[mRipN & 3] = t;
  mRipZ[mRipN & 3] = (UINT32)zone;
  mRipN++;
}


/* ---- where each key sits over the four lighting zones ----
 * Measured from a photo of the LOQ 15 keyboard lit in its four zones: x is the key's centre in photo pixels (2576 wide),
 * row 0 = Esc/F row, 1 = number row, 2 = QWERTY, 3 = ASDF, 4 = ZXCV, 5 = bottom row. The zone edges are not straight
 * vertical lines (the light guides are cut a little differently per row), so each row has its own two edges between
 * zones 1|2 (same for all rows), 2|3 and 3|4. The numeric keypad is wholly zone 4, the arrow keys zone 3. */
static const struct { UINT8 Row; UINT16 Edge23, Edge34; } mRows[6] = {
  { 0, 1430, 1900 }, { 1, 1400, 2030 }, { 2, 1480, 2030 }, { 3, 1500, 2030 }, { 4, 1330, 2030 }, { 5, 1340, 2030 }
};
#define EDGE12 660
static const struct { UINT8 Code; UINT8 Row; UINT16 X; } mKeys[] = {
  /* row 0: Esc, F1..F12, Insert, PrtSc, Delete, Home, End, PgUp, PgDn */
  { 1, 0, 205 }, { 59, 0, 328 }, { 60, 0, 443 }, { 61, 0, 560 }, { 62, 0, 675 }, { 63, 0, 790 }, { 64, 0, 905 },
  { 65, 0, 1020 }, { 66, 0, 1137 }, { 67, 0, 1253 }, { 68, 0, 1370 }, { 87, 0, 1485 }, { 88, 0, 1600 },
  { 110, 0, 1720 }, { 99, 0, 1838 }, { 111, 0, 1962 }, { 102, 0, 2085 }, { 107, 0, 2195 }, { 104, 0, 2303 }, { 109, 0, 2413 },
  /* row 1: ` 1..0 - = Backspace, then NumLock / * - on the keypad */
  { 41, 1, 185 }, { 2, 1, 270 }, { 3, 1, 400 }, { 4, 1, 535 }, { 5, 1, 668 }, { 6, 1, 800 }, { 7, 1, 932 }, { 8, 1, 1065 },
  { 9, 1, 1198 }, { 10, 1, 1332 }, { 11, 1, 1465 }, { 12, 1, 1597 }, { 13, 1, 1730 }, { 14, 1, 1930 },
  { 69, 1, 2090 }, { 98, 1, 2180 }, { 55, 1, 2290 }, { 74, 1, 2405 },
  /* row 2: Tab Q..P [ ] Enter, keypad 7 8 9 + */
  { 15, 2, 165 }, { 16, 2, 330 }, { 17, 2, 465 }, { 18, 2, 590 }, { 19, 2, 727 }, { 20, 2, 860 }, { 21, 2, 995 },
  { 22, 2, 1128 }, { 23, 2, 1255 }, { 24, 2, 1400 }, { 25, 2, 1530 }, { 26, 2, 1665 }, { 27, 2, 1800 }, { 28, 2, 1990 },
  { 71, 2, 2075 }, { 72, 2, 2188 }, { 73, 2, 2300 }, { 78, 2, 2415 },
  /* row 3: CapsLk A..L ; ' # (ISO), keypad 4 5 6 */
  { 58, 3, 170 }, { 30, 3, 355 }, { 31, 3, 490 }, { 32, 3, 625 }, { 33, 3, 757 }, { 34, 3, 895 }, { 35, 3, 1030 },
  { 36, 3, 1165 }, { 37, 3, 1300 }, { 38, 3, 1435 }, { 39, 3, 1570 }, { 40, 3, 1708 }, { 43, 3, 1848 },
  { 75, 3, 2083 }, { 76, 3, 2195 }, { 77, 3, 2310 },
  /* row 4: Shift \ Z..M , . / Shift, keypad 1 2 3 Enter */
  { 42, 4, 140 }, { 86, 4, 270 }, { 44, 4, 413 }, { 45, 4, 550 }, { 46, 4, 687 }, { 47, 4, 823 }, { 48, 4, 958 },
  { 49, 4, 1095 }, { 50, 4, 1235 }, { 51, 4, 1365 }, { 52, 4, 1505 }, { 53, 4, 1640 }, { 54, 4, 1900 },
  { 79, 4, 2085 }, { 80, 4, 2200 }, { 81, 4, 2315 }, { 96, 4, 2450 },
  /* row 5: Ctrl Win Alt Space AltGr Ctrl, arrows, keypad 0 . */
  { 29, 5, 128 }, { 125, 5, 430 }, { 56, 5, 540 }, { 57, 5, 985 }, { 100, 5, 1385 }, { 97, 5, 1515 },
  { 105, 5, 1685 }, { 103, 5, 1832 }, { 108, 5, 1835 }, { 106, 5, 1985 }, { 82, 5, 2170 }, { 83, 5, 2320 }
};

int L5pZoneOfKey (UINT16 code)
{
  UINTN i;
  for (i = 0; i < sizeof mKeys / sizeof mKeys[0]; i++) {
    if (mKeys[i].Code != code) continue;
    if (mKeys[i].X < EDGE12) return 0;
    if (mKeys[i].X < mRows[mKeys[i].Row].Edge23) return 1;
    return mKeys[i].X < mRows[mKeys[i].Row].Edge34 ? 2 : 3;
  }
  return -1;
}

/* firmware key (US layout) -> the Linux key code of the same physical key, then the table above */
UINTN L5pZoneOfEfiKey (CHAR16 c, UINT16 scan)
{
  static const char rowN[] = "1234567890", rowQ[] = "qwertyuiop", rowA[] = "asdfghjkl", rowZ[] = "zxcvbnm";
  static const char shifted[] = "!@#$%^&*()";
  static const struct { char C, S; UINT8 Code; } sym[] = {   /* plain, shifted, key */
    { '-', '_', 12 }, { '=', '+', 13 }, { '[', '{', 26 }, { ']', '}', 27 }, { ';', ':', 39 }, { '\'', '"', 40 },
    { '`', '~', 41 }, { '\\', '|', 43 }, { ',', '<', 51 }, { '.', '>', 52 }, { '/', '?', 53 }
  };
  UINT16 code = 0;
  UINTN i;
  int z;

  if (c == 0x0D) code = 28;
  else if (c == 0x09) code = 15;
  else if (c == 0x08) code = 14;
  else if (c == ' ') code = 57;
  else if (c == 0xA3) code = 4;          /* UK pound sign: shift-3 */
  else if (c == 0xAC) code = 41;         /* UK not sign */
  else if (c > 0 && c < 0x80) {
    char ch = (char)c;
    if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + 32);
    for (i = 0; i < 10; i++) if (ch == rowN[i] || ch == shifted[i]) code = (UINT16)(i == 9 ? 11 : 2 + i);
    for (i = 0; i < 10; i++) if (ch == rowQ[i]) code = (UINT16)(16 + i);
    for (i = 0; i < 9; i++) if (ch == rowA[i]) code = (UINT16)(30 + i);
    for (i = 0; i < 7; i++) if (ch == rowZ[i]) code = (UINT16)(44 + i);
    for (i = 0; i < sizeof sym / sizeof sym[0]; i++) if (ch == sym[i].C || ch == sym[i].S) code = sym[i].Code;
  } else if (scan == SCAN_ESC) code = 1;
  else if (scan >= SCAN_F1 && scan <= SCAN_F1 + 9) code = (UINT16)(59 + scan - SCAN_F1);
  else if (scan == SCAN_F11) code = 87;
  else if (scan == SCAN_F12) code = 88;
  else if (scan == SCAN_HOME) code = 102;
  else if (scan == SCAN_END) code = 107;
  else if (scan == SCAN_INSERT) code = 110;
  else if (scan == SCAN_DELETE) code = 111;
  else if (scan == SCAN_PAGE_UP) code = 104;
  else if (scan == SCAN_PAGE_DOWN) code = 109;
  else if (scan == SCAN_UP) code = 103;
  else if (scan == SCAN_DOWN) code = 108;
  else if (scan == SCAN_LEFT) code = 105;
  else if (scan == SCAN_RIGHT) code = 106;
  z = L5pZoneOfKey (code);
  return z < 0 ? (UINTN)((c ? c : scan) & 3) : (UINTN)z;
}

void L5pFxKey (UINT32 t, UINTN zone)
{
  if (!mInit) L5pFxReset ();
  if (zone > 3) zone = 3;
  mPulse[zone] = t;
  Ripple (t, zone);
}

/* strength 0..255 of the rings in zone z: each ring moves one zone per step and fades with age and distance */
static UINT32 Rings (UINT32 t, UINTN z, UINT32 step)
{
  UINT32 best = 0, i;
  for (i = 0; i < 4; i++) {
    UINT32 d, e, env;
    if (mRipT[i] == NONE) continue;
    d = mRipZ[i] > z ? (UINT32)(mRipZ[i] - z) : (UINT32)(z - mRipZ[i]);
    if (t < mRipT[i] + d * step) continue;
    e = t - mRipT[i] - d * step;
    if (e >= 700) continue;
    env = 255 * (700 - e) / 700 * (5 - d) / 5;
    if (env > best) best = env;
  }
  return best;
}

static void Put (UINT8 *rgb, UINTN z, UINT32 r, UINT32 g, UINT32 b)
{
  rgb[z * 3]     = (UINT8)(r > 255 ? 255 : r);
  rgb[z * 3 + 1] = (UINT8)(g > 255 ? 255 : g);
  rgb[z * 3 + 2] = (UINT8)(b > 255 ? 255 : b);
}

/* hue 0..1535: red, yellow, green, cyan, blue, magenta, back to red */
static void Hue (UINT32 h, UINT8 *o)
{
  UINT32 seg = (h % 1536) / 256, f = h % 256, r, g, b;
  switch (seg) {
    case 0:  r = 255;     g = f;       b = 0;       break;
    case 1:  r = 255 - f; g = 255;     b = 0;       break;
    case 2:  r = 0;       g = 255;     b = f;       break;
    case 3:  r = 0;       g = 255 - f; b = 255;     break;
    case 4:  r = f;       g = 0;       b = 255;     break;
    default: r = 255;     g = 0;       b = 255 - f; break;
  }
  o[0] = (UINT8)r; o[1] = (UINT8)g; o[2] = (UINT8)b;
}

static UINT32 Tri (UINT32 u, UINT32 c, UINT32 w)   /* 0..255 triangle of half-width w around c */
{
  UINT32 d = u > c ? u - c : c - u;
  return d >= w ? 0 : 255 * (w - d) / w;
}

void L5pFxFrame (UINT32 t, UINT8 rgb[12])
{
  UINT32 sp = gCfg.Speed < 1 ? 1 : gCfg.Speed > 4 ? 4 : gCfg.Speed;
  UINTN  z;

  if (!mInit) L5pFxReset ();
  memset (rgb, 0, 12);

  switch (gCfg.Effect) {
    case FX_RAINBOW:                         /* spectrum cycle, zones a quarter turn apart */
      for (z = 0; z < 4; z++) Hue (t * sp / 10 + (UINT32)z * 384, rgb + z * 3);
      break;

    case FX_HEARTBEAT: {                     /* lub-dub in the zone colours */
      UINT32 period = 1400 - 250 * (sp - 1), u = (t % period) * 1000 / period;
      UINT32 a = Tri (u, 120, 100), b = Tri (u, 330, 100) * 7 / 10, lv = a > b ? a : b;
      UINT32 k = 25 + lv * 230 / 255;
      for (z = 0; z < 12; z++) rgb[z] = (UINT8)(gCfg.Rgb[z] * k / 255);
      break;
    }

    case FX_FIRE: {                          /* every zone flickers on its own, red-orange */
      UINT32 step = 140 - 25 * sp;
      UINT32 n = 0;
      while (t - mLastStep >= step && n++ < 8) {
        mLastStep += step;
        for (z = 0; z < 4; z++) {
          if (Rnd () % 3 == 0) mTgt[z] = 70 + Rnd () % 186;
          mLvl[z] = (mLvl[z] + mTgt[z]) / 2;
        }
      }
      if (t - mLastStep >= step) mLastStep = t;   /* far behind (long pause): do not replay it */
      for (z = 0; z < 4; z++) Put (rgb, z, mLvl[z], mLvl[z] * mLvl[z] / 640, 0);
      break;
    }

    case FX_LIGHTNING: {                     /* dim glow in the zone colours, now and then a white flash */
      UINT32 k = 0;
      if (mFlashAt == 0xFFFFFFFFu && t >= mNextFlash) {
        mFlashAt   = t;
        mFlashMask = 1 + Rnd () % 15;
        mNextFlash = t + 300 + (1500 + Rnd () % 4000) / sp;
      }
      if (mFlashAt != 0xFFFFFFFFu) {
        UINT32 e = t - mFlashAt;
        if (e >= 280) mFlashAt = 0xFFFFFFFFu;
        else k = (255 - e * 255 / 280) / (((e / 70) & 1) ? 3 : 1);   /* strobing double strike */
      }
      for (z = 0; z < 4; z++) {
        UINT32 base = 0, c;
        for (c = 0; c < 3; c++) {
          base = gCfg.Rgb[z * 3 + c] * 30 / 100;
          if (mFlashAt != 0xFFFFFFFFu && (mFlashMask >> z & 1)) base += (255 - base) * k / 255;
          rgb[z * 3 + c] = (UINT8)base;
        }
      }
      break;
    }

    case FX_DISCO: {                         /* new random colours on every beat */
      UINT32 beat = t / (1000 / sp);
      if (beat != mBeat) {
        mBeat = beat;
        for (z = 0; z < 4; z++) Hue (Rnd () % 1536, mDisco + z * 3);
      }
      memcpy (rgb, mDisco, 12);
      break;
    }

    case FX_CHRISTMAS: {                     /* red and green swapping places */
      UINT32 period = 4800 / sp, ph = (t % period) * 2000 / period, k = ph < 1000 ? ph : 2000 - ph;
      for (z = 0; z < 4; z++) {
        UINT32 m = (z & 1) ? 1000 - k : k;      /* 0 = red, 1000 = green */
        Put (rgb, z, 255 - m * 255 / 1000, m * 200 / 1000, 0);
      }
      break;
    }

    case FX_KEYFADE: {                       /* dark until a key is pressed; the zone lights up and fades out */
      UINT32 dur = 1800 - 350 * (sp - 1);
      for (z = 0; z < 4; z++) {
        UINT32 env = 0, c;
        if (mPulse[z] != NONE && t - mPulse[z] < dur) env = 255 * (dur - (t - mPulse[z])) / dur;
        env = env * env / 255;
        for (c = 0; c < 3; c++) {
          UINT32 col = gCfg.Rgb[z * 3 + c];
          rgb[z * 3 + c] = (UINT8)(col * env / 255);
        }
      }
      break;
    }

    case FX_RIPPLE:                          /* a key press sends a ring out to the neighbouring zones */
    case FX_RAINDROP: {                      /* the same, from random drops of water, no key needed */
      UINT32 step = 260 - 40 * sp;
      if (gCfg.Effect == FX_RAINDROP && t >= mNextDrop) {
        Ripple (t, Rnd () % 4);
        mNextDrop = t + (1500 + Rnd () % 2500) / sp;
      }
      for (z = 0; z < 4; z++) {
        UINT32 env = Rings (t, z, step), c;
        if (gCfg.Effect == FX_RAINDROP) {
          UINT32 w = env > 200 ? (env - 200) * 255 / 55 : 0;       /* white-hot centre of a fresh drop */
          Put (rgb, z, 0 + w, 10 + env * 130 / 255 + w, 30 + env * 225 / 255);
        } else {
          for (c = 0; c < 3; c++) {
            UINT32 col = gCfg.Rgb[z * 3 + c];
            rgb[z * 3 + c] = (UINT8)(col * env / 255);
          }
        }
      }
      break;
    }

    default:
      break;
  }
  memcpy (gL5pFrame, rgb, 12);
}
