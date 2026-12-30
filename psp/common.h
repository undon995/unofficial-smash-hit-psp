#pragma once
#include <pspkernel.h>
#include <pspgu.h>
#include <pspgum.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float x, y, z; } V3;
typedef struct { V3 x, y, z; } M3;            // columns
static inline V3 v3(float x, float y, float z) { V3 r = {x, y, z}; return r; }
static inline V3 add(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline V3 sub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline V3 mulf(V3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V3 cross(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline float len(V3 a) { return sqrtf(dot(a, a)); }
static inline V3 norm(V3 a) { float l = len(a); return l > 1e-6f ? mulf(a, 1 / l) : v3(0, 1, 0); }
static inline V3 mv(const M3 *m, V3 v) { return v3(m->x.x * v.x + m->y.x * v.y + m->z.x * v.z, m->x.y * v.x + m->y.y * v.y + m->z.y * v.z, m->x.z * v.x + m->y.z * v.y + m->z.z * v.z); }
static inline V3 mtv(const M3 *m, V3 v) { return v3(dot(m->x, v), dot(m->y, v), dot(m->z, v)); }
static inline M3 mm(const M3 *a, const M3 *b) { M3 r = {mv(a, b->x), mv(a, b->y), mv(a, b->z)}; return r; }
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
static inline float frnd(void) { return rand() / (float)RAND_MAX; }
static inline float rnd(float a, float b) { return a + (b - a) * frnd(); }
#define COUNT(a) ((int)(sizeof(a) / sizeof(*(a))))
#define PI 3.14159265f

/* gfx.c */
typedef struct { int pw, ph, w, h, fmt, swz, alpha; void *data; } Tex;
typedef struct { float u, v; unsigned c; float x, y, z; } Vtx;
enum { T_TILES, T_SPRITES, T_DOORS, T_CHROME, T_NUM, T_NUMB, T_FONT, T_CHECK, T_SAVED, T_CROSS, T_STREAK, T_SBALLS, T_POWER, T_BORDER,
       T_LOGO, T_START, T_BUTTON, T_ENDLESS, T_POLE, T_OPTIONS, T_GRAD, T_GAMEOVER, T_HINTS, T_PROGRESS, T_PAUSEB, T_PMENU, T_PSEL, T_INF, T_NUML,
       T_EDGE, T_BSCORE, T_BMORE, T_BHELP, T_RANKS, T_PLAYM, T_PLAYS, T_OPTM, T_OPTS, T_TGFX, T_MOREM, T_MORES, T_SCOREBG, T_HELPM, T_BALL, T_BIGNUM, T_KEYS, T_RIPPLE, T_COUNT };
extern Tex tex[T_COUNT];
extern unsigned *list_mem;
extern float fogLo[3], fogHi[3], fogNear, fogFar, zNear;
void gfx_init(void); void gfx_flip(void); int gfx_seen(V3 p, float r); void gfx_end_later(void); int gfx_frames(void); float gfx_depth(float d); void gfx_tris2d(Vtx *v, int n); void gfx_mirror(int on); void gfx_mirror_shift(float dx, float dy); /* draws with the screen so far as the texture */ void gfx_view_side(V3 cam, float ysq, float fovy); void aud_options(int music, int sound); extern int sideView, quality;
void gfx_pie(int t, float x, float y, float size, float u0, float u1, float frac, unsigned c); // clockwise from the top
void gfx_load_logo(void);
void gfx_load_all(void);
void gfx_begin(void);
void gfx_end(void);
void gfx_view(V3 cam, float roll, float fovy);
void gfx_background(void);
int  gfx_project(V3 p, float *sx, float *sy, float *depth);
unsigned gfx_fogged(float r, float g, float b, float a, V3 p);
void gfx_bind(int t);
Vtx *gfx_alloc(int n);
void gfx_tris(Vtx *v, int n, int prim);
void gfx_fog(int pass);        // 0 off, 1 fade to black, 2 add the gradient
void gfx_fog_matrix(V3 pos, float scale);
void gfx_sprite(int t, float x, float y, float w, float h, float u0, float v0, float u1, float v1, unsigned c);
void gfx_image(int t, float cx, float cy, float scale, unsigned c);
void gfx_rect(float x, float y, float w, float h, unsigned c);
float gfx_text(int font, const char *s, float x, float y, float scale, int align, unsigned c);
void gfx_screenshot(const char *path);
static inline unsigned rgba(float r, float g, float b, float a) {
    return (unsigned)(clampf(r, 0, 1) * 255) | (unsigned)(clampf(g, 0, 1) * 255) << 8 | (unsigned)(clampf(b, 0, 1) * 255) << 16 | (unsigned)(clampf(a, 0, 1) * 255) << 24; }

/* audio.c */
void aud_init(void (*progress)(float));
int  aud_find(const char *name);           // "snd/ball/ball0.ogg", -1 when missing
void aud_play(int id, float vol, float rate, float pan);
void aud_playv(const char *base, int n, float vol, float rate); // one of base0..base(n-1)
void aud_music(const char *name);          // NULL or "" fades out
float aud_music_time(void);
void aud_pause(int on);
extern int aud_mem;

void logf_(const char *f, ...);
