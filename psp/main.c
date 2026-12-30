/* Smash Hit for PSP: menu, player, balls, HUD */
#include "game.h"
#include <pspctrl.h>
#include <psppower.h>
#include <pspdisplay.h>
#include <stdarg.h>
#include <malloc.h>
PSP_MODULE_INFO("SmashHitPSP", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(256);
PSP_HEAP_SIZE_KB(-1024);

void logf_(const char *f, ...) { static int n; if (n++ > 300) return; FILE *o = fopen("log.txt", n == 1 ? "w" : "a"); if (!o) return; va_list a; va_start(a, f); vfprintf(o, f, a); va_end(a); fputc('\n', o); fclose(o); }
static int onExit(int a, int b, void *c) { sceKernelExitGame(); return 0; }
static int cbThread(SceSize a, void *p) { sceKernelRegisterExitCallback(sceKernelCreateCallback("exit", onExit, 0)); sceKernelSleepThreadCB(); return 0; }

typedef struct { int level; char type[24], par[72]; } RoomDef;
static RoomDef defs[90]; static int ndefs, nlevels; static char lname[16][16];
enum { MENU, PLAY, PAUSE, OVER }; static int mode;
#ifdef AUTOTEST
static int film, clean; // film: save this many frames; clean: scenery only
#else
enum { clean = 0 };
#endif
float camRoll; static float cx = 240, cy = 130, slowK = 1, hurtT, nextZ, overT, menuX, shownLevel; static int nextDef, endless, sel, balls, streak, best, curRoomI = -1, curLevel;
static float hitFlash, cpT, popT; static int popN; static int powq[4], npow; static float frenzy, nitro, slow, fireT; static int cpSaved, lastBalls, pauseSel, hintRow, hintSeen; static float hintT, countT, pushT, usedT; static int countN, usedK;
#define BTN_DROP 2.3f
#define FOVY 36.212f // the original's view is 60 degrees across, which is this from top to bottom
static int mFocus = -1, mPop; int quality = 2; static void save_write(void);
#define VK (480 / 2048.f) // the original lays its screens out 2048 units wide
static struct { int magic, best, balls[16], opt, streaks[16], st[8]; } save; // st: longest streak, most balls, hits, thrown, rooms, streak sum, ball sum, broken
#define NBALL 40
typedef struct { V3 p, v; float life; int nitro, snd, spill, hit; } Ball; static Ball ball[NBALL]; static int ballAt;
static unsigned held, pressed;
#define BR .13f

static int tdoor = -1, tdoorT, tcrash = -1, tcrashGlass; // read by the self-test only
static void load_levels(void) { FILE *f = fopen("data/levels.txt", "r"); char l[128]; while (f && fgets(l, 128, f)) { l[strcspn(l, "\r\n")] = 0; if (l[0] == 'L' && nlevels < 16) snprintf(lname[nlevels++], 16, "%s", l + 2); else if (l[0] == 'R' && ndefs < 90) { RoomDef *d = &defs[ndefs++]; d->level = nlevels - 1; char *s = strchr(l + 2, ' '); if (s) *s++ = 0; snprintf(d->type, 24, "%s", l + 2); snprintf(d->par, 72, "%s", s ? s : ""); } } if (f) fclose(f); }
static void save_write(void) { FILE *f = fopen("save.dat", "wb"); if (f) { fwrite(&save, sizeof save, 1, f); fclose(f); } }
static void save_read(void) { FILE *f = fopen("save.dat", "rb"); if (f) { fread(&save, sizeof save, 1, f); fclose(f); } if (save.magic != 0x31484853) { memset(&save, 0, sizeof save); save.magic = 0x31484853; } save.balls[0] = 25; best = save.best; }
static int multi(void) { return 1 + (streak >= 50 ? 4 : streak / 10); }

void on_clear(int o) { if (!obst[o].score) return; int m = multi(); balls += obst[o].score; streak++; popN = obst[o].score; popT = 1; char b[40]; sprintf(b, "snd/cleared%d.ogg", streak % 10 + (obst[o].score > 3 ? 2 : 0)); aud_play(aud_find(b), .8f, 1, 0); if (multi() > m) aud_play(aud_find("snd/multiplier_increase.ogg"), 1, 1, 0); }
static void lose_streak(void) { if (streak >= 10) aud_play(aud_find("snd/multiplier_reset.ogg"), .8f, 1, 0); streak = 0; }
/* As in the original, every room takes 32 seconds, in step with its music, and counts for the distance written in the level file */
static float distBase, roomT, spdX = 1, endT; static Room *curRoom;
static float def_len(int i) { const char *p = strstr(defs[i].par, "length="); return p ? atof(p + 7) : 100; }
static int dist_now(void) { return (int)(distBase + (curRoom ? def_len(curRoomI) * clampf((curRoom->z0 - camZ) / (curRoom->z0 - curRoom->z1), 0, 1) : 0)); }
static void game_over(void) { mode = OVER; overT = 0; int d = dist_now(); if (d > save.best) save.best = d; save_write(); aud_music("menu"); }

static void next_room(void) {
    if (nextDef >= ndefs) nextDef = ndefs - 6 > 0 ? ndefs - 6 : 0; RoomDef *d = &defs[nextDef]; int r = room_run(d->type, d->par, nextZ, d->level, nextDef); if (r < 0) return; nextDef++;
    if (rooms[r].z1 >= rooms[r].z0 - 1) { logf_("room %s has no length", d->type); rooms[r].z1 = rooms[r].z0 - 1; } nextZ = rooms[r].z1;
}
static void loading(const char *t, float p) { gfx_begin(); fogLo[0] = .55f; fogLo[1] = .85f; fogLo[2] = .92f; fogHi[0] = 0; fogHi[1] = .12f; fogHi[2] = .16f; gfx_background(); sceGuDisable(GU_DEPTH_TEST); sceGuEnable(GU_BLEND); gfx_image(T_LOGO, 240, 110, .85f, ~0u); gfx_rect(140, 206, 200, 3, 0x50ffffff); gfx_rect(140, 206, 200 * clampf(p, 0, 1), 3, ~0u); if (tex[T_FONT].data) gfx_text(T_FONT, t, 240, 214, 26, 1, ~0u); gfx_end(); }
static void sndProgress(float p) { loading("preparing sounds", p); }

static void start(int level) {
    world_reset(); memset(ball, 0, sizeof ball); camZ = 0; nextZ = 0; gTime = 0; camRoll = 0; curRoomI = -1; curLevel = level; for (nextDef = 0; nextDef < ndefs && defs[nextDef].level != level; nextDef++);
    balls = save.balls[level] > 0 ? save.balls[level] : 25; streak = save.streaks[level]; npow = 0; frenzy = nitro = slow = hitFlash = popT = cpT = 0; hintT = countT = pushT = usedT = 0; hintSeen = 0; lastBalls = balls; cx = 240; cy = 130; next_room(); room_colors(-.5f, -1);
    distBase = 0; for (int i = 0; i < nextDef - 1; i++) distBase += def_len(i); curRoom = 0; roomT = 0; slowK = 1; hurtT = endT = 0; camSpeed = (rooms[0].z0 - rooms[0].z1) / 32;
    for (int i = 0; i < 400 && !world_ready(40); i++) { world_spawn(); loading("loading", i / 60.f); } mode = PLAY; aud_music(rooms[0].music);
}
static void to_menu(void) {
    pressed = 0; world_reset(); mode = MENU; camZ = 0; camRoll = 0; shakeT = 0; aud_music("menu"); aud_pause(0); fogLo[0] = 1.75f; fogLo[1] = 1.6f; fogLo[2] = 1.95f; fogHi[0] = -.1f; fogHi[1] = .2f; fogHi[2] = .25f; menuX = shownLevel = sel; mFocus = -1; mPop = 0;
}

static void shoot(float px, float py, float speed, int real) { // same start point, lift and speed rules as the original
    extern float gravity; float foc = 136 / tanf(FOVY * PI / 360), c = cosf(camRoll), s = sinf(camRoll), x = (px - 240) / foc, y = (136 - py) / foc; V3 d = norm(v3(x * c - y * s, x * s + y * c, -1)); d.y += gravity * .01f;
    if (camSpeed > 5) speed += camSpeed - 5; Ball *b = &ball[ballAt++ % NBALL]; b->p = v3(0, .9f, camZ - .5f); b->v = mulf(d, speed); b->life = 4; b->nitro = real && nitro > 0; b->snd = b->hit = 0; b->spill = !real; if (real) save.st[3]++;
}
static void throw_ball(void) {
    if (frenzy <= 0) { if (balls < 1) { aud_play(aud_find("snd/clickup0.ogg"), .6f, 1, 0); return; } balls--; }
    static const float at[5][5][2] = {{{0, 0}}, {{-.4f, 0}, {.4f, 0}}, {{-.5f, .5f}, {.5f, .5f}, {0, -.5f}}, {{-.7f, 0}, {.7f, 0}, {0, .7f}, {0, -.7f}}, {{0, 0}, {-.8f, -.8f}, {.8f, -.8f}, {-.8f, .8f}, {.8f, .8f}}};
    int n = frenzy > 0 || nitro > 0 ? 1 : multi(); for (int i = 0; i < n; i++) shoot(cx + at[n - 1][i][0] * 16, cy + at[n - 1][i][1] * 16, 20, 1);
    aud_playv("snd/swoosh", 3, .55f, rnd(.95f, 1.1f));
}
static void hurt(void) { // the balls you lose tumble out in front of you
    tcrash = 0; int lost = balls < 10 ? balls : 10; balls -= lost; hitFlash = 1; shakeT = .5f; lose_streak(); aud_play(aud_find("snd/crash0.ogg"), 1, 1, 0);
    for (int i = 0; i < lost; i++) shoot(240 + rnd(-160, 160), 181 + rnd(-68, 68), camSpeed + rnd(4, 6), 0);
}
static void boom(V3 p) { aud_playv("snd/explosion", 3, .9f, 1); shakeT = .3f; puff(p, v3(0, 0, 0), .5f, 1.6f, .35f, 36, ~0u); for (int i = 0; i < 5; i++) puff(p, v3(rnd(-2, 2), rnd(-1, 2), rnd(-2, 2)), .3f, .9f, .8f, 37, 0x90ffffff); for (int i = 0; i < NSHAPE; i++) if (shapes[i].live && shapes[i].glass) { V3 d = sub(shapes[i].p, p); if (dot(d, d) < 3.2f) break_shape(i, p, mulf(norm(d), 9), 1); } }
static void balls_step(float dt) {
    static short nb[64]; for (int i = 0; i < NBALL; i++) { Ball *b = &ball[i]; if (b->life <= 0) continue; b->life -= dt; if (b->p.z > camZ + 1 || b->p.y < -14) { b->life = 0; continue; }
        int n = 0; float sp = len(b->v); for (int s = 0; s < NSHAPE && n < 64; s++) if (shapes[s].live) { V3 d = sub(shapes[s].p, b->p); float r = shapes[s].rad + sp * dt + .4f; if (dot(d, d) < r * r) nb[n++] = s; }
        int sub_ = (int)(sp * dt / .1f) + 1; if (sub_ > 10) sub_ = 10; float h = dt / sub_;
        for (int k = 0; k < sub_ && b->life > 0; k++) { b->v.y -= gravity * h; b->p = add(b->p, mulf(b->v, h)); V3 nn; float pen;
            for (int j = 0; j < n; j++) { Shape *s = &shapes[nb[j]]; if (!s->live || !touch_shape(s, b->p, BR, &nn, &pen)) continue;
                if (b->nitro) { boom(b->p); b->life = 0; if (!s->live) break; }
                if (s->glass && !b->hit && !b->spill) { b->hit = 1; save.st[2]++; } if (s->glass && !(b->spill && obst[s->ob].score)) { save.st[7]++; break_shape(nb[j], b->p, b->v, 0); b->v = mulf(b->v, .8f); continue; }
                if (s->button && !s->down) { s->down = 1; tdoor = s->ob; tdoorT = 0; aud_play(aud_find("snd/clickdown0.ogg"), 1, 1, 0); }
                Body *o = &bodies[s->body]; if (b->spill && obst[s->ob].score); else if (!o->fixed && !o->joints && o->parent < 0 && !o->hasMove) { o->awake = 1; o->vel = add(o->vel, mulf(b->v, .14f)); o->w = add(o->w, v3(rnd(-3, 3), rnd(-3, 3), rnd(-3, 3))); body_wake(s->body); } else if (o->joints && !o->hasRot) o->w = add(o->w, mulf(cross(sub(b->p, o->anchor), b->v), .03f));
                b->p = add(b->p, mulf(nn, pen)); float vn = dot(b->v, nn); if (vn < 0) { if (vn < -2) aud_playv("snd/object/metal", 2, clampf(-vn / 16, .1f, .8f), 1); b->v = sub(b->v, mulf(nn, vn * 1.5f)); } }
            if (b->life > 0 && boxes_hit(b->p, BR, &nn, &pen)) { b->p = add(b->p, mulf(nn, pen)); float vn = dot(b->v, nn); if (vn < 0) { if (vn < -1.5f) { aud_playv(nn.y > .5f ? "snd/ball/floor" : "snd/ball/wall", 4, clampf(-vn / 18, .08f, .7f), rnd(.95f, 1.05f)); if (b->nitro) { boom(b->p); b->life = 0; } } b->v = mulf(sub(b->v, mulf(nn, vn * 1.5f)), .985f); } }
            if (!b->spill) for (int q = 0; q < NPLACE; q++) { Place *p = &places[q]; if (!p->used || p->seg < 0 || segs[p->seg].state != 2) continue; Seg *g = &segs[p->seg]; for (int w = 0; w < g->h->npow && w < 32; w++) { if (p->powGone >> w & 1) continue; V3 d = sub(add(g->pow[w].p, v3(0, 0, p->z)), b->p); if (dot(d, d) > .24f) continue; p->powGone |= 1u << w; int kd = g->pow[w].kind; aud_play(aud_find("snd/item.ogg"), 1, 1, 0); if (kd > 2) { balls += 10; popN = 10; popT = 1; } else { if (npow > 3) npow = 3; memmove(powq + 1, powq, sizeof(int) * npow); powq[0] = kd; npow++; pushT = .4f; usedT = 0; } } } } }
}
static void use_power(void) { if (!npow) return; int k = powq[0]; npow--; memmove(powq, powq + 1, sizeof(int) * 3); usedK = k; usedT = .4f; pushT = 0; aud_play(aud_find(k == 2 ? "snd/slomo.ogg" : "snd/hud/powerup.ogg"), 1, 1, 0); frenzy = nitro = slow = 0; if (k == 0) frenzy = 7; if (k == 1) nitro = 7; if (k == 2) slow = 7; fireT = 0; } // a new one ends the old one

static void hint(int row, float secs) { if (hintSeen >> row & 1) return; hintSeen |= 1 << row; hintRow = row; hintT = secs; }
static void hud_step(float dt) { // the original's hint, countdown and icon timers
    if (streak > save.st[0]) save.st[0] = streak; if (balls > save.st[1]) save.st[1] = balls; int d = dist_now(), m = multi(); static int lm; if (m > lm && lm && d < 1000) hint(2, 5); lm = m;
    if (d > 5 && d < 30) hint(0, 3); if (d > 70 && d < 100) hint(1, 4); if (d < 1000 && hitFlash > 0) hint(3, 3); if (balls == 0) hint(4, 2.5f);
    hintT -= dt; countT -= dt; pushT = fmaxf(0, pushT - dt); usedT = fmaxf(0, usedT - dt); if (balls < lastBalls && balls < 10 && balls > 0) { countN = balls; countT = .6f; } lastBalls = balls;
}
static float progress(void) { int n = 0, first = -1; for (int i = 0; i < ndefs; i++) if (defs[i].level == curLevel) { if (first < 0) first = i; n++; } for (int i = 0; i < NROOM; i++) if (rooms[i].used && rooms[i].idx == curRoomI) return n ? clampf((curRoomI - first + (rooms[i].z0 - camZ) / (rooms[i].z0 - rooms[i].z1)) / n, 0, 1) : 0; return 0; }
#ifdef AUTOTEST
#define ROOMLOG(...) logf_(__VA_ARGS__)
#else
#define ROOMLOG(...) // no memory stick writes in the middle of play
#endif
static int zaps;
static void play_step(float dt) {
    float raw = dt;
    if (pressed & PSP_CTRL_START) { mode = PAUSE; pauseSel = -1; aud_pause(1); return; }
    fireT -= dt; int fire = pressed & (PSP_CTRL_CROSS | PSP_CTRL_RTRIGGER); if (frenzy > 0 && (held & (PSP_CTRL_CROSS | PSP_CTRL_RTRIGGER)) && fireT <= 0) fire = 1;
    if (npow && fire && (pressed & (PSP_CTRL_CROSS | PSP_CTRL_RTRIGGER))) { float x = cx - 240, y = cy - (272 - 100 * VK); if (x * x + y * y < 25 * 25) { use_power(); fire = 0; } } // the original is tapped
    if (fire) { throw_ball(); fireT = fireT > -.05f && frenzy > 0 ? fireT + .1f : .1f; }
    if (pressed & (PSP_CTRL_SQUARE | PSP_CTRL_LTRIGGER)) use_power();
    frenzy -= dt; nitro -= dt; slow -= dt; hitFlash = fmaxf(0, hitFlash - dt); popT -= dt / .8f; hud_step(dt); cpT -= dt; shakeT = fmaxf(0, shakeT - dt); { float w = slow > 0 ? 1 / 3.f : 1; slowK = w < slowK ? fmaxf(w, slowK - .6f * dt) : fminf(w, slowK + .6f * dt); dt *= slowK; }
    gTime += dt; roomT += dt * (1 - endT); if (curRoom) { float n = (curRoom->z0 - curRoom->z1) / 32, w = clampf((camZ - curRoom->z1) / fmaxf(32 - roomT, .5f), n * .6f, n * 1.6f); camSpeed += (w - camSpeed) * fminf(1, dt); } camZ -= camSpeed * spdX * dt * (1 - endT); while (nextZ > camZ - 62) { float z = nextZ; next_room(); if (nextZ == z) break; }
    world_spawn(); room_colors(camZ, dt); world_step(dt); balls_step(dt); shards_step(dt);
    for (int r = 0; r < NROOM; r++) if (rooms[r].used && camZ <= rooms[r].z0 && camZ > rooms[r].z1) { Room *q = curRoom = &rooms[r]; if (q->rot) camRoll = 2 * PI * q->rot * (q->z0 - camZ) / (q->z0 - q->z1); else camRoll = 0;
        if (q->idx != curRoomI) { if (curRoomI >= 0) { aud_music(q->music); distBase += def_len(curRoomI); } curRoomI = q->idx; roomT = 0; ROOMLOG("room %d at %.1f s, distance %d, speed %.2f", curRoomI, gTime, (int)distBase, camSpeed); save.st[4]++; save.st[5] += streak; save.st[6] += balls; if (q->level != curLevel) { curLevel = q->level; cpT = 3; cpSaved = balls >= save.balls[curLevel]; if (balls > save.balls[curLevel]) { save.balls[curLevel] = balls; save.streaks[curLevel] = streak; } save_write(); aud_play(aud_find("snd/transition.ogg"), 1, 1, 0); } } }
    // As in the original: only what crosses the middle of the view hits you, each hit costs 10 balls, and then nothing can hurt you for a second
    hurtT -= raw; float step = camSpeed * spdX * dt * (1 - endT); int n = (int)(step / .04f) + 1;
    for (int i = 0; i < NOB; i++) { Obst *o = &obst[i]; if (!o->used) continue; float d = camZ - o->p.z; if (d < 0 && !o->dead) { o->dead = 1; if (o->score && !o->cleared) lose_streak(); } if (d < -6) { ob_free(i); continue; } if (o->score || d > 9) continue;
        for (int b = o->firstBody; b >= 0; b = bodies[b].next) { int loose = bodies[b].awake && !bodies[b].fixed; for (int s = bodies[b].first; s >= 0; ) { int nx = shapes[s].next, in = 0; V3 q; float pen; if (shapes[s].mask && !shapes[s].button && fabsf(shapes[s].p.z - camZ) < shapes[s].rad + step + .1f) for (int k = 0; k <= n && !in; k++) in = touch_shape(&shapes[s], v3(0, 1, camZ + step * k / n), .025f, &q, &pen);
            if (in) { int glass = shapes[s].glass; if (glass) break_shape(s, v3(0, 1, camZ), v3(0, 0, -7), 0); if (hurtT <= 0 && !loose) { tcrashGlass = glass; hurtT = 1; hurt(); } if (glass) break; } s = nx; } } if (mode != PLAY) return; }
    for (int i = 0; i < laserN; i++) { V3 a = lasers[i].a, ab = sub(lasers[i].b, a); float l2 = fmaxf(dot(ab, ab), 1e-6f);
        for (int k = -1; k < NBALL; k++) { V3 q = k < 0 ? v3(0, 1, camZ) : ball[k].p; if (k >= 0 && ball[k].life <= 0) continue; V3 e = sub(q, add(a, mulf(ab, clampf(dot(sub(q, a), ab) / l2, 0, 1)))); float r = k < 0 ? .1f : BR; if (dot(e, e) > r * r) continue;
            if (k < 0) { if (hurtT <= 0) { hurtT = 1; aud_play(aud_find("snd/laser/discharge0.ogg"), 1, 1, 0); hurt(); if (mode != PLAY) return; } }
            else { ball[k].life = 0; zaps++; aud_play(aud_find("snd/laser/discharge0.ogg"), .7f, rnd(.95f, 1.05f), 0); puff(q, v3(0, 0, 0), .5f, .9f, .25f, 21, ~0u); for (int z = 0; z < 6; z++) puff(q, v3(rnd(-2, 2), rnd(-1, 3), rnd(-2, 2)), .12f, .02f, .5f, 17, 0xffa0c0ff); } } }
    // As in the original: at 0 balls the fail sound plays at once and the camera glides to a stop in 200 frames; a crystal hit by the last ball gets you going again
    if (balls <= 0 && frenzy <= 0) { if (endT <= 0) { aud_play(aud_find("snd/failed.ogg"), 1, 1, 0); shakeT = fmaxf(shakeT, .7f); } endT += raw * .3f; if (endT >= 1) game_over(); } else endT = fmaxf(0, endT - raw * .3f);
}
enum { K_TRI, K_SQU, K_X, K_O, K_SEL };
static void key_icon(int k, float x, float y, unsigned c) { float w = k == K_SEL ? 32 : 16; gfx_sprite(T_KEYS, roundf(x - w / 2), roundf(y - 8), w, 16, k / 6.f, 0, (k + w / 16) / 6.f, 1, c); }
static void legend(float y, float size, int k1, const char *t1, int k2, const char *t2) { // button pictures with what they do, centred
    float a = gfx_text(T_FONT, t1, 0, -200, size, 0, 0), b = t2 ? gfx_text(T_FONT, t2, 0, -200, size, 0, 0) : 0, w = (k1 >= 0 ? 21 : 0) + a + (t2 ? 26 + 21 + b : 0), x = 240 - w / 2;
    if (k1 >= 0) { key_icon(k1, x + 8, y + size / 2, ~0u); x += 21; } gfx_text(T_FONT, t1, x, y, size, 0, ~0u); x += a + 26; if (t2) { key_icon(k2, x + 8, y + size / 2, ~0u); gfx_text(T_FONT, t2, x + 21, y, size, 0, ~0u); }
}
static void hud(void) {
    if (clean) return;
    char b[24]; sceGuDisable(GU_DEPTH_TEST); const float ix = 219, iy = 26, isz = 50; // the original's 90 left of centre, 110 down and 210 across, on whole pixels
    int m = multi();
    gfx_sprite(T_PROGRESS, 0, 0, 480 * progress(), 64 * VK, 0, 0, 1, 1, ~0u); gfx_image(T_PAUSEB, 480 - 110 * VK, 110 * VK, 128 * VK / tex[T_PAUSEB].w, ~0u);
    // ball icon with the dots for multiball, and the ball count to its right
    if (frenzy > 0) gfx_image(T_INF, 240 + 70 * VK, iy, 178 * VK / tex[T_INF].w, ~0u); else { sprintf(b, "%d", balls); gfx_text(T_NUMB, b, 240, 40 * VK, 128 * VK, 0, ~0u); }
    gfx_sprite(T_STREAK, ix - isz / 2, iy - isz / 2, isz, isz, .2f, 0, .4f, 1, ~0u); if (streak < 40) gfx_pie(T_STREAK, ix, iy, isz, 0, .2f, (streak % 10) / 10.f, ~0u); gfx_sprite(T_SBALLS, ix - isz / 2, iy - isz / 2, isz, isz, (m - 1) * .2f, 0, m * .2f, 1, ~0u);
    float on[3] = {frenzy, nitro, slow}; unsigned edge = 0; static const float ec[3][3] = {{0, 1, 0}, {1, 1, 0}, {1, 0, 1}};
    for (int i = 0; i < 3; i++) if (on[i] > 0) { float f = on[i] / 7, a = f < .25f ? cosf(f * 4 * PI * 5 + PI) * .4f + .6f : 1, e = clampf((7 - on[i]) * 2, 0, 1), z = isz * (1 + 3 * (1 - e) * (1 - e)); gfx_pie(T_STREAK, ix, iy, z, (i + 2) * .2f, (i + 3) * .2f, f, rgba(1, 1, 1, e)); edge = rgba(ec[i][0], ec[i][1], ec[i][2], a); }
    sprintf(b, "%d", dist_now()); gfx_text(T_NUM, b, 50 * VK, 272 - 160 * VK, 128 * VK, 0, ~0u);
    float pe = 1 - pushT / .4f, ue = 1 - usedT / .4f; pe = 1 - (1 - pe) * (1 - pe); ue = 1 - (1 - ue) * (1 - ue);
    for (int i = npow - 1; i >= 0; i--) { // the next power-up sits bottom centre, older ones queue to its left
        float x = i ? 240 - (30 + 90 * i) * VK : 240, y = 272 - (i ? 70 : 100) * VK, z = i ? .5f : 1, a = i ? .3f : 1;
        if (pushT > 0) { if (!i) { y -= 100 * VK * (1 - pe); z = 2 - pe; a = pe; } else { x += (i == 1 ? 120 : 90) * VK * (1 - pe); if (i == 1) { y -= 30 * VK * (1 - pe); z = 1 - .5f * pe; a = 1 - .7f * pe; } } }
        else if (usedT > 0) { x -= (i ? 90 : 120) * VK * (1 - ue); if (!i) { z = .5f + .5f * ue; a = .3f + .7f * ue; y += 30 * VK * (1 - ue); } }
        gfx_sprite(T_POWER, x - isz * z / 2, y - isz * z / 2, isz * z, isz * z, powq[i] / 3.f, 0, (powq[i] + 1) / 3.f, 1, rgba(1, 1, 1, a)); }
    if (npow && usedT <= 0) key_icon(K_SQU, 240 + isz / 2 + 10, 272 - 100 * VK, rgba(1, 1, 1, pushT > 0 ? pe : 1));
    if (usedT > 0) { float z = isz * (1 + ue); gfx_sprite(T_POWER, 240 - z / 2, 272 - (100 + 100 * ue) * VK - z / 2, z, z, usedK / 3.f, 0, (usedK + 1) / 3.f, 1, rgba(1, 1, 1, 1 - ue)); }
    if (hintT > -.2f) { float a = hintT > 0 ? 1 : 1 + hintT * 5; gfx_sprite(T_HINTS, 0, 272 - 200 * VK, 480, 200 * VK, 0, hintRow * .2f, 1, hintRow * .2f + .2f, rgba(1, 1, 1, a)); }
    if (countT > 0) { float t = .6f - countT, e = t < .5f ? 1 - cosf(t * PI) : 1, z = 128 * VK * (5 - 4 * e); sprintf(b, "%d", countN); gfx_text(T_BIGNUM, b, 240 - z * (countN == 1 ? 30 : 50) / 128, 136 - 200 * VK - z * 70 / 128, z, 0, rgba(1, 1, 1, cosf(t / .6f * PI / 2))); }
    if (popT > 0) { float z = 115 * VK * clampf((1 - popT) * 4, 0, 1); sprintf(b, "+%d", popN); gfx_text(T_NUMB, b, 240 + (180 + 70 * (1 - popT)) * VK, 100 * VK - z / 2, z, 1, rgba(1, 1, 1, 1 - (1 - popT) * (1 - popT))); }
    if (cpT > 0) { float a = clampf(fminf(cpT, 3 - cpT) * 2, 0, 1), e = clampf((2 - cpT) * 2, 0, 1); gfx_image(T_CHECK, 240, 136, 960 * VK / tex[T_CHECK].w, rgba(1, 1, 1, a)); if (curLevel < nlevels - 1) sprintf(b, "%d", curLevel); else strcpy(b, "\x01");
        gfx_text(T_NUML, b, 240 + 348 * VK, 136 - 64 * VK, 128 * VK, 1, rgba(0, 0, 0, a)); if (cpSaved && e > 0) gfx_image(T_SAVED, 240, 136 + 150 * VK, 532 * VK / tex[T_SAVED].w * (2 - e), rgba(1, 1, 1, fminf(a, e))); }
    if (hitFlash > 0) edge = rgba(1, 0, 0, hitFlash); if (edge) gfx_sprite(T_BORDER, 0, 0, 480, 272, 0, 0, 1, 1, edge);
    if (mode == PLAY) { gfx_image(T_CROSS, roundf(cx), roundf(cy), 32.f / tex[T_CROSS].w, ~0u); gfx_rect(cx - 1, cy - 1, 2, 2, 0xb0ffffff); }
}
static void draw_game(void) {
    V3 c = v3(rnd(-1, 1) * shakeT * .07f, 1 + rnd(-1, 1) * shakeT * .07f, camZ); gfx_view(c, camRoll, FOVY); gfx_background(); draw_world();
    int o[NBALL], n = 0; for (int i = 0; i < NBALL; i++) if (ball[i].life > 0) { int k = n++; while (k > 0 && ball[o[k - 1]].p.z > ball[i].p.z) { o[k] = o[k - 1]; k--; } o[k] = i; } // far ones first
    for (int k = 0; k < n; k++) { Ball *b = &ball[o[k]]; draw_ball(b->p, BR * 1.05f, b->nitro ? v3(1, .6f, .3f) : v3(1, 1, 1), 1 - clampf(.05f * (camZ - b->p.z - 5), 0, 1)); }
    hud();
}

/* The menu, laid out as in the original menu/main.lua (2048 units wide) and seen through the original engine's menu camera:
   50 units to the side, 4 up, looking across the scenes, which stand 32 units apart and are squashed on wide screens. */
#define SPAN 32
static float mcx = 50, mcy = 4, mcz = 0; static int mItem; static float popA, sndT; // focus -1 levels, 0 score, 1 options, 2 more, 3 help; pop 1 play 2 score 3 options 4 more 5 help
static int unlocked(int l) { return l == 0 || save.balls[l] > 0; }
static void menu_scene(void) {
    int c = (int)(menuX + .5f); for (int i = 0; i < NPLACE; i++) if (places[i].used && abs((int)(-places[i].z / SPAN + .5f) - c) > 1) { if (places[i].seg >= 0) segs[places[i].seg].refs--; places[i].used = 0; }
    for (int k = c - 1; k <= c + 1; k++) if (k >= 0 && k < nlevels && k < 11) { int f = 0; for (int i = 0; i < NPLACE; i++) if (places[i].used && (int)(-places[i].z / SPAN + .5f) == k) f = 1; if (f) continue; char n[16]; if (unlocked(k)) sprintf(n, "menu/%d", k + 1); else strcpy(n, "menu/hidden"); int w = world_request(n); if (w >= 0) for (int i = 0; i < NPLACE; i++) if (!places[i].used) { Place p = {1, -1 - w, 0, -SPAN * k, 0, 0, -10}; places[i] = p; break; } }
    float z = camZ; camZ = -31.8f * menuX; world_spawn(); const float sq = (272 / 480.f) / .75f, up = -2 + 4 * (1 - sq);
    float lo[3], hi[3]; static const float ml[3] = {2.2f, 2, 2.4f}, mh[3] = {-1.4f, -.5f, -.7f}; memcpy(lo, fogLo, 12); memcpy(hi, fogHi, 12); memcpy(fogLo, ml, 12); memcpy(fogHi, mh, 12);
    zNear = 4; fogNear = 55; fogFar = 83.6f; gfx_view_side(v3(mcx, (mcy - up) / sq, camZ + mcz), sq, FOVY); sceGuDisable(GU_DEPTH_TEST); gfx_rect(0, 0, 480, 272, rgba(0, .2f, .25f, 1)); sceGuEnable(GU_DEPTH_TEST); sideView = 1; draw_segments(); sideView = 0;
    camZ = z; zNear = .2f; fogNear = 5; fogFar = 25; memcpy(fogLo, lo, 12); memcpy(fogHi, hi, 12);
}
static void vimg(int t, float x, float y, float w, float h, unsigned c) { gfx_sprite(t, roundf(x * VK), roundf(y * VK), roundf(w * VK), roundf(h * VK), 0, 0, 1, 1, c); } // original units, from the top left
static void vtext(int f, const char *s, float x, float y, float sc, int al, unsigned c) { gfx_text(f, s, x * VK, (y - 64 * sc) * VK, 128 * sc * VK, al, c); } // y is the middle
static void pop_open(int p) { mPop = p; mItem = 0; popA = 0; aud_play(aud_find(p == 1 ? "snd/menu/showcheckpoint.ogg" : p == 2 ? "snd/menu/score_open.ogg" : "snd/menu/showmenu.ogg"), 1, 1, 0); }
static void pop_close(void) { aud_play(aud_find(mPop == 2 ? "snd/menu/score_close.ogg" : "snd/menu/hidemenu.ogg"), 1, 1, 0); mPop = 0; save_write(); }
// If this PSP misses too many screen refreshes, leave out smoke, then mirror balls and bending glass; try again in the next room
static int userQ = 2, autoQ = 2;
static void auto_quality(void) {
    static int n, miss, room = -9; int f = gfx_frames(); if (mode != PLAY || clean) { n = miss = 0; quality = userQ; return; }
    if (curRoomI != room) { room = curRoomI; autoQ = 2; n = -30; miss = 0; }
    if (++n > 0 && f > 1 && f < 6) miss++; if (n >= 45) { if (miss > 9 && autoQ > 0 && userQ > 0) { autoQ = (autoQ < userQ ? autoQ : userQ) - 1; logf_("too slow, quality %d", autoQ); } n = miss = 0; }
    quality = userQ < autoQ ? userQ : autoQ;
}
static void apply_options(void) { aud_options(!(save.opt & 1), !(save.opt & 2)); userQ = quality = 2 - (save.opt >> 2 & 3); { extern int aud_forcehalf; aud_forcehalf = quality == 0; } }
static void psel(int t, float bx, float by, float size, float x0, float y0, float x1, float y1) { gfx_sprite(t, (bx + x0) * VK, (by + y0) * VK, (x1 - x0) * VK, (y1 - y0) * VK, x0 / size, y0 / size, x1 / size, y1 / size, ~0u); }
static void menu_frame(float dt) {
    static float t; t += dt; char b[24]; const float H = 272 / VK, cy = H / 2; int go = 0, last = 0; while (last + 1 < nlevels && unlocked(last + 1)) last++;
    int lr = (pressed & (PSP_CTRL_RIGHT | PSP_CTRL_RTRIGGER) ? 1 : 0) - (pressed & (PSP_CTRL_LEFT | PSP_CTRL_LTRIGGER) ? 1 : 0), ud = (pressed & PSP_CTRL_DOWN ? 1 : 0) - (pressed & PSP_CTRL_UP ? 1 : 0), ok = pressed & (PSP_CTRL_CROSS | PSP_CTRL_START), back = pressed & PSP_CTRL_CIRCLE;
    int quick = pressed & PSP_CTRL_SELECT ? 2 : pressed & PSP_CTRL_TRIANGLE ? 3 : pressed & PSP_CTRL_SQUARE ? 4 : back ? 5 : 0; // straight to score, options, more, help
    if (mPop > 1 && quick && quick == mPop && !back) { pop_close(); quick = 0; } else if (!mPop && quick) pop_open(quick);
    else if (!mPop) { if (ud > 0 && mFocus < 0) mFocus = 1; else if (ud < 0 && mFocus >= 0) mFocus = -1;
        if (mFocus < 0) { int n = sel + lr; if (lr && n >= 0 && n < nlevels && n <= last + 1) { sel = n; aud_play(aud_find("snd/menu/camera_pan.ogg"), .6f, 1, 0); } if (ok && unlocked(sel)) { if (sel) pop_open(1); else go = 1; } }
        else { mFocus = clampf(mFocus + lr, 0, 3); if (ok) pop_open(mFocus + 2); } }
    else { popA = fminf(1, popA + dt / .15f); sndT += dt;
        if (back) pop_close();
        else if (mPop == 1) { if (ok) go = 1; } else if (mPop == 2 || mPop == 5) { if (ok) pop_close(); }
        else if (mPop == 3) { if (ud) mItem = ud > 0 ? 2 : mItem == 2 ? 0 : mItem; if (lr) mItem = mItem == 2 ? 2 : lr > 0; if (ok) { if (mItem == 0) save.opt ^= 1; if (mItem == 1) save.opt ^= 2; if (mItem == 2) { int q = (save.opt >> 2 & 3) + 1; save.opt = (save.opt & 3) | (q > 2 ? 0 : q) << 2; } apply_options(); aud_play(aud_find("snd/clickdown0.ogg"), .6f, 1, 0); } }
        else if (mPop == 4) mItem = clampf(mItem + ud, 0, 4); }
    menuX += (sel - menuX) * fminf(1, dt * 6); menu_scene(); sceGuDisable(GU_DEPTH_TEST); sceGuEnable(GU_BLEND);
    vimg(T_EDGE, 0, -100, 2048, 1030, ~0u); vimg(T_GRAD, 0, H - 385, 2048, 385, ~0u); if (clean) return;
    static const struct { int t; float x, w; } bar[4] = {{T_BSCORE, 55, 756}, {T_OPTIONS, 2048 - 649 - 373, 373}, {T_BMORE, 2048 - 347 - 281, 281}, {T_BHELP, 2048 - 55 - 270, 270}};
    for (int i = 0; i < 4; i++) for (int k = 0; k < (i == mFocus ? 4 : 1); k++) vimg(bar[i].t, bar[i].x, H - 155, bar[i].w, 100, ~0u);
    if (!mPop) { static const signed char kk[4] = {K_SEL, K_TRI, K_SQU, K_O}; for (int i = 0; i < 4; i++) key_icon(kk[i], (bar[i].x + bar[i].w / 2) * VK, 272 - 155 * VK - 10, ~0u); }
    static const short rs[15] = {0, 1000, 2000, 3000, 4000, 5000, 6000, 7000, 8000, 9000, 10000, 10500, 11000, 11500, 12000}; int rk = 0; while (rk < 14 && save.best >= rs[rk + 1]) rk++;
    sprintf(b, "%d", save.best); vtext(T_NUM, b, 325, H - 106, .5f, 2, rgba(.75f, .9f, .95f, 1)); gfx_sprite(T_RANKS, 360 * VK, (H - 153) * VK, 500 * VK, 100 * VK, 0, rk / 20.f, 1, (rk + 1) / 20.f, ~0u);
    const float dep = 1.194f, wide = 4 * (1 - H / 1536), foc = 1024 / .57735f; // the buttons float 7 units in front of the menu's own plane
    for (int i = 0; i <= last; i++) { float x = (SPAN * i - 31.8f * menuX) / 30 * foc + 15, y = BTN_DROP / 30 * foc - 50 - 75 * wide, bob = sinf(t * 2 + 2 * (i + 1)) * 5, X = 1024 + x * dep, Y = cy + y * dep; if (X < -300 || X > 2350) continue;
        int t0 = i == 0 ? T_START : i == nlevels - 1 ? T_ENDLESS : T_BUTTON; vimg(t0, X - 147 * dep, Y + (bob - 172) * dep, 294 * dep, 344 * dep, ~0u); vimg(T_POLE, X - 57 * dep, Y + 96 * dep, 114 * dep, 128 * dep, ~0u);
        if (i && i < nlevels - 1) { sprintf(b, "%d", i); vtext(T_NUML, b, X, Y + (bob - 35) * dep, dep, 1, ~0u); } if (i == sel && !mPop && mFocus < 0) key_icon(K_X, (X + 190 * dep) * VK, (Y + (bob - 0) * dep) * VK, ~0u); }
    vimg(T_LOGO, 1028 - 912, 203 - 159, 1824, 318, ~0u);
    if (mPop) { float a = popA, e = 1 - (1 - a) * (1 - a); gfx_rect(0, 0, 480, 272, rgba(0, 0, 0, .5f * a)); unsigned w = rgba(1, 1, 1, a);
        if (mPop == 1) { float z = 746 * (.3f + .7f * e), bx = 1024 - 373, by = cy - 373; vimg(T_PLAYM, 1024 - z / 2, cy - z / 2, z, z, w); if (a >= 1) { psel(T_PLAYS, bx, by, 746, 160, 400, 590, 605); int m = clampf(save.streaks[sel] / 10, 0, 4); gfx_sprite(T_SBALLS, (954 - 84) * VK, (cy - 40 - 84) * VK, 168 * VK, 168 * VK, m * .2f, 0, m * .2f + .2f, 1, ~0u); sprintf(b, "%d", save.balls[sel]); vtext(T_NUMB, b, 1060, cy - 45, .8f, 1, ~0u); if (sel < nlevels - 1) sprintf(b, "%d", sel); else strcpy(b, "\x01"); vtext(T_NUML, b, 1239, cy - 151, .68f, 1, rgba(0, 0, 0, 1)); } }
        if (mPop == 2) { vimg(T_SCOREBG, 0, cy - 435 * e, 2048, 870 * e, w); if (a >= 1) { float k = clampf((sndT - .3f), 0, 1); int *s = save.st, v[8] = {save.best, s[0], s[1], s[3] ? s[2] * 100 / s[3] : 0, s[4] ? s[5] / s[4] : 0, s[4] ? s[6] / s[4] : 0, s[3], s[7]}; for (int i = 0; i < 8; i++) { sprintf(b, i == 3 ? "%d%%" : "%d", (int)(v[i] * k)); vtext(T_NUM, b, i < 4 ? 620 : 1520, cy - 425 + (i % 4) * 89 + 360 + 38, .6f, 0, ~0u); } } }
        if (mPop == 3 || mPop == 4) { float z = 856 * (1.5f - .5f * e), z2 = 856 * (1.2f - .2f * e), bx = 1024 - 428, by = cy - 428; vimg(mPop == 3 ? T_OPTM : T_MOREM, 1024 - z / 2, cy - z2 / 2, z, z2, w); if (a >= 1) {
            if (mPop == 4) psel(T_MORES, bx, by, 856, 170, 113 + 125 * mItem, 800, 241 + 125 * mItem);
            else { int mo = save.opt & 1, so = save.opt >> 1 & 1, q = save.opt >> 2 & 3; psel(T_OPTS, bx, by, 856, mo ? 250 : 70, 218, mo ? 428 : 249, 418); psel(T_OPTS, bx, by, 856, so ? 609 : 430, 218, so ? 790 : 608, 418); if (mItem == 2) psel(T_OPTS, bx, by, 856, 180, 566, 670, 768);
                float fx = mItem == 0 ? 249 : 609; if (mItem < 2) { gfx_rect((bx + fx - 90) * VK, (by + 425) * VK, 180 * VK, 1.5f, 0xffffffff); } gfx_sprite(T_TGFX, (1024 - 256) * VK, (cy + 165) * VK, 512 * VK, 128 * VK, 0, (2 - q) / 3.f, 1, (3 - q) / 3.f, ~0u); } } }
        if (mPop == 5) { float s = .6f + .4f * e; vimg(T_HELPM, 0, cy - 435 * s, 2048, 870 * s, w); }
        if (a >= 1) { if (mPop == 1) legend(244, 22, K_X, "play", K_O, "back"); else if (mPop == 3) legend(244, 22, K_X, "change", K_O, "back"); else legend(244, 22, K_O, "back", 0, 0); } }
    if (go) { mPop = 0; mFocus = -1; aud_play(aud_find("snd/menu/hidemenu.ogg"), .8f, 1, 0); gfx_end(); start(sel); gfx_begin(); }
}

#ifdef AUTOTEST
/* data/autotest.txt drives the game: "<frame> <command> [arg]" */
static struct { int f; char c[12]; char a[32]; } tst[64]; static int ntst, tat, autop, god, lag; static FILE *perf; static int perfN; static float perfT, perfMax, perfS; unsigned nTri, nSeg, nCall;
static void test_load(void) { FILE *f = fopen("data/autotest.txt", "r"); while (f && ntst < 64 && fscanf(f, "%d %11s %31s", &tst[ntst].f, tst[ntst].c, tst[ntst].a) == 3) ntst++; if (f) fclose(f); }
int tbreak = -1;
static unsigned hold; static int test_frame(int fr) {
    pressed = 0; held = hold; { static int on, th; int k = frenzy > 0 ? 1 : nitro > 0 ? 2 : slow > 0 ? 3 : 0; if (k != on) { logf_("f%d power %d -> %d, thrown %d, balls %d, waiting %d", fr, on, k, save.st[3] - th, balls, npow); th = save.st[3]; on = k; } } int shot = -1; static int nd; { static int nb = 0; if (tbreak >= 0) { if ((tbreak == 1 || tbreak == 3 || tbreak == 7) && nb < 9) shot = 60 + nb++; if (++tbreak > 40) tbreak = -1; } } { static int nt; static short seen[6]; for (int i = 0; i < NBODY && nt < 6; i++) if (bodies[i].used && bodies[i].ride && !bodies[i].gone) { float d = camZ - bodies[i].p.z; int k; if (d < 5 || d > 7.5f) continue; for (k = 0; k < nt; k++) if (seen[k] == i) break; if (k < nt) continue; seen[nt++] = i; logf_("ride body %d on %d y %.2f tower y %.2f vel %.2f", i, bodies[i].ride - 1, bodies[i].p.y, bodies[bodies[i].ride - 1].p.y, bodies[bodies[i].ride - 1].vel.y); if (nt < 4) shot = 90 + nt; } } static int lb = -1; if (mode == PLAY && balls != lb) { logf_("f%d balls %d -> %d", fr, lb, balls); lb = balls; } if (tcrash >= 0) { if (tcrash == 0) logf_("crash glass %d balls %d", tcrashGlass, balls); if ((tcrash == 3 || tcrash == 12 || tcrash == 24) && nd < 6 && (!tcrashGlass || god < 2)) shot = nd++; if (++tcrash > 24) tcrash = -1; } if (tdoor >= 0) { if (tdoorT == 1 || tdoorT == 45) { for (int b = obst[tdoor].firstBody; b >= 0; b = bodies[b].next) logf_("door ob %d t %d body %d at %.2f %.2f %.2f", tdoor, tdoorT, b, bodies[b].p.x, bodies[b].p.y, bodies[b].p.z); if (nd < 6) shot = nd++; } if (++tdoorT > 45) tdoor = -1; } if (god && balls < 90) balls = 99; if (god == 2) pressed = 0;
    if (autop && mode == PLAY && fr % 7 == 0) { float bd = 13; int bs = -1; for (int i = 0; i < NSHAPE; i++) { Shape *s = &shapes[i]; if (!s->live || (!s->glass && !s->button) || s->down) continue; float d = camZ - s->p.z; V3 n; float p; if (d < 2.5f || d > bd) continue; if (autop == 2 && (s->button || !strcmp(obst[s->ob].type, "laser"))); else if (autop == 2) continue; else if (!obst[s->ob].score && !s->button && !touch_shape(s, v3(0, 1, s->p.z), .35f, &n, &p)) continue; bd = d; bs = i; } if (bs >= 0) { float d; gfx_project(shapes[bs].p, &cx, &cy, &d); if (cx > 0 && cx < 480 && cy > 0 && cy < 272) pressed |= PSP_CTRL_CROSS; } }
    while (tat < ntst && tst[tat].f <= fr) { char *c = tst[tat].c, *a = tst[tat].a; if (!strcmp(c, "press")) pressed |= strtoul(a, 0, 16); else if (!strcmp(c, "hold")) { hold = strtoul(a, 0, 16); held = hold; pressed |= hold; } else if (!strcmp(c, "film")) film = atoi(a); else if (!strcmp(c, "clean")) clean = atoi(a); else if (!strcmp(c, "aimx")) cx = atof(a); else if (!strcmp(c, "aimy")) cy = atof(a); else if (!strcmp(c, "add")) { memmove(powq + 1, powq, 12); powq[0] = atoi(a); npow++; } else if (!strcmp(c, "auto")) autop = atoi(a); else if (!strcmp(c, "god")) god = atoi(a); else if (!strcmp(c, "balls")) balls = atoi(a); else if (!strcmp(c, "unlock")) for (int i = 1; i < 11; i++) { save.balls[i] = i <= atoi(a) ? 30 + i : 0; save.streaks[i] = i * 7; } else if (!strcmp(c, "level")) { start(atoi(a)); autop = 1; } else if (!strcmp(c, "rec")) { extern int recWant; recWant = 1; } else if (!strcmp(c, "wav")) { extern int recN; extern short *recBuf; if (recBuf) { FILE *f = fopen("rec.raw", "wb"); fwrite(recBuf, 2, recN, f); fclose(f); } logf_("recorded %d", recN); } else if (!strcmp(c, "mx")) mcx = atof(a); else if (!strcmp(c, "half")) { extern int aud_forcehalf; aud_forcehalf = 1; } else if (!strcmp(c, "my")) mcy = atof(a); else if (!strcmp(c, "mz")) mcz = atof(a); else if (!strcmp(c, "sel")) sel = atoi(a); else if (!strcmp(c, "qual")) userQ = atoi(a); else if (!strcmp(c, "lag")) lag = atoi(a); else if (!strcmp(c, "beams")) logf_("beams %d zapped %d", laserN, zaps); else if (!strcmp(c, "speed")) spdX = atof(a) / 5; else if (!strcmp(c, "shot")) shot = tat; else if (!strcmp(c, "power")) { powq[0] = atoi(a); npow = 1; } else if (!strcmp(c, "quit")) { struct mallinfo m = mallinfo(); { int em = 0; for (int i = 0; i < NOB; i++) em += obst[i].used && !strcmp(obst[i].type, "laser"); logf_("lasers left %d beams %d zapped balls %d", em, laserN, zaps); } logf_("quit ok frame %d dist %d balls %d best %d heap %d KB", fr, dist_now(), balls, save.best, m.uordblks / 1024); sceKernelExitGame(); } tat++; }
    return shot;
}
#endif

int main(int argc, char **argv) {
    sceKernelStartThread(sceKernelCreateThread("cb", cbThread, 0x11, 0xFA0, 0, 0), 0, 0); scePowerSetClockFrequency(333, 333, 166); sceCtrlSetSamplingCycle(0); sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG); srand(sceKernelGetSystemTimeLow());
    gfx_init(); FILE *f = fopen("data/levels.txt", "r"); if (!f) { pspDebugScreenInit(); pspDebugScreenPrintf("\n  Game files are missing.\n\n  Run SmashHitPSP.exe on your PC with your\n  Smash Hit 1.0.0 APK, then copy the whole\n  PSP folder to your memory stick.\n\n  Press HOME to quit."); sceKernelSleepThread(); } fclose(f);
    gfx_load_logo(); loading("", 0); gfx_load_all(); loading("loading", .2f); load_levels(); save_read(); world_boot(); script_boot(); aud_init(sndProgress); apply_options(); { struct mallinfo m = mallinfo(); logf_("boot: %d levels, %d rooms, %d segments, sounds %d KB, heap used %d KB", nlevels, ndefs, nInfo, aud_mem / 1024, m.uordblks / 1024); } to_menu();
#ifdef AUTOTEST
    test_load(); int fr = 0;
#endif
    unsigned last = sceKernelGetSystemTimeLow(), prev = 0;
    for (;;) {
        unsigned now = sceKernelGetSystemTimeLow(); last = now; float dt = clampf(gfx_frames(), 1, 3) / 59.94f; auto_quality(); SceCtrlData p; sceCtrlPeekBufferPositive(&p, 1); held = p.Buttons; pressed = held & ~prev; prev = held;
        float ax = (p.Lx - 128) / 128.f, ay = (p.Ly - 128) / 128.f, am = sqrtf(ax * ax + ay * ay); if (am < .2f) ax = ay = 0; else { float k = (fminf(am, 1) - .2f) / .8f; k = k * (.35f + .65f * k) / am; ax *= k; ay *= k; }
        if (held & PSP_CTRL_LEFT) ax -= .55f; if (held & PSP_CTRL_RIGHT) ax += .55f; if (held & PSP_CTRL_UP) ay -= .55f; if (held & PSP_CTRL_DOWN) ay += .55f;
        cx = clampf(cx + ax * 430 * dt, 4, 476); cy = clampf(cy + ay * 380 * dt, 4, 268);
#ifdef AUTOTEST
        dt = 1 / 30.f; int shot = test_frame(fr++); unsigned t0 = sceKernelGetSystemTimeLow();
#endif
#ifdef AUTOTEST
        while (lag && sceKernelGetSystemTimeLow() - t0 < lag * 1000u);
#endif
        if (mode == PLAY) play_step(dt);
        else if (mode == PAUSE) { if (pressed & PSP_CTRL_UP) pauseSel = 0; if (pressed & PSP_CTRL_DOWN) pauseSel = 1; if (pressed & PSP_CTRL_CROSS && pauseSel == 0) pressed |= PSP_CTRL_CIRCLE; if (pressed & PSP_CTRL_CROSS && pauseSel == 1) { aud_pause(0); gfx_begin(); gfx_end(); start(curLevel); } else if (pressed & PSP_CTRL_START || (pressed & PSP_CTRL_CROSS && pauseSel < 0)) { mode = PLAY; aud_pause(0); } else if (pressed & PSP_CTRL_CIRCLE) { int d = dist_now(); if (d > save.best) save.best = d; save_write(); sel = curLevel; to_menu(); } }
        else if (mode == OVER) { overT += dt; hitFlash = fmaxf(0, hitFlash - dt); shakeT = 0; shards_step(dt * .4f); if (overT > 1.1f) { if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_START)) { gfx_begin(); gfx_end(); start(curLevel); } else if (pressed & PSP_CTRL_CIRCLE) { sel = curLevel; to_menu(); } } }
#ifdef AUTOTEST
        perfS += (sceKernelGetSystemTimeLow() - t0) / 1000.f; unsigned t1 = sceKernelGetSystemTimeLow();
#endif
        gfx_begin();
#ifdef AUTOTEST
        t0 += sceKernelGetSystemTimeLow() - t1; // waiting for the screen is not work
#endif
        if (mode == MENU) menu_frame(dt); else draw_game();
        if (mode == PAUSE) { gfx_rect(0, 0, 480, 272, 0x66000000); float z = 748 * VK, x = 240 - z / 2, y = 136 - z / 2; gfx_sprite(T_PMENU, x, y, z, z, 0, 0, 1, 1, ~0u); if (pauseSel >= 0) { float v0 = pauseSel ? .5f : .2f, v1 = pauseSel ? .8f : .5f; gfx_sprite(T_PSEL, x, y + z * v0, z, z * (v1 - v0), 0, v0, 1, v1, ~0u); } gfx_text(T_FONT, "start: resume", 240, 232, 26, 1, ~0u); }
        if (mode == OVER) { float a = clampf((overT - 1) * 10, 0, 1); gfx_rect(0, 0, 480, 272, rgba(.05f, .08f, .12f, fminf(1, overT) * .6f)); int d = dist_now(), nb = d >= save.best; float s = 176 * a; gfx_sprite(T_GAMEOVER, 240 - s / 2, 136 - s / 2, s, s, 0, nb ? .5f : 0, 1, nb ? 1 : .5f, ~0u); char b[16]; sprintf(b, "*%d", d); gfx_text(T_NUMB, b, 240 - 30 * VK * a, 136 + (100 - 64) * VK * a, 30 * a, 1, ~0u); if (overT > 1.1f) legend(238, 26, K_X, "try again", K_O, "menu"); }
#ifdef AUTOTEST
        float ms = (sceKernelGetSystemTimeLow() - t0) / 1000.f; perfT += ms; if (ms > perfMax) perfMax = ms; if (++perfN == 150) { logf_("PERF L%d sim %.2f draw %.2f max %.1f | tris %d scenery verts %d calls %d q%d", curLevel, perfS / 150, (perfT - perfS) / 150, perfMax, nTri / 450, nSeg / 150, nCall / 150, quality); nTri = nSeg = nCall = 0; perfS = 0; struct mallinfo m = mallinfo(); { extern volatile int aud_gaps, aud_blocks; static unsigned was; unsigned nw = sceKernelGetSystemTimeLow(); logf_("audio: %d empty of %d blocks, %d ms per 300 frames", aud_gaps, aud_blocks, (int)((nw - was) / 1000)); was = nw; } logf_("frame %d mode %d dist %d: cpu %.1f ms avg %.1f max, heap %d KB, lua %d KB", fr, mode, dist_now(), perfT / 150, perfMax, m.uordblks / 1024, lua_gc(L, LUA_GCCOUNT, 0)); perfN = 0; perfT = perfMax = 0; }
#endif
        gfx_end_later();
#ifdef AUTOTEST
        if (shot >= 0) gfx_flip();
        if (film > 0) { static int vf; char n[24]; gfx_flip(); sprintf(n, "v%04d.bmp", vf++); gfx_screenshot(n); film--; }
        if (shot >= 0) { int no = 0, nb = 0, ns = 0, np = 0, rd = 0; for (int i = 0; i < NOB; i++) no += obst[i].used; for (int i = 0; i < NBODY; i++) nb += bodies[i].used; for (int i = 0; i < NSHAPE; i++) ns += shapes[i].live; for (int i = 0; i < NPLACE; i++) if (places[i].used) { np++; if (places[i].seg >= 0) rd += segs[places[i].seg].state == 2; }
            logf_("shot %s: places %d ready %d obstacles %d bodies %d shapes %d balls %d streak %d camZ %.1f", tst[shot].a, np, rd, no, nb, ns, balls, streak, camZ); char n[48]; sprintf(n, "%s.bmp", tst[shot].a); gfx_screenshot(n); }
#endif
    }
}
