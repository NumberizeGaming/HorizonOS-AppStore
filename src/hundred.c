/* Hundred Horizons - a benchmark that boots 100 openHorizon computers at once,
   each one really emulated (src/hundred/pc.c), and times how long your PC takes
   to get them all to the prompt and answer a few commands. From the HorizonOS
   Application Store. openHorizon is MIT-licensed: github.com/NumberizeGaming/openHorizon */
#define HZAPP_APP
#include "../sdk/hzapp.h"
#include "hundred/pc.c"
#include "hundred/disc.h"

#define N 100
#define COLS 10
#define TW 80                                   /* a thumbnail: 1 pixel per column, 2 per row */
#define TH 50
#define GAP 4
#define GX 12
#define GY 64
#define GW (COLS * TW + (COLS - 1) * GAP)
#define GH (COLS * TH + (COLS - 1) * GAP)
#define WIN_W (GW + 2 * GX)
#define WIN_H (GY + GH + 12)

static const char *const script[] = { "ver", "mem", "date" };
#define NCMD 3

enum { RUNNING, FINISHED };

struct state {
    struct pc *m;                               /* N machines */
    xu8 *rom, *disc;
    hz_u32 *px;                                 /* the grid of thumbnails */
    int stage[N]; hz_u32 typed_hash[N];         /* commands typed so far; the screen when the last was typed */
    hz_u32 done_ms[N];
    hz_u32 seen_w[N], last_change[N], max_gap[N];   /* for "kept its screen moving" */
    int phase, next, zoom, panel, pressed, crashed;
    hz_u32 start, end, last_paint;
    hz_u32 steps;                               /* instructions run, for the score */
    char rank[64], quip[96];
};

static const hz_u32 vga[16] = {
    0x101018, 0x2840C0, 0x30A040, 0x30A0A8, 0xB03030, 0xA040B0, 0xB08030, 0xB8B8C0,
    0x606070, 0x6080FF, 0x60E070, 0x60E0F0, 0xFF6060, 0xFF70F0, 0xFFF070, 0xFFFFFF };
static const hz_color bg = HZ_RGB(16, 18, 30), fg = HZ_RGB(236, 240, 255), dim = HZ_RGB(140, 146, 178);

/* ---------------------------------------------------------------- the machines */

static struct state *S;
static void *m_alloc(xu32 n) { return hz->alloc(n); }

static void machines_free(struct state *s) {
    if (!s->m) return;
    for (int i = 0; i < N; i++) for (int c = 0; c < PC_NCHUNK; c++) if (s->m[i].mem[c]) { hz->free(s->m[i].mem[c]); s->m[i].mem[c] = 0; }
}

static void start_run(struct state *s) {
    int y, mo, d, h, mi, sec;
    hz->clock(&y, &mo, &d, &h, &mi, &sec);
    machines_free(s);
    s->start = hz->ms();
    for (int i = 0; i < N; i++) {
        struct pc *p = &s->m[i];
        p->alloc = m_alloc; p->rom = s->rom; p->iso = s->disc;
        p->iso_size = (OH_DISC_FIRST * 2048) + sizeof oh_disc; p->disc_sectors = OH_DISC_SECTORS;
        p->clock[0] = y; p->clock[1] = mo; p->clock[2] = d; p->clock[3] = h; p->clock[4] = mi; p->clock[5] = sec;
        pc_reset(p);
        s->stage[i] = 0; s->typed_hash[i] = 0; s->done_ms[i] = 0;
        s->seen_w[i] = 0; s->last_change[i] = s->start; s->max_gap[i] = 0;
    }
    s->phase = RUNNING; s->next = 0; s->panel = 0; s->crashed = 0; s->steps = 0;
    s->end = 0;
    hz->redraw();
}

/* typing: scancode set 1, with Shift for capitals and symbols */
static const char lower[] = "1234567890-=qwertyuiop[]asdfghjkl;'`\\zxcvbnm,./";
static const char upper[] = "!@#$%^&*()_+QWERTYUIOP{}ASDFGHJKL:\"~|ZXCVBNM<>?";
static const xu8 codes[] = { 2,3,4,5,6,7,8,9,10,11,12,13, 16,17,18,19,20,21,22,23,24,25,26,27,
                             30,31,32,33,34,35,36,37,38,39,40,41, 43,44,45,46,47,48,49,50,51,52,53 };
static void type_key(struct pc *p, int k) {
    if (k == ' ') { pc_key(p, 0x39); pc_key(p, 0xB9); return; }
    if (k == HZ_KEY_ENTER || k == '\n') { pc_key(p, 0x1C); pc_key(p, 0x9C); return; }
    if (k == HZ_KEY_BACKSPACE) { pc_key(p, 0x0E); pc_key(p, 0x8E); return; }
    if (k == HZ_KEY_TAB) { pc_key(p, 0x0F); pc_key(p, 0x8F); return; }
    if (k == HZ_KEY_ESC) { pc_key(p, 0x01); pc_key(p, 0x81); return; }
    if (k == HZ_KEY_UP) { pc_key(p, 0xE0); pc_key(p, 0x48); pc_key(p, 0xE0); pc_key(p, 0xC8); return; }
    if (k == HZ_KEY_DOWN) { pc_key(p, 0xE0); pc_key(p, 0x50); pc_key(p, 0xE0); pc_key(p, 0xD0); return; }
    if (k == HZ_KEY_LEFT) { pc_key(p, 0xE0); pc_key(p, 0x4B); pc_key(p, 0xE0); pc_key(p, 0xCB); return; }
    if (k == HZ_KEY_RIGHT) { pc_key(p, 0xE0); pc_key(p, 0x4D); pc_key(p, 0xE0); pc_key(p, 0xCD); return; }
    if (k == HZ_KEY_PGUP) { pc_key(p, 0xE0); pc_key(p, 0x49); pc_key(p, 0xE0); pc_key(p, 0xC9); return; }
    if (k == HZ_KEY_PGDN) { pc_key(p, 0xE0); pc_key(p, 0x51); pc_key(p, 0xE0); pc_key(p, 0xD1); return; }
    for (int i = 0; lower[i]; i++) {
        if (k == lower[i]) { pc_key(p, codes[i]); pc_key(p, (xu8)(codes[i] | 0x80)); return; }
        if (k == upper[i]) { pc_key(p, 0x2A); pc_key(p, codes[i]); pc_key(p, (xu8)(codes[i] | 0x80)); pc_key(p, 0xAA); return; }
    }
}
static void type_text(struct pc *p, const char *t) { for (; *t; t++) type_key(p, *t); type_key(p, '\n'); }

static void rate(struct state *s, hz_u32 ms) {
    static const struct { hz_u32 ms; const char *rank, *quip; } r[] = {
        { 2000, "Data centre in a box", "Your PC could host a small country's worth of openHorizon." },
        { 5000, "Server rack", "Fans spinning, lights blinking, everything booted." },
        { 12000, "Gaming PC", "Plenty fast. 100 computers before your snack is ready." },
        { 30000, "Office laptop", "Respectable. The spreadsheet can wait." },
        { 90000, "Potato", "It got there. Eventually. With feeling." },
        { 0xFFFFFFFFu, "Literally a toaster", "Crispy. 100 computers on a toaster is still 100 computers." } };
    int i = 0;
    while (ms > r[i].ms) i++;
    hz->format(s->rank, sizeof s->rank, "%s", r[i].rank);
    hz->format(s->quip, sizeof s->quip, "%s", r[i].quip);
}

/* the text screen below the title row, and the cursor */
static hz_u32 screen_hash(struct pc *p) {
    const xu8 *v = pc_screen(p);
    hz_u32 h = 2166136261u ^ p->cursor;
    if (v) for (int k = 160; k < 4000; k++) h = (h ^ v[k]) * 16777619u;
    return h;
}

static void advance(struct state *s, int i, hz_u32 now) {
    struct pc *p = &s->m[i];
    if (p->state >= PC_OFF) return;
    if (!pc_at_prompt(p) || p->kb_head != p->kb_tail || p->kb_full) return;
    /* back at a prompt, and the screen has changed since the last command was typed: it answered */
    hz_u32 h = screen_hash(p);
    if (s->stage[i] > 0 && h == s->typed_hash[i]) return;
    if (s->stage[i] < NCMD) { type_text(p, script[s->stage[i]]); s->stage[i]++; s->typed_hash[i] = h; return; }
    if (!s->done_ms[i]) s->done_ms[i] = now - s->start + 1;
}

/* ---------------------------------------------------------------- the score
   Each machine is worth 1 point, in thirds: it booted (got to the prompt), it ran
   the programs (answered every command and is still running), and it kept its
   screen moving (never froze for more than a second while it worked). */

#define MAX_FREEZE 1000
#define PANEL_H 280

static void watch(struct state *s, int i, hz_u32 now) {
    if (s->m[i].vga_w == s->seen_w[i]) return;
    s->seen_w[i] = s->m[i].vga_w;
    if (now - s->last_change[i] > s->max_gap[i]) s->max_gap[i] = now - s->last_change[i];
    s->last_change[i] = now;
}
static int booted(struct state *s, int i) { return s->stage[i] > 0; }
static int ran(struct state *s, int i) { return s->stage[i] == NCMD && s->done_ms[i] && s->m[i].state < PC_OFF; }
static int moving(struct state *s, int i) { return s->done_ms[i] && s->m[i].state < PC_OFF && s->max_gap[i] <= MAX_FREEZE; }
static int thirds(struct state *s, int i) { return booted(s, i) + ran(s, i) + moving(s, i); }
/* the score in tenths: 300 thirds make 100.0 */
static hz_u32 score10(struct state *s) { hz_u32 t = 0; for (int i = 0; i < N; i++) t += (hz_u32)thirds(s, i); return (t * 10 + 1) / 3; }

/* ---------------------------------------------------------------- drawing */

static void thumbs(struct state *s) {
    for (int i = 0; i < GW * GH; i++) s->px[i] = 0x0C0D16;
    for (int i = 0; i < N; i++) {
        int ox = (i % COLS) * (TW + GAP), oy = (i / COLS) * (TH + GAP);
        const xu8 *v = pc_screen(&s->m[i]);
        hz_u32 *o = s->px + oy * GW + ox;
        if (!v) { for (int y = 0; y < TH; y++) for (int x = 0; x < TW; x++) o[y * GW + x] = 0x000000; continue; }
        for (int r = 0; r < 25; r++)
            for (int c = 0; c < 80; c++) {
                xu8 ch = v[(r * 80 + c) * 2], at = v[(r * 80 + c) * 2 + 1];
                hz_u32 col = vga[at >> 4 & 7];
                if (ch > ' ' && ch != 0xFF) col = vga[at & 15];
                o[(r * 2) * GW + c] = col;
                o[(r * 2 + 1) * GW + c] = (ch > ' ' && ch != 0xFF && ch != '_' && ch != '-') ? (col >> 1 & 0x7F7F7F) + (vga[at >> 4 & 7] >> 1 & 0x7F7F7F) : vga[at >> 4 & 7];
            }
        static const hz_u32 by_points[4] = { 0xFF4050, 0xFF9040, 0xF0D040, 0x50D070 };   /* 0 to 3 thirds */
        hz_u32 frame = s->m[i].state == PC_CRASH ? 0xFF4050 : s->done_ms[i] ? by_points[thirds(s, i)] : 0x7A5CE0;
        for (int x = 0; x < TW; x++) { o[x] = frame; o[(TH - 1) * GW + x] = frame; }
        for (int y = 0; y < TH; y++) { o[y * GW] = frame; o[y * GW + TW - 1] = frame; }
    }
}

static int done_count(struct state *s) { int n = 0; for (int i = 0; i < N; i++) n += s->done_ms[i] != 0; return n; }
static int prompt_count(struct state *s) { int n = 0; for (int i = 0; i < N; i++) n += s->stage[i] > 0 || s->done_ms[i]; return n; }

static void commas(char *b, int n, xu32 v) {
    char t[16]; int k = 0;
    do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v);
    int o = 0;
    for (int i = k - 1; i >= 0 && o < n - 2; i--) { b[o++] = t[i]; if (i && i % 3 == 0) b[o++] = ','; }
    b[o] = 0;
}
static void secs(char *b, int n, hz_u32 ms) { hz->format(b, n, "%u.%u%u s", ms / 1000, ms / 100 % 10, ms / 10 % 10); }

/* the zoomed-in machine: its text screen, 8x16 characters */
static void draw_zoom(hz_window *w, struct state *s) {
    struct pc *p = &s->m[s->zoom];
    const xu8 *v = pc_screen(p);
    int ox = (WIN_W - 640) / 2, oy = GY + 8;
    hz->fill(w, ox - 4, oy - 4, 648, 408, HZ_RGB(122, 92, 224));
    hz->fill(w, ox, oy, 640, 400, HZ_RGB(16, 16, 24));
    if (!v) return;
    for (int r = 0; r < 25; r++) {
        int c = 0;
        while (c < 80) {
            xu8 at = v[(r * 80 + c) * 2 + 1];
            int e = c; char run[81]; int k = 0;
            while (e < 80 && v[(r * 80 + e) * 2 + 1] == at) { xu8 ch = v[(r * 80 + e) * 2]; run[k++] = (char)(ch >= 32 && ch < 127 ? ch : ch == 0xDB || ch == 0xB2 ? '#' : ' '); e++; }
            run[k] = 0;
            hz_u32 b = vga[at >> 4 & 7];
            if (b != vga[0]) hz->fill(w, ox + c * 8, oy + r * 16, (e - c) * 8, 16, b);
            hz->text(w, ox + c * 8, oy + r * 16, run, vga[at & 15], 1);
            c = e;
        }
    }
    int cur = p->cursor;
    if (cur >= 0 && cur < 2000 && (hz->ms() / 500) % 2) hz->fill(w, ox + cur % 80 * 8, oy + cur / 80 * 16 + 13, 8, 2, fg);
}

static void paint(hz_window *w) {
    struct state *s = hz->window_data(w);
    hz_u32 now = hz->ms();
    hz->fill(w, 0, 0, WIN_W, WIN_H, bg);
    for (int x = 0; x < WIN_W; x++) {                           /* purple to pink, like openHorizon's distros */
        int t = x * 255 / WIN_W;
        hz->fill(w, x, 0, 1, 4, HZ_RGB(118 + (248 - 118) * t / 255, 62 + (100 - 62) * t / 255, 232 - (232 - 150) * t / 255));
    }
    hz->text(w, GX, 12, "Hundred Horizons", fg, 2);
    char line[160], a[24], b[24];
    hz_u32 el = s->phase == RUNNING ? now - s->start : s->end;
    secs(a, sizeof a, el);
    if (s->zoom >= 0) {
        int z = s->zoom;
        if (s->m[z].state == PC_CRASH) hz->format(line, sizeof line, "Machine %d of %d  -  0 points: it crashed (%s)", z + 1, N, s->m[z].why);
        else if (!s->done_ms[z]) hz->format(line, sizeof line, "Machine %d of %d  -  still working", z + 1, N);
        else {
            char fz[24]; secs(fz, sizeof fz, s->max_gap[z]);
            hz->format(line, sizeof line, "Machine %d of %d  -  %d/3 of a point: %s, %s, %s (longest freeze %s)  -  it's yours, type away",
                       z + 1, N, thirds(s, z), booted(s, z) ? "booted" : "didn't boot", ran(s, z) ? "ran programs" : "didn't run programs",
                       moving(s, z) ? "kept moving" : "froze", fz);
        }
        hz->text(w, GX, 44, line, dim, 1);
        hz->button(w, WIN_W - GX - 150, 12, 150, 30, "Back to all 100", s->pressed == 3);
        draw_zoom(w, s);
        return;
    }
    if (s->phase == RUNNING)
        hz->format(line, sizeof line, "Booting %d openHorizon computers, then typing ver, mem and date into each.  %d booted, %d done.  %s", N, prompt_count(s), done_count(s), a);
    else
        hz->format(line, sizeof line, "All %d finished in %s.  Click any computer to look inside and type.", N, a);
    hz->text(w, GX, 44, line, dim, 1);
    hz->button(w, WIN_W - GX - 110, 12, 110, 30, s->phase == RUNNING ? "Restart" : "Run again", s->pressed == 1);
    if (s->phase == FINISHED) hz->button(w, WIN_W - GX - 230, 12, 110, 30, "Score", s->pressed == 2 || s->panel);
    thumbs(s);
    hz->pixels(w, GX, GY, GW, GH, s->px, GW);
    if (s->phase == FINISHED && s->panel) {
        int pw = 660, ph = PANEL_H, px = (WIN_W - pw) / 2, py = GY + (GH - ph) / 2;
        hz->fill(w, px - 3, py - 3, pw + 6, ph + 6, HZ_RGB(122, 92, 224));
        hz->fill(w, px, py, pw, ph, HZ_RGB(26, 24, 44));
        hz_u32 sc = score10(s);
        hz->format(line, sizeof line, "%u.%u / 100", sc / 10, sc % 10);
        hz_color big = sc >= 900 ? HZ_RGB(110, 230, 140) : sc >= 500 ? HZ_RGB(250, 210, 80) : HZ_RGB(255, 110, 120);
        hz->text(w, px + (pw - hz->text_width(line, 3)) / 2, py + 16, line, big, 3);
        hz->text(w, px + (pw - hz->text_width(s->rank, 2)) / 2, py + 70, s->rank, HZ_RGB(255, 140, 190), 2);
        hz->text(w, px + (pw - hz->text_width(s->quip, 1)) / 2, py + 104, s->quip, dim, 1);
        int nb = 0, nr = 0, nm = 0;
        for (int i = 0; i < N; i++) { nb += booted(s, i); nr += ran(s, i); nm += moving(s, i); }
        hz->format(line, sizeof line, "Booted: %d    Ran programs: %d    Kept their screens moving: %d", nb, nr, nm);
        hz->text(w, px + (pw - hz->text_width(line, 1)) / 2, py + 136, line, fg, 1);
        hz->text(w, px + (pw - hz->text_width("Each computer is worth 1 point: a third for each.", 1)) / 2, py + 156,
                 "Each computer is worth 1 point: a third for each.", dim, 1);
        hz_u32 mips10 = s->end ? s->steps / s->end / 100 : 0;     /* tenths of a million a second */
        commas(b, sizeof b, s->end ? (hz_u32)(N * 60000u / s->end) : 0);
        hz->format(line, sizeof line, "All done in %s  -  %u.%u million instructions a second  -  %s a minute", a, mips10 / 10, mips10 % 10, b);
        hz->text(w, px + (pw - hz->text_width(line, 1)) / 2, py + 184, line, fg, 1);
        if (s->crashed) hz->format(line, sizeof line, "%d of them crashed (red). Click one to see why.", s->crashed);
        else if (nm < N) hz->format(line, sizeof line, "%d froze for over a second at some point (orange or yellow frames).", N - nm);
        else hz->format(line, sizeof line, "Every one stayed smooth the whole way. Click any to look inside.");
        hz->text(w, px + (pw - hz->text_width(line, 1)) / 2, py + 208, line, dim, 1);
        hz->button(w, px + pw / 2 - 60, py + ph - 46, 120, 30, "Look around", s->pressed == 4);
    }
}

/* ---------------------------------------------------------------- running */

static void tick(hz_window *w) {
    struct state *s = hz->window_data(w);
    hz_u32 t0 = hz->ms(), now = t0;
    if (s->phase == RUNNING) {
        while (now - t0 < 30) {                                    /* ~30 ms of emulation per tick */
            for (int k = 0; k < 10; k++) {
                int i = s->next; s->next = (s->next + 1) % N;
                if (s->m[i].state < PC_OFF && !s->done_ms[i]) { s->steps += pc_run(&s->m[i], 20000); watch(s, i, hz->ms()); }
                if (!s->done_ms[i]) advance(s, i, now);
            }
            now = hz->ms();
        }
        int finished = 0, crashed = 0;
        for (int i = 0; i < N; i++) { if (s->m[i].state >= PC_OFF && !s->done_ms[i]) s->done_ms[i] = now - s->start + 1; if (s->m[i].state == PC_CRASH) crashed++; if (s->done_ms[i]) finished++; }
        if (finished == N) {
            s->phase = FINISHED; s->end = now - s->start; s->crashed = crashed; s->panel = 1;
            rate(s, s->end);
            hz->tone(523, 90, HZ_TRIANGLE, 0); hz->tone(659, 90, HZ_TRIANGLE, 100); hz->tone(784, 90, HZ_TRIANGLE, 200); hz->tone(1047, 240, HZ_TRIANGLE, 300);
        }
        if (now - s->last_paint >= 100 || s->phase == FINISHED) { s->last_paint = now; hz->redraw(); }
    } else {
        if (s->zoom >= 0 && s->m[s->zoom].state < PC_OFF) pc_run(&s->m[s->zoom], 300000);   /* the one you're using */
        if (now - s->last_paint >= (hz_u32)(s->zoom >= 0 ? 50 : 500)) { s->last_paint = now; hz->redraw(); }
    }
}

static int hit(int x, int y, int bx, int by, int bw, int bh) { return x >= bx && x < bx + bw && y >= by && y < by + bh; }
static int button_at(struct state *s, int x, int y) {
    if (s->zoom >= 0) return hit(x, y, WIN_W - GX - 150, 12, 150, 30) ? 3 : 0;
    if (hit(x, y, WIN_W - GX - 110, 12, 110, 30)) return 1;
    if (s->phase == FINISHED && hit(x, y, WIN_W - GX - 230, 12, 110, 30)) return 2;
    if (s->phase == FINISHED && s->panel) {
        int pw = 660, ph = PANEL_H, px = (WIN_W - pw) / 2, py = GY + (GH - ph) / 2;
        if (hit(x, y, px + pw / 2 - 60, py + ph - 46, 120, 30)) return 4;
    }
    return 0;
}

static void mouse(hz_window *w, int x, int y, int bt, int kind) {
    (void)bt;
    struct state *s = hz->window_data(w);
    if (kind == HZ_MOUSE_DOWN || kind == HZ_DOUBLE_CLICK) {
        s->pressed = button_at(s, x, y);
        if (!s->pressed && s->zoom < 0 && !(s->phase == FINISHED && s->panel) && x >= GX && y >= GY && x < GX + GW && y < GY + GH) {
            int c = (x - GX) / (TW + GAP), r = (y - GY) / (TH + GAP);
            if ((x - GX) % (TW + GAP) < TW && (y - GY) % (TH + GAP) < TH && r < COLS) s->zoom = r * COLS + c;
        }
        hz->redraw();
    } else if (kind == HZ_MOUSE_UP) {
        int b = button_at(s, x, y);
        if (b && b == s->pressed) {
            if (b == 1) start_run(s);
            else if (b == 2) s->panel = !s->panel;
            else if (b == 3) s->zoom = -1;
            else if (b == 4) s->panel = 0;
        }
        s->pressed = 0;
        hz->redraw();
    }
}

static void key(hz_window *w, int k, int mods) {
    (void)mods;
    struct state *s = hz->window_data(w);
    if (s->zoom >= 0) {
        if (k == HZ_KEY_ESC && !s->done_ms[s->zoom]) { s->zoom = -1; hz->redraw(); return; }
        if (s->done_ms[s->zoom] && s->m[s->zoom].state < PC_OFF) type_key(&s->m[s->zoom], k);
        else if (k == HZ_KEY_ESC) s->zoom = -1;
        hz->redraw();
        return;
    }
    if (k == HZ_KEY_ESC) { if (s->panel) { s->panel = 0; hz->redraw(); } else hz->window_close(w); }
    else if ((k == 'r' || k == 'R') && s->phase == FINISHED) start_run(s);
}

static void closed(hz_window *w) {
    struct state *s = hz->window_data(w);
    machines_free(s);
    hz->free(s->m); hz->free(s->rom); hz->free(s->disc); hz->free(s->px); hz->free(s);
    S = 0;
}

HZ_MAIN {
    struct state *s = hz->alloc(sizeof *s);
    if (!s) return 1;
    s->m = hz->alloc(sizeof(struct pc) * N);
    s->rom = hz->alloc(65536);
    xu32 disc_size = OH_DISC_FIRST * 2048 + sizeof oh_disc;
    s->disc = hz->alloc(disc_size);
    s->px = hz->alloc(GW * GH * 4);
    if (!s->m || !s->rom || !s->disc || !s->px) { hz->message("Hundred Horizons", "Not enough memory to start. It needs about 80 MB."); return 1; }
    for (xu32 i = 0; i < sizeof oh_disc; i++) s->disc[OH_DISC_FIRST * 2048 + i] = oh_disc[i];
    pc_tables();
    pc_rom_make(s->rom);
    s->zoom = -1;
    S = s;
    static const struct hz_handlers h = { paint, key, mouse, tick, closed };
    if (!hz->window_open("Hundred Horizons", WIN_W, WIN_H, &h, s)) { hz->free(s); return 2; }
    start_run(s);
    return 0;
}
