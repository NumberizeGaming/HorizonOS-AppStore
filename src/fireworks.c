/* Fireworks - an example HorizonOS app. Click to launch a rocket. */
#define HZAPP_APP
#include "../sdk/hzapp.h"

#define MAXP 600
struct particle { int x, y, vx, vy; int life; hz_color c; };   /* positions in 1/256 pixel */
struct rocket { int x, y, vy, target; hz_color c; int alive; };
struct state { struct particle p[MAXP]; struct rocket r[8]; int launched; hz_u32 last, auto_at; };

static const hz_color colors[] = { HZ_RGB(255, 90, 90), HZ_RGB(255, 200, 60), HZ_RGB(110, 220, 255), HZ_RGB(160, 255, 120), HZ_RGB(230, 120, 255), HZ_RGB(255, 255, 255) };

/* sine table for 32 directions, times 256 */
static const short sn[32] = { 0, 50, 98, 142, 181, 213, 237, 251, 256, 251, 237, 213, 181, 142, 98, 50, 0, -50, -98, -142, -181, -213, -237, -251, -256, -251, -237, -213, -181, -142, -98, -50 };

static void launch(struct state *s, hz_window *w, int x, int y) {
    int ww, hh; hz->window_size(w, &ww, &hh);
    for (int i = 0; i < 8; i++) if (!s->r[i].alive) {
        struct rocket *r = &s->r[i];
        r->x = x << 8; r->y = (hh - 4) << 8; r->vy = -(6 << 8) - (int)(hz->random() % 512);
        r->target = y < 20 ? 20 : y; r->c = colors[hz->random() % 6]; r->alive = 1;
        s->launched++;
        hz->tone(300, 120, HZ_NOISE, 0);
        return;
    }
}
static void burst(struct state *s, struct rocket *r) {
    int n = 0;
    for (int i = 0; i < MAXP && n < 64; i++) if (s->p[i].life <= 0) {
        struct particle *p = &s->p[i];
        int dir = n % 32, speed = 256 + (int)(hz->random() % 900);
        p->x = r->x; p->y = r->y;
        p->vx = sn[(dir + 8) % 32] * speed / 256; p->vy = sn[dir] * speed / 256;
        p->life = 60 + (int)(hz->random() % 40);
        p->c = (hz->random() & 3) ? r->c : HZ_RGB(255, 255, 255);
        n++;
    }
    hz->tone(90 + hz->random() % 60, 400, HZ_NOISE, 0);
}

static void paint(hz_window *w) {
    struct state *s = hz->window_data(w);
    int ww, hh; hz->window_size(w, &ww, &hh);
    hz->fill(w, 0, 0, ww, hh, HZ_RGB(8, 10, 30));
    for (int i = 0; i < 8; i++) if (s->r[i].alive) hz->fill(w, s->r[i].x >> 8, s->r[i].y >> 8, 3, 6, HZ_RGB(255, 230, 180));
    for (int i = 0; i < MAXP; i++) if (s->p[i].life > 0) {
        struct particle *p = &s->p[i];
        hz_color c = p->c;
        if (p->life < 30) {                                    /* fade out */
            int k = p->life * 256 / 30;
            c = HZ_RGB(((c >> 16) & 255) * k / 256, ((c >> 8) & 255) * k / 256, (c & 255) * k / 256);
        }
        hz->fill(w, p->x >> 8, p->y >> 8, 2, 2, c);
    }
    char msg[64];
    hz->format(msg, sizeof msg, "Click anywhere!   Rockets: %d", s->launched);
    hz->text(w, 10, 8, msg, HZ_RGB(200, 200, 230), 1);
    hz->text(w, 10, hh - 22, "An example .hzapp - see hos/sdk", HZ_RGB(90, 96, 130), 1);
}
static void tick(hz_window *w) {
    struct state *s = hz->window_data(w);
    hz_u32 now = hz->ms();
    if (now - s->last < 16) return;
    s->last = now;
    int ww, hh; hz->window_size(w, &ww, &hh);
    if (now > s->auto_at) { launch(s, w, 40 + (int)(hz->random() % (ww - 80)), 40 + (int)(hz->random() % (hh / 2))); s->auto_at = now + 2500; }
    for (int i = 0; i < 8; i++) {
        struct rocket *r = &s->r[i];
        if (!r->alive) continue;
        r->y += r->vy;
        r->vy += 8;
        if ((r->y >> 8) <= r->target || r->vy >= 0) { r->alive = 0; burst(s, r); }
    }
    for (int i = 0; i < MAXP; i++) {
        struct particle *p = &s->p[i];
        if (p->life <= 0) continue;
        p->x += p->vx; p->y += p->vy; p->vy += 6;
        p->vx = p->vx * 63 / 64;
        p->life--;
        if ((p->y >> 8) >= hh || (p->x >> 8) < 0 || (p->x >> 8) >= ww) p->life = 0;
    }
    hz->redraw();
}
static void mouse(hz_window *w, int x, int y, int buttons, int kind) {
    (void)buttons;
    struct state *s = hz->window_data(w);
    if (kind == HZ_MOUSE_DOWN || kind == HZ_DOUBLE_CLICK) { launch(s, w, x, y); s->auto_at = hz->ms() + 6000; }
}
static void key(hz_window *w, int k, int mods) {
    (void)mods;
    if (k == HZ_KEY_ESC) hz->window_close(w);
    if (k == ' ') { int ww, hh; hz->window_size(w, &ww, &hh); launch(hz->window_data(w), w, ww / 2, hh / 3); }
}
static void closed(hz_window *w) { hz->free(hz->window_data(w)); }

HZ_MAIN {
    struct state *s = hz->alloc(sizeof *s);
    if (!s) return 1;
    static const struct hz_handlers h = { paint, key, mouse, tick, closed };
    if (!hz->window_open("Fireworks", 560, 400, &h, s)) { hz->free(s); return 2; }
    return 0;
}
