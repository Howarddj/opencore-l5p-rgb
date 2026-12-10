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
          UINT32 col = gCfg.Rgb[z * 3 + c], idle = col * 8 / 100;
          rgb[z * 3 + c] = (UINT8)(idle + (col - idle) * env / 255);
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
            UINT32 col = gCfg.Rgb[z * 3 + c], idle = col * 8 / 100;
            rgb[z * 3 + c] = (UINT8)(idle + (col - idle) * env / 255);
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
