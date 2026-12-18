/* Stopwatch - a stopwatch with laps, and a countdown timer. From the HorizonOS Application Store. */
#define HZAPP_APP
#include "../sdk/hzapp.h"

#define MAXLAP 99
struct state {
    int tab;                                   /* 0 stopwatch, 1 timer */
    /* stopwatch */
    int running; hz_u32 start, banked;         /* ms counted before the current run */
    hz_u32 laps[MAXLAP]; int nlap;
    /* timer */
    int t_running, t_set_s; hz_u32 t_end, t_left; int ringing; hz_u32 ring_next;
    int pressed; hz_u32 last_paint;
};
static const hz_color bg = HZ_RGB(24, 28, 44), fg = HZ_RGB(236, 240, 255), dim = HZ_RGB(130, 138, 170);

static hz_u32 sw_now(struct state *s) { return s->banked + (s->running ? hz->ms() - s->start : 0); }
static void fmt_time(char *b, int n, hz_u32 ms, int hundredths) {
    hz_u32 h = ms / 3600000, m = ms / 60000 % 60, sec = ms / 1000 % 60, cs = ms / 10 % 100;
    if (!hundredths) { if (h) hz->format(b, n, "%u:%u%u:%u%u", h, m / 10, m % 10, sec / 10, sec % 10); else hz->format(b, n, "%u%u:%u%u", m / 10, m % 10, sec / 10, sec % 10); }
    else if (h) hz->format(b, n, "%u:%u%u:%u%u.%u%u", h, m / 10, m % 10, sec / 10, sec % 10, cs / 10, cs % 10);
    else hz->format(b, n, "%u%u:%u%u.%u%u", m / 10, m % 10, sec / 10, sec % 10, cs / 10, cs % 10);
}

/* buttons: id, x, y, w, h */
struct btn { int id, x, y, w, h; const char *label; };
static int buttons(struct state *s, int ww, int hh, struct btn *b) {
    int n = 0, y = 168, bw = 110;
    (void)hh;
    if (s->tab == 0) {
        b[n++] = (struct btn){ 1, ww / 2 - bw - 8, y, bw, 34, s->running ? "Stop" : "Start" };
        b[n++] = (struct btn){ 2, ww / 2 + 8, y, bw, 34, s->running ? "Lap" : "Reset" };
    } else {
        if (!s->t_running && !s->ringing) {
            b[n++] = (struct btn){ 10, ww / 2 - 170, 120, 50, 28, "-1m" };
            b[n++] = (struct btn){ 11, ww / 2 - 114, 120, 50, 28, "-10s" };
            b[n++] = (struct btn){ 12, ww / 2 + 64, 120, 50, 28, "+10s" };
            b[n++] = (struct btn){ 13, ww / 2 + 120, 120, 50, 28, "+1m" };
        }
        b[n++] = (struct btn){ 14, ww / 2 - bw - 8, y, bw, 34, s->ringing ? "OK" : s->t_running ? "Pause" : "Start" };
        b[n++] = (struct btn){ 15, ww / 2 + 8, y, bw, 34, "Reset" };
    }
    b[n++] = (struct btn){ 20, 12, 10, 100, 26, "Stopwatch" };
    b[n++] = (struct btn){ 21, 116, 10, 80, 26, "Timer" };
    return n;
}

static void paint(hz_window *w) {
    struct state *s = hz->window_data(w);
    int ww, hh; hz->window_size(w, &ww, &hh);
    hz->fill(w, 0, 0, ww, hh, s->ringing && (hz->ms() / 300) % 2 ? HZ_RGB(90, 30, 50) : bg);
    char t[32];
    if (s->tab == 0) fmt_time(t, sizeof t, sw_now(s), 1);
    else fmt_time(t, sizeof t, s->t_running ? (s->t_end > hz->ms() ? s->t_end - hz->ms() + 999 : 0) : s->t_left, 0);
    int scale = 4, tw = hz->text_width(t, scale);
    hz->text(w, (ww - tw) / 2, 58, t, s->ringing ? HZ_RGB(255, 150, 170) : fg, scale);
    if (s->tab == 1) {
        const char *hint = s->ringing ? "Time's up!" : s->t_running ? "Counting down" : "Set the time, then Start";
        hz->text(w, (ww - hz->text_width(hint, 1)) / 2, 128 + (s->t_running || s->ringing ? 0 : 36), hint, dim, 1);
    }
    struct btn b[10]; int n = buttons(s, ww, hh, b);
    for (int i = 0; i < n; i++) hz->button(w, b[i].x, b[i].y, b[i].w, b[i].h, b[i].label, s->pressed == b[i].id || (b[i].id == 20 && s->tab == 0) || (b[i].id == 21 && s->tab == 1));
    if (s->tab == 0) {                         /* laps, newest first */
        int y = 220;
        hz_u32 best = 0, worst = 0;
        for (int i = 0; i < s->nlap; i++) {
            hz_u32 d = s->laps[i] - (i ? s->laps[i - 1] : 0);
            if (!best || d < best) best = d;
            if (d > worst) worst = d;
        }
        for (int i = s->nlap - 1; i >= 0 && y + 20 <= hh; i--, y += 22) {
            hz_u32 d = s->laps[i] - (i ? s->laps[i - 1] : 0);
            char a[32], c[32], line[80];
            fmt_time(a, sizeof a, d, 1); fmt_time(c, sizeof c, s->laps[i], 1);
            hz->format(line, sizeof line, "Lap %d", i + 1);
            hz_color col = s->nlap > 2 && d == best ? HZ_RGB(120, 230, 150) : s->nlap > 2 && d == worst ? HZ_RGB(255, 140, 140) : fg;
            hz->fill(w, 24, y + 19, ww - 48, 1, HZ_RGB(50, 56, 80));
            hz->text(w, 30, y, line, col, 1);
            hz->text(w, ww / 2 - hz->text_width(a, 1) / 2, y, a, col, 1);
            hz->text(w, ww - 30 - hz->text_width(c, 1), y, c, dim, 1);
        }
    }
}

static void press(struct state *s, int id) {
    hz_u32 now = hz->ms();
    switch (id) {
    case 1: if (s->running) { s->banked += now - s->start; s->running = 0; } else { s->start = now; s->running = 1; } break;
    case 2: if (s->running) { if (s->nlap < MAXLAP) s->laps[s->nlap++] = sw_now(s); } else { s->banked = 0; s->nlap = 0; } break;
    case 10: s->t_left = s->t_left > 60000 ? s->t_left - 60000 : 0; break;
    case 11: s->t_left = s->t_left > 10000 ? s->t_left - 10000 : 0; break;
    case 12: if (s->t_left < 99 * 3600000u) s->t_left += 10000; break;
    case 13: if (s->t_left < 99 * 3600000u) s->t_left += 60000; break;
    case 14:
        if (s->ringing) { s->ringing = 0; s->t_left = (hz_u32)s->t_set_s * 1000; }
        else if (s->t_running) { s->t_left = s->t_end > now ? s->t_end - now : 0; s->t_running = 0; }
        else if (s->t_left) { s->t_set_s = s->t_left / 1000; s->t_end = now + s->t_left; s->t_running = 1; }
        break;
    case 15: s->t_running = 0; s->ringing = 0; s->t_left = s->t_set_s ? (hz_u32)s->t_set_s * 1000 : 300000; break;
    case 20: s->tab = 0; break;
    case 21: s->tab = 1; break;
    }
    hz->redraw();
}
static void mouse(hz_window *w, int x, int y, int bt, int kind) {
    (void)bt;
    struct state *s = hz->window_data(w);
    int ww, hh; hz->window_size(w, &ww, &hh);
    struct btn b[10]; int n = buttons(s, ww, hh, b);
    int hit = 0;
    for (int i = 0; i < n; i++) if (x >= b[i].x && x < b[i].x + b[i].w && y >= b[i].y && y < b[i].y + b[i].h) hit = b[i].id;
    if (kind == HZ_MOUSE_DOWN || kind == HZ_DOUBLE_CLICK) { s->pressed = hit; hz->redraw(); }
    if (kind == HZ_MOUSE_UP) { if (hit && hit == s->pressed) press(s, hit); s->pressed = 0; hz->redraw(); }
}
static void key(hz_window *w, int k, int mods) {
    (void)mods;
    struct state *s = hz->window_data(w);
    if (k == ' ') press(s, s->tab == 0 ? 1 : 14);
    else if (k == 'l' || k == 'L' || k == HZ_KEY_ENTER) press(s, s->tab == 0 ? 2 : 14);
    else if (k == 'r' || k == 'R') { if (s->tab == 0) { if (!s->running) press(s, 2); } else press(s, 15); }
    else if (k == HZ_KEY_TAB) press(s, s->tab ? 20 : 21);
    else if (k == HZ_KEY_ESC) hz->window_close(w);
}
static void tick(hz_window *w) {
    struct state *s = hz->window_data(w);
    hz_u32 now = hz->ms();
    if (s->t_running && now >= s->t_end) { s->t_running = 0; s->t_left = 0; s->ringing = 1; s->ring_next = now; }
    if (s->ringing && now >= s->ring_next) {   /* a little chime every 1.2 s until OK */
        hz->tone(880, 120, HZ_TRIANGLE, 0); hz->tone(1175, 160, HZ_TRIANGLE, 140); hz->tone(1568, 220, HZ_TRIANGLE, 300);
        s->ring_next = now + 1200;
    }
    int fast = (s->tab == 0 && s->running) || s->ringing;
    if (now - s->last_paint >= (hz_u32)(fast ? 33 : s->t_running ? 250 : 1000)) { s->last_paint = now; hz->redraw(); }
    (void)w;
}
static void closed(hz_window *w) { hz->free(hz->window_data(w)); }

HZ_MAIN {
    struct state *s = hz->alloc(sizeof *s);
    if (!s) return 1;
    s->t_left = 300000; s->t_set_s = 300;
    static const struct hz_handlers h = { paint, key, mouse, tick, closed };
    if (!hz->window_open("Stopwatch", 420, 400, &h, s)) { hz->free(s); return 2; }
    return 0;
}
