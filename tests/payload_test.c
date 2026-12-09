/* Host-side test: argument parsing + payload layout must match
 * 4JX/L5P-Keyboard-RGB driver/src/lib.rs build_payload(). */
#include "../src/l5p.c"
#include "../src/profiles.c"
#include <stdio.h>

static int fails;
static UINTN strlen_ (const char *s) { UINTN n = 0; while (s[n]) n++; return n; }
static int streq (const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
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

  return fails != 0;
}
