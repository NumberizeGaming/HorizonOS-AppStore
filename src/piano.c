/* Pocket Piano - two octaves to play with the mouse or the keyboard. From the HorizonOS Application Store. */
#define HZAPP_APP
#include "../sdk/hzapp.h"

#define NOTES 25                                  /* C4 .. C6 */
static const short freq[NOTES] = { 262, 277, 294, 311, 330, 349, 370, 392, 415, 440, 466, 494,
                                   523, 554, 587, 622, 659, 698, 740, 784, 831, 880, 932, 988, 1047 };
static const char black[12] = { 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0 };
static const char *const names[7] = { "C", "D", "E", "F", "G", "A", "B" };
/* the computer keys for each note: bottom two rows for the low octave, top two for the high one */
static const char keys[NOTES] = { 'z', 's', 'x', 'd', 'c', 'v', 'g', 'b', 'h', 'n', 'j', 'm',
                                  'q', '2', 'w', '3', 'e', 'r', '5', 't', '6', 'y', '7', 'u', 'i' };
static const char *const waves[3] = { "Soft", "Bright", "Buzzy" };
static const int wave_id[3] = { HZ_TRIANGLE, HZ_SQUARE, HZ_SAW };

struct state { hz_u32 lit[NOTES]; int wave, held, last_note; int len_ms; };
#define TOP 46

static int white_count(void) { int n = 0; for (int i = 0; i < NOTES; i++) if (!black[i % 12]) n++; return n; }
/* key rectangles */
static void key_rect(int note, int ww, int hh, int *x, int *y, int *w, int *h) {
    int wn = white_count(), kw = (ww - 20) / wn, idx = 0;
    for (int i = 0; i < note; i++) if (!black[i % 12]) idx++;
    if (!black[note % 12]) { *x = 10 + idx * kw; *y = TOP; *w = kw; *h = hh - TOP - 10; }
    else { *w = kw * 6 / 10; *x = 10 + idx * kw - *w / 2; *y = TOP; *h = (hh - TOP - 10) * 6 / 10; }
}
static int note_at(int x, int y, int ww, int hh) {
    for (int pass = 0; pass < 2; pass++)          /* black keys sit on top, so test them first */
        for (int i = 0; i < NOTES; i++) {
            if ((pass == 0) != (black[i % 12] != 0)) continue;
            int kx, ky, kw, kh; key_rect(i, ww, hh, &kx, &ky, &kw, &kh);
            if (x >= kx && x < kx + kw && y >= ky && y < ky + kh) return i;
        }
    return -1;
}
static void play(struct state *s, int n) {
    if (n < 0) return;
    hz->tone(freq[n], s->len_ms, wave_id[s->wave], 0);
    s->lit[n] = hz->ms() + 220; s->last_note = n;
    hz->redraw();
}

static void paint(hz_window *w) {
    struct state *s = hz->window_data(w);
    int ww, hh; hz->window_size(w, &ww, &hh);
    hz_u32 now = hz->ms();
    hz_color acc = hz->accent();
    hz->fill(w, 0, 0, ww, hh, HZ_RGB(36, 30, 52));
    hz->text(w, 12, 14, "Sound:", HZ_RGB(200, 196, 220), 1);
    for (int i = 0; i < 3; i++) hz->button(w, 70 + i * 74, 9, 68, 26, waves[i], s->wave == i);
    char info[48];
    static const char *const all[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    if (s->last_note >= 0) { int n = s->last_note; hz->format(info, sizeof info, "%s%d  -  %d Hz", all[n % 12], 4 + n / 12, freq[n]); }
    else hz->format(info, sizeof info, "Click a key, or type Z S X ... and Q 2 W ...");
    hz->text(w, ww - 12 - hz->text_width(info, 1), 14, info, HZ_RGB(200, 196, 220), 1);
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < NOTES; i++) {
            int bk = black[i % 12] != 0;
            if (bk != pass) continue;
            int x, y, kw, kh; key_rect(i, ww, hh, &x, &y, &kw, &kh);
            int on = s->lit[i] > now;
            if (!bk) {
                hz->fill(w, x + 1, y, kw - 2, kh, on ? acc : HZ_RGB(250, 250, 252));
                hz->fill(w, x + 1, y + kh - 6, kw - 2, 6, on ? acc : HZ_RGB(214, 214, 224));
                int wi = 0; for (int j = 0; j < i; j++) if (!black[j % 12]) wi++;
                char lab[8]; hz->format(lab, sizeof lab, "%s", names[wi % 7]);
                if (wi % 7 == 0) hz->format(lab, sizeof lab, "C%d", 4 + i / 12);
                hz->text(w, x + (kw - hz->text_width(lab, 1)) / 2, y + kh - 44, lab, HZ_RGB(120, 120, 140), 1);
                char kc[2] = { (char)(keys[i] >= 'a' ? keys[i] - 32 : keys[i]), 0 };
                hz->text(w, x + (kw - 8) / 2, y + kh - 26, kc, HZ_RGB(170, 170, 190), 1);
            } else {
                hz->fill(w, x, y, kw, kh, on ? acc : HZ_RGB(28, 26, 34));
                hz->fill(w, x + 2, y + kh - 8, kw - 4, 6, on ? acc : HZ_RGB(60, 58, 72));
                char kc[2] = { (char)(keys[i] >= 'a' ? keys[i] - 32 : keys[i]), 0 };
                hz->text(w, x + (kw - 8) / 2, y + kh - 30, kc, HZ_RGB(150, 150, 170), 1);
            }
        }
}
static void mouse(hz_window *w, int x, int y, int buttons, int kind) {
    struct state *s = hz->window_data(w);
    int ww, hh; hz->window_size(w, &ww, &hh);
    if ((kind == HZ_MOUSE_DOWN || kind == HZ_DOUBLE_CLICK) && y < TOP) {
        for (int i = 0; i < 3; i++) if (x >= 70 + i * 74 && x < 138 + i * 74) { s->wave = i; play(s, 12); }
        return;
    }
    int n = note_at(x, y, ww, hh);
    if (kind == HZ_MOUSE_DOWN || kind == HZ_DOUBLE_CLICK) { s->held = n; play(s, n); }
    else if (kind == HZ_MOUSE_MOVE && (buttons & 1) && n >= 0 && n != s->held) { s->held = n; play(s, n); }   /* slide along the keys */
    else if (kind == HZ_MOUSE_UP) s->held = -1;
}
static void key(hz_window *w, int k, int mods) {
    (void)mods;
    struct state *s = hz->window_data(w);
    if (k == HZ_KEY_ESC) { hz->window_close(w); return; }
    if (k >= 'A' && k <= 'Z') k += 32;
    if (k == HZ_KEY_TAB) { s->wave = (s->wave + 1) % 3; hz->redraw(); return; }
    for (int i = 0; i < NOTES; i++) if (keys[i] == k) play(s, i);
}
static void tick(hz_window *w) {
    struct state *s = hz->window_data(w);
    static hz_u32 last;
    hz_u32 now = hz->ms();
    int any = 0;
    for (int i = 0; i < NOTES; i++) if (s->lit[i] && s->lit[i] <= now) { s->lit[i] = 0; any = 1; }
    if (any && now - last > 15) { last = now; hz->redraw(); }
    (void)w;
}
static void closed(hz_window *w) { hz->free(hz->window_data(w)); }

HZ_MAIN {
    struct state *s = hz->alloc(sizeof *s);
    if (!s) return 1;
    s->held = -1; s->last_note = -1; s->len_ms = 380;
    static const struct hz_handlers h = { paint, key, mouse, tick, closed };
    if (!hz->window_open("Pocket Piano", 620, 300, &h, s)) { hz->free(s); return 2; }
    return 0;
}
