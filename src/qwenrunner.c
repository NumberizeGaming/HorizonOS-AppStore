/* QwenRunner - chat with a Qwen language model, right on your PC.
   From the HorizonOS Application Store. The model itself runs in
   qwen/qwen.c; this file is the window around it. */
#define HZAPP_APP
#include "../sdk/hzapp.h"

#define QW_ALLOC(n) hz->alloc(n)
#define QW_FREE(p) hz->free(p)
#include "qwen/qwen.c"

#define W0 660
#define H0 500
#define TOP 44
#define BOTTOM 56
#define LINE_H 18
#define MAXMSG 160
#define MAXMODELS 16
#define CONTEXT 2048
#define SYSTEM "You are Qwen, created by Alibaba Cloud. You are a helpful assistant."

enum { PICK, LOADING, READY, FAILED };

struct msg { int user; char *t; int len, cap; };

struct state {
    int load_painted;                          /* "Loading..." is on screen: safe to start the long read */
    int mode;
    char models[MAXMODELS][160]; int n_models, hover;
    char path[160], err[200];
    void *file; hz_u32 file_size;
    struct qw m; int loaded;
    struct msg msgs[MAXMSG]; int n_msgs;
    char input[1000]; int in_len, in_cur;
    int busy, stick; int scroll, content_h, view_h;
    struct qw_ascii conv;
    hz_u32 gen_t0; int gen_n; int tps10;     /* tokens per second x 10 */
};

static const hz_color C_BG = HZ_RGB(246, 244, 252), C_BAR0 = HZ_RGB(92, 52, 170), C_BAR1 = HZ_RGB(214, 76, 160);
static const hz_color C_USER = HZ_RGB(120, 70, 210), C_BOT = HZ_RGB(255, 255, 255), C_INK = HZ_RGB(40, 34, 56);
static const hz_color C_DIM = HZ_RGB(120, 112, 140), C_LINE = HZ_RGB(222, 216, 236);

/* ---------------------------------------------------------------- small helpers */

static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void scpy(char *d, int size, const char *s) { int i = 0; for (; s[i] && i < size - 1; i++) d[i] = s[i]; d[i] = 0; }
static void scat(char *d, int size, const char *s) { int n = slen(d); scpy(d + n, size - n, s); }
static int ends_gguf(const char *s) {
    int n = slen(s);
    if (n < 5) return 0;
    const char *e = s + n - 5;
    return e[0] == '.' && (e[1] | 32) == 'g' && (e[2] | 32) == 'g' && (e[3] | 32) == 'u' && (e[4] | 32) == 'f';
}
static const char *base_name(const char *p) { const char *b = p; for (; *p; p++) if (*p == '/') b = p + 1; return b; }

static void msg_add(struct state *s, int user, const char *t) {
    if (s->n_msgs == MAXMSG) {                       /* forget the oldest one on screen */
        hz->free(s->msgs[0].t);
        for (int i = 1; i < MAXMSG; i++) s->msgs[i - 1] = s->msgs[i];
        s->n_msgs--;
    }
    struct msg *m = &s->msgs[s->n_msgs++];
    m->user = user; m->len = 0; m->cap = 256; m->t = hz->alloc(m->cap);
    if (m->t && t) { int n = slen(t); for (int i = 0; i < n; i++) { if (m->len + 1 >= m->cap) break; m->t[m->len++] = t[i]; } m->t[m->len] = 0; }
}

static void msg_append(struct msg *m, const char *t) {
    int n = slen(t);
    if (!m->t) return;
    if (m->len + n + 1 > m->cap) {
        int cap = m->cap * 2; while (cap < m->len + n + 1) cap *= 2;
        if (cap > 65536) return;
        char *b = hz->alloc(cap);
        if (!b) return;
        for (int i = 0; i < m->len; i++) b[i] = m->t[i];
        hz->free(m->t); m->t = b; m->cap = cap;
    }
    for (int i = 0; i < n; i++) m->t[m->len++] = t[i];
    m->t[m->len] = 0;
}

/* wrapped lines of t at `cols` characters: starts and lengths, returns the count */
static int wrap(const char *t, int len, int cols, int *st, int *ln, int max) {
    int n = 0, i = 0;
    if (cols < 4) cols = 4;
    while (i <= len && n < max) {
        int j = i, last_sp = -1;
        while (j < len && t[j] != '\n' && j - i < cols) { if (t[j] == ' ') last_sp = j; j++; }
        if (j < len && t[j] != '\n' && j - i == cols && last_sp > i) j = last_sp;
        if (st) { st[n] = i; ln[n] = j - i; }
        n++;
        if (j >= len) break;
        i = (t[j] == '\n' || t[j] == ' ') ? j + 1 : j;
    }
    return n;
}

/* ---------------------------------------------------------------- finding models */

static void find_in(struct state *s, const char *dir) {
    char name[128];
    for (int i = 0; s->n_models < MAXMODELS && hz->folder_list(dir, i, name, sizeof name); i++) {
        if (!ends_gguf(name)) continue;
        char p[160]; scpy(p, sizeof p, dir); scat(p, sizeof p, "/"); scat(p, sizeof p, name);
        if (hz->file_exists(p) == 1) scpy(s->models[s->n_models++], 160, p);
    }
}

static void find_models(struct state *s) {
    s->n_models = 0;
    find_in(s, "/Documents"); find_in(s, "/Downloads"); find_in(s, "/Desktop"); find_in(s, "/Models");
    char name[128];
    for (int i = 0; hz->folder_list("/Drives", i, name, sizeof name); i++) {
        char p[160]; scpy(p, sizeof p, "/Drives/"); scat(p, sizeof p, name);
        find_in(s, p);
        char q[160]; scpy(q, sizeof q, p); scat(q, sizeof q, "/Models"); find_in(s, q);
    }
}

static void unload(struct state *s) {
    if (s->loaded) qw_free(&s->m);
    s->loaded = 0;
    if (s->file) hz->free(s->file);
    s->file = 0;
    for (int i = 0; i < s->n_msgs; i++) hz->free(s->msgs[i].t);
    s->n_msgs = 0; s->busy = 0;
}

static void start_load(struct state *s, const char *path) {
    unload(s);
    scpy(s->path, sizeof s->path, path);
    s->mode = LOADING;
    hz->redraw();
}

/* ---------------------------------------------------------------- drawing */

static void bar(hz_window *w, int ww) {             /* purple to pink, left to right, in bands */
    for (int x = 0; x < ww; x += 4) {
        int t = x * 256 / (ww ? ww : 1);
        int r = ((C_BAR0 >> 16 & 255) * (256 - t) + (C_BAR1 >> 16 & 255) * t) >> 8;
        int g = ((C_BAR0 >> 8 & 255) * (256 - t) + (C_BAR1 >> 8 & 255) * t) >> 8;
        int b = ((C_BAR0 & 255) * (256 - t) + (C_BAR1 & 255) * t) >> 8;
        hz->fill(w, x, 0, 4, TOP, HZ_RGB(r, g, b));
    }
}

static void paint_center(hz_window *w, int ww, int y, const char *t, hz_color c) {
    hz->text(w, (ww - hz->text_width(t, 1)) / 2, y, t, c, 1);
}

static void paint(hz_window *w) {
    struct state *s = hz->window_data(w);
    int ww, hh; hz->window_size(w, &ww, &hh);
    hz->fill(w, 0, 0, ww, hh, C_BG);
    bar(w, ww);
    hz->text(w, 14, 7, "QwenRunner", HZ_RGB(255, 255, 255), 1);

    if (s->mode == PICK) {
        hz->text(w, 14, 24, "Chat with a Qwen model, right on this PC", HZ_RGB(240, 226, 255), 1);
        int y = TOP + 18;
        if (!s->n_models) {
            paint_center(w, ww, y + 30, "No Qwen model found yet.", C_INK);
            const char *lines[] = {
                "QwenRunner needs a Qwen model file (.gguf). Put one in",
                "Documents, Downloads or Models, or on a USB drive, then click Look again.",
                "",
                "A good first model: qwen2.5-0.5b-instruct-q8_0.gguf (676 MB)",
                "from huggingface.co/Qwen/Qwen2.5-0.5B-Instruct-GGUF",
                "",
                "It needs about 1 GB of memory, plus the file's own size if",
                "the file is on the RAM disk. Q8_0 and Q4_0 files work.",
            };
            for (int i = 0; i < 8; i++) paint_center(w, ww, y + 70 + i * LINE_H, lines[i], i == 3 || i == 4 ? C_USER : C_DIM);
            hz->button(w, ww / 2 - 60, y + 230, 120, 30, "Look again", 0);
        } else {
            hz->text(w, 24, y, "Pick a model:", C_INK, 1);
            for (int i = 0; i < s->n_models; i++) {
                int ry = y + 26 + i * 34;
                hz->fill(w, 20, ry, ww - 40, 30, i == s->hover ? HZ_RGB(234, 224, 252) : HZ_RGB(255, 255, 255));
                hz->rect(w, 20, ry, ww - 40, 30, C_LINE);
                hz->text(w, 32, ry + 7, base_name(s->models[i]), C_INK, 1);
                char where[160]; scpy(where, sizeof where, s->models[i]);
                where[base_name(s->models[i]) - s->models[i]] = 0;
                hz->text(w, ww - 32 - hz->text_width(where, 1), ry + 7, where, C_DIM, 1);
            }
        }
        return;
    }
    if (s->mode == LOADING) {
        s->load_painted = 1;
        char t[200]; scpy(t, sizeof t, "Loading "); scat(t, sizeof t, base_name(s->path)); scat(t, sizeof t, "...");
        paint_center(w, ww, hh / 2 - 20, t, C_INK);
        paint_center(w, ww, hh / 2 + 4, "This can take a minute, and the screen may stand still while it reads.", C_DIM);
        return;
    }
    if (s->mode == FAILED) {
        paint_center(w, ww, hh / 2 - 40, "This model didn't load:", C_INK);
        paint_center(w, ww, hh / 2 - 16, s->err, HZ_RGB(190, 40, 70));
        hz->button(w, ww / 2 - 60, hh / 2 + 20, 120, 30, "Back", 0);
        return;
    }

    /* the chat */
    char info[160];
    if (s->busy && qw_chat_pending(&s->m)) hz->format(info, sizeof info, "Reading... %d", qw_chat_pending(&s->m));
    else if (s->busy) hz->format(info, sizeof info, "Writing... %d.%d tokens/s", s->tps10 / 10, s->tps10 % 10);
    else if (s->tps10) hz->format(info, sizeof info, "%s - last reply %d.%d tokens/s", s->m.name, s->tps10 / 10, s->tps10 % 10);
    else hz->format(info, sizeof info, "%s - %uM weights, %s", s->m.name, s->m.n_params_m, qw_type_name(s->m.L[0].wq.type));
    hz->text(w, 14, 24, info, HZ_RGB(240, 226, 255), 1);
    hz->button(w, ww - 196, 8, 90, 28, "New chat", 0);
    hz->button(w, ww - 100, 8, 88, 28, "Models", 0);

    int top = TOP, bot = hh - BOTTOM;
    int bw = (ww - 40) * 3 / 4; if (bw < 160) bw = 160;
    int cols = (bw - 24) / 8;
    static int st[1200], ln[1200];
    /* total height */
    int total = 12;
    for (int i = 0; i < s->n_msgs; i++) total += wrap(s->msgs[i].t, s->msgs[i].len, cols, 0, 0, 1200) * LINE_H + 24 + 10;
    s->content_h = total; s->view_h = bot - top;
    int maxs = total - s->view_h; if (maxs < 0) maxs = 0;
    if (s->stick) s->scroll = maxs;
    if (s->scroll > maxs) s->scroll = maxs;
    if (s->scroll < 0) s->scroll = 0;

    if (!s->n_msgs) {
        paint_center(w, ww, top + 60, "Ask Qwen anything.", C_INK);
        paint_center(w, ww, top + 84, "It runs right here on your PC: no internet, nothing sent anywhere.", C_DIM);
        paint_center(w, ww, top + 108, "Small models make mistakes, so check anything important.", C_DIM);
    }
    int y = top + 12 - s->scroll;
    for (int i = 0; i < s->n_msgs; i++) {
        struct msg *m = &s->msgs[i];
        int n = wrap(m->t, m->len, cols, st, ln, 1200);
        int widest = 0;
        for (int k = 0; k < n; k++) if (ln[k] > widest) widest = ln[k];
        int h = n * LINE_H + 24, bwid = widest * 8 + 24;
        if (bwid < 60) bwid = 60;
        int x = m->user ? ww - 20 - bwid : 20;
        if (y + h > top && y < bot) {
            hz_color bg = m->user ? C_USER : C_BOT, fg = m->user ? HZ_RGB(255, 255, 255) : C_INK;
            hz->fill(w, x + 2, y, bwid - 4, h, bg); hz->fill(w, x, y + 2, bwid, h - 4, bg);
            if (!m->user) { hz->rect(w, x, y + 2, 1, h - 4, C_LINE); hz->rect(w, x + bwid - 1, y + 2, 1, h - 4, C_LINE);
                            hz->fill(w, x + 2, y, bwid - 4, 1, C_LINE); hz->fill(w, x + 2, y + h - 1, bwid - 4, 1, C_LINE); }
            for (int k = 0; k < n; k++) {
                int ly = y + 12 + k * LINE_H;
                if (ly + LINE_H <= top || ly >= bot) continue;
                char buf[256]; int l = ln[k] < 255 ? ln[k] : 255;
                for (int c = 0; c < l; c++) buf[c] = m->t[st[k] + c];
                buf[l] = 0;
                hz->text(w, x + 12, ly, buf, fg, 1);
            }
            if (!m->user && s->busy && i == s->n_msgs - 1 && (hz->ms() / 400) % 2) {
                int cx = x + 12 + (n ? ln[n - 1] : 0) * 8;
                hz->fill(w, cx, y + 12 + (n - 1) * LINE_H + 2, 7, 13, C_USER);
            }
        }
        y += h + 10;
    }
    hz->fill(w, 0, 0, ww, TOP, 0);                   /* the bar again, over anything scrolled under it */
    bar(w, ww);
    hz->text(w, 14, 7, "QwenRunner", HZ_RGB(255, 255, 255), 1);
    hz->text(w, 14, 24, info, HZ_RGB(240, 226, 255), 1);
    hz->button(w, ww - 196, 8, 90, 28, "New chat", 0);
    hz->button(w, ww - 100, 8, 88, 28, "Models", 0);

    /* the typing box */
    hz->fill(w, 0, bot, ww, BOTTOM, HZ_RGB(255, 255, 255));
    hz->fill(w, 0, bot, ww, 1, C_LINE);
    hz->fill(w, 14, bot + 12, ww - 124, 32, C_BG);
    hz->rect(w, 14, bot + 12, ww - 124, 32, C_LINE);
    int icols = (ww - 148) / 8, off = s->in_cur > icols ? s->in_cur - icols : 0;
    if (!s->in_len && !s->busy) hz->text(w, 24, bot + 20, "Type a message and press Enter", C_DIM, 1);
    else {
        char buf[256]; int l = 0;
        for (int i = off; i < s->in_len && l < icols && l < 255; i++) buf[l++] = s->input[i];
        buf[l] = 0;
        hz->text(w, 24, bot + 20, buf, C_INK, 1);
    }
    if ((hz->ms() / 530) % 2 == 0) hz->fill(w, 24 + (s->in_cur - off) * 8, bot + 19, 2, 17, C_INK);
    hz->button(w, ww - 100, bot + 12, 86, 32, s->busy ? "Stop" : "Send", 0);
}

/* ---------------------------------------------------------------- doing things */

static void send(struct state *s) {
    if (s->busy || !s->in_len) return;
    s->input[s->in_len] = 0;
    msg_add(s, 1, s->input);
    msg_add(s, 0, "");
    qw_chat_user(&s->m, s->input);
    s->in_len = s->in_cur = 0;
    s->busy = 1; s->stick = 1; s->gen_n = 0; s->gen_t0 = 0;
    s->conv.left = 0;
    hz->redraw();
}

static void stop(struct state *s) {
    if (!s->busy) return;
    qw_chat_stop(&s->m);
    s->busy = 0;
    if (s->n_msgs && !s->msgs[s->n_msgs - 1].len) msg_append(&s->msgs[s->n_msgs - 1], "(stopped)");
    hz->redraw();
}

static void new_chat(struct state *s) {
    if (s->busy) stop(s);
    for (int i = 0; i < s->n_msgs; i++) hz->free(s->msgs[i].t);
    s->n_msgs = 0; s->tps10 = 0;
    qw_chat_reset(&s->m, SYSTEM);
    hz->redraw();
}

static void tick(hz_window *w) {
    struct state *s = hz->window_data(w);
    if (s->mode == LOADING) {
        if (!s->load_painted) { hz->redraw(); return; }   /* let "Loading..." show first: the read takes a while */
        s->load_painted = 0;
        void *data = 0; hz_u32 size = 0;
        if (!hz->file_read(s->path, &data, &size)) { scpy(s->err, sizeof s->err, "QwenRunner couldn't read the file (not enough memory?)"); s->mode = FAILED; hz->redraw(); return; }
        s->file = data; s->file_size = size;
        if (!qw_load(&s->m, data, size, CONTEXT, s->err, sizeof s->err)) {
            qw_free(&s->m); hz->free(s->file); s->file = 0;
            s->mode = FAILED; hz->redraw(); return;
        }
        s->loaded = 1;
        qw_seed(&s->m, hz->random() ^ hz->ms());
        qw_chat_reset(&s->m, SYSTEM);
        s->mode = READY; s->tps10 = 0;
        hz->redraw();
        return;
    }
    if (s->mode != READY) return;
    static hz_u32 blink;
    if (!s->busy) { if (hz->ms() - blink > 500) { blink = hz->ms(); hz->redraw(); } return; }
    hz_u32 t0 = hz->ms();
    char out[128], text[256];
    int changed = 0;
    while (s->busy && hz->ms() - t0 < 40) {
        int r = qw_chat_work(&s->m, out, sizeof out);
        if (r == QW_TEXT) {
            if (!s->gen_t0) s->gen_t0 = hz->ms();
            s->gen_n++;
            qw_to_ascii(&s->conv, out, text, sizeof text);
            struct msg *m = &s->msgs[s->n_msgs - 1];
            if (!m->len) { char *p = text; while (*p == '\n' || *p == ' ') p++; msg_append(m, p); }
            else msg_append(m, text);
            changed = 1;
        } else if (r == QW_DONE || r == QW_IDLE) {
            s->busy = 0; changed = 1;
            struct msg *m = &s->msgs[s->n_msgs - 1];
            while (m->len && (m->t[m->len - 1] == '\n' || m->t[m->len - 1] == ' ')) m->t[--m->len] = 0;
        } else if (r == QW_FULL) {
            s->busy = 0; changed = 1;
            msg_append(&s->msgs[s->n_msgs - 1], "\n\n(This chat is as long as QwenRunner can remember. Click New chat to start fresh.)");
        }
    }
    if (s->gen_t0 && s->gen_n > 1) {
        hz_u32 dt = hz->ms() - s->gen_t0;
        if (dt) s->tps10 = (int)((s->gen_n - 1) * 10000u / dt);
    }
    if (changed || hz->ms() - blink > 400) { blink = hz->ms(); hz->redraw(); }
}

static void key(hz_window *w, int k, int mods) {
    struct state *s = hz->window_data(w);
    (void)mods;
    if (s->mode == PICK) {
        if (k == HZ_KEY_ENTER && s->n_models) start_load(s, s->models[s->hover >= 0 ? s->hover : 0]);
        else if (k == HZ_KEY_DOWN && s->hover < s->n_models - 1) { s->hover++; hz->redraw(); }
        else if (k == HZ_KEY_UP && s->hover > 0) { s->hover--; hz->redraw(); }
        return;
    }
    if (s->mode == FAILED) { if (k == HZ_KEY_ENTER || k == HZ_KEY_ESC) { s->mode = PICK; find_models(s); hz->redraw(); } return; }
    if (s->mode != READY) return;
    if (k == HZ_KEY_ESC) { stop(s); return; }
    if (k == HZ_KEY_ENTER) { send(s); return; }
    if (k == HZ_KEY_PGUP) { s->stick = 0; s->scroll -= s->view_h - LINE_H; hz->redraw(); return; }
    if (k == HZ_KEY_PGDN) { s->scroll += s->view_h - LINE_H; if (s->scroll >= s->content_h - s->view_h) s->stick = 1; hz->redraw(); return; }
    if (k == HZ_KEY_BACKSPACE) { if (s->in_cur > 0) { for (int i = s->in_cur - 1; i < s->in_len - 1; i++) s->input[i] = s->input[i + 1]; s->in_cur--; s->in_len--; } }
    else if (k == HZ_KEY_DELETE) { if (s->in_cur < s->in_len) { for (int i = s->in_cur; i < s->in_len - 1; i++) s->input[i] = s->input[i + 1]; s->in_len--; } }
    else if (k == HZ_KEY_LEFT) { if (s->in_cur > 0) s->in_cur--; }
    else if (k == HZ_KEY_RIGHT) { if (s->in_cur < s->in_len) s->in_cur++; }
    else if (k == HZ_KEY_HOME) s->in_cur = 0;
    else if (k == HZ_KEY_END) s->in_cur = s->in_len;
    else if (k >= 32 && k < 127 && s->in_len < (int)sizeof s->input - 1) {
        for (int i = s->in_len; i > s->in_cur; i--) s->input[i] = s->input[i - 1];
        s->input[s->in_cur++] = (char)k; s->in_len++;
    }
    hz->redraw();
}

static void mouse(hz_window *w, int x, int y, int buttons, int kind) {
    struct state *s = hz->window_data(w);
    int ww, hh; hz->window_size(w, &ww, &hh);
    (void)buttons;
    if (s->mode == PICK) {
        int base = TOP + 18 + 26, row = y >= base ? (y - base) / 34 : -1;
        if (s->n_models && row >= 0 && row < s->n_models && x >= 20 && x < ww - 20) {
            if (kind == HZ_MOUSE_MOVE && s->hover != row) { s->hover = row; hz->redraw(); }
            if (kind == HZ_MOUSE_DOWN) start_load(s, s->models[row]);
        }
        if (!s->n_models && kind == HZ_MOUSE_DOWN && x >= ww / 2 - 60 && x < ww / 2 + 60 && y >= TOP + 248 && y < TOP + 278) {
            find_models(s);
            if (s->n_models == 1) start_load(s, s->models[0]);
            hz->redraw();
        }
        return;
    }
    if (s->mode == FAILED) {
        if (kind == HZ_MOUSE_DOWN && x >= ww / 2 - 60 && x < ww / 2 + 60 && y >= hh / 2 + 20 && y < hh / 2 + 50) { s->mode = PICK; find_models(s); hz->redraw(); }
        return;
    }
    if (s->mode != READY) return;
    if (kind == HZ_WHEEL_UP) { s->stick = 0; s->scroll -= 3 * LINE_H; hz->redraw(); return; }
    if (kind == HZ_WHEEL_DOWN) { s->scroll += 3 * LINE_H; if (s->scroll >= s->content_h - s->view_h) s->stick = 1; hz->redraw(); return; }
    if (kind != HZ_MOUSE_DOWN) return;
    if (y >= 8 && y < 36 && x >= ww - 196 && x < ww - 106) { new_chat(s); return; }
    if (y >= 8 && y < 36 && x >= ww - 100 && x < ww - 12) { stop(s); unload(s); s->mode = PICK; find_models(s); hz->redraw(); return; }
    int bot = hh - BOTTOM;
    if (y >= bot + 12 && y < bot + 44 && x >= ww - 100 && x < ww - 14) { if (s->busy) stop(s); else send(s); return; }
}

static void on_close(hz_window *w) {
    struct state *s = hz->window_data(w);
    unload(s);
    hz->free(s);
}

static const struct hz_handlers handlers = { paint, key, mouse, tick, on_close };

HZ_MAIN {
    struct state *s = hz->alloc(sizeof *s);
    if (!s) { hz->message("QwenRunner", "Not enough memory to start."); return 1; }
    s->hover = 0; s->stick = 1;
    find_models(s);
    s->mode = PICK;
    if (s->n_models == 1) { scpy(s->path, sizeof s->path, s->models[0]); s->mode = LOADING; }
    if (!hz->window_open("QwenRunner", W0, H0, &handlers, s)) { hz->free(s); return 1; }
    return 0;
}
