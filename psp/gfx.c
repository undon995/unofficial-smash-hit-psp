#include "common.h"
#include <pspdisplay.h>
#include <pspge.h>
#include <psputils.h>

#define LISTSZ (96 * 1024)
#define DYN (420 * 1024)
static unsigned __attribute__((aligned(64))) lists[2][LISTSZ / 4];
static unsigned char *dyn[2];
static int dynAt, cur;
static void *frontbuf = 0, *backbuf = (void *)(512 * 272 * 4);
static unsigned drawAt = 512 * 272 * 4; // where the picture now being drawn is in video memory
static unsigned vramAt = 512 * 272 * (4 + 4 + 2);
Tex tex[T_COUNT];
float fogLo[3], fogHi[3], fogNear = 5, fogFar = 25, zNear = .2f;
static ScePspFMatrix4 viewM, projM;
static V3 camP; static M3 camR; static float focal;
static unsigned __attribute__((aligned(64))) grad[2][128 * 4]; // screen height fog colours, one texture per frame in flight
static int bound = -2;

static const char *names[T_COUNT] = {"tiles", "sprites", "doors", "logo_ball", "numbers", "numbers_bold_shadow", "smashhit", "checkpoint", "checkpoint_saved",
    "crosshair", "streak", "streak_balls", "powerup_bg", "border", "logo", "start", "button", "endless", "button_pole", "optionsbutton", "gradient_bottom", "gameover", "hints", "progress", "pause", "pausemenu", "pausemenu_select", "hint_swipe_score", "numbers_light", "gradient_edges", "scorebutton", "morebutton", "helpbutton", "ranks", "play_menu", "play_menu_select", "options", "options_select", "toggle_graphics", "menu_more", "menu_more_select", "background", "help", "ball", "countdown", "pspbuttons", "glassripple"};

static int load(int i, int vram) {
    char p[96]; sprintf(p, "data/tex/%s.tex", names[i]);
    FILE *f = fopen(p, "rb"); if (!f) { logf_("missing %s", p); return 0; }
    unsigned short h[8]; fread(h, 1, 16, f);
    Tex *t = &tex[i]; t->pw = h[2]; t->ph = h[3]; t->w = h[4]; t->h = h[5]; t->fmt = h[6]; t->swz = 1;
    t->alpha = h[7] & 2; int sz = t->fmt == 3 ? t->pw * t->ph * 4 : t->pw * t->ph + 1024; void *d = memalign(64, sz);
    if (!d) { fclose(f); logf_("no memory for %s", p); return 0; }
    fread(d, 1, sz, f); fclose(f); sceKernelDcacheWritebackRange(d, sz);
    if (vram && vramAt + sz <= 2 * 1024 * 1024) {
        void *v = (char *)sceGeEdramGetAddr() + vramAt; vramAt += sz;
        memcpy((void *)((unsigned)v | 0x40000000), d, sz); free(d); d = v;
    }
    t->data = d; return 1;
}
void gfx_load_logo(void) { load(T_LOGO, 0); load(T_CHROME, 0); }
void gfx_load_all(void) { for (int i = 0; i < T_COUNT; i++) if (!tex[i].data) load(i, i <= T_SPRITES); }

void gfx_init(void) {
    dyn[0] = memalign(64, DYN); dyn[1] = memalign(64, DYN);
    sceGuInit(); sceGuStart(GU_DIRECT, lists[0]);
    sceGuDrawBuffer(GU_PSM_8888, backbuf, 512); // full colour: 16-bit left a dot pattern over everything
    sceGuDispBuffer(480, 272, frontbuf, 512);
    sceGuDepthBuffer((void *)(512 * 272 * 8), 512);
    sceGuOffset(2048 - 240, 2048 - 136); sceGuViewport(2048, 2048, 480, 272);
    sceGuDepthRange(65535, 0); sceGuScissor(0, 0, 480, 272); sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL); sceGuEnable(GU_DEPTH_TEST);
    sceGuShadeModel(GU_SMOOTH); sceGuDisable(GU_CULL_FACE); sceGuEnable(GU_CLIP_PLANES);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR); sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuFinish(); sceGuSync(0, 0); sceDisplayWaitVblankStart(); sceGuDisplay(GU_TRUE);
}
// The picture is finished by the graphics chip while the processor already works on the next step
static int pending, lastV, frames = 1;
void gfx_flip(void) {
    if (!pending) return; pending = 0; sceGuSync(0, 0); sceDisplayWaitVblankStart(); drawAt = (unsigned)sceGuSwapBuffers() & 0x1fffff;
    int v = sceDisplayGetVcount(); frames = v - lastV; lastV = v; if (frames < 1) frames = 1;
}
int gfx_frames(void) { return frames; }
void gfx_end_later(void) { sceGuFinish(); pending = 1; }
void gfx_begin(void) {
    gfx_flip();
    cur ^= 1; dynAt = 0; bound = -2;
    sceGuStart(GU_DIRECT, lists[cur]);
    sceGuDepthMask(0); sceGuClearDepth(0); sceGuClear(GU_DEPTH_BUFFER_BIT);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0); sceGuEnable(GU_BLEND);
    sceGuDisable(GU_FOG); sceGuDisable(GU_FRAGMENT_2X); sceGuEnable(GU_DEPTH_TEST);
}
void gfx_end(void) { gfx_end_later(); gfx_flip(); }
static float fogAt(int k, float y) { return clampf(mixf(fogHi[k], fogLo[k], y / 272), 0, 1); }

static void view(V3 cam, float fovy) {
    camP = cam; focal = 136 / tanf(fovy * PI / 360);
    sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity(); sceGumPerspective(fovy, 480 / 272.f, zNear, 90); sceGumStoreMatrix(&projM);
    memset(&viewM, 0, sizeof viewM); viewM.w.w = 1;
    viewM.x.x = camR.x.x; viewM.x.y = camR.y.x; viewM.x.z = camR.z.x; viewM.y.x = camR.x.y; viewM.y.y = camR.y.y; viewM.y.z = camR.z.y; viewM.z.x = camR.x.z; viewM.z.y = camR.y.z; viewM.z.z = camR.z.z;
    viewM.w.x = -dot(camR.x, cam); viewM.w.y = -dot(camR.y, cam); viewM.w.z = -dot(camR.z, cam);
    sceGumMatrixMode(GU_VIEW); sceGumLoadMatrix(&viewM);
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity(); sceGumUpdateMatrix();
    unsigned *g = grad[cur]; for (int i = 0; i < 128; i++) { float y = (i + .5f) * 272 / 128; unsigned q = rgba(fogAt(0, y), fogAt(1, y), fogAt(2, y), 1); for (int k = 0; k < 4; k++) g[i * 4 + k] = q; } sceKernelDcacheWritebackRange(g, sizeof grad[0]);
}
void gfx_view(V3 cam, float roll, float fovy) { float c = cosf(roll), s = sinf(roll); camR.x = v3(c, s, 0); camR.y = v3(-s, c, 0); camR.z = v3(0, 0, 1); view(cam, fovy); }
void gfx_view_side(V3 cam, float ysq, float fovy) { camR.x = v3(0, 0, -1); camR.y = v3(0, ysq, 0); camR.z = v3(1, 0, 0); view(cam, fovy); } // looks along -x with heights squashed
int gfx_project(V3 p, float *sx, float *sy, float *depth) {
    V3 l = mtv(&camR, sub(p, camP)); float d = -l.z; *depth = d; if (d < .1f) { *sx = *sy = -999; return 0; }
    *sx = 240 + l.x / d * focal; *sy = 136 - l.y / d * focal; return 1;
}
int gfx_seen(V3 p, float r) { // is any of this ball-shaped space on screen
    V3 l = mtv(&camR, sub(p, camP)); float d = -l.z + r; if (d < 0) return 0; return fabsf(l.x) < d * 240 / focal + r * 1.5f && fabsf(l.y) < d * 136 / focal + r * 1.5f;
}
unsigned gfx_fogged(float r, float g, float b, float a, V3 p) { // same fog the level shader uses, worked out per point
    float x, y, d; gfx_project(p, &x, &y, &d);
    float f = clampf(.05f * (d - 5), 0, 1); if (f <= 0) return rgba(r, g, b, a);
    y = clampf(y, 0, 272); return rgba(mixf(r, fogAt(0, y), f), mixf(g, fogAt(1, y), f), mixf(b, fogAt(2, y), f), a);
}
void gfx_background(void) {
    Vtx *v = gfx_alloc(18); if (!v) return;
    for (int i = 0; i < 9; i++) { float y = i * 34; unsigned c = rgba(fogAt(0, y), fogAt(1, y), fogAt(2, y), 1);
        for (int k = 0; k < 2; k++) { Vtx q = {0, 0, c, k * 480, y, 0}; v[i * 2 + k] = q; } }
    gfx_bind(-1); sceGuDisable(GU_DEPTH_TEST); sceGuDisable(GU_BLEND);
    sceGuDrawArray(GU_TRIANGLE_STRIP, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 18, 0, v);
    sceGuEnable(GU_DEPTH_TEST);
}
// The original shader fades distant scenery into a colour that depends on screen height, which PSP fog cannot do.
// Pass 1 draws the scenery fading to black. Pass 2 adds the height gradient, projected from the screen, with the fog
// range reversed so it fades in by exactly the amount pass 1 faded out.
void gfx_fog(int pass) {
    if (pass == 1) { sceGuFog(fogNear, fogFar, 0); sceGuEnable(GU_FOG); }
    else if (pass == 3) { sceGuFog(fogNear, fogFar, rgba(fogAt(0, 136), fogAt(1, 136), fogAt(2, 136), 1)); sceGuEnable(GU_FOG); } // low quality: one colour, half the work
    else if (pass == 2) {
        bound = -2; sceGuEnable(GU_TEXTURE_2D); sceGuTexMode(GU_PSM_8888, 0, 0, 0); sceGuTexImage(0, 4, 128, 4, grad[cur]); sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB); sceGuTexScale(1, 1); sceGuTexOffset(0, 0);
        sceGuTexMapMode(GU_TEXTURE_MATRIX, 0, 0); sceGuTexProjMapMode(GU_POSITION); sceGuFog(fogFar, fogNear, 0); sceGuEnable(GU_FOG); sceGuDisable(GU_FRAGMENT_2X);
        sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0xffffff, 0xffffff); sceGuDepthOffset(1); sceGuDepthFunc(GU_GREATER); // each pixel moves one step nearer once lit, so it cannot be lit twice
    } else { sceGuDepthOffset(0); sceGuDepthFunc(GU_GEQUAL); sceGuDisable(GU_FOG); sceGuTexMapMode(GU_TEXTURE_COORDS, 0, 0); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0); sceGuDepthMask(0); bound = -2; }
}
void gfx_fog_matrix(V3 pos, float scale) { // model position -> (s, t, q) so that t / q is the height on screen
    ScePspFMatrix4 m; memset(&m, 0, sizeof m); V3 o = sub(pos, camP); float k = .5f * focal / 136; const float *y = &camR.y.x, *bz = &camR.z.x; ScePspFVector4 *col = &m.x;
    for (int i = 0; i < 3; i++) { float q = -bz[i] * scale; col[i].z = q; col[i].x = .5f * q; col[i].y = .5f * q - k * y[i] * scale; }
    m.w.z = -dot(camR.z, o); m.w.x = .5f * m.w.z; m.w.y = .5f * m.w.z - k * dot(camR.y, o); m.w.w = 1; sceGuSetMatrix(GU_TEXTURE, &m);
}
void gfx_mirror(int on) {
    if (!on) { sceGuTexMapMode(GU_TEXTURE_COORDS, 0, 0); bound = -2; return; }
    bound = -3; sceGuEnable(GU_TEXTURE_2D); sceGuTexMode(GU_PSM_8888, 0, 0, 0); sceGuTexImage(0, 512, 512, 512, (void *)(0x04000000 + drawAt)); sceGuTexFlush(); sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGB); sceGuTexScale(1, 1); sceGuTexOffset(0, 0);
}
void gfx_mirror_shift(float dx, float dy) { // world position -> its own place on the screen, moved by dx, dy pixels
    ScePspFMatrix4 m; memset(&m, 0, sizeof m); const float *x = &camR.x.x, *y = &camR.y.x, *z = &camR.z.x; ScePspFVector4 *col = &m.x; float a = 240 + dx, b = 136 + dy;
    for (int i = 0; i < 3; i++) { col[i].z = -z[i]; col[i].x = (focal * x[i] - a * z[i]) / 512; col[i].y = (-focal * y[i] - b * z[i]) / 512; }
    float q = dot(camR.z, camP); m.w.z = q; m.w.x = (a * q - focal * dot(camR.x, camP)) / 512; m.w.y = (b * q + focal * dot(camR.y, camP)) / 512; m.w.w = 1;
    sceGuTexMapMode(GU_TEXTURE_MATRIX, 0, 0); sceGuTexProjMapMode(GU_POSITION); sceGuSetMatrix(GU_TEXTURE, &m);
}
void gfx_bind(int t) {
    if (t == bound) return; bound = t;
    if (t < 0 || !tex[t].data) { sceGuDisable(GU_TEXTURE_2D); return; }
    Tex *x = &tex[t]; sceGuEnable(GU_TEXTURE_2D); if (x->fmt == 5) { sceGuClutMode(GU_PSM_8888, 0, 255, 0); sceGuClutLoad(32, (char *)x->data + x->pw * x->ph); } sceGuTexMode(x->fmt, 0, 0, x->swz);
    sceGuTexImage(0, x->pw, x->ph, x->pw, x->data); sceGuTexFunc(GU_TFX_MODULATE, x->alpha ? GU_TCC_RGBA : GU_TCC_RGB);
    sceGuTexScale(1, 1); sceGuTexOffset(0, 0);
}
Vtx *gfx_alloc(int n) { int s = n * sizeof(Vtx); if (dynAt + s > DYN) return 0; Vtx *v = (Vtx *)(dyn[cur] + dynAt); dynAt += s; return v; }
void gfx_tris(Vtx *v, int n, int prim) {
    if (n < 1) return; sceKernelDcacheWritebackRange(v, n * sizeof(Vtx));
#ifdef AUTOTEST
    { extern unsigned nTri, nCall; nTri += n; nCall++; }
#endif
    sceGuDrawArray(prim, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, n, 0, v);
}
float gfx_depth(float d) { return 32767 - 32768 * ((90 + zNear) - 2 * 90 * zNear / d) / (90 - zNear); } // the depth the 3D path would store
void gfx_tris2d(Vtx *v, int n) {
    if (n < 1) return; sceKernelDcacheWritebackRange(v, n * sizeof(Vtx));
#ifdef AUTOTEST
    { extern unsigned nTri, nCall; nTri += n; nCall++; }
#endif
    sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, n, 0, v);
}
static void spr(Vtx *v) { sceKernelDcacheWritebackRange(v, 2 * sizeof(Vtx)); sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v); }
void gfx_sprite(int t, float x, float y, float w, float h, float u0, float v0, float u1, float v1, unsigned c) { // uv 0..1 of the used area
    Vtx *v = gfx_alloc(2); if (!v) return; gfx_bind(t); Tex *q = &tex[t];
    Vtx a = {u0 * q->w, v0 * q->h, c, x, y, 0}, b = {u1 * q->w, v1 * q->h, c, x + w, y + h, 0}; v[0] = a; v[1] = b; spr(v);
}
void gfx_pie(int t, float x, float y, float size, float u0, float u1, float frac, unsigned c) {
    if (frac <= 0) return; if (frac > 1) frac = 1; int n = (int)(frac * 40) + 1; Vtx *v = gfx_alloc(n + 2); if (!v) return; gfx_bind(t); Tex *q = &tex[t]; float w = (u1 - u0) * q->w, r = size / 2;
    for (int i = 0; i <= n + 1; i++) { float a = 2 * PI * frac * (i - 1) / n, s = i ? sinf(a) : 0, k = i ? -cosf(a) : 0; Vtx p = {u0 * q->w + w * (.5f + s * .5f), q->h * (.5f + k * .5f), c, x + s * r, y + k * r, 0}; v[i] = p; }
    sceKernelDcacheWritebackRange(v, (n + 2) * sizeof(Vtx)); sceGuDisable(GU_CULL_FACE); sceGuDrawArray(GU_TRIANGLE_FAN, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, n + 2, 0, v);
}
void gfx_image(int t, float cx, float cy, float s, unsigned c) { float w = tex[t].w * s, h = tex[t].h * s; gfx_sprite(t, cx - w / 2, cy - h / 2, w, h, 0, 0, 1, 1, c); }
void gfx_rect(float x, float y, float w, float h, unsigned c) { Vtx *v = gfx_alloc(2); if (!v) return; gfx_bind(-1); Vtx a = {0, 0, c, x, y, 0}, b = {0, 0, c, x + w, y + h, 0}; v[0] = a; v[1] = b; spr(v); }

static const unsigned char wFont[64] = {25,13,25,45,49,38,57,13,21,21,25,53,13,33,13,38,42,14,42,42,42,42,42,42,42,49,13,13,30,33,30,49,49,49,49,49,49,49,20,49,49,13,13,47,13,53,49,49,49,49,26,49,29,49,42,53,45,49,49,21,38,21,49,49};
static const unsigned char wNum[16] = {60,24,60,60,60,60,60,55,60,60,10,120,60,110,54,21};
float gfx_text(int font, const char *s, float x, float y, float sc, int align, unsigned c) { // align 0 left, 1 centre, 2 right; sc is cell height in pixels
    int num = font != T_FONT, cols = num ? 4 : 8; static const char *fs = " !\"#$%&'[]*+,-./0123456789:;<=>?@abcdefghijklmnopqrstuvwxyz(\\)^_", *ns = "0123456789 \x01+*%.";
    float w = 0, k = sc / 64; for (int pass = 0; pass < 2; pass++) {
        if (pass) x -= align == 1 ? w / 2 : align == 2 ? w : 0;
        for (const char *p = s; *p; p++) { const char *q = strchr(num ? ns : fs, *p); if (!q) continue; int i = q - (num ? ns : fs); float cw = (num ? wNum[i] : wFont[i]) * k * .5f;
            if (!pass) { w += cw + 3 * k; continue; }
            float u = (i % cols) / (float)cols, v = (i / cols) / (float)cols, e = 1.f / cols;
            gfx_sprite(font, x, y, sc, sc, u, v, u + e, v + e, c); x += cw + 3 * k; } }
    return w;
}
void gfx_screenshot(const char *path) {
    FILE *f = fopen(path, "wb"); if (!f) return; void *fb; int bw, fmt; sceDisplayGetFrameBuf(&fb, &bw, &fmt, 0);
    unsigned *s = (unsigned *)((unsigned)fb | 0x44000000); unsigned char h[54] = {'B', 'M'}; int n = 54 + 480 * 272 * 3;
    memcpy(h + 2, &n, 4); h[10] = 54; h[14] = 40; int W = 480, H = 272; memcpy(h + 18, &W, 4); memcpy(h + 22, &H, 4); h[26] = 1; h[28] = 24; fwrite(h, 1, 54, f);
    static unsigned char row[1440]; for (int y = 271; y >= 0; y--) { for (int x = 0; x < 480; x++) { unsigned p = s[y * bw + x]; row[x * 3] = p >> 16; row[x * 3 + 1] = p >> 8; row[x * 3 + 2] = p; } fwrite(row, 1, 1440, f); }
    fclose(f);
}
