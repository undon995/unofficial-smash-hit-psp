#include "common.h"
#include <pspaudio.h>
#include <dirent.h>
#include <vorbis/codec.h>
#include <vorbis/vorbisfile.h>

#define MAXS 128
#define VOICES 14
typedef struct { char name[36]; int off, n; } Snd;
static Snd snds[MAXS]; static int nsnd; static short *pool; int aud_mem;
typedef struct { const short *d; int n; unsigned pos, step; int l, r; } Voice;
static volatile Voice voices[VOICES];
static volatile int paused; volatile int aud_gaps, aud_blocks;

/* music: decoder thread fills a ring, mixer thread drains it */
#define RING 16384
static short ring[RING][2]; static volatile unsigned rw, rr;
static char want[32], playing[32]; static volatile int fade = 256, target = 256; static volatile unsigned played;
static int open_; static volatile int musicOn = 1, soundOn = 1;

/* Uses the float Vorbis decoder: the toolchain's integer one (Tremor) overflows and gives noise. */
static OggVorbis_File vf; static volatile int half; int aud_forcehalf; // half = decode at half rate, about half the work
static inline int pcm(float v) { v *= 32767; return v > 32767 ? 32767 : v < -32768 ? -32768 : (int)v; }
static int dec_open(OggVorbis_File *v, const char *path, int hr) { FILE *f = fopen(path, "rb"); if (!f) return 0; if (ov_open(f, v, 0, 0) < 0) { fclose(f); return 0; } if (hr) ov_halfrate(v, 1); return 1; }
static int decode(const char *path, short *out, int max) { // mono 22050
    OggVorbis_File v; if (!dec_open(&v, path, 0)) return 0; vorbis_info *vi = ov_info(&v, -1); int ch = vi->channels, div = vi->rate >= 32000 ? 2 : 1, n = 0, k = 0, bs; long r; float acc = 0, **b;
    while ((r = ov_read_float(&v, &b, 1024, &bs)) != 0) { if (r < 0) continue; for (int i = 0; i < r; i++) { for (int c = 0; c < ch; c++) acc += b[c][i]; if (++k == div) { if (n < max) out[n++] = pcm(acc / (div * ch)); acc = 0; k = 0; } } }
    ov_clear(&v); return n;
}
static void scan(const char *dir, const char *rel) {
    DIR *d = opendir(dir); if (!d) return; struct dirent *e;
    while ((e = readdir(d))) { if (e->d_name[0] == '.') continue; char p[160], r[80]; snprintf(p, 160, "%s/%s", dir, e->d_name); snprintf(r, 80, "%s/%s", rel, e->d_name);
        for (char *q = r; *q; q++) if (*q >= 'A' && *q <= 'Z') *q += 32; // short names come back in capitals
        if (!strstr(r, ".ogg")) scan(p, r); else if (nsnd < MAXS && strncmp(r, "snd/menu/score", 14)) { snprintf(snds[nsnd].name, 36, "%s", r); nsnd++; } }
    closedir(d);
}
int recWant, recN; short *recBuf;
static int mixer(SceSize a, void *p) {
    int ch = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, 1024, PSP_AUDIO_FORMAT_STEREO); static short out[2][1024][2]; static int mix[1024][2]; int b = 0;
    for (;;) { memset(mix, 0, sizeof mix);
        if (!paused) {
            for (int i = 0; i < 1024; i++) { if (rr == rw) { if (open_ && !strcmp(want, playing)) aud_gaps++; break; } if (!(i & 7)) { if (fade < target) fade++; else if (fade > target) fade--; }
                int q = rr % RING; if (musicOn) { mix[i][0] = ring[q][0] * fade >> 9; mix[i][1] = ring[q][1] * fade >> 9; } rr++; played++; }
            for (int k = 0; k < VOICES; k++) { volatile Voice *v = &voices[k]; const short *d = v->d; if (!d) continue; unsigned pos = v->pos, st = v->step; int l = v->l, r = v->r, n = v->n;
                for (int i = 0; i < 1024; i++) { int x = pos >> 14; if (x >= n - 1) { v->d = 0; break; } int f = pos & 16383, s = d[x] + ((d[x + 1] - d[x]) * f >> 14); mix[i][0] += s * l >> 8; mix[i][1] += s * r >> 8; pos += st; }
                v->pos = pos; } }
        for (int i = 0; i < 1024; i++) for (int c = 0; c < 2; c++) { int s = mix[i][c]; out[b][i][c] = s > 32767 ? 32767 : s < -32768 ? -32768 : s; }
#ifdef AUTOTEST
        { extern int recWant; static short *rec; static int rn; if (recWant && !rec) rec = malloc(44100 * 4 * 4); if (rec && recWant == 1) { memcpy(rec + rn, out[b], 4096); rn += 2048; if (rn + 2048 > 44100 * 2 * 4) { recWant = 2; recBuf = rec; recN = rn; } } }
#endif
        sceAudioOutputPannedBlocking(ch, 0x8000, 0x8000, out[b]); b ^= 1; aud_blocks++; }
    return 0;
}
static int musicThread(SceSize a, void *p) {
    float **b; char f[80]; int bs, hr = 0, c2 = 0, gaps = 0;
    for (;;) {
        if (strcmp(want, playing)) { target = 0; if (fade == 0 || !open_ || rr == rw) { if (open_) ov_clear(&vf); open_ = 0; strcpy(playing, want); rr = rw; played = 0;
                if (playing[0]) { sprintf(f, "data/music/%s.ogg", playing); hr = half || aud_forcehalf; open_ = dec_open(&vf, f, hr); if (open_) c2 = ov_info(&vf, -1)->channels > 1; } fade = 40; target = 256; gaps = aud_gaps; } }
        if (!open_ || RING - (rw - rr) < 4096) { sceKernelDelayThread(12000); continue; }
        if (!half && aud_gaps - gaps > 12) half = 1; // this machine can't keep up: the next track is decoded the cheap way
        long n = ov_read_float(&vf, &b, 1024, &bs); if (n == 0) { if (half && !hr) { ov_clear(&vf); hr = 1; open_ = dec_open(&vf, f, 1); } else if (ov_pcm_seek(&vf, 0)) { ov_clear(&vf); open_ = dec_open(&vf, f, hr); } continue; } if (n < 0) continue;
        unsigned w = rw; if (!hr) for (int i = 0; i < n; i++, w++) { int q = w % RING; ring[q][0] = pcm(b[0][i]); ring[q][1] = pcm(b[c2][i]); }
        else { static int l, r; for (int i = 0; i < n; i++, w += 2) { int x = pcm(b[0][i]), y = pcm(b[c2][i]), q = w % RING, q2 = (w + 1) % RING; ring[q][0] = (l + x) >> 1; ring[q][1] = (r + y) >> 1; ring[q2][0] = l = x; ring[q2][1] = r = y; } }
        rw = w;
    }
    return 0;
}
void aud_init(void (*progress)(float)) {
    FILE *f = fopen("data/sfx.bin", "rb"); int ok = 0, tot = 0, magic = 0;
    if (f) { fread(&magic, 4, 1, f); fread(&nsnd, 4, 1, f); fread(&tot, 4, 1, f);
        if (magic == 0x35584653 && nsnd <= MAXS && (pool = malloc(tot * 2))) { ok = fread(snds, sizeof(Snd), nsnd, f) == (size_t)nsnd && fread(pool, 2, tot, f) == (size_t)tot; } fclose(f); }
    if (!ok) { // first run: unpack the sound effects once and keep the result
        nsnd = 0; tot = 0; scan("data/snd", "snd"); int max = 22050 * 7; short *tmp = malloc(max * 2); f = fopen("data/sfx.tmp", "wb");
        for (int i = 0; i < nsnd; i++) { char p[80]; sprintf(p, "data/%s", snds[i].name); int n = decode(p, tmp, max); snds[i].off = tot; snds[i].n = n; tot += n; if (f) fwrite(tmp, 2, n, f); progress((i + 1.f) / nsnd); }
        if (f) fclose(f); free(tmp); pool = malloc(tot * 2); f = fopen("data/sfx.tmp", "rb"); if (f && pool) { fread(pool, 2, tot, f); }
        if (f) fclose(f); f = pool ? fopen("data/sfx.bin", "wb") : 0;
        if (f) { magic = 0x35584653; fwrite(&magic, 4, 1, f); fwrite(&nsnd, 4, 1, f); fwrite(&tot, 4, 1, f); fwrite(snds, sizeof(Snd), nsnd, f); fwrite(pool, 2, tot, f); fclose(f); }
        remove("data/sfx.tmp"); if (!pool) nsnd = 0; }
    aud_mem = tot * 2;
    sceKernelStartThread(sceKernelCreateThread("mix", mixer, 0x12, 0x4000, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, 0), 0, 0);
    sceKernelStartThread(sceKernelCreateThread("music", musicThread, 0x16, 0x10000, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, 0), 0, 0);
}
int aud_find(const char *n) { for (int i = 0; i < nsnd; i++) if (!strcmp(snds[i].name, n)) return i; return -1; }
void aud_play(int id, float vol, float rt, float pan) {
    if (!soundOn || id < 0 || id >= nsnd || snds[id].n < 8) return; int b = 0; unsigned far = 0;
    for (int i = 0; i < VOICES; i++) { if (!voices[i].d) { b = i; break; } if (voices[i].pos > far) { far = voices[i].pos; b = i; } }
    volatile Voice *v = &voices[b]; v->d = 0; v->n = snds[id].n; v->pos = 0; v->step = (unsigned)(8192 * rt);
    v->l = (int)(190 * vol * clampf(1 - pan, 0, 1)); v->r = (int)(190 * vol * clampf(1 + pan, 0, 1)); v->d = pool + snds[id].off;
}
void aud_playv(const char *base, int n, float vol, float rt) { char b[64]; sprintf(b, "%s%d.ogg", base, rand() % n); aud_play(aud_find(b), vol, rt, 0); }
void aud_music(const char *n) { if (!n || !strcmp(n, "silent")) n = ""; snprintf(want, 32, "%s", n); }
float aud_music_time(void) { return played / 44100.f; }
void aud_options(int music, int sound) { musicOn = music; soundOn = sound; }
void aud_pause(int on) { paused = on; }
