// A tiny Intel HD Audio driver: finds the sound chip, finds a way from a DAC to the speakers, and keeps a ring of sound playing
typedef struct Pci { H poll[2], mem[2], io[2]; S (*cfgr)(struct Pci *, u32, u32, u64, void *); S (*cfgw)(struct Pci *, u32, u32, u64, void *); H copy;
    S (*map)(struct Pci *, u32, void *, u64 *, u64 *, void **); S (*unmap)(struct Pci *, void *);
    S (*alloc)(struct Pci *, u32, u32, u64, void **, u64); S (*free)(struct Pci *, u64, void *); H flush, where;
    S (*attr)(struct Pci *, u32, u64, u64 *); } Pci;
#define RING 0x40000u                                   // about 1.5 seconds
#define AHEAD 0x15000u                                  // how much of it to keep filled: about half a second
static struct { Pci *pci; volatile u8 *r, *sd; u8 *dma, *ring; u64 at; void *map; u32 wp, last, cgctl; u64 played, filled, base; u8 cad, dead; } au;
#define R8(o)  (*(volatile u8 *)(au.r + (o)))
#define R16(o) (*(volatile u16 *)(au.r + (o)))
#define R32(o) (*(volatile u32 *)(au.r + (o)))
#define D8(o)  (*(volatile u8 *)(au.sd + (o)))
#define D16(o) (*(volatile u16 *)(au.sd + (o)))
#define D32(o) (*(volatile u32 *)(au.sd + (o)))
#define WAIT(c) ({ int i_ = 0; while (!(c) && i_++ < 2000) bs->stall(50); !!(c); })

#ifndef FAKE_CODEC                                      // the test puts a pretend chip here
static u32 verb(u32 nid, u32 v) {                       // ask the chip something, get its answer
    if (au.dead) return 0;
    u32 n = (R16(0x48) + 1) & 255;
    ((volatile u32 *)au.dma)[n] = (u32)au.cad << 28 | nid << 20 | v;
    __asm__ volatile("mfence"); R16(0x48) = n;
    if (!WAIT((R16(0x58) & 255) != au.wp)) { au.dead = 1; return 0; }
    au.wp = (au.wp + 1) & 255; R8(0x5D) = 5;
    return ((volatile u32 *)(au.dma + 1024))[au.wp * 2];
}
#endif
#define PARAM(nid, p) verb(nid, 0xF0000 | (p))

static u32 links(u32 nid, u8 *out) {                    // what feeds this part
    u32 len = PARAM(nid, 0x0E), wide = len >> 7 & 1, n = 0, prev = 0; len &= 127;
    for (u32 i = 0; i < len && n < 32; i++) {
        u32 per = wide ? 2 : 4, e = verb(nid, 0xF0200 | (i / per * per)) >> (i % per * (wide ? 16 : 8));
        u32 id = e & (wide ? 0x7FFF : 0x7F);
        if (e & (wide ? 0x8000 : 0x80) && i) for (u32 k = prev + 1; k < id && n < 32; k++) out[n++] = k;      // a range
        if (n < 32) out[n++] = id;
        prev = id;
    }
    return n;
}
static void amp(u32 afg, u32 nid, u32 caps, int in, u32 idx, u32 quieter) {     // unmute, at normal volume
    u32 a = PARAM(caps & 8 ? nid : afg, in ? 0x0D : 0x12), gain = a & 127, down = quieter * 4 / ((a >> 16 & 127) + 1);
    gain = gain > down ? gain - down : 0;
    verb(nid, 0x30000 | (in ? 0x7000 | idx << 8 : 0xB000) | gain);
}
static int path(u32 afg, u32 nid, int deep) {           // from the speaker back to a DAC, opening everything on the way
    u32 caps = PARAM(nid, 9), type = caps >> 20 & 15; u8 from[32];
    if (caps & 1 << 9 || deep > 5 || (deep && type == 4)) return 0;             // digital, lost, or another plug
    if (type == 0) {
        verb(nid, 0x70500); verb(nid, 0x70610); verb(nid, 0x24011);             // stream 1, 44100 Hz, 16 bit, stereo
        if (caps & 4) amp(afg, nid, caps, 0, 0, 6);
        return 1;
    }
    if (type > 4 || type == 1) return 0;
    u32 n = links(nid, from);
    for (u32 i = 0; i < n; i++) if (path(afg, from[i], deep + 1)) {
        verb(nid, 0x70500);
        if (type != 2 && n > 1) verb(nid, 0x70100 | i);
        if (caps & 2 && type != 4) amp(afg, nid, caps, 1, type == 2 || n > 1 ? i : 0, 0);
        if (caps & 4) amp(afg, nid, caps, 0, 0, 0);
        return 1;
    }
    return 0;
}
static int speakers(void) {                             // turn on every speaker and headphone plug this chip has
    int found = 0; u32 fg = PARAM(0, 4);
    for (u32 afg = fg >> 16 & 255, e = afg + (fg & 255); afg < e; afg++) {
        if ((PARAM(afg, 5) & 255) != 1) continue;
        verb(afg, 0x70500); bs->stall(10000);
        u32 w = PARAM(afg, 4);
        for (u32 nid = w >> 16 & 255, end = nid + (w & 255); nid < end && !au.dead; nid++) {
            if ((PARAM(nid, 9) >> 20 & 15) != 4) continue;
            u32 cfg = verb(nid, 0xF1C00), can = PARAM(nid, 0x0C), kind = cfg >> 20 & 15;
            if (cfg >> 30 == 1 || kind > 2 || !(can & 16) || !path(afg, nid, 0)) continue;
            verb(nid, 0x70740 | (kind == 2 ? 0x80 : 0));
            if (can & 1 << 16) verb(nid, 0x70C02);      // the speaker's own amplifier
            found++;
        }
    }
    return found && !au.dead;
}

#ifndef FAKE_CODEC
static Guid gPci = {0x4cf5b200, 0x68b8, 0x4ca5, {0x9e, 0xec, 0xb2, 0x3e, 0x3f, 0x50, 0x02, 0x9a}};

static void audio_off(void) {
    if (!au.pci) return;
    if (au.sd) { D8(0) &= ~2; WAIT(!(D8(0) & 2)); D8(0) |= 1; bs->stall(100); D8(0) &= ~1; }
    R8(0x4C) = 0; R8(0x5C) = 0; bs->stall(1000); R32(8) &= ~1; WAIT(!(R32(8) & 1));     // Linux starts it up fresh
    if (au.cgctl) au.pci->cfgw(au.pci, 2, 0x48, 1, &au.cgctl);
    if (au.map) au.pci->unmap(au.pci, au.map);
    if (au.dma) au.pci->free(au.pci, RING / 4096 + 2, au.dma);
    memset(&au, 0, sizeof au);
}
static void stream(void) {                                // set the output stream up from the start of the ring
    D8(0) &= ~2; D8(0) |= 1; WAIT(D8(0) & 1); D8(0) &= ~1; WAIT(!(D8(0) & 1));
    u32 *bdl = (u32 *)(au.dma + 4096);
    for (u32 i = 0; i < 4; i++) { u64 a = au.at + 8192 + i * (RING / 4); bdl[i * 4] = a; bdl[i * 4 + 1] = a >> 32; bdl[i * 4 + 2] = RING / 4; bdl[i * 4 + 3] = 0; }
    D32(0x18) = au.at + 4096; D32(0x1C) = (au.at + 4096) >> 32; D32(8) = RING; D16(0x0C) = 3; D16(0x12) = 0x4011; D8(2) = 0x10;
    au.played = au.filled = 0; au.last = D32(4) % RING;     // some chips keep the old position after a reset
}
static int audio_try(Pci *pci) {
    u32 id, cls, bar, barhi = 0; u64 size = RING + 8192, old;
    pci->cfgr(pci, 2, 0, 1, &id); pci->cfgr(pci, 2, 8, 1, &cls); pci->cfgr(pci, 2, 0x10, 1, &bar);
    if (cls >> 16 != 0x0403 || bar & 1) return 0;
    if ((bar & 6) == 4) pci->cfgr(pci, 2, 0x14, 1, &barhi);
    if (!(bar & ~15u) && !barhi) return 0;
    pci->attr(pci, 0, 0, &old); if (ERR(pci->attr(pci, 2, 0x600, 0))) return 0;         // memory + DMA on
    au.r = (u8 *)((u64)barhi << 32 | (bar & ~15u));
    if (R32(8) == ~0u) return 0;
    au.pci = pci;
    if ((id & 0xFFFF) == 0x8086) {                      // newer Intel chips can sleep through a reset without this
        u32 v; pci->cfgr(pci, 2, 0x48, 1, &v);
        if (v & 1 << 6) { au.cgctl = v; v &= ~(1u << 6); pci->cfgw(pci, 2, 0x48, 1, &v); }
    }
    if (ERR(pci->alloc(pci, 0, 4, RING / 4096 + 2, (void **)&au.dma, 0))) { au.dma = 0; audio_off(); return 0; }
    if (ERR(pci->map(pci, 2, au.dma, &size, &au.at, &au.map)) || size < RING + 8192) { audio_off(); return 0; }
    memset(au.dma, 0, 8192); au.ring = au.dma + 8192; __builtin_memset(au.ring, 0, RING);
    R32(8) &= ~1; WAIT(!(R32(8) & 1)); bs->stall(1000); R32(8) |= 1;
    if (!WAIT(R32(8) & 1)) { audio_off(); return 0; }
    bs->stall(5000); u32 chips = R16(0x0E); R32(0x20) = 0;
    R8(0x4C) = 0; R8(0x5C) = 0; bs->stall(1000);
    R32(0x40) = au.at; R32(0x44) = au.at >> 32; R8(0x4E) = 2;
    R32(0x50) = au.at + 1024; R32(0x54) = (au.at + 1024) >> 32; R8(0x5E) = 2;
    R16(0x48) = 0; R16(0x4A) = 0x8000; bs->stall(100); R16(0x4A) = 0; bs->stall(100);
    R16(0x58) = 0x8000; R16(0x5A) = 1; R8(0x5C) = 3; R8(0x4C) = 2;       // 3: it flags every answer, and only then can the flag be cleared. No interrupts, INTCTL is 0
    au.wp = R16(0x58) & 255; int ok = 0;
    for (au.cad = 0; au.cad < 15 && !ok; au.cad++) if (chips >> au.cad & 1) { au.dead = 0; ok = speakers(); }
    if (!ok) { audio_off(); return 0; }
    au.sd = au.r + 0x80 + (R16(0) >> 8 & 15) * 0x20;    // the first output stream
    return 1;
}
static int audio_on(void) {
    u64 n = 0; H *all;
    if (ERR(bs->lochandles(2, &gPci, 0, &n, &all))) return 0;
    for (u64 i = 0; i < n; i++) { Pci *p; if (!ERR(bs->handle(all[i], &gPci, (void **)&p)) && audio_try(p)) { bs->free(all); return 1; } }
    bs->free(all); return 0;
}
static u64 audio_pos(void) {                            // bytes that have come out of the speaker so far
    u32 p = D32(4) % RING; au.played += (p + RING - au.last) % RING; au.last = p; return au.played;
}

// The sound file: IMA ADPCM, 4 bits a sample, in blocks that start over on their own. All of it gets unpacked before the video starts
static short *song; static u64 songlen; static u32 volume = 8;
static const short steps[89] = {7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
static int unpack(u8 *file, u64 size) {
    static const signed char move[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
    u32 block = *(u32 *)(file + 4); u8 *p = file + 16, *end = file + size; int v[2] = {0}, at[2] = {0};
    if (*(u32 *)file != 0x53504142 || block < 16 || block % 8 || ERR(bs->alloc(2, size * 4, (void **)&song))) { song = 0; return 0; }
    short *o = song;
    for (u32 left = 0; p + 8 <= end; p += 8) {
        if (!left) {
            for (int c = 0; c < 2; c++) { v[c] = (short)(p[c * 4] | p[c * 4 + 1] << 8); at[c] = p[c * 4 + 2] > 88 ? 88 : p[c * 4 + 2]; *o++ = v[c]; }
            left = block - 8; continue;
        }
        for (int c = 0; c < 2; c++) for (int i = 0; i < 8; i++) {
            u32 n = p[c * 4 + i / 2] >> i % 2 * 4 & 15; int s = steps[at[c]], d = s >> 3;
            if (n & 1) d += s >> 2;
            if (n & 2) d += s >> 1;
            if (n & 4) d += s;
            v[c] += n & 8 ? -d : d; if (v[c] > 32767) v[c] = 32767; if (v[c] < -32768) v[c] = -32768;
            at[c] += move[n & 7]; if (at[c] < 0) at[c] = 0; if (at[c] > 88) at[c] = 88;
            o[i * 2 + c] = v[c];
        }
        o += 16; left -= 8;
    }
    songlen = (u64)(o - song) * 2; return 1;
}
static u32 late;
static void audio_fill(void) {
    u64 want = audio_pos() + AHEAD; short *r = (short *)au.ring; int v = volume * volume;
    if (au.filled < au.played) { if (au.played) late++; au.filled = (au.played + 4096) & ~3ull; }
    for (; au.filled < want; au.filled += 2) { u64 s = au.base + au.filled; r[au.filled % RING / 2] = s < songlen ? song[s / 2] * v / 100 : 0; }
    __asm__ volatile("mfence");
}
static void audio_volume(int by) { if ((int)volume + by >= 0 && volume + by <= 10) volume += by; au.filled = (audio_pos() + 8192) & ~3ull; }
static void audio_start(void) { stream(); audio_fill(); __asm__ volatile("wbinvd"); D8(0) |= 2; }
static void audio_stop(void) { u64 heard = audio_pos() & ~3ull; D8(0) &= ~2; WAIT(!(D8(0) & 2)); au.base += heard; au.played = au.filled = 0; }     // and remember where
#endif
