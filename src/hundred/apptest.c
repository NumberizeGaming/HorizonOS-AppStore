/* apptest.c - runs hundred.c on Windows with a stand-in for the HorizonOS app API (for testing) */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <windows.h>
#include "../hundred.c"
static hz_window *win; static void *wdata; static const struct hz_handlers *hh;
static hz_u32 f_ms(void) { return GetTickCount(); }
static void *f_alloc(hz_u32 n) { return calloc(1, n); }
static void f_free(void *p) { free(p); }
static int f_format(char *b, int n, const char *f, ...) { va_list a; va_start(a, f); int r = vsnprintf(b, n, f, a); va_end(a); return r; }
static void f_clock(int *y, int *mo, int *d, int *h, int *mi, int *s) { *y = 2026; *mo = 12; *d = 18; *h = 12; *mi = 0; *s = 0; }
static hz_window *f_open(const char *t, int w, int h, const struct hz_handlers *x, void *d) { (void)t; (void)w; (void)h; hh = x; wdata = d; win = (hz_window *)1; return win; }
static void *f_data(hz_window *w) { (void)w; return wdata; }
static void f_size(hz_window *w, int *a, int *b) { (void)w; *a = WIN_W; *b = WIN_H; }
static void f_nop0(void) {}
static void f_tone(hz_u32 a, hz_u32 b, int c, hz_u32 d) { (void)a; (void)b; (void)c; (void)d; }
static void f_msg(const char *a, const char *b) { printf("message: %s: %s\n", a, b); }
int main(void) {
    static struct hz_api api;
    api.ms = f_ms; api.alloc = f_alloc; api.free = f_free; api.format = f_format; api.clock = f_clock;
    api.window_open = (void *)f_open; api.window_data = f_data; api.window_size = f_size; api.redraw = f_nop0; api.tone = f_tone; api.message = f_msg;
    hz_entry(&api);
    struct state *s = wdata;
    hz_u32 t0 = GetTickCount();
    while (s->phase == RUNNING && GetTickCount() - t0 < 120000) hh->tick(win);
    int nb = 0, nr = 0, nm = 0; hz_u32 worst = 0;
    for (int i = 0; i < N; i++) { nb += booted(s, i); nr += ran(s, i); nm += moving(s, i); if (s->max_gap[i] > worst) worst = s->max_gap[i]; }
    hz_u32 sc = score10(s);
    printf("phase %d, %u ms, score %u.%u / 100, booted %d, ran %d, moving %d, worst freeze %u ms, rank %s, %u steps\n", s->phase, s->end, sc / 10, sc % 10, nb, nr, nm, worst, s->rank, s->steps);
    const xu8 *v = pc_screen(&s->m[57]);
    for (int r = 12; r < 25; r++) { char l[81]; for (int c = 0; c < 80; c++) { xu8 ch = v[(r * 80 + c) * 2]; l[c] = ch >= 32 && ch < 127 ? (char)ch : ' '; } l[80] = 0; printf("|%s\n", l); }
    return 0;
}
