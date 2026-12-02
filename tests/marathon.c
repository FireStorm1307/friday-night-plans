/* Random-play marathon with screen invariants. Build with -fsanitize=address,undefined. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
static char scr[65536]; static size_t len;
static void out(const char *s){
    const char *c = strstr(s, "\x1b[2J");
    if (c) { len = 0; s = c; }
    size_t n = strlen(s);
    if (len + n >= sizeof scr) { fprintf(stderr, "screen overflow\n"); exit(2); }
    memcpy(scr + len, s, n); len += n; scr[len] = 0;
}
static unsigned long keys, games, fails;
static unsigned long seen[32]; static const char *pat[] = {
 "ENDING 1:", "ENDING 2:", "ENDING 3:", "THE CRASH", "THE DRINK", "THE ROOFTOP DARE", "THE KITCHEN FIRE", "THE WING DARE",
 "TRIVIA SHOWDOWN vs THEO", "ORDER FOOD", "SKEE-BALL", "THE BOUNCER", "MAP OF THE NIGHT", "INVENTORY", "JACKPOT", "Welcome in",
 "Back at your last checkpoint", "Room 1/8", "Room 2/8", "Room 3/8", "Room 4/8", "Room 5/8", "Room 6/8", "Room 7/8", "Room 8/8", 0};
static void fail(const char *why, unsigned char k){
    if (fails++ < 5) fprintf(stderr, "\n--- FAIL: %s after key %d ---\n%s\n", why, k, scr);
}
static void check(unsigned char k){
    /* last line must be a prompt */
    const char *last = strrchr(scr, '\n'); last = last ? last + 1 : scr;
    if (!strchr(last, '>') && !strstr(last, "[press any key")) fail("no prompt on last line", k);
    /* width/height (ignore ANSI escapes) */
    int rows = 0, col = 0, maxc = 0;
    for (const char *p = scr; *p; p++) {
        if (*p == 0x1b) { while (*p && !( (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z'))) p++; continue; }
        if (*p == '\n') { rows++; col = 0; } else if (*p != '\r' && *p != '\b') { if (++col > maxc) maxc = col; }
    }
    if (maxc > 100) fail("line wider than 100", k);
    if (rows > 40) fail("screen taller than 40 rows", k);
    for (int i = 0; pat[i]; i++) if (strstr(scr, pat[i])) seen[i]++;
}
int main(int argc, char **argv){
    unsigned long G = argc > 1 ? strtoul(argv[1], 0, 10) : 20000;
    srand(2026);
    for (games = 0; games < G; games++) {
        len = 0; Game_Init(out); Game_Start();
        int steps = 200 + rand() % 2800;
        for (int i = 0; i < steps; i++) {
            int r = rand() % 100; unsigned char k;
            if (r < 70) k = '1' + rand() % 6;            /* mostly valid menu choices */
            else if (r < 78) k = "mMiIrRdDcCqQfFpP"[rand() % 16];
            else if (r < 84) k = ' ';
            else if (r < 90) k = "\r\b"[rand() % 2];
            else if (r < 97) k = 'A' + rand() % 26;
            else k = (unsigned char)rand();
            if (strstr(scr, "THE BOUNCER") && rand() % 3 == 0) {          /* sometimes know the password */
                const char *w = (rand() % 2) ? "GOLDFISH\r" : "FLAMINGO\r";
                for (; *w; w++) { keys++; Game_Key((unsigned char)*w, (unsigned)rand()); check((unsigned char)*w); }
                continue;
            }
            keys++;
            if (Game_Key(k, (unsigned)rand())) { len = 0; Game_Init(out); Game_Start(); }
            check(k);
        }
    }
    printf("%lu games, %lu key presses, %lu invariant failures\n", games, keys, fails);
    for (int i = 0; pat[i]; i++) printf("  %-30s %lu\n", pat[i], seen[i]);
    return fails != 0;
}
