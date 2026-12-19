/*
 * Shared code for L5pRgbDxe (boot driver) and L5pRgbSetup (picker tool).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef L5P_H
#define L5P_H

#include "efi.h"

#define ITE_VID 0x048D

enum { FX_STATIC, FX_BREATH, FX_SMOOTH, FX_WAVE_LEFT, FX_WAVE_RIGHT, FX_OFF,
       /* animated, played by the host, see fx.h */
       FX_RAINBOW, FX_HEARTBEAT, FX_FIRE, FX_LIGHTNING, FX_DISCO, FX_CHRISTMAS,
       /* reactive: also animated, and flashed by key presses in the setup tool */
       FX_KEYFADE, FX_RIPPLE, FX_RAINDROP, FX_COUNT };

#define L5P_NAME_MAX 24   /* longest profile name, in characters */

typedef struct {
  UINT8   Effect;
  UINT8   Speed;       /* 1..4 */
  UINT8   Brightness;  /* 1..2 */
  UINT8   Rgb[12];     /* 4 zones x R,G,B, left -> right */
  UINT16  Vid;
  UINT16  ExtraPid;
  UINT32  Retries;
  BOOLEAN UseNvram;
  BOOLEAN Animate;     /* driver: keep an animated effect running until the OS takes over (default on) */
  UINT8   Theme;       /* setup tool only: 0 = default (dark), 1 = dark, 2 = light */
  CHAR16  Profile[L5P_NAME_MAX + 1]; /* profile=NAME: file to load from EFI/OC/RgbProfiles, "" if none */
} L5P_CONFIG;

/* What is stored in NVRAM (variable L5pRgbConfig). */
#define L5P_NVRAM_MAGIC   0x42475235u /* "5RGB" */
#define L5P_NVRAM_VERSION 1
#pragma pack(push, 1)
typedef struct {
  UINT32 Magic;
  UINT8  Version;
  UINT8  Effect;
  UINT8  Speed;
  UINT8  Brightness;
  UINT8  Rgb[12];
} L5P_SAVED;
#pragma pack(pop)

extern EFI_SYSTEM_TABLE  *gST;
extern EFI_BOOT_SERVICES *gBS;
extern BOOLEAN            gVerbose;
extern UINT32             gL5pTimeoutMs;
extern L5P_CONFIG         gCfg;

void        L5pInit (EFI_SYSTEM_TABLE *SystemTable);
void        L5pSetDefaults (void);
void        L5pParseToken (const CHAR16 *Token, UINTN Length);
void        L5pParseOptions (EFI_HANDLE ImageHandle);
void        L5pSetZone (UINTN Zone, UINT32 Rgb);
UINT32      L5pGetZone (UINTN Zone);
const char *L5pEffectName (UINT8 Effect);
void        L5pBuildPayload (UINT8 Payload[33]);
BOOLEAN     L5pIsKnownPid (UINT16 Pid);   /* ITE controller product IDs this project knows (plus pid=) */
BOOLEAN     L5pProfileNameOk (const CHAR16 *Name, UINTN Length); /* 1..24 of A-Z a-z 0-9 _ - */
void        L5pPrintSummary (void);      /* verbose only: effect, brightness, speed, zones */

/* Send the current gCfg to every matching keyboard.
 * Returns how many interfaces accepted it; *Found says if any matched. */
UINTN       L5pApply (BOOLEAN *Found);
/* L5pApply, connecting controllers and retrying if not found. */
UINTN       L5pApplyWithRetry (BOOLEAN *Found, UINT32 Retries);
/* Last matching keyboard's product ID (0 if none seen). */
extern UINT16 gL5pLastPid;

BOOLEAN     L5pLoadNvram (void);     /* overwrite effect/speed/brightness/rgb if saved */
EFI_STATUS  L5pSaveNvram (void);
EFI_STATUS  L5pDeleteNvram (void);
BOOLEAN     L5pNvramExists (void);

void        Print (const char *s);       /* only when gVerbose */
void        PrintHex (UINT64 v, int digits);

#ifdef L5P_HOST
#include <string.h>
#else
void *memset (void *d, int c, UINTN n);
void *memcpy (void *d, const void *s, UINTN n);
#endif

#endif
