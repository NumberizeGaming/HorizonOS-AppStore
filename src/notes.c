/* Sticky Notes - a note that saves itself. From the HorizonOS Application Store. */
#define HZAPP_APP
#include "../sdk/hzapp.h"

#define CAP 8000
#define FILE "/Documents/Sticky Notes.txt"
#define BAR 34
#define LINE_H 18

struct state {
    char text[CAP]; int len, cur;
    int color, scroll;
    int dirty; hz_u32 changed_at, saved_at;
};
static const hz_color paper[4] = { HZ_RGB(255, 236, 140), HZ_RGB(255, 196, 214), HZ_RGB(178, 226, 255), HZ_RGB(190, 240, 180) };
static const hz_color edge[4]  = { HZ_RGB(232, 200, 80), HZ_RGB(236, 150, 178), HZ_RGB(120, 186, 232), HZ_RGB(130, 200, 120) };
static const hz_color ink = HZ_RGB(70, 60, 40);

/* where each character goes: wrapped at `cols`, starting new lines at '\n' */
static void pos_of(struct state *s, int cols, int upto, int *line, int *col) {
    int l = 0, c = 0;
    for (int i = 0; i < upto; i++) {
        if (s->text[i] == '\n') { l++; c = 0; continue; }
        if (c == cols) { l++; c = 0; }
        c++;
    }
    if (c == cols && upto < s->len && s->text[upto] != '\n') { l++; c = 0; }
    *line = l; *col = c;
}

static void save(struct state *s) {
    if (hz->file_write(FILE, s->text, s->len)) { s->dirty = 0; s->saved_at = hz->ms(); }
}

static void paint(hz_window *w) {
    struct state *s = hz->window_data(w);
    int ww, hh; hz->window_size(w, &ww, &hh);
    hz->fill(w, 0, 0, ww, hh, paper[s->color]);
    hz->fill(w, 0, 0, ww, BAR, edge[s->color]);
    for (int i = 0; i < 4; i++) {
        int cx = 20 + i * 28;
        hz->circle(w, cx, BAR / 2, 9, paper[i], 1);
        hz->circle(w, cx, BAR / 2, 9, i == s->color ? ink : edge[i], 0);
        if (i == s->color) hz->circle(w, cx, BAR / 2, 10, ink, 0);
    }
    const char *st = s->dirty ? "Saving..." : s->saved_at ? "Saved to Documents" : "Saves itself to Documents";
    hz->text(w, ww - hz->text_width(st, 1) - 12, 9, st, ink, 1);

    int cols = (ww - 28) / 8; if (cols < 4) cols = 4;
    int rows = (hh - BAR - 16) / LINE_H; if (rows < 1) rows = 1;
    int cl, cc; pos_of(s, cols, s->cur, &cl, &cc);
    if (cl < s->scroll) s->scroll = cl;                      /* keep the cursor in view */
    if (cl >= s->scroll + rows) s->scroll = cl - rows + 1;

    /* faint ruled lines, like paper */
    for (int r = 0; r < rows; r++) hz->fill(w, 12, BAR + 10 + r * LINE_H + LINE_H - 1, ww - 24, 1, edge[s->color]);

    char buf[256]; int n = 0, line = 0, col = 0;
    for (int i = 0; i <= s->len; i++) {
        int end = i == s->len || s->text[i] == '\n' || col == cols;
        if (end) {
            buf[n] = 0;
            if (line >= s->scroll && line < s->scroll + rows) hz->text(w, 14, BAR + 10 + (line - s->scroll) * LINE_H, buf, ink, 1);
            n = 0; line++; col = 0;
            if (i == s->len) break;
            if (s->text[i] == '\n') continue;
        }
        if (n < 255) buf[n++] = s->text[i];
        col++;
    }
    if ((hz->ms() / 530) % 2 == 0 && cl >= s->scroll && cl < s->scroll + rows)
        hz->fill(w, 14 + cc * 8, BAR + 10 + (cl - s->scroll) * LINE_H, 2, 16, ink);
}

static void changed(struct state *s) { s->dirty = 1; s->changed_at = hz->ms(); hz->redraw(); }

static void insert(struct state *s, char c) {
    if (s->len >= CAP - 1) return;
    for (int i = s->len; i > s->cur; i--) s->text[i] = s->text[i - 1];
    s->text[s->cur++] = c; s->len++;
    changed(s);
}
static void key(hz_window *w, int k, int mods) {
    struct state *s = hz->window_data(w);
    if (mods & 2) return;
    if (k == HZ_KEY_ENTER) insert(s, '\n');
    else if (k == HZ_KEY_TAB) { insert(s, ' '); insert(s, ' '); }
    else if (k == HZ_KEY_BACKSPACE) {
        if (s->cur > 0) { for (int i = s->cur - 1; i < s->len - 1; i++) s->text[i] = s->text[i + 1]; s->cur--; s->len--; changed(s); }
    } else if (k == HZ_KEY_DELETE) {
        if (s->cur < s->len) { for (int i = s->cur; i < s->len - 1; i++) s->text[i] = s->text[i + 1]; s->len--; changed(s); }
    } else if (k == HZ_KEY_LEFT) { if (s->cur > 0) s->cur--; hz->redraw(); }
    else if (k == HZ_KEY_RIGHT) { if (s->cur < s->len) s->cur++; hz->redraw(); }
    else if (k == HZ_KEY_HOME) { while (s->cur > 0 && s->text[s->cur - 1] != '\n') s->cur--; hz->redraw(); }
    else if (k == HZ_KEY_END) { while (s->cur < s->len && s->text[s->cur] != '\n') s->cur++; hz->redraw(); }
    else if (k == HZ_KEY_UP || k == HZ_KEY_DOWN) {           /* same column, the line above or below */
        int ww, hh; hz->window_size(w, &ww, &hh);
        int cols = (ww - 28) / 8; if (cols < 4) cols = 4;
        int l, c; pos_of(s, cols, s->cur, &l, &c);
        int want = k == HZ_KEY_UP ? l - 1 : l + 1, best = -1;
        if (want < 0) { s->cur = 0; hz->redraw(); return; }
        for (int i = 0; i <= s->len; i++) {
            int li, ci; pos_of(s, cols, i, &li, &ci);
            if (li == want && ci <= c) best = i;
            if (li > want) break;
        }
        s->cur = best >= 0 ? best : (k == HZ_KEY_DOWN ? s->len : s->cur);
        hz->redraw();
    }
    else if (k >= 32 && k < 127) insert(s, (char)k);
}
static void mouse(hz_window *w, int x, int y, int buttons, int kind) {
    (void)buttons;
    struct state *s = hz->window_data(w);
    if (kind == HZ_WHEEL_UP && s->scroll > 0) { s->scroll--; hz->redraw(); }
    if (kind != HZ_MOUSE_DOWN && kind != HZ_DOUBLE_CLICK) return;
    if (y < BAR) {
        for (int i = 0; i < 4; i++) {
            int dx = x - (20 + i * 28), dy = y - BAR / 2;
            if (dx * dx + dy * dy <= 121) { s->color = i; hz->redraw(); }
        }
        return;
    }
    /* put the cursor where the click was */
    int ww, hh; hz->window_size(w, &ww, &hh);
    int cols = (ww - 28) / 8; if (cols < 4) cols = 4;
    int want_l = s->scroll + (y - BAR - 10) / LINE_H, want_c = (x - 14 + 4) / 8, best = s->len;
    if (want_l < 0) want_l = 0;
    for (int i = 0; i <= s->len; i++) {
        int li, ci; pos_of(s, cols, i, &li, &ci);
        if (li == want_l && ci <= want_c) best = i;
        if (li > want_l) { if (best == s->len && i > 0) best = i - 1; break; }
    }
    s->cur = best; hz->redraw();
}
static void tick(hz_window *w) {
    struct state *s = hz->window_data(w);
    hz_u32 now = hz->ms();
    if (s->dirty && now - s->changed_at > 700) { save(s); hz->redraw(); }
    static hz_u32 blink;
    if (now / 530 != blink) { blink = now / 530; hz->redraw(); }
    (void)w;
}
static void closed(hz_window *w) {
    struct state *s = hz->window_data(w);
    if (s->dirty) save(s);
    hz->free(s);
}

HZ_MAIN {
    struct state *s = hz->alloc(sizeof *s);
    if (!s) return 1;
    void *data; hz_u32 size;
    if (hz->file_read(FILE, &data, &size)) {
        const char *d = data;
        for (hz_u32 i = 0; i < size && s->len < CAP - 1; i++) if (d[i] != '\r') s->text[s->len++] = d[i];
        hz->free(data);
    } else {
        const char *hello = "Hello! Type anything here.\nThis note saves itself to Documents.\n\nClick a dot up top to change its colour.";
        while (hello[s->len]) { s->text[s->len] = hello[s->len]; s->len++; }
    }
    s->cur = s->len;
    static const struct hz_handlers h = { paint, key, mouse, tick, closed };
    if (!hz->window_open("Sticky Notes", 380, 340, &h, s)) { hz->free(s); return 2; }
    return 0;
}
