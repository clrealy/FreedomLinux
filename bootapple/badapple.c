// Plays badapple.bin (see /usr/lib/freedom/badapple-convert) in ASCII, straight from the bootloader. No OS running.
// Space pauses, up and down change the volume. Any other key quits, back to GRUB.    ./bootapple/build.sh builds it
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64;
typedef u64 S; typedef void *H;                         // EFI_STATUS, EFI_HANDLE
#define ERR(s) ((s) >> 63)
typedef struct { u32 a; u16 b, c; u8 d[8]; } Guid;
typedef struct { u64 sig; u32 rev, size, crc, res; } Hdr;
typedef struct { u16 scan, ch; } Key;
typedef struct In { S (*reset)(struct In *, u8); S (*read)(struct In *, Key *); H wait; } In;
typedef struct Out { H reset; S (*print)(struct Out *, u16 *); H test, query, setmode, attr; S (*clear)(struct Out *); H pos; S (*cursor)(struct Out *, u8); } Out;
typedef struct {
    Hdr h; H tpl[2], pages[2], map;
    S (*alloc)(u32, u64, void **); S (*free)(void *);
    H ev[6], proto[3]; S (*handle)(H, Guid *, void **);
    H more[9], exitbs, mono; S (*stall)(u64); S (*watchdog)(u64, u64, u64, u16 *);
    H conn[2], open[3], perhandle; S (*lochandles)(u32, Guid *, void *, u64 *, H **); S (*locate)(Guid *, void *, void **);
} BS;
typedef struct { Hdr h; u16 *vendor; u32 rev, pad; H inh; In *in; H outh; Out *out; H errh; Out *err; H rt; BS *bs; } Sys;
typedef struct { u32 ver, w, h; } Info;
typedef struct { u32 max, mode; Info *info; } GMode;
typedef struct Gop { H query; S (*set)(struct Gop *, u32); S (*blt)(struct Gop *, u32 *, u32, u64, u64, u64, u64, u64, u64, u64); GMode *mode; } Gop;
typedef struct { u32 rev, pad; H parent, st, dev; } Loaded;
typedef struct File { u64 rev; S (*open)(struct File *, struct File **, u16 *, u64, u64); S (*close)(struct File *); H del;
    S (*read)(struct File *, u64 *, void *); H write; S (*getpos)(struct File *, u64 *); S (*setpos)(struct File *, u64); } File;
typedef struct Fs { u64 rev; S (*root)(struct Fs *, File **); } Fs;

static Guid gGop = {0x9042a9de, 0x23dc, 0x4a38, {0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a}};
static Guid gLoaded = {0x5b1b31a1, 0x9562, 0x11d2, {0x8e, 0x3f, 0, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};
static Guid gFs = {0x964e5b22, 0x6459, 0x11d2, {0x8e, 0x39, 0, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};
static const u8 font[95][16] = {
#include "font.h"
};
void *memset(void *d, int c, u64 n) { u8 *p = d; while (n--) *(volatile u8 *)p++ = c; return d; }
void *memcpy(void *d, const void *s, u64 n) { u8 *p = d; const u8 *q = s; while (n--) *(volatile u8 *)p++ = *q++; return d; }

static Sys *st; static BS *bs; static Gop *gop;
static u32 cols, rows, cw, ch, X, Y, *back, *glyphs;    // glyphs: every letter already drawn at this screen's size
static u8 *cells, *lo, *hi;                             // lo / hi: which part of a row changed

static u64 tsc(void) { u32 a, d; __asm__ volatile("lfence; rdtsc" : "=a"(a), "=d"(d)); return (u64)d << 32 | a; }
#include "hda.h"
static S fail(u16 *why) { st->out->print(st->out, why); bs->stall(4000000); return 0; }

static void touch(u32 r, u32 c) { if (c < lo[r]) lo[r] = c; if (c + 1 > hi[r]) hi[r] = c + 1; }
static void letter(u32 r, u32 c, u8 l) {
    if (l < 32 || l > 126) l = ' ';
    u32 *g = glyphs + (u32)(l - 32) * cw * ch, *d = back + (r * ch * cols + c) * cw;
    for (u32 y = 0; y < ch; y++, d += cols * cw, g += cw) for (u32 x = 0; x < cw; x++) d[x] = g[x];
    touch(r, c);
}
static void show(void) {
    for (u32 r = 0; r < rows; r++) {
        if (hi[r] > lo[r]) gop->blt(gop, back, 2, lo[r] * cw, r * ch, X + lo[r] * cw, Y + r * ch, (hi[r] - lo[r]) * cw, ch, cols * cw * 4);
        lo[r] = 255; hi[r] = 0;
    }
}
static void redraw(void) { for (u32 r = 0; r < rows; r++) for (u32 c = 0; c < cols; c++) letter(r, c, cells[r * cols + c]); show(); }

// One frame: only what changed since the last one. Returns 0 if the file is cut off or broken
static u8 *frame(u8 *p, u8 *end) {
    u32 at = 0, all = cols * rows;
    while (p < end) {
        u8 op = *p++; u32 n;
        if (!op) return p;
        if (op >= 0xC0) { at += (op - 0xBF) * 64; continue; }           // skip a lot
        if (op >= 0x80) { at += op - 0x7F; continue; }                  // skip a bit
        n = op >= 0x40 ? op - 0x3F : op;                                // the same letter n times, or n letters
        if (at + n > all || p + (op >= 0x40 ? 1 : n) > end) return 0;
        for (u32 i = 0; i < n; i++, at++) { cells[at] = op >= 0x40 ? *p : p[i]; letter(at / cols, at % cols, cells[at]); }
        p += op >= 0x40 ? 1 : n;
    }
    return 0;
}

static u8 *load(File *root, u16 *name, u64 *size) {     // a whole file into memory
    File *f; u8 *d = 0; u64 got;
    if (ERR(root->open(root, &f, name, 1, 0))) return 0;
    f->setpos(f, ~0ull); f->getpos(f, size); f->setpos(f, 0); got = *size;
    if (*size >= 16 && *size <= 64 << 20 && !ERR(bs->alloc(2, *size, (void **)&d)) && (ERR(f->read(f, &got, d)) || got != *size)) { bs->free(d); d = 0; }
    f->close(f); return d;
}

S efi_main(H me, Sys *sys) {
    st = sys; bs = sys->bs;
    Loaded *li; Fs *fs; File *root; u64 size, ssize = 0, black = 0; u8 *data, *p, *sound; int loud = 0;
    if (ERR(bs->locate(&gGop, 0, (void **)&gop))) return fail(L"No graphics here, so no Bad Apple.\r\n");
    gop->set(gop, gop->mode->mode);                     // GRUB can change the screen without telling the firmware, so set it again
    if (ERR(bs->handle(me, &gLoaded, (void **)&li)) || ERR(bs->handle(li->dev, &gFs, (void **)&fs)) || ERR(fs->root(fs, &root)) ||
        !(data = load(root, L"\\EFI\\badapple\\badapple.bin", &size))) return fail(L"badapple.bin is missing or broken. Run: liberty apple your-video.mp4\r\n");
    sound = load(root, L"\\EFI\\badapple\\badapple.snd", &ssize); root->close(root);
    cols = data[4] | data[5] << 8; rows = data[6] | data[7] << 8;
    u32 fps = data[8], frames = *(u32 *)(data + 12), W = gop->mode->info->w, V = gop->mode->info->h;
    if (*(u32 *)data != 0x4C504142 || !cols || cols > 254 || !rows || rows > 200 || !fps) return fail(L"badapple.bin is broken. Make it again with liberty apple.\r\n");
    cw = W / cols; if (V / rows / 2 < cw) cw = V / rows / 2;
    if (!cw) return fail(L"This screen is too small.\r\n");
    ch = cw * 2; X = (W - cols * cw) / 2; Y = (V - rows * ch) / 2;
    if (ERR(bs->alloc(2, 95ull * cw * ch * 4, (void **)&glyphs)) || ERR(bs->alloc(2, (u64)cols * cw * rows * ch * 4, (void **)&back)) ||
        ERR(bs->alloc(2, cols * rows + 512, (void **)&cells))) return fail(L"Not enough memory.\r\n");
    lo = cells + cols * rows; hi = lo + 256; memset(cells, ' ', cols * rows); memset(lo, 255, 256); memset(hi, 0, 256);
    for (u32 g = 0; g < 95; g++) for (u32 y = 0; y < ch; y++) for (u32 x = 0; x < cw; x++) {     // 4x4 samples a pixel keeps odd sizes smooth
        u32 on = 0;
        for (u32 k = 0; k < 16; k++) on += font[g][((y * 4 + k / 4) * 2 + 1) * 16 / (ch * 8)] >> (7 - ((x * 4 + k % 4) * 2 + 1) * 8 / (cw * 8)) & 1;
        glyphs[g * cw * ch + y * cw + x] = (on * 255 / 16) * 0x010101;
    }
    bs->watchdog(0, 0, 0, 0);                           // or the PC reboots itself after 5 minutes of anime
    st->out->cursor(st->out, 0);
    gop->blt(gop, (u32 *)&black, 0, 0, 0, 0, 0, W, V, 0);
    redraw();
    u64 t = tsc(); bs->stall(100000); u64 sec = (tsc() - t) * 10;
    Key k; while (!ERR(st->in->read(st->in, &k)));      // the Enter that got us here
    if (sound && unpack(sound, ssize) && (loud = audio_on())) audio_start();     // no sound chip it knows: it just plays silent
    p = data + 16; t = tsc(); u64 was = ~0ull, moved = t;
    for (u32 n = 0; n < frames && (p = frame(p, data + size)); ) {
        n++;
        if (tsc() - t < n * sec / fps) show();          // running late? skip drawing this one, catch up
        do {
            if (loud) {                                 // the sound is the clock, so the picture always matches it
                audio_fill();
                u64 b = au.base + au.played, heard = b / 1764 * (sec / 100);
                if (au.played != was) { was = au.played; moved = tsc(); }
                if (tsc() - moved > sec / 2) { t = moved - heard; audio_off(); loud = 0; }      // it's stuck. Don't let it freeze the picture
                else t = tsc() - (heard + b % 1764 * (sec / 100) / 1764);
            }
            if (!ERR(st->in->read(st->in, &k))) {
                if (k.scan == 1 || k.scan == 2) { if (loud) audio_volume(k.scan == 1 ? 1 : -1); continue; }
                if (k.ch != ' ') goto out;
                u64 stop = tsc(); static const char msg[] = "  it's just letters  ";
                if (loud) audio_stop();
                if (cols >= sizeof msg) for (u32 i = 0; i < sizeof msg - 1; i++) letter(rows / 2, (cols - sizeof msg) / 2 + i, msg[i]);
                show();
                while (ERR(st->in->read(st->in, &k))) bs->stall(10000);
                if (k.ch != ' ') goto out;
                redraw(); if (loud) audio_start();
                t += tsc() - stop; moved = tsc();
            }
            bs->stall(1000);
        } while (tsc() - t < n * sec / fps);
    }
out:
#ifdef TEST
    { char d[24]; int i = 0; u32 x = late; do d[i++] = '0' + x % 10; while (x /= 10); while (i--) __asm__ volatile("outb %0, $0xe9" :: "a"(d[i])); }
#endif
    audio_off();
    gop->blt(gop, (u32 *)&black, 0, 0, 0, 0, 0, W, V, 0);
    st->out->clear(st->out);
    bs->free(cells); bs->free(back); bs->free(glyphs); bs->free(data); if (sound) bs->free(sound); if (song) bs->free(song);
    return 0;
}
