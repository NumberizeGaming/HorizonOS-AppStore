/* Little Bloom - a flower in a pot that's happiest when you take breaks.
   While your PC is switched off, the flower grows: sprout, bud, flower, full
   bloom. After 2 hours of screen time in one go it starts to droop, and a
   rest (switching off) perks it back up. From the HorizonOS Application Store.

   The flower is saved to HorizonOS\Little Bloom.txt on a writable drive
   (where HorizonOS keeps its settings), so it lives on across restarts. With
   no such drive it's kept in /Documents, which lasts until you switch off. */
#define HZAPP_APP
#include "../sdk/hzapp.h"

#define W0 300
#define H0 340
#define GROW_MIN_PER_POINT 3            /* bloom +1 for every 3 minutes switched off (sprout to full bloom: about 5 hours) */
#define DROOP_AFTER_MIN 120             /* screen time before it starts to droop */
#define DROOP_FULL_MIN 120              /* ...and how long after that until it's fully droopy */
#define PERK_MIN_PER_POINT 1            /* droop -1 for every minute switched off */

struct state {
    int bloom, droop;                   /* 0..100 each */
    int night_droop;                    /* the droop saved before this start (rest takes it off) */
    hz_u32 last_seen;                   /* seconds since 2000, when it was last saved */
    hz_u32 rested_min;                  /* how long it rested before this start, to tell you */
    int born;                           /* 0: a brand-new seed this time */
    char path[200];
    int lasting;                        /* saved somewhere that survives a restart */
    hz_u32 saved_ms, petted_ms, opened_ms, warned;
    int pressed;
};

/* ---------------------------------------------------------------- time and numbers */

static hz_u32 now_s(void) {                                     /* seconds since 1 Jan 2000 */
    int y, mo, d, h, mi, s;
    hz->clock(&y, &mo, &d, &h, &mi, &s);
    if (y < 2000) y = 2000;
    int yy = y - (mo <= 2), era = yy / 400, yoe = yy - era * 400;
    int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 730425;   /* 730425: 1 Mar 0000 to 1 Jan 2000 */
    return (hz_u32)days * 86400u + (hz_u32)(h * 3600 + mi * 60 + s);
}
static hz_u32 screen_min(void) { return hz->ms() / 60000; }    /* minutes since HorizonOS started */

static int isin(int deg) {                                      /* sine times 1000, for any angle in degrees */
    deg %= 360; if (deg < 0) deg += 360;
    int neg = deg >= 180; if (neg) deg -= 180;
    int v = 4000 * deg * (180 - deg) / (40500 - deg * (180 - deg)) ;   /* Bhaskara's approximation */
    return neg ? -v : v;
}
static int icos(int deg) { return isin(deg + 90); }
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int parse_int(const char **p) { int v = 0; while (**p == ' ' || **p == '\n' || **p == '\r') (*p)++; while (**p >= '0' && **p <= '9') v = v * 10 + *(*p)++ - '0'; return v; }

/* ---------------------------------------------------------------- saving */

static void scpy(char *d, int n, const char *s) { int i = 0; for (; s[i] && i < n - 1; i++) d[i] = s[i]; d[i] = 0; }

static void pick_place(struct state *s) {
    /* an existing save; else a writable drive with a HorizonOS folder (where HorizonOS keeps its settings); else any writable drive */
    char name[128], dir[200], test[220];
    for (int i = 0; hz->folder_list("/Drives", i, name, sizeof name); i++) {     /* a flower saved earlier */
        hz->format(test, sizeof test, "/Drives/%s/HorizonOS/Little Bloom.txt", name);
        if (hz->file_exists(test) == 1) { scpy(s->path, sizeof s->path, test); s->lasting = 1; return; }
        hz->format(test, sizeof test, "/Drives/%s/Little Bloom.txt", name);
        if (hz->file_exists(test) == 1) { scpy(s->path, sizeof s->path, test); s->lasting = 1; return; }
    }
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; hz->folder_list("/Drives", i, name, sizeof name); i++) {
            hz->format(dir, sizeof dir, "/Drives/%s/HorizonOS", name);
            int has = hz->file_exists(dir) == 2;
            if (pass == 0 && !has) continue;
            if (has) hz->format(test, sizeof test, "%s/Little Bloom.txt", dir);
            else hz->format(test, sizeof test, "/Drives/%s/Little Bloom.txt", name);   /* no HorizonOS folder yet: the drive itself */
            if (hz->file_write(test, "", 0)) { scpy(s->path, sizeof s->path, test); s->lasting = 1; return; }
        }
    scpy(s->path, sizeof s->path, "/Documents/Little Bloom.txt");
    s->lasting = 0;
}

static void save(struct state *s) {
    char b[96];
    int n = hz->format(b, sizeof b, "LittleBloom 1\n%d %d %u\n", s->bloom, s->droop, now_s());
    hz->file_write(s->path, b, (hz_u32)n);
    s->saved_ms = hz->ms();
}

static void load(struct state *s) {
    void *data; hz_u32 size;
    s->bloom = 8; s->droop = 0; s->born = 0;
    if (!hz->file_read(s->path, &data, &size)) return;
    const char *p = data;
    if (size > 14 && p[0] == 'L' && p[11] == ' ') {
        while (*p && *p != '\n') p++;                         /* past the "LittleBloom 1" line */
        int b = parse_int(&p), d = parse_int(&p); hz_u32 seen = (hz_u32)parse_int(&p);
        s->bloom = clamp(b, 0, 100); s->droop = clamp(d, 0, 100); s->last_seen = seen; s->born = 1;
    }
    hz->free(data);
}

/* time off since the last save: grow, and rest away the droop */
static void rest(struct state *s) {
    if (!s->born) return;
    hz_u32 booted = now_s() - hz->ms() / 1000;                 /* when this start began */
    if (booted <= s->last_seen) return;                       /* same session (the app was just reopened) */
    hz_u32 off = (booted - s->last_seen) / 60;
    s->rested_min = off;
    s->bloom = clamp(s->bloom + (int)(off / GROW_MIN_PER_POINT), 0, 100);
    s->droop = clamp(s->droop - (int)(off / PERK_MIN_PER_POINT), 0, 100);
}

/* screen time: past 2 hours, it droops */
static void update_droop(struct state *s) {
    hz_u32 m = screen_min();
    int want = m <= DROOP_AFTER_MIN ? 0 : clamp((int)(m - DROOP_AFTER_MIN) * 100 / DROOP_FULL_MIN, 0, 100);
    if (want > s->droop) s->droop = want;
    if (s->droop >= 25 && !s->warned) { s->warned = 1; hz->notify("Your flower is drooping. Maybe take a break?"); }
}

/* ---------------------------------------------------------------- drawing */

static hz_color mix(hz_color a, hz_color b, int t) {        /* t 0..100 from a to b */
    int r = ((a >> 16 & 255) * (100 - t) + (b >> 16 & 255) * t) / 100;
    int g = ((a >> 8 & 255) * (100 - t) + (b >> 8 & 255) * t) / 100;
    int bl = ((a & 255) * (100 - t) + (b & 255) * t) / 100;
    return HZ_RGB(r, g, bl);
}

static void thick_line(hz_window *w, int x0, int y0, int x1, int y1, int t, hz_color c) {
    for (int k = -t / 2; k <= t / 2; k++) { hz->line(w, x0 + k, y0, x1 + k, y1, c); hz->line(w, x0, y0 + k, x1, y1 + k, c); }
}

static const char *stage_name(int b) { return b < 20 ? "Sprout" : b < 45 ? "Bud" : b < 75 ? "Flower" : b < 100 ? "Big bloom" : "Full bloom!"; }

static const char *mood(struct state *s) {
    if (s->droop >= 70) return "So... sleepy... please, a break?";
    if (s->droop >= 40) return "Getting tired. Time for a rest?";
    if (s->droop >= 10) return "A little droopy. Break soon?";
    if (hz->ms() - s->petted_ms < 2500 && s->petted_ms) return "Hee hee! That tickles.";
    if (s->bloom >= 100) return "Look at me! Fully bloomed!";
    if (s->bloom >= 75) return "Feeling wonderful today.";
    if (s->bloom >= 45) return "Petals coming along nicely.";
    if (s->bloom >= 20) return "Something's budding...";
    return "Just a little sprout. Let me rest.";
}

static void paint(hz_window *w) {
    struct state *s = hz->window_data(w);
    int ww, hh; hz->window_size(w, &ww, &hh);
    hz_u32 t = hz->ms();
    int dr = s->droop, bl = s->bloom;
    /* sky: warm when happy, dusky when droopy */
    for (int y = 0; y < hh; y++) {
        hz_color top = mix(HZ_RGB(255, 226, 236), HZ_RGB(150, 146, 186), dr), bot = mix(HZ_RGB(255, 246, 222), HZ_RGB(196, 186, 206), dr);
        hz->fill(w, 0, y, ww, 1, mix(top, bot, y * 100 / hh));
    }
    /* the taskbar it sits on */
    int ty = hh - 74;
    hz->fill(w, 10, ty, ww - 20, 26, HZ_RGB(70, 58, 110));
    hz->fill(w, 10, ty, ww - 20, 2, HZ_RGB(130, 112, 200));
    for (int i = 0; i < 4; i++) hz->fill(w, 22 + i * 20, ty + 8, 12, 10, HZ_RGB(150, 136, 210));
    int ch, cm; hz->clock(0, 0, 0, &ch, &cm, 0);
    char clk[8]; hz->format(clk, sizeof clk, "%d:%d%d", ch, cm / 10, cm % 10);
    hz->text(w, ww - 18 - hz->text_width(clk, 1), ty + 5, clk, HZ_RGB(220, 214, 255), 1);
    /* the pot */
    int cx = ww / 2, pt = ty - 56, pb = ty;
    for (int y = pt; y < pb; y++) { int half = 34 - (y - pt) * 8 / 56; hz->fill(w, cx - half, y, half * 2, 1, HZ_RGB(214, 118, 84)); }
    hz->fill(w, cx - 40, pt - 10, 80, 12, HZ_RGB(232, 140, 100));
    hz->fill(w, cx - 30, pt - 10, 60, 4, HZ_RGB(110, 76, 56));             /* soil */
    /* the pot's face */
    int ey = pt + 18;
    if (dr >= 70 && (t / 3000) % 2) { hz->line(w, cx - 16, ey, cx - 8, ey, HZ_RGB(70, 40, 30)); hz->line(w, cx + 8, ey, cx + 16, ey, HZ_RGB(70, 40, 30)); }
    else { hz->circle(w, cx - 12, ey, 3, HZ_RGB(70, 40, 30), 1); hz->circle(w, cx + 12, ey, 3, HZ_RGB(70, 40, 30), 1); }
    hz->circle(w, cx - 22, ey + 8, 4, HZ_RGB(240, 150, 150), 1); hz->circle(w, cx + 22, ey + 8, 4, HZ_RGB(240, 150, 150), 1);
    int my = ey + 12;
    for (int x = -7; x <= 7; x++) {                                         /* smile, flat or frown */
        int curve = dr < 30 ? (49 - x * x) / 12 : dr < 70 ? 0 : -(49 - x * x) / 14;
        hz->fill(w, cx + x, my + curve, 1, 2, HZ_RGB(70, 40, 30));
    }
    /* the stem: bends over as it droops, and sways a little */
    int len = 30 + bl * 85 / 100, segs = 12;
    int sway = isin((int)(t / 12 % 360)) * (dr > 60 ? 1 : 3) / 1000;
    int x = cx * 16, y = (pt - 8) * 16, ang = 0;
    hz_color stem = mix(HZ_RGB(70, 160, 80), HZ_RGB(130, 140, 70), dr);
    int leaf_at = segs / 3;
    for (int i = 0; i < segs; i++) {
        ang = sway + dr * 110 / 100 * (i + 1) / segs;                     /* degrees from straight up */
        int nx = x + isin(ang) * len * 16 / segs / 1000, ny = y - icos(ang) * len * 16 / segs / 1000;
        thick_line(w, x / 16, y / 16, nx / 16, ny / 16, 4, stem);
        if (i == leaf_at || (i == leaf_at * 2 && bl > 30)) {              /* leaves */
            int side = i == leaf_at ? -1 : 1, la = ang + side * (70 + dr / 3);
            for (int r = 0; r < 14; r++) hz->circle(w, x / 16 + isin(la) * r / 1000, y / 16 - icos(la) * r / 1000, 5 - r / 4, stem, 1);
        }
        x = nx; y = ny;
    }
    int hx = x / 16, hy = y / 16;
    /* the flower head */
    hz_color petal = mix(HZ_RGB(255, 110, 170), HZ_RGB(176, 140, 150), dr), middle = mix(HZ_RGB(255, 210, 80), HZ_RGB(190, 170, 110), dr);
    if (bl < 20) {
        hz->circle(w, hx - 5, hy, 5, stem, 1); hz->circle(w, hx + 5, hy, 5, stem, 1);
    } else if (bl < 45) {
        int r = 6 + (bl - 20) / 5;
        hz->circle(w, hx, hy, r, HZ_RGB(90, 170, 90), 1);
        hz->circle(w, hx + isin(ang) * r / 1000, hy - icos(ang) * r / 1000, r / 2 + 1, petal, 1);
    } else {
        int n = bl < 75 ? 5 : bl < 100 ? 6 : 8, pr = 6 + (bl - 45) / 6, d = pr + 3;
        int open = 100 - dr / 2;                                             /* petals fold in as it droops */
        for (int k = 0; k < n; k++) {
            int a = ang + k * 360 / n + (int)(t / 80 % 360) * (bl >= 100 && dr < 10);
            hz->circle(w, hx + isin(a) * d * open / 100000, hy - icos(a) * d * open / 100000, pr, petal, 1);
        }
        hz->circle(w, hx, hy, pr - 1, middle, 1);
        if (bl >= 100 && dr < 10 && (t / 400) % 3 == 0) {                   /* sparkles */
            hz->circle(w, hx - d - 10, hy - d, 2, HZ_RGB(255, 255, 255), 1); hz->circle(w, hx + d + 8, hy - d - 6, 2, HZ_RGB(255, 255, 255), 1);
        }
    }
    if (s->petted_ms && t - s->petted_ms < 1200) {                         /* a little heart when petted */
        int up = (int)(t - s->petted_ms) / 40;
        hz->circle(w, hx + 14 - 3, hy - 20 - up, 3, HZ_RGB(255, 90, 130), 1); hz->circle(w, hx + 14 + 3, hy - 20 - up, 3, HZ_RGB(255, 90, 130), 1);
        for (int k = 0; k < 5; k++) hz->fill(w, hx + 14 - 5 + k, hy - 18 - up + k, 11 - k * 2, 1, HZ_RGB(255, 90, 130));
    }
    /* words */
    char line[96];
    hz->format(line, sizeof line, "%s   %d%%", stage_name(bl), bl);
    hz->text(w, 12, 10, line, HZ_RGB(110, 60, 110), 1);
    const char *m = mood(s);
    hz->text(w, (ww - hz->text_width(m, 1)) / 2, 30, m, dr >= 40 ? HZ_RGB(90, 70, 120) : HZ_RGB(150, 70, 120), 1);
    hz_u32 sm = screen_min();
    hz->format(line, sizeof line, "Screen time: %u h %u min", sm / 60, sm % 60);
    hz->text(w, 12, hh - 42, line, HZ_RGB(90, 80, 120), 1);
    if (!s->lasting) hz->text(w, 12, hh - 22, "Plug in a USB stick to keep it.", HZ_RGB(150, 110, 140), 1);
    else if (s->rested_min && hz->ms() - s->opened_ms < 15000) {
        hz->format(line, sizeof line, "Rested %u h %u min. Thanks!", s->rested_min / 60, s->rested_min % 60);
        hz->text(w, 12, hh - 22, line, HZ_RGB(150, 110, 140), 1);
    } else if (!s->born && hz->ms() - s->opened_ms < 15000) hz->text(w, 12, hh - 22, "A new seed! Rest and it grows.", HZ_RGB(150, 110, 140), 1);
}

/* ---------------------------------------------------------------- events */

static void tick(hz_window *w) {
    struct state *s = hz->window_data(w);
    hz_u32 t = hz->ms();
    static hz_u32 last_frame;
    if (t - last_frame >= 80) { last_frame = t; update_droop(s); hz->redraw(); }
    if (t - s->saved_ms >= 60000) save(s);                                 /* once a minute: also marks "last seen" */
}
static void mouse(hz_window *w, int x, int y, int b, int kind) {
    (void)x; (void)y; (void)b;
    struct state *s = hz->window_data(w);
    if (kind == HZ_MOUSE_DOWN) { s->petted_ms = hz->ms(); hz->tone(1320, 60, HZ_TRIANGLE, 0); hz->tone(1760, 80, HZ_TRIANGLE, 70); hz->redraw(); }
}
static void key(hz_window *w, int k, int mods) { (void)mods; if (k == HZ_KEY_ESC) hz->window_close(w); }
static void closed(hz_window *w) { struct state *s = hz->window_data(w); save(s); hz->free(s); }

HZ_MAIN {
    struct state *s = hz->alloc(sizeof *s);
    if (!s) return 1;
    pick_place(s);
    load(s);
    rest(s);
    s->opened_ms = hz->ms();
    save(s);
    static const struct hz_handlers h = { paint, key, mouse, tick, closed };
    if (!hz->window_open("Little Bloom", W0, H0, &h, s)) { hz->free(s); return 2; }
    return 0;
}
