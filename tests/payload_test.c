/* Host-side test: argument parsing + payload layout must match
 * 4JX/L5P-Keyboard-RGB driver/src/lib.rs build_payload(). */
#include "../src/l5p.c"
#include "../src/profiles.c"
#include "../src/fx.c"
#include <stdio.h>

static int fails;
static UINTN strlen_ (const char *s) { UINTN n = 0; while (s[n]) n++; return n; }
static int streq (const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int memcmp_ (const UINT8 *a, const UINT8 *b, int n) { while (n--) if (*a++ != *b++) return 1; return 0; }
static int L5pGetTheme (void) { return gCfg.Theme; }

static void run (const CHAR16 *args, const UINT8 expect[33], const char *name)
{
  UINT8 p[33]; const CHAR16 *s = args; UINTN i, start = 0, len = 0;
  L5pSetDefaults ();
  while (s[len]) len++;
  for (i = 0; i <= len; i++)
    if (i == len || s[i] == L' ') { if (i > start) L5pParseToken (s + start, i - start); start = i + 1; }
  L5pBuildPayload (p);
  for (i = 0; i < 33; i++) if (p[i] != expect[i]) {
    printf ("FAIL %s: byte %zu = %02x, want %02x\n", name, (size_t)i, p[i], expect[i]); fails++; return; }
  printf ("ok   %s\n", name);
}

int main (void)
{
  UINT8 e1[33] = {0xCC,0x16,0x01,0x02,0x02, 0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
  run (L"", e1, "defaults: static white");

  UINT8 e2[33] = {0xCC,0x16,0x01,0x02,0x01, 0xFF,0,0, 0,0xFF,0, 0,0,0xFF, 0x12,0x34,0x56};
  run (L"effect=static brightness=1 zones=ff0000,00FF00,#0000ff,123456", e2, "static per-zone");

  UINT8 e3[33] = {0xCC,0x16,0x03,0x04,0x02, 0xAB,0xCD,0xEF,0xAB,0xCD,0xEF,0xAB,0xCD,0xEF,0xAB,0xCD,0xEF};
  run (L"effect=breath speed=4 color=abcdef", e3, "breath single colour");

  UINT8 e4[33] = {0xCC,0x16,0x04,0x03,0x02}; e4[19] = 1;
  run (L"effect=wave-left speed=3 color=ff0000", e4, "wave-left ignores colours");

  UINT8 e5[33] = {0xCC,0x16,0x04,0x01,0x01}; e5[18] = 1;
  run (L"EFFECT=Wave-Right speed=1 brightness=1", e5, "wave-right, case-insensitive");

  UINT8 e6[33] = {0xCC,0x16,0x06,0x02,0x02};
  run (L"effect=smooth", e6, "smooth");

  UINT8 e7[33] = {0xCC,0x16,0x01,0x02,0x02};
  run (L"effect=off color=ffffff", e7, "off = static black");

  UINT8 e8[33] = {0xCC,0x16,0x01,0x02,0x02, 0x11,0x22,0x33,0x11,0x22,0x33,0x11,0x22,0x33,0x11,0x22,0x33};
  run (L"speed=9 brightness=0 brightness=3 color=zz0000 color=112233 junk", e8, "bad values ignored");

  L5pSetDefaults ();
  L5pParseToken (L"theme=light", 11);
  printf (L5pGetTheme () == 2 ? "ok   theme=light\n" : "FAIL theme=light\n"); fails += L5pGetTheme () != 2;
  L5pParseToken (L"theme=dark", 10);
  printf (L5pGetTheme () == 1 ? "ok   theme=dark\n" : "FAIL theme=dark\n"); fails += L5pGetTheme () != 1;
  L5pParseToken (L"theme=bogus", 11);
  printf (L5pGetTheme () == 1 ? "ok   theme bad value ignored\n" : "FAIL theme bad value\n"); fails += L5pGetTheme () != 1;

  /* profiles: text round trip, comments, and only the lighting keys are honoured */
  {
    char   t[160];
    UINTN  n;
    const char *hostile = "# note\neffect=breath speed=3 pid=beef nvram=off profile=evil verbose\n"
                          "zones=00ff00,#112233,ffffff,000001 brightness=1\r\ncolor=zz";
    L5pSetDefaults (); gVerbose = FALSE;
    L5pProfileParse (hostile, strlen_ (hostile));
    n = L5pProfileText (t, sizeof (t));
    t[n] = 0;
    int ok = streq (t, "# L5pRgb profile\neffect=breath\nbrightness=1\nspeed=3\nzones=00ff00,112233,ffffff,000001\n")
             && gCfg.ExtraPid == 0 && gCfg.UseNvram && !gCfg.Profile[0] && !gVerbose;
    printf (ok ? "ok   profile text + whitelist\n" : "FAIL profile text: %s\n", t); fails += !ok;

    L5pSetDefaults (); L5pProfileParse (t, n);
    ok = gCfg.Effect == FX_BREATH && gCfg.Speed == 3 && gCfg.Brightness == 1 && L5pGetZone (3) == 1;
    printf (ok ? "ok   profile round trip\n" : "FAIL profile round trip\n"); fails += !ok;

    L5pSetDefaults (); L5pParseToken (L"profile=Gaming_1", 16);
    ok = gCfg.Profile[0] == L'G' && gCfg.Profile[7] == L'1' && !gCfg.Profile[8];
    L5pParseToken (L"profile=../x", 12);   /* bad name: ignored */
    ok = ok && gCfg.Profile[0] == L'G';
    printf (ok ? "ok   profile= argument\n" : "FAIL profile= argument\n"); fails += !ok;
  }

    /* animated effects */
  {
    UINT8 f[12], g[12]; UINT32 t; int bad = 0, changed = 0; UINTN i;
    UINT8 p[33];
    for (int e = FX_RAINBOW; e < FX_COUNT; e++) {
      L5pSetDefaults (); gCfg.Effect = (UINT8)e; L5pFxReset ();
      L5pFxFrame (0, f);
      memcpy (g, f, 12);
      L5pFxKey (500, 1);                       /* reactive effects need a key press */
      for (t = 0; t < 20000; t += 50) { L5pFxFrame (t, f); if (memcmp_ (f, g, 12)) changed = 1; }
      if (!changed) { printf ("FAIL %s never changes\n", L5pEffectName ((UINT8)e)); fails++; bad = 1; }
      changed = 0;
      gL5pTimeMs = 0; L5pFxReset (); L5pBuildPayload (p);
      if (p[2] != 0x01 || p[1] != 0x16) { printf ("FAIL %s payload mode\n", L5pEffectName ((UINT8)e)); fails++; bad = 1; }
      if (!bad) printf ("ok   animated %s moves and is sent as static\n", L5pEffectName ((UINT8)e));
      bad = 0;
    }
    /* christmas starts red/green/red/green */
    L5pSetDefaults (); gCfg.Effect = FX_CHRISTMAS; L5pFxReset (); L5pFxFrame (0, f);
    if (f[0] == 255 && f[1] == 0 && f[4] == 200 && f[6] == 255) printf ("ok   christmas frame 0\n");
    else { printf ("FAIL christmas frame 0\n"); fails++; }
    /* heartbeat keeps the zone colours (pure red stays pure red) */
    L5pSetDefaults (); gCfg.Effect = FX_HEARTBEAT; L5pSetZone (0, 0xFF0000); L5pFxReset ();
    for (t = 0, i = 0; t < 3000; t += 20) { L5pFxFrame (t, f); if (f[1] || f[2]) i = 1; }
    if (!i) printf ("ok   heartbeat keeps hue\n"); else { printf ("FAIL heartbeat hue\n"); fails++; }
    /* names round trip through the parser */
    for (int e = FX_RAINBOW; e < FX_COUNT; e++) {
      CHAR16 w[32]; UINTN n = 0; const char *nm = L5pEffectName ((UINT8)e);
      L5pSetDefaults (); while (nm[n]) { w[n] = (CHAR16)nm[n]; n++; } w[n] = 0;
      { CHAR16 tok[48] = L"effect="; UINTN k = 7, j; for (j = 0; j <= n; j++) tok[k++] = w[j]; L5pParseToken (tok, 7 + n); }
      if (gCfg.Effect != e) { printf ("FAIL parse %s\n", nm); fails++; }
    }
    printf ("ok   animated effect names parse\n");
  }

  /* key -> zone map, from the photo of the four lit zones (Linux key codes) */
  {
    static const struct { int code; int zone; const char *what; } k[] = {
      { 1, 0, "Esc" }, { 30, 0, "A" }, { 16, 0, "Q" }, { 18, 0, "E" }, { 29, 0, "Ctrl" }, { 56, 0, "Alt" }, { 61, 0, "F3" },
      { 62, 1, "F4" }, { 63, 1, "F5" }, { 19, 1, "R" }, { 33, 1, "F" }, { 46, 1, "C" }, { 57, 1, "Space" }, { 24, 1, "O" }, { 38, 1, "L" }, { 50, 1, "M" },
      { 25, 2, "P" }, { 39, 2, ";" }, { 51, 2, "," }, { 100, 2, "AltGr" }, { 105, 2, "Left" }, { 103, 2, "Up" }, { 108, 2, "Down" }, { 106, 2, "Right" },
      { 110, 2, "Insert" }, { 28, 2, "Enter" }, { 14, 2, "Backspace" }, { 54, 2, "RShift" },
      { 111, 3, "Delete" }, { 102, 3, "Home" }, { 109, 3, "PgDn" },
      { 69, 3, "NumLock" }, { 98, 3, "KP /" }, { 55, 3, "KP *" }, { 74, 3, "KP -" }, { 78, 3, "KP +" }, { 96, 3, "KP Enter" },
      { 71, 3, "KP7" }, { 72, 3, "KP8" }, { 73, 3, "KP9" }, { 75, 3, "KP4" }, { 76, 3, "KP5" }, { 77, 3, "KP6" },
      { 79, 3, "KP1" }, { 80, 3, "KP2" }, { 81, 3, "KP3" }, { 82, 3, "KP0" }, { 83, 3, "KP ." }
    };
    unsigned i, bad = 0;
    for (i = 0; i < sizeof k / sizeof k[0]; i++)
      if (L5pZoneOfKey ((UINT16)k[i].code) != k[i].zone) {
        printf ("FAIL key %s is zone %d, want %d\n", k[i].what, (int)L5pZoneOfKey ((UINT16)k[i].code), k[i].zone); fails++; bad = 1; }
    if (L5pZoneOfKey (9999) != -1) { printf ("FAIL unknown key\n"); fails++; bad = 1; }
    if (L5pZoneOfEfiKey (L'a', 0) != 0 || L5pZoneOfEfiKey (L'A', 0) != 0 || L5pZoneOfEfiKey (L'p', 0) != 2 ||
        L5pZoneOfEfiKey (L' ', 0) != 1 || L5pZoneOfEfiKey (0x0D, 0) != 2 || L5pZoneOfEfiKey (L'0', 0) != 2 ||
        L5pZoneOfEfiKey (L'1', 0) != 0 || L5pZoneOfEfiKey (0, SCAN_HOME) != 3 || L5pZoneOfEfiKey (0, SCAN_DELETE) != 3 ||
        L5pZoneOfEfiKey (0, SCAN_INSERT) != 2 || L5pZoneOfEfiKey (0, SCAN_F1 + 4) != 1 || L5pZoneOfEfiKey (0, SCAN_ESC) != 0 ||
        L5pZoneOfEfiKey (0, SCAN_UP) != 2) { printf ("FAIL firmware key map\n"); fails++; bad = 1; }
    if (!bad) printf ("ok   key positions map to the right zones\n");
  }
  return fails != 0;
}
