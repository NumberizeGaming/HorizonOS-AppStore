/* pc.c - a small PC, emulated: a 386-class CPU (real and protected mode, no
   paging), memory, and the parts of a PC that openHorizon uses: the BIOS
   (as quick built-in handlers), a CD drive holding an ISO image, the
   interrupt controller, the timer, the clock, the keyboard and a text screen.

   Plain C with no C library. The program that includes this file gives each
   machine a memory allocator (pc.alloc), the ISO image and the time of day.

   Time inside a machine is counted in instructions: 100 million make a
   second ("a 100 MHz CPU"). When a machine waits (HLT, or a tight loop that
   only reads memory) its clock jumps ahead to the next timer tick, so
   waiting costs nothing and only real work is counted. */

#pragma GCC diagnostic ignored "-Wunused-function"

typedef unsigned char xu8;
typedef signed char xi8;
typedef unsigned short xu16;
typedef short xi16;
typedef unsigned int xu32;
typedef int xi32;
typedef unsigned long long xu64;
typedef long long xi64;

#define PC_RAM_MB 32
#define PC_NCHUNK (PC_RAM_MB * 16)            /* 64 KB chunks, made when first written */
#define PC_HZ 100000000u                      /* instructions per virtual second */

enum { ES_, CS_, SS_, DS_, FS_, GS_ };
enum { PC_RUN, PC_PROMPT, PC_OFF, PC_CRASH };
enum { F_CF = 1, F_PF = 4, F_AF = 0x10, F_ZF = 0x40, F_SF = 0x80, F_TF = 0x100, F_IF = 0x200, F_DF = 0x400, F_OF = 0x800 };

struct pc_seg { xu32 base; xu16 sel; xu8 big; };

struct pc {
    /* the CPU */
    xu32 r[8], eip, fl, cr0, cr2, cr3, cr4;
    struct pc_seg s[6];
    xu32 gdtb, idtb; xu16 gdtl, idtl;
    /* memory */
    xu8 *mem[PC_NCHUNK];
    void *(*alloc)(xu32 n);                  /* zeroed */
    const xu8 *rom;                           /* the BIOS, shared by every machine (pc_rom_make) */
    const xu8 *iso; xu32 iso_size; xu32 disc_sectors;      /* the disc's size; past iso_size it reads as zeros */
    /* time */
    xu64 icount, worked, next_tick;           /* worked: instructions really run (not skipped) */
    xu32 tick_period;
    /* devices */
    xu8 pic_base[2], pic_mask[2], pic_isr[2], pic_irr[2], pic_init[2];
    xu16 pit_div; xu8 pit_lo, pit_flip;
    xu8 cmos_idx;
    xu8 kbq[64]; int kb_head, kb_tail; xu8 kb_data; int kb_full;
    xu8 kb_cfg, kb_cmd;                       /* the 8042 command byte, and a command waiting for its data */
    xu8 crtc_idx; xu16 cursor;
    int bios_row, bios_col;
    int clock[6];                             /* year month day hour min sec, set by the host */
    /* the run */
    int state, shadow, irq_ready, slept;
    xu32 vga_w;                               /* writes to the text screen and cursor moves: "is it alive?" */
    xu32 disk_hi;                             /* the highest CD sector read, plus one */
    char why[80];
    int osz, asz, seg, rep;                   /* the instruction being run */
    xu32 start_eip;
    xu32 spin_eip, spin_w, writes, spins; xu32 io_count, spin_io;
    char serial[200]; int serial_n;
};

/* ---------------------------------------------------------------- memory */

static void pc_crash(struct pc *p, const char *why) {
    if (p->state == PC_CRASH) return;
    p->state = PC_CRASH;
    int i = 0; for (; why[i] && i < (int)sizeof p->why - 1; i++) p->why[i] = why[i];
    p->why[i] = 0;
}

static xu8 *pc_chunk(struct pc *p, xu32 a) {
    xu32 c = a >> 16;
    if (c >= PC_NCHUNK) return 0;
    if (c == 15) return 0;                    /* the BIOS ROM: read-only */
    if (!p->mem[c]) { p->mem[c] = p->alloc(65536); if (!p->mem[c]) { pc_crash(p, "out of memory"); return 0; } }
    return p->mem[c];
}

static xu8 rb(struct pc *p, xu32 a) {
    xu32 c = a >> 16;
    if (c < PC_NCHUNK) { const xu8 *m = c == 15 ? p->rom : p->mem[c]; return m ? m[a & 0xFFFF] : 0; }
    return 0xFF;
}
static void wb(struct pc *p, xu32 a, xu8 v) {
    p->writes++;
    if ((a & ~0x7FFFu) == 0xB8000) p->vga_w++;
    xu8 *m = pc_chunk(p, a);
    if (m) m[a & 0xFFFF] = v;
}
struct __attribute__((packed)) pc_u16p { xu16 v; };
struct __attribute__((packed)) pc_u32p { xu32 v; };
static xu16 rw(struct pc *p, xu32 a) {
    xu32 c = a >> 16;
    if ((a & 0xFFFF) <= 0xFFFE && c < PC_NCHUNK) { const xu8 *m = c == 15 ? p->rom : p->mem[c]; return m ? ((const struct pc_u16p *)(m + (a & 0xFFFF)))->v : 0; }
    return (xu16)(rb(p, a) | rb(p, a + 1) << 8);
}
static xu32 rd(struct pc *p, xu32 a) {
    xu32 c = a >> 16;
    if ((a & 0xFFFF) <= 0xFFFC && c < PC_NCHUNK) { const xu8 *m = c == 15 ? p->rom : p->mem[c]; return m ? ((const struct pc_u32p *)(m + (a & 0xFFFF)))->v : 0; }
    return rw(p, a) | (xu32)rw(p, a + 2) << 16;
}
static void ww(struct pc *p, xu32 a, xu16 v) {
    if ((a & 0xFFFF) <= 0xFFFE) { p->writes++; if ((a & ~0x7FFFu) == 0xB8000) p->vga_w++; xu8 *m = pc_chunk(p, a); if (m) ((struct pc_u16p *)(m + (a & 0xFFFF)))->v = v; return; }
    wb(p, a, (xu8)v); wb(p, a + 1, (xu8)(v >> 8));
}
static void wd(struct pc *p, xu32 a, xu32 v) {
    if ((a & 0xFFFF) <= 0xFFFC) { p->writes++; if ((a & ~0x7FFFu) == 0xB8000) p->vga_w++; xu8 *m = pc_chunk(p, a); if (m) ((struct pc_u32p *)(m + (a & 0xFFFF)))->v = v; return; }
    ww(p, a, (xu16)v); ww(p, a + 2, (xu16)(v >> 16));
}
static xu32 mr(struct pc *p, xu32 a, int sz) { return sz == 1 ? rb(p, a) : sz == 2 ? rw(p, a) : rd(p, a); }
static void mw(struct pc *p, xu32 a, int sz, xu32 v) { if (sz == 1) wb(p, a, (xu8)v); else if (sz == 2) ww(p, a, (xu16)v); else wd(p, a, v); }

/* the text screen, for the host to show */
const xu8 *pc_screen(struct pc *p) { return p->mem[0xB] ? p->mem[0xB] + 0x8000 : 0; }

/* ---------------------------------------------------------------- registers and flags */

static xu8 parity_tab[256];
static void pc_tables(void) {
    for (int i = 0; i < 256; i++) { int b = 0; for (int k = 0; k < 8; k++) b += i >> k & 1; parity_tab[i] = (b & 1) ? 0 : F_PF; }
}

static xu32 mask_of(int sz) { return sz == 1 ? 0xFF : sz == 2 ? 0xFFFF : 0xFFFFFFFFu; }
static xu32 sign_of(int sz) { return sz == 1 ? 0x80 : sz == 2 ? 0x8000 : 0x80000000u; }

static xu32 reg(struct pc *p, int i, int sz) {
    if (sz == 4) return p->r[i];
    if (sz == 2) return p->r[i] & 0xFFFF;
    return i < 4 ? p->r[i] & 0xFF : (p->r[i - 4] >> 8) & 0xFF;
}
static void setreg(struct pc *p, int i, int sz, xu32 v) {
    if (sz == 4) p->r[i] = v;
    else if (sz == 2) p->r[i] = (p->r[i] & 0xFFFF0000u) | (v & 0xFFFF);
    else if (i < 4) p->r[i] = (p->r[i] & ~0xFFu) | (v & 0xFF);
    else p->r[i - 4] = (p->r[i - 4] & ~0xFF00u) | (v & 0xFF) << 8;
}

static void szp(struct pc *p, xu32 r, int sz) {
    r &= mask_of(sz);
    p->fl &= ~(xu32)(F_ZF | F_SF | F_PF);
    if (!r) p->fl |= F_ZF;
    if (r & sign_of(sz)) p->fl |= F_SF;
    p->fl |= parity_tab[r & 0xFF];
}

/* the 8 ALU operations: add or adc sbb and sub xor cmp */
static xu32 alu(struct pc *p, int op, xu32 a, xu32 b, int sz) {
    xu32 m = mask_of(sz), sg = sign_of(sz), r = 0;
    a &= m; b &= m;
    int c = p->fl & F_CF;
    switch (op) {
    case 0: case 2: {
        xu64 t = (xu64)a + b + (op == 2 ? c : 0);
        r = (xu32)t & m;
        p->fl &= ~(xu32)(F_CF | F_OF | F_AF);
        if (t > m) p->fl |= F_CF;
        if ((a ^ r) & (b ^ r) & sg) p->fl |= F_OF;
        if ((a ^ b ^ r) & 0x10) p->fl |= F_AF;
        break;
    }
    case 3: case 5: case 7: {
        xu64 t = (xu64)b + (op == 3 ? c : 0);
        r = (a - (xu32)t) & m;
        p->fl &= ~(xu32)(F_CF | F_OF | F_AF);
        if ((xu64)a < t) p->fl |= F_CF;
        if ((a ^ b) & (a ^ r) & sg) p->fl |= F_OF;
        if ((a ^ b ^ r) & 0x10) p->fl |= F_AF;
        break;
    }
    case 1: r = a | b; p->fl &= ~(xu32)(F_CF | F_OF | F_AF); break;
    case 4: r = a & b; p->fl &= ~(xu32)(F_CF | F_OF | F_AF); break;
    case 6: r = a ^ b; p->fl &= ~(xu32)(F_CF | F_OF | F_AF); break;
    }
    szp(p, r, sz);
    return r;
}

static int cond(struct pc *p, int cc) {
    xu32 f = p->fl;
    int r;
    switch (cc >> 1) {
    case 0: r = (f & F_OF) != 0; break;
    case 1: r = (f & F_CF) != 0; break;
    case 2: r = (f & F_ZF) != 0; break;
    case 3: r = (f & (F_CF | F_ZF)) != 0; break;
    case 4: r = (f & F_SF) != 0; break;
    case 5: r = (f & F_PF) != 0; break;
    case 6: r = ((f & F_SF) != 0) != ((f & F_OF) != 0); break;
    default: r = (f & F_ZF) || (((f & F_SF) != 0) != ((f & F_OF) != 0)); break;
    }
    return (cc & 1) ? !r : r;
}

/* ---------------------------------------------------------------- fetching and addressing */

static xu8 f8(struct pc *p) { xu8 v = rb(p, p->s[CS_].base + p->eip); p->eip++; return v; }
static xu16 f16(struct pc *p) { xu16 v = rw(p, p->s[CS_].base + p->eip); p->eip += 2; return v; }
static xu32 f32(struct pc *p) { xu32 v = rd(p, p->s[CS_].base + p->eip); p->eip += 4; return v; }
static xu32 fimm(struct pc *p, int sz) { return sz == 1 ? f8(p) : sz == 2 ? f16(p) : f32(p); }

struct ea { int reg, rm, isreg; xu32 off, lin; };

static void modrm(struct pc *p, struct ea *e) {
    xu8 m = f8(p);
    int mod = m >> 6;
    e->reg = (m >> 3) & 7; e->rm = m & 7;
    if (mod == 3) { e->isreg = 1; return; }
    e->isreg = 0;
    int seg = DS_;
    xu32 off = 0;
    if (p->asz == 2) {
        xu32 *r = p->r;
        switch (e->rm) {
        case 0: off = r[3] + r[6]; break;
        case 1: off = r[3] + r[7]; break;
        case 2: off = r[5] + r[6]; seg = SS_; break;
        case 3: off = r[5] + r[7]; seg = SS_; break;
        case 4: off = r[6]; break;
        case 5: off = r[7]; break;
        case 6: if (mod == 0) off = f16(p); else { off = r[5]; seg = SS_; } break;
        case 7: off = r[3]; break;
        }
        if (mod == 1) off += (xu32)(xi32)(xi8)f8(p);
        else if (mod == 2) off += f16(p);
        off &= 0xFFFF;
    } else {
        if (e->rm == 4) {
            xu8 sib = f8(p);
            int sc = sib >> 6, ix = (sib >> 3) & 7, bs = sib & 7;
            if (bs == 5 && mod == 0) off = f32(p);
            else { off = p->r[bs]; if (bs == 4 || bs == 5) seg = SS_; }
            if (ix != 4) off += p->r[ix] << sc;
        } else if (e->rm == 5 && mod == 0) off = f32(p);
        else { off = p->r[e->rm]; if (e->rm == 5) seg = SS_; }
        if (mod == 1) off += (xu32)(xi32)(xi8)f8(p);
        else if (mod == 2) off += f32(p);
    }
    if (p->seg >= 0) seg = p->seg;
    e->off = off;
    e->lin = p->s[seg].base + off;
}

static xu32 rm_get(struct pc *p, struct ea *e, int sz) { return e->isreg ? reg(p, e->rm, sz) : mr(p, e->lin, sz); }
static void rm_set(struct pc *p, struct ea *e, int sz, xu32 v) { if (e->isreg) setreg(p, e->rm, sz, v); else mw(p, e->lin, sz, v); }

/* ---------------------------------------------------------------- the stack */

static xu32 sp_get(struct pc *p) { return p->s[SS_].big ? p->r[4] : (p->r[4] & 0xFFFF); }
static void sp_add(struct pc *p, xi32 d) {
    if (p->s[SS_].big) p->r[4] += (xu32)d;
    else p->r[4] = (p->r[4] & 0xFFFF0000u) | ((p->r[4] + (xu32)d) & 0xFFFF);
}
static void push(struct pc *p, int sz, xu32 v) { sp_add(p, -sz); mw(p, p->s[SS_].base + sp_get(p), sz, v); }
static xu32 pop(struct pc *p, int sz) { xu32 v = mr(p, p->s[SS_].base + sp_get(p), sz); sp_add(p, sz); return v; }

/* ---------------------------------------------------------------- segments */

static void load_seg(struct pc *p, int s, xu16 sel) {
    p->s[s].sel = sel;
    if (!(p->cr0 & 1)) { p->s[s].base = (xu32)sel << 4; if (s == CS_) p->s[s].big = 0; return; }
    if ((sel & ~7u) == 0) { p->s[s].base = 0; return; }
    xu32 d = p->gdtb + (sel & ~7u);
    xu32 lo = rd(p, d), hi = rd(p, d + 4);
    p->s[s].base = (lo >> 16) | (hi & 0xFF) << 16 | (hi & 0xFF000000u);
    p->s[s].big = (hi >> 22) & 1;
}

/* ---------------------------------------------------------------- interrupts */

static void interrupt(struct pc *p, int n, int has_err, xu32 err) {
    if (p->cr0 & 1) {
        if ((xu32)n * 8 + 7 > p->idtl) { pc_crash(p, "an interrupt with no handler (triple fault)"); return; }
        xu32 g = p->idtb + (xu32)n * 8;
        xu32 lo = rd(p, g), hi = rd(p, g + 4);
        if (!(hi & 0x8000)) { pc_crash(p, "an interrupt with no handler (triple fault)"); return; }
        int sz = (hi & 0x800) ? 4 : 2;
        push(p, sz, p->fl); push(p, sz, p->s[CS_].sel); push(p, sz, p->eip);
        if (has_err) push(p, sz, err);
        if (((hi >> 8) & 0xF) == 0xE || ((hi >> 8) & 0xF) == 0x6) p->fl &= ~(xu32)F_IF;
        p->fl &= ~(xu32)F_TF;
        load_seg(p, CS_, (xu16)(lo >> 16));
        p->eip = (lo & 0xFFFF) | (hi & 0xFFFF0000u);
        if (sz == 2) p->eip &= 0xFFFF;
    } else {
        push(p, 2, p->fl); push(p, 2, p->s[CS_].sel); push(p, 2, p->eip);
        p->fl &= ~(xu32)(F_IF | F_TF);
        xu32 v = rd(p, (xu32)n * 4);
        load_seg(p, CS_, (xu16)(v >> 16));
        p->eip = v & 0xFFFF;
    }
}

static void fault(struct pc *p, int n, const char *why) {
    if (!p->why[0]) { int i = 0; for (; why[i] && i < (int)sizeof p->why - 1; i++) p->why[i] = why[i]; p->why[i] = 0; }
    p->eip = p->start_eip;
    interrupt(p, n, n == 13 || n == 14 || n == 8 || (n >= 10 && n <= 12) || n == 17, 0);
}

static void pic_update(struct pc *p) {
    xu8 pend = p->pic_irr[0] & ~p->pic_mask[0];
    p->irq_ready = 0;
    for (int i = 0; i < 8; i++) {
        if (p->pic_isr[0] & (1 << i)) return;        /* something as important is being handled */
        if (pend & (1 << i)) { p->irq_ready = 1; return; }
    }
}
static void irq(struct pc *p, int n) { p->pic_irr[0] |= (xu8)(1 << n); pic_update(p); }

static void deliver_irq(struct pc *p) {
    xu8 pend = p->pic_irr[0] & ~p->pic_mask[0];
    for (int i = 0; i < 8; i++) {
        if (pend & (1 << i)) {
            p->pic_irr[0] &= (xu8)~(1 << i); p->pic_isr[0] |= (xu8)(1 << i);
            pic_update(p);
            interrupt(p, p->pic_base[0] + i, 0, 0);
            return;
        }
    }
}

static void kb_next(struct pc *p) {
    if (p->kb_full || p->kb_head == p->kb_tail) return;
    p->kb_data = p->kbq[p->kb_tail]; p->kb_tail = (p->kb_tail + 1) & 63;
    p->kb_full = 1;
    irq(p, 1);
}

/* a key on the machine's keyboard (scancode set 1) */
void pc_key(struct pc *p, xu8 sc) {
    int n = (p->kb_head + 1) & 63;
    if (n == p->kb_tail) return;
    p->kbq[p->kb_head] = sc; p->kb_head = n;
    kb_next(p);
}

/* ---------------------------------------------------------------- I/O ports */

static xu8 bcd(int v) { return (xu8)((v / 10) << 4 | v % 10); }

static xu32 port_in(struct pc *p, xu16 port, int sz) {
    p->io_count++;
    switch (port) {
    case 0x20: return p->pic_irr[0];
    case 0x21: return p->pic_mask[0];
    case 0xA0: return 0;
    case 0xA1: return p->pic_mask[1];
    case 0x40: { xu32 left = (xu32)(p->next_tick - p->icount); xu32 c = left / 100 * 1193 / 1000; return c & 0xFF; }
    case 0x60: { xu8 v = p->kb_data; p->kb_full = 0; kb_next(p); return v; }
    case 0x64: return p->kb_full ? 1 : 0;
    case 0x71: {
        switch (p->cmos_idx & 0x7F) {
        case 0: return bcd(p->clock[5]); case 2: return bcd(p->clock[4]); case 4: return bcd(p->clock[3]);
        case 7: return bcd(p->clock[2]); case 8: return bcd(p->clock[1]); case 9: return bcd(p->clock[0] % 100);
        case 0x0A: return 0x26; case 0x0B: return 0x02; case 0x32: return bcd(p->clock[0] / 100);
        }
        return 0;
    }
    case 0x92: return 2;
    case 0x3D5: return p->crtc_idx == 0x0E ? p->cursor >> 8 : p->crtc_idx == 0x0F ? (p->cursor & 0xFF) : 0;
    case 0x3FD: return 0x60;
    case 0x3DA: return 0;
    case 0xCFC: return 0xFFFFFFFFu;
    }
    return sz == 1 ? 0xFF : sz == 2 ? 0xFFFF : 0xFFFFFFFFu;
}

static void port_out(struct pc *p, xu16 port, int sz, xu32 v) {
    p->io_count++;
    (void)sz;
    switch (port) {
    case 0x20: case 0xA0: {
        int c = port == 0xA0;
        if (v & 0x10) { p->pic_init[c] = 1; p->pic_isr[c] = 0; p->pic_irr[c] = c ? p->pic_irr[c] : p->pic_irr[c]; }
        else if ((v & 0x18) == 0 && (v & 0x20)) {            /* end of interrupt */
            for (int i = 0; i < 8; i++) if (p->pic_isr[c] & (1 << i)) { p->pic_isr[c] &= (xu8)~(1 << i); break; }
        }
        pic_update(p);
        break;
    }
    case 0x21: case 0xA1: {
        int c = port == 0xA1;
        if (p->pic_init[c] == 1) { p->pic_base[c] = (xu8)(v & 0xF8); p->pic_init[c] = 2; }
        else if (p->pic_init[c] == 2) p->pic_init[c] = 3;
        else if (p->pic_init[c] == 3) p->pic_init[c] = 0;
        else p->pic_mask[c] = (xu8)v;
        pic_update(p);
        break;
    }
    case 0x43: p->pit_flip = 0; break;
    case 0x40:
        if (!p->pit_flip) { p->pit_lo = (xu8)v; p->pit_flip = 1; }
        else {
            p->pit_flip = 0;
            p->pit_div = (xu16)(p->pit_lo | (v & 0xFF) << 8);
            xu32 d = p->pit_div ? p->pit_div : 65536;
            p->tick_period = d * 8381 / 100;   /* 100 MHz / 1.193182 MHz = 83.81 */
            p->next_tick = p->icount + p->tick_period;
        }
        break;
    case 0x70: p->cmos_idx = (xu8)v; break;
    case 0x3D4: p->crtc_idx = (xu8)v; break;
    case 0x3D5:
        p->vga_w++;
        if (p->crtc_idx == 0x0E) p->cursor = (xu16)((p->cursor & 0xFF) | (v & 0xFF) << 8);
        else if (p->crtc_idx == 0x0F) p->cursor = (xu16)((p->cursor & 0xFF00) | (v & 0xFF));
        break;
    case 0x3F8: if (p->serial_n < (int)sizeof p->serial - 1) { p->serial[p->serial_n++] = (char)v; p->serial[p->serial_n] = 0; } break;
    case 0x604: case 0xB004: case 0x4004: if (port != 0x4004 || (v & 0x2000)) p->state = PC_OFF; break;
    case 0xCF9: if (v & 4) p->state = PC_OFF; break;
    case 0x64:
        if (v == 0xFE) p->state = PC_OFF;
        else if (v == 0x20) { p->kb_data = p->kb_cfg; p->kb_full = 1; }      /* read the command byte: no interrupt */
        else if (v == 0x60) p->kb_cmd = 0x60;
        else if (v == 0xAA) { p->kb_data = 0x55; p->kb_full = 1; }
        else if (v == 0xAB) { p->kb_data = 0; p->kb_full = 1; }
        break;
    case 0x60:
        if (p->kb_cmd == 0x60) { p->kb_cfg = (xu8)v; p->kb_cmd = 0; }
        else { p->kb_data = 0xFA; p->kb_full = 1; irq(p, 1); }            /* a keyboard command: ACK */
        break;
    }
}

/* ---------------------------------------------------------------- the BIOS */

/* The ROM (F0000-FFFFF): for each interrupt n a handler at F000:n*4 that is
   "0F FF n" (our trap into bios() below) then IRET. An 8x16 font area at
   F000:8000 (left empty: openHorizon only copies it). */
void pc_rom_make(xu8 *rom) {
    for (int i = 0; i < 65536; i++) rom[i] = 0;
    for (int n = 0; n < 256; n++) { rom[n * 4] = 0x0F; rom[n * 4 + 1] = 0xFF; rom[n * 4 + 2] = (xu8)n; rom[n * 4 + 3] = 0xCF; }
    const char *id = "Hundred Horizons BIOS";
    for (int i = 0; id[i]; i++) rom[0xE000 + i] = (xu8)id[i];
}

static void rm_cf(struct pc *p, int on) {                     /* the carry flag the BIOS returns */
    xu32 a = p->s[SS_].base + (p->r[4] & 0xFFFF) + 4;
    xu16 f = rw(p, a);
    ww(p, a, on ? (xu16)(f | F_CF) : (xu16)(f & ~F_CF));
}

static void scr_put(struct pc *p, int row, int col, xu8 ch, xu8 attr) {
    if (row < 0 || row >= 25 || col < 0 || col >= 80) return;
    ww(p, 0xB8000 + (xu32)(row * 80 + col) * 2, (xu16)(ch | attr << 8));
}
static void scr_scroll(struct pc *p, int top, int left, int bottom, int right, int n, xu8 attr) {
    if (n <= 0 || n > bottom - top) n = bottom - top + 1;
    for (int r = top; r <= bottom; r++)
        for (int c = left; c <= right; c++) {
            int from = r + n;
            xu16 v = from <= bottom ? rw(p, 0xB8000 + (xu32)(from * 80 + c) * 2) : (xu16)(' ' | attr << 8);
            ww(p, 0xB8000 + (xu32)(r * 80 + c) * 2, v);
        }
}

static void bios(struct pc *p, int n) {
    xu32 *r = p->r;
    xu8 ah = (xu8)(r[0] >> 8), al = (xu8)r[0];
    if ((n >= 8 && n <= 0x0F) || (n >= 0x70 && n <= 0x77)) {      /* hardware interrupts: acknowledge */
        if (n == 8) wd(p, 0x46C, rd(p, 0x46C) + 1);
        if (n == 9) { (void)port_in(p, 0x60, 1); }
        for (int i = 0; i < 8; i++) if (p->pic_isr[0] & (1 << i)) { p->pic_isr[0] &= (xu8)~(1 << i); break; }
        pic_update(p);
        return;
    }
    switch (n) {
    case 0x10:
        switch (ah) {
        case 0x00: for (int i = 0; i < 2000; i++) ww(p, 0xB8000 + (xu32)i * 2, 0x0720); p->bios_row = p->bios_col = 0; break;
        case 0x02: p->bios_row = (xu8)(r[2] >> 8); p->bios_col = (xu8)r[2]; break;
        case 0x03: setreg(p, 2, 2, (xu32)(p->bios_row << 8 | p->bios_col)); setreg(p, 1, 2, 0x0607); break;
        case 0x06: scr_scroll(p, (xu8)(r[1] >> 8), (xu8)r[1], (xu8)(r[2] >> 8), (xu8)r[2], al, (xu8)(r[3] >> 8)); break;
        case 0x09: {
            int cnt = r[1] & 0xFFFF, pos = p->bios_row * 80 + p->bios_col;
            for (int i = 0; i < cnt && pos + i < 2000; i++) scr_put(p, (pos + i) / 80, (pos + i) % 80, al, (xu8)r[3]);
            break;
        }
        case 0x0E:
            if (al == 13) p->bios_col = 0;
            else if (al == 10) p->bios_row++;
            else if (al == 8) { if (p->bios_col) p->bios_col--; }
            else {
                xu16 old = rw(p, 0xB8000 + (xu32)(p->bios_row * 80 + p->bios_col) * 2);
                scr_put(p, p->bios_row, p->bios_col, al, (xu8)(old >> 8) ? (xu8)(old >> 8) : 7);
                if (++p->bios_col >= 80) { p->bios_col = 0; p->bios_row++; }
            }
            if (p->bios_row >= 25) { scr_scroll(p, 0, 0, 24, 79, 1, 7); p->bios_row = 24; }
            break;
        case 0x11:
            if (al == 0x30) { load_seg(p, ES_, 0xF000); setreg(p, 5, 2, 0x8000); setreg(p, 1, 2, 16); setreg(p, 2, 1, 24); }
            break;
        case 0x0F: setreg(p, 0, 2, 0x5003); setreg(p, 3, 1 + 0, (xu32)(r[3] & 0xFF)); break;
        }
        break;
    case 0x13: {
        int drv = r[2] & 0xFF;
        if (drv != 0xE0) { setreg(p, 0, 2, 0x0100); rm_cf(p, 1); break; }
        if (ah == 0x00) { setreg(p, 0, 2, 0); rm_cf(p, 0); break; }
        if (ah == 0x41) { setreg(p, 3, 2, 0xAA55); setreg(p, 1, 2, 1); setreg(p, 0, 2, 0x3000); rm_cf(p, 0); break; }
        if (ah == 0x48) {
            xu32 b = p->s[DS_].base + (r[6] & 0xFFFF);
            ww(p, b, 0x1E); ww(p, b + 2, 0x74);
            wd(p, b + 4, 0); wd(p, b + 8, 0); wd(p, b + 12, 0);
            wd(p, b + 16, p->disc_sectors ? p->disc_sectors : p->iso_size / 2048); wd(p, b + 20, 0);
            ww(p, b + 24, 2048);
            setreg(p, 0, 2, 0); rm_cf(p, 0); break;
        }
        if (ah == 0x42) {
            xu32 d = p->s[DS_].base + (r[6] & 0xFFFF);
            xu32 cnt = rw(p, d + 2), dst = ((xu32)rw(p, d + 6) << 4) + rw(p, d + 4);
            xu32 lba = rd(p, d + 8);
            if (lba + cnt > p->disk_hi) p->disk_hi = lba + cnt;
            for (xu32 i = 0; i < cnt * 2048; i += 4) {
                xu32 src = lba * 2048 + i, v = 0;
                if (src + 4 <= p->iso_size) v = p->iso[src] | p->iso[src + 1] << 8 | p->iso[src + 2] << 16 | (xu32)p->iso[src + 3] << 24;
                wd(p, dst + i, v);
            }
            p->icount += cnt * 20000;                         /* a CD read takes a little while */
            setreg(p, 0, 2, 0); rm_cf(p, 0); break;
        }
        setreg(p, 0, 2, 0x0100); rm_cf(p, 1);
        break;
    }
    case 0x15:
        if (r[0] == 0xE820 && r[2] == 0x534D4150) {
            static const xu32 map[4][3] = { { 0, 0x9FC00, 1 }, { 0x9FC00, 0x400, 2 }, { 0xF0000, 0x10000, 2 }, { 0x100000, PC_RAM_MB * 0x100000u - 0x100000, 1 } };
            xu32 i = r[3];
            if (i > 3) { rm_cf(p, 1); break; }
            xu32 b = p->s[ES_].base + (r[7] & 0xFFFF);
            wd(p, b, map[i][0]); wd(p, b + 4, 0); wd(p, b + 8, map[i][1]); wd(p, b + 12, 0); wd(p, b + 16, map[i][2]);
            r[0] = 0x534D4150; r[1] = 20; r[3] = i == 3 ? 0 : i + 1;
            rm_cf(p, 0); break;
        }
        if ((r[0] & 0xFFFF) == 0x2401) { setreg(p, 0, 1 + 0, 0); rm_cf(p, 0); break; }
        if ((r[0] & 0xFFFF) == 0xE801) { setreg(p, 0, 2, 15 * 1024); setreg(p, 3, 2, (PC_RAM_MB - 16) * 16); setreg(p, 1, 2, 15 * 1024); setreg(p, 2, 2, (PC_RAM_MB - 16) * 16); rm_cf(p, 0); break; }
        setreg(p, 0, 2, 0x8600); rm_cf(p, 1);
        break;
    case 0x16: setreg(p, 0, 2, 0x1C0D); break;
    case 0x1A: rm_cf(p, 1); break;
    }
}

/* ---------------------------------------------------------------- the machine */

/* switch on: the BIOS has loaded the CD's boot image to 0000:7C00 */
void pc_reset(struct pc *p) {
    for (int i = 0; i < PC_NCHUNK; i++) if (p->mem[i]) { xu8 *m = p->mem[i]; for (int k = 0; k < 65536; k++) m[k] = 0; }
    for (int i = 0; i < 8; i++) p->r[i] = 0;
    p->fl = 0x202; p->cr0 = 0x10; p->cr2 = p->cr3 = p->cr4 = 0;
    for (int i = 0; i < 6; i++) { p->s[i].base = 0; p->s[i].sel = 0; p->s[i].big = 0; }
    p->gdtb = p->idtb = 0; p->gdtl = 0; p->idtl = 0x3FF;
    p->icount = p->worked = 0;
    p->tick_period = 65536u * 8381 / 100; p->next_tick = p->tick_period;
    p->pic_base[0] = 8; p->pic_base[1] = 0x70; p->pic_mask[0] = 0xB8; p->pic_mask[1] = 0x8F;
    p->pic_isr[0] = p->pic_isr[1] = p->pic_irr[0] = p->pic_irr[1] = 0; p->pic_init[0] = p->pic_init[1] = 0;
    p->kb_head = p->kb_tail = 0; p->kb_full = 0; p->kb_cfg = 0x45; p->kb_cmd = 0; p->irq_ready = 0;
    p->state = PC_RUN; p->why[0] = 0; p->serial_n = 0; p->serial[0] = 0; p->shadow = 0;
    p->bios_row = p->bios_col = 0;
    p->spins = 0; p->spin_eip = 0xFFFFFFFFu;
    for (int n = 0; n < 256; n++) wd(p, (xu32)n * 4, 0xF0000000u | (xu32)n * 4);   /* the interrupt table */
    ww(p, 0x413, 639); wb(p, 0x475, 0); ww(p, 0x40E, 0);
    for (int i = 0; i < 2000; i++) ww(p, 0xB8000 + (xu32)i * 2, 0x0720);
    for (xu32 i = 0; i < 2048; i++) wb(p, 0x7C00 + i, 24 * 2048 + i < p->iso_size ? p->iso[24 * 2048 + i] : 0);
    p->eip = 0x7C00; p->r[2] = 0xE0; p->r[4] = 0x7C00;
}

static void shift(struct pc *p, struct ea *e, int sz, int op, xu32 cnt) {
    xu32 m = mask_of(sz), sg = sign_of(sz);
    int bits = sz * 8;
    cnt &= 31;
    if (!cnt) return;
    xu32 v = rm_get(p, e, sz) & m, r = v;
    int cf = 0;
    switch (op) {
    case 0: { int c = (int)(cnt % (xu32)bits); r = c ? ((v << c) | (v >> (bits - c))) & m : v; cf = r & 1;
              p->fl = (p->fl & ~(xu32)F_CF) | (xu32)cf; if (cnt == 1) p->fl = (p->fl & ~(xu32)F_OF) | (((r & sg) != 0) != cf ? F_OF : 0); break; }
    case 1: { int c = (int)(cnt % (xu32)bits); r = c ? ((v >> c) | (v << (bits - c))) & m : v; cf = (r & sg) != 0;
              p->fl = (p->fl & ~(xu32)F_CF) | (xu32)cf; if (cnt == 1) p->fl = (p->fl & ~(xu32)F_OF) | ((((r ^ (r << 1)) & sg) != 0) ? F_OF : 0); break; }
    case 2: case 3: {
        cf = p->fl & F_CF;
        for (xu32 i = 0; i < cnt; i++) {
            if (op == 2) { int nc = (r & sg) != 0; r = ((r << 1) | (xu32)cf) & m; cf = nc; }
            else { int nc = r & 1; r = (r >> 1) | (cf ? sg : 0); cf = nc; }
        }
        p->fl = (p->fl & ~(xu32)(F_CF | F_OF)) | (xu32)cf;
        if (op == 2 && (((r & sg) != 0) != cf)) p->fl |= F_OF;
        if (op == 3 && ((r ^ (r << 1)) & sg)) p->fl |= F_OF;
        break;
    }
    case 4: case 6:
        r = cnt >= (xu32)bits ? 0 : (v << cnt) & m;
        cf = cnt <= (xu32)bits ? (v >> (bits - cnt)) & 1 : 0;
        p->fl = (p->fl & ~(xu32)(F_CF | F_OF)) | (xu32)cf;
        if (((r & sg) != 0) != cf) p->fl |= F_OF;
        szp(p, r, sz);
        break;
    case 5:
        r = cnt >= (xu32)bits ? 0 : v >> cnt;
        cf = (v >> (cnt - 1)) & 1;
        p->fl = (p->fl & ~(xu32)(F_CF | F_OF)) | (xu32)cf;
        if (v & sg) p->fl |= F_OF;
        szp(p, r, sz);
        break;
    case 7: {
        xi32 sv = sz == 1 ? (xi8)v : sz == 2 ? (xi16)v : (xi32)v;
        xu32 c = cnt >= (xu32)bits ? (xu32)bits - 1 : cnt;
        r = (xu32)(sv >> c) & m;
        cf = (sv >> (c - 1)) & 1;
        if (cnt >= (xu32)bits) cf = sv < 0;
        p->fl = (p->fl & ~(xu32)(F_CF | F_OF)) | (xu32)cf;
        szp(p, r, sz);
        break;
    }
    }
    rm_set(p, e, sz, r);
}

/* 64 / 32 bits without a 64-bit division instruction: q and r, or 0 if the quotient doesn't fit */
static int div64(xu32 hi, xu32 lo, xu32 d, xu32 *q, xu32 *rem) {
    if (hi >= d) return 0;
    if (!hi) { *q = lo / d; *rem = lo % d; return 1; }
    xu32 r = hi, qq = 0;
    for (int i = 31; i >= 0; i--) {
        int top = (r >> 31) & 1;
        r = (r << 1) | ((lo >> i) & 1);
        qq <<= 1;
        if (top || r >= d) { r -= d; qq |= 1; }
    }
    *q = qq; *rem = r;
    return 1;
}

static void string_op(struct pc *p, xu8 op, int sz) {
    int a32 = p->asz == 4;
    xu32 cmask = a32 ? 0xFFFFFFFFu : 0xFFFF;
    int src = p->seg >= 0 ? p->seg : DS_;
    xi32 d = (p->fl & F_DF) ? -sz : sz;
    /* rep movs / rep stos going forward: copy whole runs inside one 64 KB chunk at a time */
    while (p->rep && d > 0 && (op == 0xA4 || op == 0xA5 || op == 0xAA || op == 0xAB) && (p->r[1] & cmask)) {
        xu32 cnt = p->r[1] & cmask, si = p->r[6] & cmask, di = p->r[7] & cmask;
        xu32 dl = p->s[ES_].base + di, sl = p->s[src].base + si;
        xu32 n = cnt, room = (0x10000 - (dl & 0xFFFF)) / (xu32)sz;
        if (room < n) n = room;
        if (!a32 && (0x10000 - di) / (xu32)sz < n) n = (0x10000 - di) / (xu32)sz;
        const xu8 *sp = 0;
        if (op <= 0xA5) {
            room = (0x10000 - (sl & 0xFFFF)) / (xu32)sz; if (room < n) n = room;
            if (!a32 && (0x10000 - si) / (xu32)sz < n) n = (0x10000 - si) / (xu32)sz;
            xu32 sc = sl >> 16;
            if (sc >= PC_NCHUNK) break;
            sp = sc == 15 ? p->rom : p->mem[sc];
            if (sp) sp += sl & 0xFFFF;
        }
        if (!n) break;
        xu8 *dp = pc_chunk(p, dl);
        if (!dp) break;
        dp += dl & 0xFFFF;
        xu32 bytes = n * (xu32)sz;
        if (op >= 0xAA) {
            xu32 v = reg(p, 0, sz);
            if (sz == 1) { for (xu32 i = 0; i < bytes; i++) dp[i] = (xu8)v; }
            else if (sz == 2) { for (xu32 i = 0; i < bytes; i += 2) ((struct pc_u16p *)(dp + i))->v = (xu16)v; }
            else { for (xu32 i = 0; i < bytes; i += 4) ((struct pc_u32p *)(dp + i))->v = v; }
        } else if (sp) { for (xu32 i = 0; i < bytes; i++) dp[i] = sp[i]; }      /* forward, like the CPU */
        else { for (xu32 i = 0; i < bytes; i++) dp[i] = 0; }
        p->writes++; if ((dl & ~0x7FFFu) == 0xB8000) p->vga_w++;
        if (op <= 0xA5) p->r[6] = (p->r[6] & ~cmask) | ((si + bytes) & cmask);
        p->r[7] = (p->r[7] & ~cmask) | ((di + bytes) & cmask);
        p->r[1] = (p->r[1] & ~cmask) | ((cnt - n) & cmask);
        p->icount += n;
    }
    for (;;) {
        if (p->rep && !(p->r[1] & cmask)) return;
        xu32 si = p->r[6] & cmask, di = p->r[7] & cmask;
        int stop = 0;
        switch (op) {
        case 0xA4: case 0xA5: mw(p, p->s[ES_].base + di, sz, mr(p, p->s[src].base + si, sz)); si += (xu32)d; di += (xu32)d; break;
        case 0xAA: case 0xAB: mw(p, p->s[ES_].base + di, sz, reg(p, 0, sz)); di += (xu32)d; break;
        case 0xAC: case 0xAD: setreg(p, 0, sz, mr(p, p->s[src].base + si, sz)); si += (xu32)d; break;
        case 0xA6: case 0xA7: alu(p, 7, mr(p, p->s[src].base + si, sz), mr(p, p->s[ES_].base + di, sz), sz); si += (xu32)d; di += (xu32)d; stop = 1; break;
        case 0xAE: case 0xAF: alu(p, 7, reg(p, 0, sz), mr(p, p->s[ES_].base + di, sz), sz); di += (xu32)d; stop = 1; break;
        }
        p->r[6] = (p->r[6] & ~cmask) | (si & cmask);
        p->r[7] = (p->r[7] & ~cmask) | (di & cmask);
        if (!p->rep) return;
        p->r[1] = (p->r[1] & ~cmask) | ((p->r[1] - 1) & cmask);
        p->icount++;
        if (stop && p->rep == 0xF3 && !(p->fl & F_ZF)) return;
        if (stop && p->rep == 0xF2 && (p->fl & F_ZF)) return;
    }
}

static void jump_back_check(struct pc *p, xu32 target) {
    /* a tight loop that only reads memory is waiting for the timer: skip ahead */
    if (target == p->spin_eip && p->writes == p->spin_w && p->io_count == p->spin_io) {
        if (++p->spins > 40 && (p->fl & F_IF)) { p->icount = p->next_tick; p->spins = 0; }
    } else { p->spin_eip = target; p->spins = 0; }
    p->spin_w = p->writes; p->spin_io = p->io_count;
}

static void jmp_rel(struct pc *p, xi32 d) {
    xu32 t = p->eip + (xu32)d;
    if (p->osz == 2) t &= 0xFFFF;
    if (d < 0) jump_back_check(p, t);
    p->eip = t;
}

static const char hexd[] = "0123456789ABCDEF";
static void bad_op(struct pc *p, int op) {
    char w[48] = "unknown instruction 0F00 at 00000000";
    w[20] = op > 0xFF ? '0' : hexd[(op >> 4) & 15]; w[21] = op > 0xFF ? 'F' : hexd[op & 15];
    if (op > 0xFF) { w[22] = hexd[(op >> 4) & 15]; w[23] = hexd[op & 15]; } else { w[22] = ' '; w[23] = ' '; }
    for (int i = 0; i < 8; i++) w[28 + i] = hexd[(p->start_eip >> (28 - i * 4)) & 15];
    fault(p, 6, w);
}

/* one instruction */
static void step(struct pc *p) {
    p->start_eip = p->eip;
    int big = p->s[CS_].big;
    p->osz = p->asz = big ? 4 : 2;
    p->seg = -1; p->rep = 0;
    xu8 op;
    for (;;) {
        op = f8(p);
        if (op == 0x66) p->osz = big ? 2 : 4;
        else if (op == 0x67) p->asz = big ? 2 : 4;
        else if (op == 0x26) p->seg = ES_; else if (op == 0x2E) p->seg = CS_; else if (op == 0x36) p->seg = SS_;
        else if (op == 0x3E) p->seg = DS_; else if (op == 0x64) p->seg = FS_; else if (op == 0x65) p->seg = GS_;
        else if (op == 0xF2 || op == 0xF3) p->rep = op;
        else if (op == 0xF0) { }
        else break;
    }
    int sz = p->osz;
    struct ea e;
    xu32 a, b;
    if (op < 0x40 && (op & 7) < 6) {                               /* the ALU block */
        int aop = op >> 3, kind = op & 7, s = (kind & 1) ? sz : 1;
        switch (kind) {
        case 0: case 1: modrm(p, &e); a = rm_get(p, &e, s); b = reg(p, e.reg, s); a = alu(p, aop, a, b, s); if (aop != 7) rm_set(p, &e, s, a); break;
        case 2: case 3: modrm(p, &e); a = reg(p, e.reg, s); b = rm_get(p, &e, s); a = alu(p, aop, a, b, s); if (aop != 7) setreg(p, e.reg, s, a); break;
        case 4: case 5: b = fimm(p, s); a = alu(p, aop, reg(p, 0, s), b, s); if (aop != 7) setreg(p, 0, s, a); break;
        }
        return;
    }
    switch (op) {
    case 0x06: push(p, sz, p->s[ES_].sel); break;
    case 0x07: load_seg(p, ES_, (xu16)pop(p, sz)); break;
    case 0x0E: push(p, sz, p->s[CS_].sel); break;
    case 0x16: push(p, sz, p->s[SS_].sel); break;
    case 0x17: load_seg(p, SS_, (xu16)pop(p, sz)); p->shadow = 1; break;
    case 0x1E: push(p, sz, p->s[DS_].sel); break;
    case 0x1F: load_seg(p, DS_, (xu16)pop(p, sz)); break;
    case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47:
    case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F: {
        xu32 cf = p->fl & F_CF;
        a = alu(p, op < 0x48 ? 0 : 5, reg(p, op & 7, sz), 1, sz);
        p->fl = (p->fl & ~(xu32)F_CF) | cf;
        setreg(p, op & 7, sz, a);
        break;
    }
    case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
        push(p, sz, reg(p, op & 7, sz)); break;
    case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
        a = pop(p, sz); setreg(p, op & 7, sz, a); break;
    case 0x60: { xu32 t = reg(p, 4, sz); for (int i = 0; i < 8; i++) push(p, sz, i == 4 ? t : reg(p, i, sz)); break; }
    case 0x61: for (int i = 7; i >= 0; i--) { a = pop(p, sz); if (i != 4) setreg(p, i, sz, a); } break;
    case 0x68: push(p, sz, fimm(p, sz)); break;
    case 0x6A: push(p, sz, (xu32)(xi32)(xi8)f8(p)); break;
    case 0x69: case 0x6B: {
        modrm(p, &e);
        xi32 x = sz == 2 ? (xi16)rm_get(p, &e, 2) : (xi32)rm_get(p, &e, 4);
        xi32 y = op == 0x6B ? (xi8)f8(p) : sz == 2 ? (xi16)f16(p) : (xi32)f32(p);
        xi64 t = (xi64)x * y;
        setreg(p, e.reg, sz, (xu32)t);
        int over = sz == 2 ? t != (xi16)t : t != (xi32)t;
        p->fl = (p->fl & ~(xu32)(F_CF | F_OF)) | (over ? F_CF | F_OF : 0);
        break;
    }
    case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
    case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F: {
        xi32 d = (xi8)f8(p);
        if (cond(p, op & 15)) jmp_rel(p, d);
        break;
    }
    case 0x80: case 0x81: case 0x82: case 0x83: {
        int s = op == 0x81 || op == 0x83 ? sz : 1;
        modrm(p, &e);
        a = rm_get(p, &e, s);
        b = op == 0x83 ? (xu32)(xi32)(xi8)f8(p) : fimm(p, s);
        a = alu(p, e.reg, a, b, s);
        if (e.reg != 7) rm_set(p, &e, s, a);
        break;
    }
    case 0x84: case 0x85: { int s = op == 0x85 ? sz : 1; modrm(p, &e); alu(p, 4, rm_get(p, &e, s), reg(p, e.reg, s), s); break; }
    case 0x86: case 0x87: { int s = op == 0x87 ? sz : 1; modrm(p, &e); a = rm_get(p, &e, s); rm_set(p, &e, s, reg(p, e.reg, s)); setreg(p, e.reg, s, a); break; }
    case 0x88: modrm(p, &e); rm_set(p, &e, 1, reg(p, e.reg, 1)); break;
    case 0x89: modrm(p, &e); rm_set(p, &e, sz, reg(p, e.reg, sz)); break;
    case 0x8A: modrm(p, &e); setreg(p, e.reg, 1, rm_get(p, &e, 1)); break;
    case 0x8B: modrm(p, &e); setreg(p, e.reg, sz, rm_get(p, &e, sz)); break;
    case 0x8C: modrm(p, &e); rm_set(p, &e, e.isreg ? sz : 2, p->s[e.reg].sel); break;
    case 0x8D: modrm(p, &e); setreg(p, e.reg, sz, e.off); break;
    case 0x8E: modrm(p, &e); load_seg(p, e.reg, (xu16)rm_get(p, &e, 2)); if (e.reg == SS_) p->shadow = 1; break;
    case 0x8F: modrm(p, &e); a = pop(p, sz); rm_set(p, &e, sz, a); break;
    case 0x90: if (p->rep == 0xF3) { } break;
    case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97:
        a = reg(p, 0, sz); setreg(p, 0, sz, reg(p, op & 7, sz)); setreg(p, op & 7, sz, a); break;
    case 0x98: if (sz == 2) setreg(p, 0, 2, (xu32)(xi32)(xi8)p->r[0]); else p->r[0] = (xu32)(xi32)(xi16)p->r[0]; break;
    case 0x99: if (sz == 2) setreg(p, 2, 2, (p->r[0] & 0x8000) ? 0xFFFF : 0); else p->r[2] = (p->r[0] & 0x80000000u) ? 0xFFFFFFFFu : 0; break;
    case 0x9A: { xu32 off = fimm(p, sz); xu16 sel = f16(p); push(p, sz, p->s[CS_].sel); push(p, sz, p->eip); load_seg(p, CS_, sel); p->eip = off; break; }
    case 0x9C: push(p, sz, p->fl & 0x3F7FD5); break;
    case 0x9D: { xu32 f = pop(p, sz); if (sz == 2) f = (p->fl & 0xFFFF0000u) | (f & 0xFFFF); p->fl = (f & 0x3F7FD5) | 2; break; }
    case 0x9E: p->fl = (p->fl & ~0xD5u) | ((p->r[0] >> 8) & 0xD5); break;
    case 0x9F: setreg(p, 4, 1, (p->fl & 0xD5) | 2); break;
    case 0xA0: case 0xA1: case 0xA2: case 0xA3: {
        int s = (op & 1) ? sz : 1;
        xu32 off = p->asz == 4 ? f32(p) : f16(p);
        xu32 lin = p->s[p->seg >= 0 ? p->seg : DS_].base + off;
        if (op < 0xA2) setreg(p, 0, s, mr(p, lin, s)); else mw(p, lin, s, reg(p, 0, s));
        break;
    }
    case 0xA4: case 0xA5: case 0xA6: case 0xA7: case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF:
        string_op(p, op, (op & 1) ? sz : 1); break;
    case 0xA8: alu(p, 4, p->r[0], f8(p), 1); break;
    case 0xA9: alu(p, 4, p->r[0], fimm(p, sz), sz); break;
    case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6: case 0xB7: setreg(p, op & 7, 1, f8(p)); break;
    case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF: setreg(p, op & 7, sz, fimm(p, sz)); break;
    case 0xC0: case 0xC1: case 0xD0: case 0xD1: case 0xD2: case 0xD3: {
        int s = (op & 1) ? sz : 1;
        modrm(p, &e);
        xu32 cnt = op <= 0xC1 ? f8(p) : op <= 0xD1 ? 1 : (p->r[1] & 0xFF);
        shift(p, &e, s, e.reg, cnt);
        break;
    }
    case 0xC2: { xu16 n = f16(p); p->eip = pop(p, sz); sp_add(p, n); break; }
    case 0xC3: p->eip = pop(p, sz); break;
    case 0xC4: case 0xC5: { modrm(p, &e); xu32 off = mr(p, e.lin, sz); xu16 sel = rw(p, e.lin + (xu32)sz); load_seg(p, op == 0xC4 ? ES_ : DS_, sel); setreg(p, e.reg, sz, off); break; }
    case 0xC6: modrm(p, &e); rm_set(p, &e, 1, f8(p)); break;
    case 0xC7: modrm(p, &e); rm_set(p, &e, sz, fimm(p, sz)); break;
    case 0xC8: { xu16 n = f16(p); xu8 lv = f8(p); push(p, sz, reg(p, 5, sz)); xu32 fp = sp_get(p);
                 for (int i = 1; i < (lv & 31); i++) { /* nested frames: not used */ }
                 setreg(p, 5, sz, fp); sp_add(p, -(xi32)n); break; }
    case 0xC9: if (p->s[SS_].big) p->r[4] = p->r[5]; else setreg(p, 4, 2, p->r[5]); setreg(p, 5, sz, pop(p, sz)); break;
    case 0xCA: case 0xCB: { xu16 n = op == 0xCA ? f16(p) : 0; xu32 off = pop(p, sz); xu16 sel = (xu16)pop(p, sz); load_seg(p, CS_, sel); p->eip = off; sp_add(p, n); break; }
    case 0xCC: interrupt(p, 3, 0, 0); break;
    case 0xCD: interrupt(p, f8(p), 0, 0); break;
    case 0xCF: {
        xu32 off = pop(p, sz); xu16 sel = (xu16)pop(p, sz); xu32 f = pop(p, sz);
        if (sz == 2) f = (p->fl & 0xFFFF0000u) | (f & 0xFFFF);
        load_seg(p, CS_, sel); p->eip = off; p->fl = (f & 0x3F7FD5) | 2;
        break;
    }
    case 0xE0: case 0xE1: case 0xE2: {
        xi32 d = (xi8)f8(p);
        xu32 cm = p->asz == 4 ? 0xFFFFFFFFu : 0xFFFF;
        xu32 c = (p->r[1] - 1) & cm;
        p->r[1] = (p->r[1] & ~cm) | c;
        int go = c != 0;
        if (op == 0xE0) go = go && !(p->fl & F_ZF);
        if (op == 0xE1) go = go && (p->fl & F_ZF);
        if (go) jmp_rel(p, d);
        break;
    }
    case 0xE3: { xi32 d = (xi8)f8(p); if (!(p->r[1] & (p->asz == 4 ? 0xFFFFFFFFu : 0xFFFF))) jmp_rel(p, d); break; }
    case 0xE4: setreg(p, 0, 1, port_in(p, f8(p), 1)); break;
    case 0xE5: setreg(p, 0, sz, port_in(p, f8(p), sz)); break;
    case 0xE6: { xu8 pt = f8(p); port_out(p, pt, 1, p->r[0] & 0xFF); break; }
    case 0xE7: { xu8 pt = f8(p); port_out(p, pt, sz, reg(p, 0, sz)); break; }
    case 0xE8: { xu32 d = fimm(p, sz); push(p, sz, p->eip); p->eip += d; if (sz == 2) p->eip &= 0xFFFF; break; }
    case 0xE9: { xu32 d = fimm(p, sz); jmp_rel(p, sz == 2 ? (xi16)d : (xi32)d); break; }
    case 0xEA: { xu32 off = fimm(p, sz); xu16 sel = f16(p); load_seg(p, CS_, sel); p->eip = off; break; }
    case 0xEB: { xi32 d = (xi8)f8(p); jmp_rel(p, d); break; }
    case 0xEC: setreg(p, 0, 1, port_in(p, (xu16)p->r[2], 1)); break;
    case 0xED: setreg(p, 0, sz, port_in(p, (xu16)p->r[2], sz)); break;
    case 0xEE: port_out(p, (xu16)p->r[2], 1, p->r[0] & 0xFF); break;
    case 0xEF: port_out(p, (xu16)p->r[2], sz, reg(p, 0, sz)); break;
    case 0xF4:
        if (!(p->fl & F_IF)) { p->state = PC_OFF; break; }
        p->icount = p->next_tick;                                  /* sleep until the next tick */
        p->slept = 1;
        break;
    case 0xF5: p->fl ^= F_CF; break;
    case 0xF6: case 0xF7: {
        int s = op == 0xF7 ? sz : 1;
        modrm(p, &e);
        a = rm_get(p, &e, s);
        xu32 m = mask_of(s);
        switch (e.reg) {
        case 0: case 1: alu(p, 4, a, fimm(p, s), s); break;
        case 2: rm_set(p, &e, s, ~a); break;
        case 3: { xu32 fl = p->fl; xu32 r2 = alu(p, 5, 0, a, s); (void)fl; rm_set(p, &e, s, r2); if (a & m) p->fl |= F_CF; else p->fl &= ~(xu32)F_CF; break; }
        case 4: case 5: {
            int over;
            if (s == 1) {
                xu32 t = e.reg == 4 ? (p->r[0] & 0xFF) * a : (xu32)((xi32)(xi8)p->r[0] * (xi8)a);
                setreg(p, 0, 2, t);
                over = e.reg == 4 ? (t >> 8) != 0 : (xi32)(xi16)t != (xi32)(xi8)t;
            } else if (s == 2) {
                xu32 t = e.reg == 4 ? (p->r[0] & 0xFFFF) * a : (xu32)((xi32)(xi16)p->r[0] * (xi16)a);
                setreg(p, 0, 2, t); setreg(p, 2, 2, t >> 16);
                over = e.reg == 4 ? (t >> 16) != 0 : (xi32)t != (xi16)t;
            } else {
                xu64 t = e.reg == 4 ? (xu64)p->r[0] * a : (xu64)((xi64)(xi32)p->r[0] * (xi32)a);
                p->r[0] = (xu32)t; p->r[2] = (xu32)(t >> 32);
                over = e.reg == 4 ? p->r[2] != 0 : (xi64)t != (xi32)t;
            }
            p->fl = (p->fl & ~(xu32)(F_CF | F_OF)) | (over ? F_CF | F_OF : 0);
            break;
        }
        case 6: case 7: {
            if (!a) { fault(p, 0, "division by zero"); return; }
            if (s == 1) {
                xu32 n = p->r[0] & 0xFFFF;
                if (e.reg == 6) { xu32 q = n / a; if (q > 0xFF) { fault(p, 0, "division overflow"); return; } setreg(p, 0, 2, (n % a) << 8 | q); }
                else { xi32 sn = (xi16)n, sd = (xi8)a, q = sn / sd; if (q > 127 || q < -128) { fault(p, 0, "division overflow"); return; } setreg(p, 0, 2, ((xu32)(sn % sd) & 0xFF) << 8 | ((xu32)q & 0xFF)); }
            } else if (s == 2) {
                xu32 n = (p->r[2] & 0xFFFF) << 16 | (p->r[0] & 0xFFFF);
                if (e.reg == 6) { xu32 q = n / a; if (q > 0xFFFF) { fault(p, 0, "division overflow"); return; } setreg(p, 0, 2, q); setreg(p, 2, 2, n % a); }
                else { xi32 sn = (xi32)n, sd = (xi16)a, q = sn / sd; if (q > 32767 || q < -32768) { fault(p, 0, "division overflow"); return; } setreg(p, 0, 2, (xu32)q); setreg(p, 2, 2, (xu32)(sn % sd)); }
            } else {
                xu32 q, rem;
                if (e.reg == 6) { if (!div64(p->r[2], p->r[0], a, &q, &rem)) { fault(p, 0, "division overflow"); return; } }
                else {
                    int nneg = (p->r[2] & 0x80000000u) != 0, dneg = (a & 0x80000000u) != 0;
                    xu32 hi = p->r[2], lo = p->r[0];
                    if (nneg) { lo = ~lo + 1; hi = ~hi + (lo == 0); }
                    xu32 da = dneg ? ~a + 1 : a;
                    if (!div64(hi, lo, da, &q, &rem)) { fault(p, 0, "division overflow"); return; }
                    if (nneg != dneg) { if (q > 0x80000000u) { fault(p, 0, "division overflow"); return; } q = ~q + 1; }
                    else if (q > 0x7FFFFFFFu) { fault(p, 0, "division overflow"); return; }
                    if (nneg) rem = ~rem + 1;
                }
                p->r[0] = q; p->r[2] = rem;
            }
            break;
        }
        }
        break;
    }
    case 0xF8: p->fl &= ~(xu32)F_CF; break;
    case 0xF9: p->fl |= F_CF; break;
    case 0xFA: p->fl &= ~(xu32)F_IF; break;
    case 0xFB: if (!(p->fl & F_IF)) p->shadow = 1; p->fl |= F_IF; break;
    case 0xFC: p->fl &= ~(xu32)F_DF; break;
    case 0xFD: p->fl |= F_DF; break;
    case 0xFE: case 0xFF: {
        int s = op == 0xFF ? sz : 1;
        modrm(p, &e);
        switch (e.reg) {
        case 0: case 1: { xu32 cf = p->fl & F_CF; a = alu(p, e.reg ? 5 : 0, rm_get(p, &e, s), 1, s); p->fl = (p->fl & ~(xu32)F_CF) | cf; rm_set(p, &e, s, a); break; }
        case 2: a = rm_get(p, &e, sz); push(p, sz, p->eip); p->eip = a; break;
        case 3: { xu32 off = mr(p, e.lin, sz); xu16 sel = rw(p, e.lin + (xu32)sz); push(p, sz, p->s[CS_].sel); push(p, sz, p->eip); load_seg(p, CS_, sel); p->eip = off; break; }
        case 4: p->eip = rm_get(p, &e, sz); break;
        case 5: { xu32 off = mr(p, e.lin, sz); xu16 sel = rw(p, e.lin + (xu32)sz); load_seg(p, CS_, sel); p->eip = off; break; }
        case 6: push(p, sz, rm_get(p, &e, sz)); break;
        default: bad_op(p, op);
        }
        break;
    }
    case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF: {
        xu8 m = f8(p);                                              /* x87: only FNINIT and the like */
        if (op == 0xDB && m == 0xE3) break;
        if (op == 0xDB && m == 0xE2) break;
        p->eip--; modrm(p, &e);                                     /* anything else: skip it */
        break;
    }
    case 0x0F: {
        xu8 o2 = f8(p);
        switch (o2) {
        case 0x01: {
            modrm(p, &e);
            switch (e.reg) {
            case 0: ww(p, e.lin, p->gdtl); wd(p, e.lin + 2, p->gdtb); break;
            case 1: ww(p, e.lin, p->idtl); wd(p, e.lin + 2, p->idtb); break;
            case 2: p->gdtl = rw(p, e.lin); p->gdtb = rd(p, e.lin + 2) & (sz == 2 ? 0xFFFFFF : 0xFFFFFFFFu); break;
            case 3: p->idtl = rw(p, e.lin); p->idtb = rd(p, e.lin + 2) & (sz == 2 ? 0xFFFFFF : 0xFFFFFFFFu); break;
            case 4: rm_set(p, &e, 2, p->cr0 & 0xFFFF); break;
            case 6: p->cr0 = (p->cr0 & ~0xFu) | (rm_get(p, &e, 2) & 0xF); break;
            case 7: break;
            default: bad_op(p, 0x100 | o2);
            }
            break;
        }
        case 0x06: p->cr0 &= ~8u; break;
        case 0x09: case 0x08: break;
        case 0x0B: fault(p, 6, "ud2"); break;
        case 0x1F: modrm(p, &e); break;
        case 0x20: { modrm(p, &e); xu32 v = e.reg == 0 ? p->cr0 : e.reg == 2 ? p->cr2 : e.reg == 3 ? p->cr3 : p->cr4; p->r[e.rm] = v; break; }
        case 0x22: {
            modrm(p, &e); xu32 v = p->r[e.rm];
            if (e.reg == 0) { if (v & 0x80000000u) { pc_crash(p, "paging switched on (not emulated)"); break; } p->cr0 = v | 0x10; }
            else if (e.reg == 2) p->cr2 = v; else if (e.reg == 3) p->cr3 = v; else p->cr4 = v;
            break;
        }
        case 0x31: p->r[0] = (xu32)p->icount; p->r[2] = (xu32)(p->icount >> 32); break;
        case 0xA2: {
            xu32 leaf = p->r[0];
            static const char brand[48] = "Hundred Horizons virtual CPU";
            if (leaf == 0) { p->r[0] = 1; p->r[3] = 0x69726F48; p->r[2] = 0x426E6F7A; p->r[1] = 0x68636E65; }   /* "Hori" "zonB" "ench" (EBX EDX ECX) */
            else if (leaf == 1) { p->r[0] = 0x0433; p->r[1] = 0; p->r[2] = 0; p->r[3] = 0x11; }
            else if (leaf == 0x80000000u) { p->r[0] = 0x80000004u; p->r[1] = p->r[2] = p->r[3] = 0; }
            else if (leaf >= 0x80000002u && leaf <= 0x80000004u) {
                const char *s = brand + (leaf - 0x80000002u) * 16;
                for (int i = 0; i < 4; i++) {
                    const char *q = s + i * 4;
                    xu32 v = (xu32)(xu8)q[0] | (xu32)(xu8)q[1] << 8 | (xu32)(xu8)q[2] << 16 | (xu32)(xu8)q[3] << 24;
                    if (i == 0) p->r[0] = v; else if (i == 1) p->r[3] = v; else if (i == 2) p->r[1] = v; else p->r[2] = v;
                }
            } else { p->r[0] = p->r[1] = p->r[2] = p->r[3] = 0; }
            break;
        }
        case 0xA0: push(p, sz, p->s[FS_].sel); break;
        case 0xA1: load_seg(p, FS_, (xu16)pop(p, sz)); break;
        case 0xA8: push(p, sz, p->s[GS_].sel); break;
        case 0xA9: load_seg(p, GS_, (xu16)pop(p, sz)); break;
        case 0xA3: case 0xAB: case 0xB3: case 0xBB: case 0xBA: {
            modrm(p, &e);
            xu32 bit; int kind;
            if (o2 == 0xBA) { bit = f8(p); kind = e.reg - 4; }
            else { bit = reg(p, e.reg, sz); kind = o2 == 0xA3 ? 0 : o2 == 0xAB ? 1 : o2 == 0xB3 ? 2 : 3; }
            xu32 lin = e.lin;
            if (!e.isreg && o2 != 0xBA) { xi32 sb = sz == 2 ? (xi16)bit : (xi32)bit; lin += (xu32)((sb >> 5) * 4); if (sz == 2) lin = e.lin + (xu32)((sb >> 4) * 2); }
            bit &= (xu32)(sz * 8 - 1);
            xu32 v = e.isreg ? reg(p, e.rm, sz) : mr(p, lin, sz);
            p->fl = (p->fl & ~(xu32)F_CF) | ((v >> bit) & 1);
            if (kind == 1) v |= 1u << bit; else if (kind == 2) v &= ~(1u << bit); else if (kind == 3) v ^= 1u << bit;
            if (kind) { if (e.isreg) setreg(p, e.rm, sz, v); else mw(p, lin, sz, v); }
            break;
        }
        case 0xA4: case 0xA5: case 0xAC: case 0xAD: {
            modrm(p, &e);
            xu32 cnt = (o2 == 0xA4 || o2 == 0xAC) ? f8(p) : p->r[1];
            cnt &= 31;
            if (!cnt) break;
            xu32 dst = rm_get(p, &e, sz), src = reg(p, e.reg, sz), r;
            int bits = sz * 8;
            if (o2 <= 0xA5) {
                xu64 t = sz == 4 ? ((xu64)dst << 32 | src) : ((xu64)(dst & 0xFFFF) << 48 | (xu64)(src & 0xFFFF) << 32);
                t <<= cnt; r = sz == 4 ? (xu32)(t >> 32) : (xu32)(t >> 48);
                p->fl = (p->fl & ~(xu32)F_CF) | ((dst >> (bits - cnt)) & 1);
            } else {
                xu64 t = sz == 4 ? ((xu64)src << 32 | dst) : ((xu64)(src & 0xFFFF) << 16 | (dst & 0xFFFF));
                t >>= cnt; r = (xu32)t;
                p->fl = (p->fl & ~(xu32)F_CF) | ((dst >> (cnt - 1)) & 1);
            }
            szp(p, r, sz);
            rm_set(p, &e, sz, r);
            break;
        }
        case 0xAF: {
            modrm(p, &e);
            xi64 t = sz == 2 ? (xi64)(xi16)reg(p, e.reg, 2) * (xi16)rm_get(p, &e, 2) : (xi64)(xi32)p->r[e.reg] * (xi32)rm_get(p, &e, 4);
            setreg(p, e.reg, sz, (xu32)t);
            int over = sz == 2 ? t != (xi16)t : t != (xi32)t;
            p->fl = (p->fl & ~(xu32)(F_CF | F_OF)) | (over ? F_CF | F_OF : 0);
            break;
        }
        case 0xB0: case 0xB1: {
            int s = o2 == 0xB1 ? sz : 1;
            modrm(p, &e);
            a = rm_get(p, &e, s);
            alu(p, 7, reg(p, 0, s), a, s);
            if (p->fl & F_ZF) rm_set(p, &e, s, reg(p, e.reg, s)); else setreg(p, 0, s, a);
            break;
        }
        case 0xB6: modrm(p, &e); setreg(p, e.reg, sz, rm_get(p, &e, 1)); break;
        case 0xB7: modrm(p, &e); setreg(p, e.reg, sz, rm_get(p, &e, 2)); break;
        case 0xBE: modrm(p, &e); setreg(p, e.reg, sz, (xu32)(xi32)(xi8)rm_get(p, &e, 1)); break;
        case 0xBF: modrm(p, &e); setreg(p, e.reg, sz, (xu32)(xi32)(xi16)rm_get(p, &e, 2)); break;
        case 0xBC: case 0xBD: {
            modrm(p, &e);
            a = rm_get(p, &e, sz);
            if (!a) { p->fl |= F_ZF; break; }
            p->fl &= ~(xu32)F_ZF;
            int i;
            if (o2 == 0xBC) { i = 0; while (!(a >> i & 1)) i++; }
            else { i = sz * 8 - 1; while (!(a >> i & 1)) i--; }
            setreg(p, e.reg, sz, (xu32)i);
            break;
        }
        case 0xC0: case 0xC1: {
            int s = o2 == 0xC1 ? sz : 1;
            modrm(p, &e);
            a = rm_get(p, &e, s); b = reg(p, e.reg, s);
            setreg(p, e.reg, s, a);
            rm_set(p, &e, s, alu(p, 0, a, b, s));
            break;
        }
        case 0xC8: case 0xC9: case 0xCA: case 0xCB: case 0xCC: case 0xCD: case 0xCE: case 0xCF: {
            xu32 v = p->r[o2 & 7];
            p->r[o2 & 7] = v >> 24 | (v >> 8 & 0xFF00) | (v << 8 & 0xFF0000) | v << 24;
            break;
        }
        case 0xFF: bios(p, f8(p)); break;                           /* our BIOS trap */
        default:
            if (o2 >= 0x40 && o2 <= 0x4F) { modrm(p, &e); a = rm_get(p, &e, sz); if (cond(p, o2 & 15)) setreg(p, e.reg, sz, a); break; }
            if (o2 >= 0x80 && o2 <= 0x8F) { xu32 d = fimm(p, sz); if (cond(p, o2 & 15)) jmp_rel(p, sz == 2 ? (xi16)d : (xi32)d); break; }
            if (o2 >= 0x90 && o2 <= 0x9F) { modrm(p, &e); rm_set(p, &e, 1, (xu32)cond(p, o2 & 15)); break; }
            bad_op(p, 0x100 | o2);
        }
        break;
    }
    default:
        bad_op(p, op);
    }
}

/* run up to n instructions; returns how many were really run */
xu32 pc_run(struct pc *p, xu32 n) {
    xu32 done = 0;
    p->slept = 0;
    while (done < n && p->state <= PC_PROMPT) {
        if (p->icount >= p->next_tick) {
            p->next_tick += p->tick_period;
            if (p->next_tick <= p->icount) p->next_tick = p->icount + p->tick_period;
            irq(p, 0);
        }
        if (p->irq_ready && (p->fl & F_IF) && !p->shadow) deliver_irq(p);
        p->shadow = 0;
        xu64 before = p->icount;
        step(p);
        if (p->icount == before) p->icount++;
        else if (p->icount < before + 1) p->icount = before + 1;
        done++;
        if (p->slept) break;                                       /* asleep: give the time to the others */
    }
    p->worked += done;
    return done;
}

/* is the screen showing the openHorizon prompt with the cursor after it? */
int pc_at_prompt(struct pc *p) {
    const xu8 *v = pc_screen(p);
    if (!v) return 0;
    int pos = p->cursor;
    if (pos < 4 || pos >= 2000) return 0;
    return v[(pos - 1) * 2] == ' ' && v[(pos - 2) * 2] == '>' && v[(pos - 3) * 2] == '\\' && v[(pos - 4) * 2] == ':';
}
