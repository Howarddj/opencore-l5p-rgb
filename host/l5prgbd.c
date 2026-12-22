/*
 * l5prgbd - plays the L5pRgb effects from inside Linux, macOS or Windows, so an animated effect carries on after boot.
 * The boot driver (L5pRgbDxe) stops animating when the OS starts; this program takes over with the same effect engine
 * (src/fx.c) and the same settings: the look saved by L5pRgbSetup is read back from NVRAM, or give the same options on
 * the command line / in a profile file.
 *
 *   l5prgbd [options] [effect=... speed=... color=... zones=... brightness=...]
 *     --profile FILE   a profile file (EFI/OC/RgbProfiles/NAME.cfg, or any file in that format)
 *     nvram=off        do not read the settings saved by L5pRgbSetup (default: read them, they override the rest)
 *     --dry-run        print the frames instead of talking to the keyboard
 *     --frames N       stop after N frames (testing)
 *     --list           list matching keyboards and exit
 *
 * Built-in effects (static, breath, smooth, wave) are sent once; the keyboard keeps them going by itself.
 * Animated ones keep this program running. Key fade and ripple react to key presses on Linux (reads /dev/input).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "../src/l5p.h"
#include "../src/fx.h"
#include <hidapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
static UINT32 NowMs (void) { return (UINT32)GetTickCount64 (); }
static void SleepMs (unsigned ms) { Sleep (ms); }
#else
#include <time.h>
#include <unistd.h>
static UINT32 NowMs (void) { struct timespec t; clock_gettime (CLOCK_MONOTONIC, &t); return (UINT32)(t.tv_sec * 1000u + t.tv_nsec / 1000000u); }
static void SleepMs (unsigned ms) { usleep (ms * 1000u); }
#endif

#define VAR_NAME "L5pRgbConfig"
#define VAR_GUID "7C3E5A21-4B8D-4F6A-9E2C-3D1B5A6C8F42"

/* ---------------------------------------------------------------- saved settings (NVRAM) */
static int ApplySaved (const unsigned char *d, size_t n)
{
  L5P_SAVED s;
  if (n != sizeof (s)) return 0;
  memcpy (&s, d, n);
  if (s.Magic != L5P_NVRAM_MAGIC || s.Version != L5P_NVRAM_VERSION) return 0;
  if (s.Effect >= FX_COUNT || s.Speed < 1 || s.Speed > 4 || s.Brightness < 1 || s.Brightness > 2) return 0;
  gCfg.Effect = s.Effect; gCfg.Speed = s.Speed; gCfg.Brightness = s.Brightness;
  memcpy (gCfg.Rgb, s.Rgb, 12);
  return 1;
}

static void ParseText (const char *s);
/* The look saved by "Save for boot" is the file EFI/OC/RgbProfiles/boot.cfg on the EFI partition. */
static int LoadBootFile (void)
{
  static const char *const paths[] = {
#if defined(__linux__)
    "/boot/efi/EFI/OC/RgbProfiles/boot.cfg", "/efi/EFI/OC/RgbProfiles/boot.cfg", "/boot/EFI/OC/RgbProfiles/boot.cfg",
    "/mnt/efi/EFI/OC/RgbProfiles/boot.cfg",
#elif defined(__APPLE__)
    "/Volumes/EFI/EFI/OC/RgbProfiles/boot.cfg",
#else
    "S:\\EFI\\OC\\RgbProfiles\\boot.cfg",
#endif
    NULL };
  int i;
  for (i = 0; paths[i]; i++) {
    FILE *f = fopen (paths[i], "rb");
    char buf[2048]; size_t n;
    if (!f) continue;
    n = fread (buf, 1, sizeof buf - 1, f); buf[n] = 0; fclose (f);
    ParseText (buf);
    return 1;
  }
  return 0;
}

static int LoadSaved (void)
{
  if (LoadBootFile ()) return 1;
  unsigned char buf[64];
  size_t n = 0;
#if defined(__linux__)
  char path[128];
  FILE *f;
  snprintf (path, sizeof path, "/sys/firmware/efi/efivars/%s-%s", VAR_NAME, "7c3e5a21-4b8d-4f6a-9e2c-3d1b5a6c8f42");
  f = fopen (path, "rb");
  if (!f) return 0;
  n = fread (buf, 1, sizeof buf, f);
  fclose (f);
  if (n < 4) return 0;
  return ApplySaved (buf + 4, n - 4);                    /* first 4 bytes: variable attributes */
#elif defined(__APPLE__)
  FILE *p = popen ("/usr/sbin/nvram " VAR_GUID ":" VAR_NAME " 2>/dev/null", "r");
  int c;
  if (!p) return 0;
  while ((c = fgetc (p)) != EOF && c != '\t') {}         /* "<name>\t<value>" */
  while ((c = fgetc (p)) != EOF && n < sizeof buf) {
    if (c == '%') {                                      /* nvram prints non-text bytes as %xx */
      int h = fgetc (p), l = fgetc (p);
      if (h == EOF || l == EOF) break;
      char hx[3] = { (char)h, (char)l, 0 };
      buf[n++] = (unsigned char)strtoul (hx, NULL, 16);
    } else if (c != '\n') {
      buf[n++] = (unsigned char)c;
    }
  }
  pclose (p);
  return ApplySaved (buf, n);
#elif defined(_WIN32)
  HANDLE tok; TOKEN_PRIVILEGES tp; DWORD got;
  if (OpenProcessToken (GetCurrentProcess (), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok)) {   /* needs an administrator */
    LookupPrivilegeValueA (NULL, "SeSystemEnvironmentPrivilege", &tp.Privileges[0].Luid);
    tp.PrivilegeCount = 1; tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    AdjustTokenPrivileges (tok, FALSE, &tp, 0, NULL, NULL);
    CloseHandle (tok);
  }
  got = GetFirmwareEnvironmentVariableA (VAR_NAME, "{" VAR_GUID "}", buf, sizeof buf);
  return got ? ApplySaved (buf, got) : 0;
#else
  (void)buf; (void)n;
  return 0;
#endif
}

/* ---------------------------------------------------------------- settings text */
static void ParseText (const char *s)       /* one option per token, '#' starts a comment (profile files) */
{
  CHAR16 tok[96];
  size_t i = 0, n = 0;
  for (;; i++) {
    char c = s[i];
    if (c == '#') { while (s[i] && s[i] != '\n') i++; c = s[i]; }
    if (c == 0 || c == ' ' || c == '\n' || c == '\r' || c == '\t') {
      if (n) L5pParseToken (tok, n);
      n = 0;
      if (!c) break;
    } else if (n < 95) {
      tok[n++] = (CHAR16)c;
    }
  }
}

/* ---------------------------------------------------------------- keyboard */
static hid_device *mDev[8];
static int         mNdev;

static void CloseKeyboards (void) { while (mNdev) hid_close (mDev[--mNdev]); }

static int OpenKeyboards (int list)
{
  struct hid_device_info *all = hid_enumerate (gCfg.Vid, 0), *p;
  CloseKeyboards ();
  for (p = all; p && mNdev < 8; p = p->next) {
    if (!L5pIsKnownPid (p->product_id)) continue;
    if (list) printf ("%04x:%04x interface %d usage %04x:%04x %s\n", p->vendor_id, p->product_id, p->interface_number,
                      p->usage_page, p->usage, p->path);
    else if ((mDev[mNdev] = hid_open_path (p->path)) != NULL) mNdev++;
  }
  hid_free_enumeration (all);
  return mNdev;
}

static int Send (void)             /* returns how many interfaces took the report */
{
  unsigned char payload[33];
  int i, ok = 0;
  L5pBuildPayload (payload);
  for (i = 0; i < mNdev; i++) if (hid_send_feature_report (mDev[i], payload, sizeof payload) >= 0) ok++;
  return ok;
}

/* ---------------------------------------------------------------- key presses (Linux only) */
#ifdef __linux__
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
static int mKeyFd[16], mKeyN;

static void OpenKeys (void)
{
  DIR *d = opendir ("/dev/input");
  struct dirent *e;
  if (!d) return;
  while ((e = readdir (d)) != NULL && mKeyN < 16) {
    char path[300];
    unsigned long ev = 0, keys[KEY_MAX / 64 + 1] = { 0 };
    int fd;
    if (strncmp (e->d_name, "event", 5)) continue;
    snprintf (path, sizeof path, "/dev/input/%s", e->d_name);
    fd = open (path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) continue;
    ioctl (fd, EVIOCGBIT (0, sizeof ev), &ev);
    ioctl (fd, EVIOCGBIT (EV_KEY, sizeof keys), keys);
    if ((ev >> EV_KEY & 1) && (keys[KEY_Q / 64] >> (KEY_Q % 64) & 1)) mKeyFd[mKeyN++] = fd;   /* a real keyboard */
    else close (fd);
  }
  closedir (d);
}

static UINTN ZoneOfCode (int code)    /* physical key position -> zone, table in src/fx.c */
{
  int z = L5pZoneOfKey ((UINT16)code);
  return z < 0 ? (UINTN)(code & 3) : (UINTN)z;
}

static void PollKeys (UINT32 now)
{
  int i;
  struct input_event ev;
  for (i = 0; i < mKeyN; i++)
    while (read (mKeyFd[i], &ev, sizeof ev) == (ssize_t)sizeof ev)
      if (ev.type == EV_KEY && ev.value == 1) L5pFxKey (now, ZoneOfCode (ev.code));
}
#else
static void OpenKeys (void) {}
static void PollKeys (UINT32 now) { (void)now; }
#endif

/* ---------------------------------------------------------------- main */
int main (int argc, char **argv)
{
  int  dry = 0, frames = -1, list = 0, i, wantNvram = 1;
  UINT32 start, now, frame = 0;
  const char *profile = NULL;

  gVerbose = FALSE;
  L5pSetDefaults ();
  for (i = 1; i < argc; i++) {
    if (!strcmp (argv[i], "--dry-run")) dry = 1;
    else if (!strcmp (argv[i], "--list")) list = 1;
    else if (!strcmp (argv[i], "--frames") && i + 1 < argc) frames = atoi (argv[++i]);
    else if (!strcmp (argv[i], "--profile") && i + 1 < argc) profile = argv[++i];
    else if (!strcmp (argv[i], "--help") || !strcmp (argv[i], "-h")) {
      puts ("usage: l5prgbd [--profile FILE] [--dry-run] [--frames N] [--list] [effect=NAME speed=1..4 brightness=1|2 color=RRGGBB zones=A,B,C,D nvram=off]");
      return 0;
    } else ParseText (argv[i]);
  }
  if (profile) {
    FILE *f = fopen (profile, "r");
    char buf[2048]; size_t n;
    if (!f) { perror (profile); return 1; }
    n = fread (buf, 1, sizeof buf - 1, f); buf[n] = 0; fclose (f);
    ParseText (buf);
  }
  wantNvram = gCfg.UseNvram;
  if (wantNvram && LoadSaved ()) fprintf (stderr, "l5prgbd: using the settings saved by L5pRgbSetup\n");

  if (!dry) {
    if (hid_init ()) { fprintf (stderr, "l5prgbd: hid_init failed\n"); return 1; }
    if (list) { OpenKeyboards (1); hid_exit (); return 0; }
    if (!OpenKeyboards (0)) { fprintf (stderr, "l5prgbd: no supported keyboard found (permissions? see README)\n"); }
  }

  if (!L5pIsSoft (gCfg.Effect)) {                          /* the firmware runs these on its own */
    if (dry) { unsigned char p[33]; L5pBuildPayload (p); for (i = 0; i < 33; i++) printf ("%02x", p[i]); putchar ('\n'); }
    else { int ok = Send (); if (!ok) fprintf (stderr, "l5prgbd: keyboard did not take the report\n"); hid_exit (); return ok ? 0 : 1; }
    return 0;
  }

  if (L5pIsSoft (gCfg.Effect) && (gCfg.Effect == FX_KEYFADE || gCfg.Effect == FX_RIPPLE)) OpenKeys ();
  start = NowMs ();
  L5pFxReset ();
  for (;;) {
    now = NowMs () - start;
    gL5pTimeMs = now;
    PollKeys (now);
    if (dry) {
      unsigned char p[33];
      L5pBuildPayload (p);
      printf ("%6u ms:", now);
      for (i = 5; i < 17; i++) printf (" %02x", p[i]);
      putchar ('\n');
    } else if (!Send ()) {                                 /* keyboard gone (suspend, unplug): look for it again */
      CloseKeyboards ();
      SleepMs (1000);
      OpenKeyboards (0);
    }
    if (frames > 0 && ++frame >= (UINT32)frames) break;
    SleepMs (60);
  }
  if (!dry) { CloseKeyboards (); hid_exit (); }
  return 0;
}
