/* test.c - boots openHorizon machines on Windows and prints the screen (for testing pc.c) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "pc.c"
static void *zalloc(xu32 n) { return calloc(1, n); }
static void show(struct pc *p) {
    const xu8 *v = pc_screen(p);
    if (!v) { puts("(no screen)"); return; }
    for (int r = 0; r < 25; r++) { char line[81]; for (int c = 0; c < 80; c++) { xu8 ch = v[(r * 80 + c) * 2]; line[c] = ch >= 32 && ch < 127 ? (char)ch : (ch ? '#' : ' '); } line[80] = 0; int e = 80; while (e && line[e-1] == ' ') line[--e] = 0; printf("|%s\n", line); }
}
static const xu8 sc_of[128] = { ['a']=0x1E,['b']=0x30,['c']=0x2E,['d']=0x20,['e']=0x12,['f']=0x21,['g']=0x22,['h']=0x23,['i']=0x17,['j']=0x24,['k']=0x25,['l']=0x26,['m']=0x32,['n']=0x31,['o']=0x18,['p']=0x19,['q']=0x10,['r']=0x13,['s']=0x1F,['t']=0x14,['u']=0x16,['v']=0x2F,['w']=0x11,['x']=0x2D,['y']=0x15,['z']=0x2C,[' ']=0x39,['\n']=0x1C };
static void type(struct pc *p, const char *s) { for (; *s; s++) { xu8 k = sc_of[(int)*s]; pc_key(p, k); pc_key(p, k | 0x80); } }
int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb"); if (!f) return 1;
    static xu8 iso[2 << 20]; xu32 n = (xu32)fread(iso, 1, sizeof iso, f); fclose(f);
    int count = argc > 2 ? atoi(argv[2]) : 1;
    pc_tables();
    xu8 *rom = malloc(65536); pc_rom_make(rom);
    struct pc *m = calloc((size_t)count, sizeof *m);
    for (int i = 0; i < count; i++) { m[i].alloc = zalloc; m[i].rom = rom; m[i].iso = iso; m[i].iso_size = n; int ck[6] = {2026,12,18,12,0,0}; memcpy(m[i].clock, ck, sizeof ck); pc_reset(&m[i]); }
    clock_t t0 = clock(); int typed = 0; xu64 total = 0;
    for (int round = 0; round < 4000; round++) {
        int ready = 0;
        for (int i = 0; i < count; i++) { if (m[i].state <= PC_PROMPT) total += pc_run(&m[i], 200000); if (pc_at_prompt(&m[i])) ready++; }
        if (ready == count && !typed) { for (int i = 0; i < count; i++) type(&m[i], "ver\n"); typed = round; printf("all at prompt after round %d, %.2fs\n", round, (double)(clock()-t0)/CLOCKS_PER_SEC); }
        if (typed && round > typed + 20) break;
        if (m[0].state >= PC_OFF) break;
    }
    double s = (double)(clock() - t0) / CLOCKS_PER_SEC;
    printf("state %d why '%s' eip %08X virtual %.2fs worked %llu, %.1f MIPS host, %.2fs\n", m[0].state, m[0].why, m[0].eip, (double)m[0].icount / PC_HZ, (unsigned long long)total, total / s / 1e6, s);
    int ch = 0; for (int i = 0; i < PC_NCHUNK; i++) ch += m[0].mem[i] != 0;
    printf("disk sectors read up to %u (%u KB), memory chunks %d (%d KB)\n", m[0].disk_hi, m[0].disk_hi * 2, ch, ch * 64);
    show(&m[0]);
    return 0;
}
