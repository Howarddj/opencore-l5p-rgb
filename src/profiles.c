/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "profiles.h"

static EFI_GUID gFsGuid     = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
static EFI_GUID gLoadedGuid = EFI_LOADED_IMAGE_PROTOCOL_GUID;

static EFI_HANDLE         mImage;
static EFI_FILE_PROTOCOL *mRoot;

#define DIR_PATH L"EFI\\OC\\RgbProfiles"

void L5pProfilesInit (EFI_HANDLE image) { mImage = image; }

void L5pProfilesDone (void)
{
  if (mRoot != NULL) { mRoot->Close (mRoot); mRoot = NULL; }
}

/* --------------------------------------------------------------------- */
/* text form                                                             */
/* --------------------------------------------------------------------- */
static char *PutStr (char *d, const char *s) { while (*s) *d++ = *s++; return d; }

UINTN L5pProfileText (char *buf, UINTN size)
{
  char  tmp[160], *d = tmp;
  UINTN z, len;

  d = PutStr (d, "# L5pRgb profile\neffect=");
  d = PutStr (d, L5pEffectName (gCfg.Effect));
  d = PutStr (d, "\nbrightness="); *d++ = (char)('0' + gCfg.Brightness);
  d = PutStr (d, "\nspeed=");      *d++ = (char)('0' + gCfg.Speed);
  d = PutStr (d, "\nzones=");
  for (z = 0; z < 4; z++) {
    UINT32 v = L5pGetZone (z);
    int    k;
    if (z) *d++ = ',';
    for (k = 5; k >= 0; k--) *d++ = "0123456789abcdef"[(v >> (k * 4)) & 0xF];
  }
  *d++ = '\n';
  len = (UINTN)(d - tmp);
  if (len > size) len = size;
  memcpy (buf, tmp, len);
  return len;
}

static BOOLEAN KeyOk (const CHAR16 *t, UINTN n)
{
  static const char *const keys[] = { "effect", "color", "colour", "zones", "brightness", "speed" };
  UINTN k, i;
  for (k = 0; k < sizeof (keys) / sizeof (keys[0]); k++) {
    for (i = 0; i < n && keys[k][i] && t[i] == (CHAR16)keys[k][i]; i++);
    if (i == n && keys[k][i] == 0) return TRUE;
  }
  return FALSE;
}

void L5pProfileParse (const char *text, UINTN len)
{
  CHAR16 tok[64];
  UINTN  i = 0, n, eq;

  while (i < len) {
    char c = text[i];
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { i++; continue; }
    if (c == '#') { while (i < len && text[i] != '\n') i++; continue; }
    n = 0;
    while (i < len && text[i] != ' ' && text[i] != '\t' && text[i] != '\r' && text[i] != '\n') {
      if (n < 63) tok[n] = (CHAR16)(UINT8)text[i];
      n++; i++;
    }
    if (n > 63) continue;
    for (eq = 0; eq < n && tok[eq] != L'='; eq++);
    if (eq < n && KeyOk (tok, eq)) L5pParseToken (tok, n);
  }
}

/* --------------------------------------------------------------------- */
/* the EFI partition                                                     */
/* --------------------------------------------------------------------- */
static EFI_FILE_PROTOCOL *OpenRoot (EFI_HANDLE h)
{
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = NULL;
  EFI_FILE_PROTOCOL               *root = NULL, *oc = NULL;

  if (h == NULL || EFI_ERROR (gBS->HandleProtocol (h, &gFsGuid, (VOID **)&fs)) || fs == NULL) return NULL;
  if (EFI_ERROR (fs->OpenVolume (fs, &root)) || root == NULL) return NULL;
  /* the right volume is the one holding EFI\OC */
  if (EFI_ERROR (root->Open (root, &oc, L"EFI\\OC", EFI_FILE_MODE_READ, 0)) || oc == NULL) {
    root->Close (root);
    return NULL;
  }
  oc->Close (oc);
  return root;
}

static EFI_FILE_PROTOCOL *Root (void)
{
  EFI_LOADED_IMAGE_PROTOCOL *li = NULL;
  EFI_HANDLE                *handles = NULL;
  UINTN                      count = 0, i;

  if (mRoot != NULL) return mRoot;

  /* OpenCore usually starts us from the EFI partition itself... */
  if (mImage != NULL && !EFI_ERROR (gBS->HandleProtocol (mImage, &gLoadedGuid, (VOID **)&li)) && li != NULL)
    mRoot = OpenRoot (li->DeviceHandle);
  if (mRoot != NULL) return mRoot;

  /* ...otherwise look at every file system for EFI\OC. */
  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gFsGuid, NULL, &count, &handles))) {
    for (i = 0; i < count && mRoot == NULL; i++) mRoot = OpenRoot (handles[i]);
    gBS->FreePool (handles);
  }
  return mRoot;
}

static UINTN StrLenW (const CHAR16 *s) { UINTN n = 0; while (s[n]) n++; return n; }

static EFI_STATUS FilePath (const CHAR16 *name, CHAR16 *out)
{
  static const CHAR16 dir[] = DIR_PATH L"\\";
  UINTN n = 0, i;
  if (!L5pProfileNameOk (name, StrLenW (name))) return EFI_INVALID_PARAMETER;
  for (i = 0; dir[i]; i++) out[n++] = dir[i];
  for (i = 0; name[i]; i++) out[n++] = name[i];
  out[n++] = L'.'; out[n++] = L'c'; out[n++] = L'f'; out[n++] = L'g'; out[n] = 0;
  return EFI_SUCCESS;
}

/* --------------------------------------------------------------------- */
/* files                                                                 */
/* --------------------------------------------------------------------- */
EFI_STATUS L5pProfileLoad (const CHAR16 *name)
{
  static char        buf[1024];
  CHAR16             path[L5P_NAME_MAX + 32];
  EFI_FILE_PROTOCOL *root = Root (), *f = NULL;
  EFI_STATUS         st;
  UINTN              size = sizeof (buf);

  if (root == NULL) return EFI_NOT_FOUND;
  st = FilePath (name, path);
  if (EFI_ERROR (st)) return st;
  st = root->Open (root, &f, path, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (st) || f == NULL) return EFI_ERROR (st) ? st : EFI_NOT_FOUND;
  st = f->Read (f, &size, buf);
  f->Close (f);
  if (EFI_ERROR (st)) return st;
  L5pProfileParse (buf, size);
  return EFI_SUCCESS;
}

EFI_STATUS L5pProfileSave (const CHAR16 *name)
{
  char               text[160];
  CHAR16             path[L5P_NAME_MAX + 32];
  EFI_FILE_PROTOCOL *root = Root (), *dir = NULL, *f = NULL;
  EFI_STATUS         st;
  UINTN              len;

  if (root == NULL) return EFI_NOT_FOUND;
  st = FilePath (name, path);
  if (EFI_ERROR (st)) return st;

  /* make EFI\OC\RgbProfiles if it isn't there yet */
  st = root->Open (root, &dir, DIR_PATH, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, EFI_FILE_DIRECTORY);
  if (EFI_ERROR (st) || dir == NULL) return EFI_ERROR (st) ? st : EFI_DEVICE_ERROR;
  dir->Close (dir);

  /* replace an existing file: write at 0 would leave old bytes behind */
  if (!EFI_ERROR (root->Open (root, &f, path, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0)) && f != NULL) {
    f->Delete (f);
    f = NULL;
  }
  st = root->Open (root, &f, path, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0);
  if (EFI_ERROR (st) || f == NULL) return EFI_ERROR (st) ? st : EFI_DEVICE_ERROR;
  len = L5pProfileText (text, sizeof (text));
  st  = f->Write (f, &len, text);
  if (!EFI_ERROR (st)) st = f->Flush (f);
  f->Close (f);
  return st;
}

EFI_STATUS L5pProfileDelete (const CHAR16 *name)
{
  CHAR16             path[L5P_NAME_MAX + 32];
  EFI_FILE_PROTOCOL *root = Root (), *f = NULL;
  EFI_STATUS         st;

  if (root == NULL) return EFI_NOT_FOUND;
  st = FilePath (name, path);
  if (EFI_ERROR (st)) return st;
  st = root->Open (root, &f, path, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0);
  if (EFI_ERROR (st) || f == NULL) return EFI_ERROR (st) ? st : EFI_NOT_FOUND;
  return f->Delete (f);   /* closes the handle either way */
}

static int Lower (CHAR16 c) { return (c >= L'A' && c <= L'Z') ? c + 32 : c; }

static BOOLEAN Before (const CHAR16 *a, const CHAR16 *b)
{
  while (*a && Lower (*a) == Lower (*b)) { a++; b++; }
  return Lower (*a) < Lower (*b);
}

UINTN L5pProfileList (CHAR16 names[][L5P_NAME_MAX + 1], UINTN max)
{
  static UINT64      buf[64];                 /* 512 bytes, 8-aligned, holds one directory entry */
  EFI_FILE_PROTOCOL *root = Root (), *dir = NULL;
  UINTN              count = 0;

  if (root == NULL || max == 0) return 0;
  if (EFI_ERROR (root->Open (root, &dir, DIR_PATH, EFI_FILE_MODE_READ, 0)) || dir == NULL) return 0;

  for (;;) {
    EFI_FILE_INFO *fi = (EFI_FILE_INFO *)buf;
    UINTN          size = sizeof (buf), n, j;

    if (EFI_ERROR (dir->Read (dir, &size, buf)) || size == 0) break;
    if (fi->Attribute & EFI_FILE_DIRECTORY) continue;
    n = StrLenW (fi->FileName);
    if (n < 5 || Lower (fi->FileName[n - 4]) != L'.' || Lower (fi->FileName[n - 3]) != L'c' ||
        Lower (fi->FileName[n - 2]) != L'f' || Lower (fi->FileName[n - 1]) != L'g') continue;
    n -= 4;
    if (!L5pProfileNameOk (fi->FileName, n) || count >= max) continue;

    /* insert, keeping the list sorted */
    memcpy (names[count], fi->FileName, n * sizeof (CHAR16));
    names[count][n] = 0;
    for (j = count; j > 0 && Before (names[j], names[j - 1]); j--) {
      CHAR16 t[L5P_NAME_MAX + 1];
      memcpy (t, names[j], sizeof (t));
      memcpy (names[j], names[j - 1], sizeof (t));
      memcpy (names[j - 1], t, sizeof (t));
    }
    count++;
  }
  dir->Close (dir);
  return count;
}
