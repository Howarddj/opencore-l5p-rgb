/*
 * Profiles: named keyboard settings stored as small text files on the EFI
 * system partition, in EFI/OC/RgbProfiles/NAME.cfg. A profile uses the same
 * options as the driver arguments (effect, brightness, speed, color, zones).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef L5P_PROFILES_H
#define L5P_PROFILES_H

#include "l5p.h"

#define L5P_PROFILE_MAX 16   /* most profiles listed */

/* Remember the image handle (used to find the EFI partition). Call once. */
void       L5pProfilesInit (EFI_HANDLE ImageHandle);
/* Release the open volume handle. */
void       L5pProfilesDone (void);

/* Text of the current gCfg as a profile file; returns its length. */
UINTN      L5pProfileText (char *Buf, UINTN Size);
/* Apply a profile's text to gCfg. Only effect, brightness, speed, color and zones count. */
void       L5pProfileParse (const char *Text, UINTN Length);

EFI_STATUS L5pProfileSave (const CHAR16 *Name);    /* writes gCfg, replacing any file of that name */
EFI_STATUS L5pProfileLoad (const CHAR16 *Name);    /* applies the file to gCfg */
EFI_STATUS L5pProfileDelete (const CHAR16 *Name);
/* Fill Names[] (each L5P_NAME_MAX + 1 chars) with profile names, sorted; returns how many. */
UINTN      L5pProfileList (CHAR16 Names[][L5P_NAME_MAX + 1], UINTN Max);

#endif
