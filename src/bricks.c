/* Brick Bounce - bounce the ball, clear the bricks. From the HorizonOS Application Store. */
#define HZAPP_APP
#include "../sdk/hzapp.h"

#define W 480
#define H 420
#define COLS 10
#define ROWS 6
#define BW 44
#define BH 16
#define BX0 20
#define BY0 60
#define PW 76
#define PY (H - 34)
#define FP 256                                   /* positions in 1/256 pixel */
#define MAXF 80

struct fleck { int x, y, vx, vy, life; hz_color c; };
struct state {
    signed char hits[ROWS][COLS];               /* hits left; 0 = gone */
    int px, ball_x, ball_y, vx, vy, stuck;       /* stuck: the ball sits on the paddle */
    int score, best, lives, level, left_down, right_down, over;
    hz_u32 last;
    struct fleck f[MAXF];
};
static const hz_color row_col[ROWS] = { HZ_RGB(255, 94, 120), HZ_RGB(255, 150, 80), HZ_RGB(255, 214, 90),
                                        HZ_RGB(120, 220, 130), HZ_RGB(90, 190, 255), HZ_RGB(170, 130, 255) };

static void new_level(struct state *s) {
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) {
        int pattern = (s->level % 3 == 2) ? ((r + c) % 2 == 0) : (s->level % 3 == 1) ? (c != 4 && c != 5) || r > 2 : 1;
        s->hits[r][c] = pattern ? (s->level >= 2 && r < 2 ? 2 : 1) : 0;
    }
    s->stuck = 1;
}
static void reset(struct state *s) {
    s->score = 0; s->lives = 3; s->level = 0; s->over = 0;
    s->px = (W - PW) / 2;
    new_level(s);
}
static void launch(struct state *s) {
    if (!s->stuck) return;
    int speed = 4 * FP + s->level * 40;
    s->stuck = 0;
    s->vx = (hz->random() & 1 ? 1 : -1) * speed / 2;
    s->vy = -speed;
    hz->tone(520, 60, HZ_SQUARE, 0);
}
static void flecks(struct state *s, int x, int y, hz_color c) {
    int n = 0;
    for (int i = 0; i < MAXF && n < 10; i++) if (s->f[i].life <= 0) {
        struct fleck *f = &s->f[i];
        f->x = x * FP; f->y = y * FP;
        f->vx = (int)(hz->random() % 900) - 450; f->vy = -(int)(hz->random() % 500) - 100;
        f->life = 30 + (int)(hz->random() % 20); f->c = c; n++;
    }
}

static void paint(hz_window *w) {
    struct state *s = hz->window_data(w);
    hz->fill(w, 0, 0, W, H, HZ_RGB(16, 18, 34));
    for (int y = 0; y < H; y += 24) hz->fill(w, 0, y, W, 1, HZ_RGB(22, 25, 46));   /* a faint grid */
    char top[80];
    hz->format(top, sizeof top, "Score %d", s->score);
    hz->text(w, 16, 16, top, HZ_RGB(230, 232, 255), 1);
    hz->format(top, sizeof top, "Level %d", s->level + 1);
    hz->text(w, (W - hz->text_width(top, 1)) / 2, 16, top, HZ_RGB(160, 166, 210), 1);
    for (int i = 0; i < s->lives; i++) hz->circle(w, W - 24 - i * 18, 24, 6, HZ_RGB(255, 110, 140), 1);
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) {
        if (!s->hits[r][c]) continue;
        int x = BX0 + c * BW, y = BY0 + r * BH;
        hz_color col = row_col[r];
        hz->fill(w, x + 1, y + 1, BW - 2, BH - 2, col);
        hz->fill(w, x + 1, y + 1, BW - 2, 3, ((col >> 1) & 0x7F7F7F) + 0x808080);   /* a lighter edge on top */
        if (s->hits[r][c] > 1) hz->rect(w, x + 3, y + 3, BW - 6, BH - 6, HZ_RGB(255, 255, 255));
    }
    for (int i = 0; i < MAXF; i++) if (s->f[i].life > 0) hz->fill(w, s->f[i].x / FP, s->f[i].y / FP, 3, 3, s->f[i].c);
    hz_color acc = hz->accent();
    hz->fill(w, s->px + 4, PY, PW - 8, 10, acc);
    hz->circle(w, s->px + 5, PY + 5, 5, acc, 1);
    hz->circle(w, s->px + PW - 6, PY + 5, 5, acc, 1);
    hz->circle(w, s->ball_x / FP, s->ball_y / FP, 6, HZ_RGB(255, 255, 255), 1);
    const char *msg = s->over == 1 ? "Game over - click to play again" : s->over == 2 ? "You cleared every level!" :
                      s->stuck ? "Click or press Space to launch" : 0;
    if (msg) hz->text(w, (W - hz->text_width(msg, 1)) / 2, H / 2 + 20, msg, HZ_RGB(230, 232, 255), 1);
    if (s->best) { hz->format(top, sizeof top, "Best %d", s->best); hz->text(w, 16, H - 20, top, HZ_RGB(90, 96, 140), 1); }
}

static void step(struct state *s) {
    if (s->left_down) s->px -= 7;
    if (s->right_down) s->px += 7;
    if (s->px < 0) s->px = 0;
    if (s->px > W - PW) s->px = W - PW;
    for (int i = 0; i < MAXF; i++) if (s->f[i].life > 0) { struct fleck *f = &s->f[i]; f->x += f->vx; f->y += f->vy; f->vy += 30; f->life--; }
    if (s->over) return;
    if (s->stuck) { s->ball_x = (s->px + PW / 2) * FP; s->ball_y = (PY - 7) * FP; return; }
    /* move in small steps so the ball never skips through a brick */
    for (int k = 0; k < 4; k++) {
        s->ball_x += s->vx / 4; s->ball_y += s->vy / 4;
        int bx = s->ball_x / FP, by = s->ball_y / FP;
        if (bx < 6) { s->ball_x = 6 * FP; s->vx = -s->vx; hz->tone(300, 20, HZ_SQUARE, 0); }
        if (bx > W - 6) { s->ball_x = (W - 6) * FP; s->vx = -s->vx; hz->tone(300, 20, HZ_SQUARE, 0); }
        if (by < 42) { s->ball_y = 42 * FP; s->vy = -s->vy; hz->tone(300, 20, HZ_SQUARE, 0); }
        if (s->vy > 0 && by + 6 >= PY && by < PY + 8 && bx >= s->px - 4 && bx <= s->px + PW + 4) {
            int off = bx - (s->px + PW / 2);                 /* where it hit the paddle sets the angle */
            int speed = 4 * FP + s->level * 40 + s->score / 4;
            if (speed > 8 * FP) speed = 8 * FP;
            s->vx = off * speed / (PW / 2) * 3 / 4;
            s->vy = -speed;
            if (s->vx > -FP / 2 && s->vx < FP / 2) s->vx = s->vx < 0 ? -FP / 2 : FP / 2;
            s->ball_y = (PY - 7) * FP;
            hz->tone(440, 40, HZ_TRIANGLE, 0);
        }
        int c = (bx - BX0) / BW, r = (by - BY0) / BH;
        if (bx >= BX0 && by >= BY0 && c >= 0 && c < COLS && r >= 0 && r < ROWS && s->hits[r][c]) {
            int cx = BX0 + c * BW + BW / 2, cy = BY0 + r * BH + BH / 2;
            int dx = bx - cx, dy = by - cy;
            if ((dx < 0 ? -dx : dx) * BH > (dy < 0 ? -dy : dy) * BW) s->vx = -s->vx; else s->vy = -s->vy;
            s->ball_x -= s->vx / 4; s->ball_y -= s->vy / 4;
            if (--s->hits[r][c] == 0) { s->score += 10 * (ROWS - r); flecks(s, cx, cy, row_col[r]); hz->tone(660 + (ROWS - r) * 80, 50, HZ_TRIANGLE, 0); }
            else hz->tone(220, 50, HZ_SQUARE, 0);
            if (s->score > s->best) s->best = s->score;
            int left = 0;
            for (int rr = 0; rr < ROWS; rr++) for (int cc = 0; cc < COLS; cc++) left += s->hits[rr][cc] != 0;
            if (!left) {
                s->level++;
                hz->tone(523, 120, HZ_TRIANGLE, 0); hz->tone(659, 120, HZ_TRIANGLE, 130); hz->tone(784, 200, HZ_TRIANGLE, 260);
                if (s->level >= 9) s->over = 2; else new_level(s);
                return;
            }
            break;
        }
        if (by > H + 10) {
            s->lives--;
            hz->tone(160, 300, HZ_SAW, 0);
            if (s->lives <= 0) s->over = 1; else s->stuck = 1;
            return;
        }
    }
}
static void tick(hz_window *w) {
    struct state *s = hz->window_data(w);
    hz_u32 now = hz->ms();
    if (now - s->last < 16) return;
    s->last = now;
    step(s);
    hz->redraw();
    (void)w;
}
static void mouse(hz_window *w, int x, int y, int buttons, int kind) {
    (void)y; (void)buttons;
    struct state *s = hz->window_data(w);
    if (kind == HZ_MOUSE_MOVE || kind == HZ_MOUSE_DOWN) s->px = x - PW / 2;
    if (kind == HZ_MOUSE_DOWN || kind == HZ_DOUBLE_CLICK) { if (s->over) reset(s); else launch(s); }
}
static void key(hz_window *w, int k, int mods) {
    (void)mods;
    struct state *s = hz->window_data(w);
    if (k == HZ_KEY_ESC) { hz->window_close(w); return; }
    if (k == HZ_KEY_LEFT) { s->px -= 28; s->left_down = 0; }
    if (k == HZ_KEY_RIGHT) { s->px += 28; s->right_down = 0; }
    if (k == ' ' || k == HZ_KEY_ENTER || k == HZ_KEY_UP) { if (s->over) reset(s); else launch(s); }
}
static void closed(hz_window *w) { hz->free(hz->window_data(w)); }

HZ_MAIN {
    struct state *s = hz->alloc(sizeof *s);
    if (!s) return 1;
    reset(s);
    static const struct hz_handlers h = { paint, key, mouse, tick, closed };
    if (!hz->window_open("Brick Bounce", W, H, &h, s)) { hz->free(s); return 2; }
    return 0;
}
