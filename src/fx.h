/*
 * Animated ("software") effects. The keyboard firmware only knows Static, Breath, Smooth and Wave, so these are
 * played from the host: every frame is one static 4-zone colour report. L5pRgbSetup steps them while it is open;
 * the boot driver (which cannot animate) applies frame 0 as a still picture.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef L5P_FX_H
#define L5P_FX_H

#include "l5p.h"

extern UINT32 gL5pTimeMs;     /* animation clock, set by the caller before each L5pApply */
extern UINT8  gL5pFrame[12];  /* colours of the last frame built for a software effect */

BOOLEAN L5pIsSoft (UINT8 Effect);
void    L5pFxKey (UINT32 Ms, UINTN Zone);          /* a key was pressed over Zone 0..3 (key fade, ripple) */
int    L5pZoneOfKey (UINT16 Code);                 /* zone 0..3 under a Linux input key code (KEY_*), -1 if the key is unknown */
UINTN   L5pZoneOfEfiKey (CHAR16 Char, UINT16 Scan); /* same for a firmware key (US layout); numpad digits look like top-row digits */
BOOLEAN L5pIsAuto (UINT8 Effect);                   /* animated without key presses (everything but key fade and ripple) */
void    L5pFxReset (void);                         /* restart the animation and its random generator */
void    L5pFxFrame (UINT32 Ms, UINT8 Rgb[12]);     /* colours of gCfg.Effect at time Ms (Ms must not go backwards) */

#endif
