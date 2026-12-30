/* Level streaming, obstacle bodies, breaking glass and drawing the 3D scene */
#include "game.h"
#include <malloc.h>
Seg segs[NSEG]; Place places[NPLACE]; Room rooms[NROOM]; Obst obst[NOB]; Body bodies[NBODY]; Shape shapes[NSHAPE]; Joint joints[NJOINT];
SegInfo *info; float *infoLen; int nInfo; Mesh meshes[24]; int nmesh; float gTime, camZ, camSpeed = 5.5f, gravity = 10, shakeT; Laser lasers[24]; int laserN;
#define NTINY 96
#define NSHARD (150 + NTINY) // the last ones are the tiny triangles
typedef struct { V3 p, v, w; M3 r; float x[8], y[8]; int n; float life; float c[3], h; } Shard; static Shard shards[NSHARD]; static int shardAt, tinyAt;
typedef struct { V3 p, v; float s0, s1, life, max, rot; int tile, add; float g; unsigned c; } Puff;
#define NPUFF 96
static Puff puffs[NPUFF]; static int puffAt;

/* ---- loading ---- */
#include <unistd.h>
static char home[128]; // threads do not share a current folder on the PSP, so the loader needs the full path
static SceUID loadSem; static volatile short queue[NSEG]; static volatile unsigned qh, qt;
static int loader(SceSize a, void *p) {
    for (;;) { sceKernelWaitSema(loadSem, 1, 0); Seg *s = &segs[queue[qh % NSEG]]; qh++; char f[224]; snprintf(f, 224, "%s/data/seg/%s.seg", home, info[s->info].name);
        SceUID fd = sceIoOpen(f, PSP_O_RDONLY, 0); int ok = 0, sz = info[s->info].size; if (fd >= 0) { ok = sceIoRead(fd, s->h, sz) == sz; sceIoClose(fd); }
        if (!ok || memcmp(s->h->magic, "SEG1", 4)) { s->state = 3; logf_("could not load %s", f); continue; }
        SegHead *h = s->h; char *q = (char *)(h + 1); s->vtx = q; q += h->nv * 16; s->slices = (unsigned *)q; q += 64; s->idx = (unsigned short *)q; q += ((h->ni + 1) & ~1) * 2;
        s->box = (Box *)q; q += h->nbox * sizeof(Box); s->obs = (ObDef *)q; q += h->nobs * sizeof(ObDef); s->decal = (Decal *)q; q += h->ndecal * sizeof(Decal); s->pow = (PowDef *)q; q += h->npow * sizeof(PowDef); s->str = q;
        sceKernelDcacheWritebackRange(s->h, sz); s->state = 2; }
    return 0;
}
void world_boot(void) {
    if (!getcwd(home, sizeof home)) home[0] = 0; else if (home[0] && home[strlen(home) - 1] == '/') home[strlen(home) - 1] = 0;
    FILE *f = fopen("data/segs.txt", "r"); if (!f) return; info = malloc(400 * sizeof *info); infoLen = malloc(400 * 4);
    while (nInfo < 400 && fscanf(f, "%47s %d %f", info[nInfo].name, &info[nInfo].size, &infoLen[nInfo]) == 3) nInfo++;
    fclose(f); loadSem = sceKernelCreateSema("load", 0, 0, 64, 0); sceKernelStartThread(sceKernelCreateThread("loader", loader, 0x22, 0x2000, PSP_THREAD_ATTR_USER, 0), 0, 0); mesh_boot();
}
int world_request(const char *n) { for (int i = 0; i < nInfo; i++) if (!strcmp(info[i].name, n)) return i;
    for (int i = 0; i < nInfo; i++) { const char *a = info[i].name, *b = n; for (;;) { while (*a == '_') a++; while (*b == '_') b++; if (*a != *b) break; if (!*a) return i; a++; b++; } } return -1; } // one room script misspells a part name
static void place_free(int i) { Place *p = &places[i]; for (int o = 0; o < NOB; o++) if (obst[o].used && obst[o].place == i) ob_free(o); if (p->seg >= 0) segs[p->seg].refs--; p->used = 0; }
void drop_places(void) { for (int i = 0; i < NPLACE; i++) if (places[i].used) place_free(i); }
void world_reset(void) {
    drop_places(); memset(rooms, 0, sizeof(Room) * NROOM); for (int i = 0; i < NSHARD; i++) shards[i].life = 0; for (int i = 0; i < NPUFF; i++) puffs[i].life = 0; laserN = 0; lua_gc(L, LUA_GCCOLLECT, 0);
}
int world_ready(float ahead) { for (int i = 0; i < NPLACE; i++) if (places[i].used && places[i].z > camZ - ahead && (places[i].seg < 0 || segs[places[i].seg].state == 1)) return 0; return 1; }

void world_spawn(void) {
    for (int i = 0; i < NPLACE; i++) { Place *p = &places[i]; if (!p->used) continue;
        if (p->seg < 0) { if (p->z < camZ - 46) continue; int want = -1 - p->seg, s, fr = -1; for (s = 0; s < NSEG; s++) { if (segs[s].state && segs[s].info == want) break; if (!segs[s].refs && segs[s].state != 1 && (fr < 0 || !segs[s].state)) fr = s; }
            if (s == NSEG) { if (fr < 0) continue; s = fr; gfx_flip(); if (segs[s].h) { free(segs[s].h); segs[s].h = 0; } segs[s].state = 0;
                segs[s].h = memalign(64, (info[want].size + 63) & ~63); if (!segs[s].h) { for (int k = 0; k < NSEG; k++) if (!segs[k].refs && segs[k].h && segs[k].state != 1) { free(segs[k].h); segs[k].h = 0; segs[k].state = 0; } segs[s].h = memalign(64, (info[want].size + 63) & ~63); if (!segs[s].h) { logf_("no memory for %s", info[want].name); continue; } }
                segs[s].info = want; segs[s].state = 1; queue[qt++ % NSEG] = s; sceKernelSignalSema(loadSem, 1); }
            segs[s].refs++; p->seg = s; }
        Seg *s = &segs[p->seg]; if (s->state == 3 && p->z < camZ) continue; float ln = infoLen[s->info];
        if (camZ < p->z - ln - 7) { place_free(i); continue; }
        if (s->state != 2 || p->x) continue;
        for (int n = 0; p->nextOb < s->h->nobs && n < 2; ) { ObDef *d = &s->obs[p->nextOb]; float z = p->z + d->p.z; if (z < camZ - 33) break; p->nextOb++; if (z > camZ) continue; int o; for (o = 0; o < NOB && obst[o].used; o++); if (o == NOB) break; n++;
            Obst *b = &obst[o]; memset(b, 0, sizeof *b); b->used = 1; b->firstBody = -1; b->place = i; b->p = add(d->p, v3(0, 0, p->z)); b->r = euler(d->r); const char *t = s->str + d->str; snprintf(b->type, 20, "%s", t); b->par = t + strlen(t) + 1; b->np = d->np; ob_init(o); }
    }
    for (int r = 0; r < NROOM; r++) if (rooms[r].used && camZ < rooms[r].z1 - 8) rooms[r].used = 0;
}
void room_colors(float z, float dt) { for (int r = 0; r < NROOM; r++) if (rooms[r].used && z <= rooms[r].z0 && z > rooms[r].z1) { float k = dt < 0 ? 1 : fminf(1, dt * 2); for (int i = 0; i < 3; i++) { fogLo[i] += (rooms[r].fogLo[i] - fogLo[i]) * k; fogHi[i] += (rooms[r].fogHi[i] - fogHi[i]) * k; } gravity = 10 * rooms[r].grav; } }

/* ---- shapes ---- */
void mesh_boot(void) {
    // 0 box, 1 cylinder along x, then the game's own convex meshes
    static const signed char bf[6][4] = {{0,2,6,4}, {1,5,7,3}, {0,4,5,1}, {2,3,7,6}, {0,1,3,2}, {4,6,7,5}}; Mesh *m = &meshes[0]; m->nv = 8; m->v = malloc(8 * 12); m->nf = 6; m->fn = malloc(6); m->fi = malloc(24);
    for (int i = 0; i < 8; i++) m->v[i] = v3(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1); for (int f = 0; f < 6; f++) { m->fn[f] = 4; for (int k = 0; k < 4; k++) m->fi[f * 4 + k] = bf[f][k]; }
    enum { C = 12 }; m = &meshes[1]; m->nv = C * 2; m->v = malloc(C * 24); m->nf = C + 2; m->fn = malloc(C + 2); m->fi = malloc(C * 6); unsigned char *q = m->fi;
    for (int i = 0; i < C; i++) { float a = i * 2 * PI / C; m->v[i] = v3(-1, cosf(a), sinf(a)); m->v[i + C] = v3(1, cosf(a), sinf(a)); int j = (i + 1) % C; m->fn[i] = 4; *q++ = i; *q++ = j; *q++ = j + C; *q++ = i + C; }
    m->fn[C] = m->fn[C + 1] = C; for (int i = 0; i < C; i++) *q++ = i; for (int i = 0; i < C; i++) *q++ = i + C; nmesh = 2;
    FILE *f = fopen("data/meshes.txt", "r"); char nm[32]; int a, b; while (f && nmesh < 24 && fscanf(f, " M %31s %d %d", nm, &a, &b) == 3) { m = &meshes[nmesh++]; snprintf(m->name, 14, "%s", nm); m->nv = a; m->nf = b; m->v = malloc(a * 12); m->fn = malloc(b); m->fi = malloc(b * 32); q = m->fi;
        for (int i = 0; i < a; i++) fscanf(f, "%f %f %f", &m->v[i].x, &m->v[i].y, &m->v[i].z); for (int i = 0; i < b; i++) { int n, k; fscanf(f, "%d", &n); m->fn[i] = n; while (n--) { fscanf(f, "%d", &k); *q++ = k; } } }
    if (f) fclose(f);
    for (int i = 0; i < nmesh; i++) { m = &meshes[i]; m->n = malloc(m->nf * 12); m->d = malloc(m->nf * 4); q = m->fi; V3 c = v3(0, 0, 0); for (int k = 0; k < m->nv; k++) c = add(c, mulf(m->v[k], 1.f / m->nv));
        for (int k = 0; k < m->nf; k++) { V3 p = m->v[q[0]], n = norm(cross(sub(m->v[q[1]], p), sub(m->v[q[2]], p))); if (dot(n, sub(p, c)) < 0) n = mulf(n, -1); m->n[k] = n; m->d[k] = dot(n, p); q += m->fn[k]; } }
}
int mesh_find(const char *n) { for (int i = 2; i < nmesh; i++) if (!strcmp(meshes[i].name, n)) return i; return -1; }
M3 euler(V3 e) { float a = cosf(e.x), b = sinf(e.x), c = cosf(e.y), d = sinf(e.y), g = cosf(e.z), h = sinf(e.z); M3 r; // Rx * Ry * Rz
    r.x = v3(c * g, a * h + b * d * g, b * h - a * d * g); r.y = v3(-c * h, a * g - b * d * h, b * g + a * d * h); r.z = v3(d, -b * c, a * c); return r; }
static M3 spin(V3 ax, float a) { float c = cosf(a), s = sinf(a), t = 1 - c; M3 r; r.x = v3(t * ax.x * ax.x + c, t * ax.x * ax.y + s * ax.z, t * ax.x * ax.z - s * ax.y); r.y = v3(t * ax.x * ax.y - s * ax.z, t * ax.y * ax.y + c, t * ax.y * ax.z + s * ax.x); r.z = v3(t * ax.x * ax.z + s * ax.y, t * ax.y * ax.z - s * ax.x, t * ax.z * ax.z + c); return r; }
static void turn(M3 *r, V3 w, float dt) { float l = len(w); if (l < 1e-4f) return; M3 q = spin(mulf(w, 1 / l), l * dt); *r = mm(&q, r); r->x = norm(r->x); r->z = norm(cross(r->x, r->y)); r->y = cross(r->z, r->x); }
V3 ob_world(const Obst *o, V3 p) { return add(o->p, mv(&o->r, p)); }

int new_body(int ob) { for (int i = 0; i < NBODY; i++) if (!bodies[i].used) { Body *b = &bodies[i]; memset(b, 0, sizeof *b); b->used = 1; b->first = b->parent = -1; b->ob = ob; b->r = euler(v3(0, 0, 0)); b->next = obst[ob].firstBody; obst[ob].firstBody = i; return i; } logf_("out of bodies"); return -1; }
int new_shape(int body) { for (int i = 0; i < NSHAPE; i++) if (!shapes[i].live && !shapes[i].broken) { Shape *s = &shapes[i]; memset(s, 0, sizeof *s); s->live = 1; s->body = body; s->ob = bodies[body].ob; s->lr = euler(v3(0, 0, 0)); s->next = -1; short *t = &bodies[body].first; while (*t >= 0) t = &shapes[*t].next; *t = i; return i; } logf_("out of shapes"); return -1; }
void ob_free(int i) { Obst *o = &obst[i]; if (!o->used) return; for (int s = 0; s < NSHAPE; s++) if ((shapes[s].live || shapes[s].broken) && shapes[s].ob == i) shapes[s].live = shapes[s].broken = 0;
    for (int b = 0; b < NBODY; b++) if (bodies[b].used && bodies[b].ob == i) bodies[b].used = 0; for (int j = 0; j < NJOINT; j++) if (joints[j].used && joints[j].ob == i) joints[j].used = 0; if (o->env) luaL_unref(L, LUA_REGISTRYINDEX, o->env); o->used = 0; }
void body_place(int b) { Body *o = &bodies[b]; for (int s = o->first; s >= 0; s = shapes[s].next) { Shape *q = &shapes[s]; q->p = add(o->p, mv(&o->r, q->lp)); q->r = mm(&o->r, &q->lr); } }

static float shape_dist(const Shape *s, V3 p, V3 *nn) { // distance outside the convex shape, negative inside
    const Mesh *m = &meshes[s->mesh]; V3 l = mtv(&s->r, sub(p, s->p)), inv = v3(1 / s->s.x, 1 / s->s.y, 1 / s->s.z), bn = v3(0, 1, 0); float best = -1e9f;
    for (int i = 0; i < m->nf; i++) { V3 n = v3(m->n[i].x * inv.x, m->n[i].y * inv.y, m->n[i].z * inv.z); float q = 1 / len(n), d = (dot(n, l) - m->d[i]) * q; if (d > best) { best = d; bn = mulf(n, q); } }
    if (nn) *nn = mv(&s->r, bn); return best;
}
int touch_shape(const Shape *s, V3 p, float r, V3 *n, float *pen) { V3 d = sub(p, s->p); float q = s->rad + r; if (dot(d, d) > q * q) return 0; float k = shape_dist(s, p, n); if (k > r) return 0; *pen = r - k; return 1; }
static int separated(const Shape *a, const Shape *b, float gap) { const Mesh *m = &meshes[a->mesh], *k = &meshes[b->mesh]; V3 v[24]; int nv = k->nv > 24 ? 24 : k->nv; for (int i = 0; i < nv; i++) v[i] = mtv(&a->r, sub(add(b->p, mv(&b->r, v3(k->v[i].x * b->s.x, k->v[i].y * b->s.y, k->v[i].z * b->s.z))), a->p));
    for (int f = 0; f < m->nf; f++) { V3 n = v3(m->n[f].x / a->s.x, m->n[f].y / a->s.y, m->n[f].z / a->s.z); float l = len(n), lo = 1e9f; for (int i = 0; i < nv; i++) lo = fminf(lo, dot(n, v[i])); if (lo - m->d[f] > gap * l) return 1; } return 0; }
static int touching(const Shape *a, const Shape *b) { V3 d = sub(a->p, b->p); float r = a->rad + b->rad + .05f; return dot(d, d) < r * r && !separated(a, b, .045f) && !separated(b, a, .045f); }

static int ray_box(V3 a, V3 d, V3 c, V3 h, float *t) { float lo = 0, hi = *t; const float *A = &a.x, *D = &d.x, *C = &c.x, *H = &h.x; for (int i = 0; i < 3; i++) { if (fabsf(D[i]) < 1e-6f) { if (fabsf(A[i] - C[i]) > H[i]) return 0; continue; } float q = 1 / D[i], x = (C[i] - H[i] - A[i]) * q, y = (C[i] + H[i] - A[i]) * q; if (x > y) { float z = x; x = y; y = z; } if (x > lo) lo = x; if (y < hi) hi = y; if (lo > hi) return 0; } if (lo <= 0) return 0; *t = lo; return 1; }
int rayHit;
int raycast(V3 a, V3 b, int mask, V3 *hit) {
    rayHit = -1;
    V3 d = sub(b, a); float t = 1; int r = 0; float z0 = fminf(a.z, b.z) - .1f, z1 = fmaxf(a.z, b.z) + .1f;
    for (int i = 0; i < NPLACE; i++) { Place *p = &places[i]; if (!p->used || p->seg < 0 || segs[p->seg].state != 2 || p->x) continue; Seg *s = &segs[p->seg]; if (p->z < z0 - 2 || p->z - s->h->sz > z1 + 2) continue; Box *q = s->box; for (int k = 0; k < s->h->nbox; k++, q++) { float cz = q->p.z + p->z; if (cz - q->h.z > z1 || cz + q->h.z < z0) continue; if (ray_box(a, d, v3(q->p.x, q->p.y, cz), q->h, &t)) r = 1; } }
    if (mask & ~1) for (int i = 0; i < NSHAPE; i++) { Shape *s = &shapes[i]; if (!s->live || !(s->cat & mask & ~1) || s->ob == curOb || s->glass || fabsf(s->p.z - a.z) > s->rad + 1) continue; V3 h = s->s; if (ray_box(a, d, s->p, h, &t)) { r = 1; rayHit = bodies[s->body].hasMove || !bodies[s->body].awake ? s->body : -1; } }
    *hit = add(a, mulf(d, t)); return r;
}
int boxes_hit(V3 p, float r, V3 *n, float *pen) {
    float best = 1e9f; int hit = 0;
    for (int i = 0; i < NPLACE; i++) { Place *pl = &places[i]; if (!pl->used || pl->seg < 0 || segs[pl->seg].state != 2 || pl->x) continue; Seg *s = &segs[pl->seg]; float z = p.z - pl->z; if (z > 3 || z < -s->h->sz - 3) continue; Box *q = s->box;
        for (int k = 0; k < s->h->nbox; k++, q++) { float dx = p.x - q->p.x, dy = p.y - q->p.y, dz = z - q->p.z; if (fabsf(dz) > q->h.z + r || fabsf(dx) > q->h.x + r || fabsf(dy) > q->h.y + r) continue;
            V3 c = v3(dx - clampf(dx, -q->h.x, q->h.x), dy - clampf(dy, -q->h.y, q->h.y), dz - clampf(dz, -q->h.z, q->h.z)); float l = len(c);
            if (l > r) continue; if (l > 1e-5f) { if (l < best) { best = l; *n = mulf(c, 1 / l); *pen = r - l; hit = 1; } }
            else { float ax = q->h.x - fabsf(dx), ay = q->h.y - fabsf(dy), az = q->h.z - fabsf(dz); if (-fminf(ax, fminf(ay, az)) < best) { best = -fminf(ax, fminf(ay, az)); *n = ax < ay && ax < az ? v3(dx < 0 ? -1 : 1, 0, 0) : ay < az ? v3(0, dy < 0 ? -1 : 1, 0) : v3(0, 0, dz < 0 ? -1 : 1); *pen = r - best; hit = 1; } } } }
    return hit;
}

/* ---- breaking ---- */
typedef struct { float x[10], y[10]; int n; } Poly;
static float parea(const Poly *p) { float a = 0; for (int i = 0; i < p->n; i++) { int j = (i + 1) % p->n; a += p->x[i] * p->y[j] - p->x[j] * p->y[i]; } return fabsf(a) * .5f; }
static void pmid(const Poly *p, float *x, float *y) { *x = *y = 0; for (int i = 0; i < p->n; i++) { *x += p->x[i] / p->n; *y += p->y[i] / p->n; } }
static void pcut(const Poly *p, Poly *a, Poly *b, float px, float py, float nx, float ny) { a->n = b->n = 0; for (int i = 0; i < p->n; i++) { int j = (i + 1) % p->n; float da = (p->x[i] - px) * nx + (p->y[i] - py) * ny, db = (p->x[j] - px) * nx + (p->y[j] - py) * ny; Poly *q = da >= 0 ? a : b; if (q->n < 8) { q->x[q->n] = p->x[i]; q->y[q->n++] = p->y[i]; }
        if (da * db < 0) { float t = da / (da - db), x = p->x[i] + (p->x[j] - p->x[i]) * t, y = p->y[i] + (p->y[j] - p->y[i]) * t; if (a->n < 8) { a->x[a->n] = x; a->y[a->n++] = y; } if (b->n < 8) { b->x[b->n] = x; b->y[b->n++] = y; } } } }
static V3 rvec(float l) { V3 v = v3(rnd(-1, 1), rnd(-1, 1), rnd(-1, 1)); return mulf(norm(v), l); }
static float gauss(void) { return rnd(-1, 1) + rnd(-1, 1) + rnd(-1, 1); }
static void chip(V3 p, V3 v, float s0, float s1, float life, float g, int tile, unsigned c) { Puff *q = &puffs[puffAt++ % NPUFF]; q->p = p; q->v = v; q->s0 = s0; q->s1 = s1; q->life = q->max = life; q->tile = tile << 2 | ((int)rnd(0, 3.99f)); q->add = 1; q->g = g; q->c = c; }
// What the original adds to every break: ten bright chips and two puffs of smoke where the ball hit, and up to 32 tiny triangles of the glass's colour
static void glass_burst(const Shape *s, V3 at, V3 vel, const Poly *ps, int n, V3 ax, V3 ay) {
    if (!quality) return; V3 b = dot(vel, vel) > .01f ? mulf(norm(vel), -2) : v3(0, 0, 2);
    for (int i = 0; i < 10; i++) chip(add(at, rvec(.4f * gauss())), add(b, rvec(5 * gauss())), .1f, 0, rnd(.2f, .5f), -6, 38, rgba(1, 1, 1, .4f));
    for (int i = 0; i < 2; i++) chip(add(at, rvec(.4f * gauss())), rvec(.4f * gauss()), .005f, .5f, rnd(.3f, 2), -1, 30, rgba(.5f + .5f * s->c[0], .5f + .5f * s->c[1], .5f + .5f * s->c[2], .6f));
    for (int i = 0, m = quality > 1 ? 32 : 12; i < m; i++) { Shard *k = &shards[NSHARD - NTINY + tinyAt++ % NTINY]; float x, y, g = gauss(), e = gauss(), w = (g * g * .1f + .02f) * .9f, h = (e * e * .1f + .02f) * .9f; w = fminf(w, .2f); h = fminf(h, .2f); pmid(&ps[i % n], &x, &y);
        k->n = 3; k->x[0] = -w; k->y[0] = -h; k->x[1] = w; k->y[1] = -h; k->x[2] = rnd(.2f, .5f) * w; k->y[2] = h; k->h = 0; k->p = add(s->p, add(mulf(ax, x), mulf(ay, y))); k->v = add(rvec(2), mulf(vel, .1f)); k->w = rvec(8); k->r.x = norm(rvec(1)); k->r.y = norm(cross(k->r.x, v3(.3f, .8f, .5f))); k->r.z = cross(k->r.x, k->r.y); k->life = rnd(1, 2); for (int j = 0; j < 3; j++) k->c[j] = s->c[j] * .5f; }
}
static void shatter(const Shape *s, V3 at, V3 vel) {
    float h[3] = {s->s.x, s->s.y, s->s.z}; if (s->mesh > 1) for (int i = 0; i < 3; i++) h[i] *= .8f; const V3 *ax = &s->r.x; int a = 0, b = 1, c = 2, t; if (h[a] < h[b]) { t = a; a = b; b = t; } if (h[b] < h[c]) { t = b; b = c; c = t; } if (h[a] < h[b]) { t = a; a = b; b = t; }
    V3 d = sub(at, s->p); float ix = clampf(dot(d, ax[a]), -h[a], h[a]), iy = clampf(dot(d, ax[b]), -h[b], h[b]); static Poly ps[20]; int n = 1, N = (int)clampf(6 + h[a] * h[b] * 10, 6, 18); Poly r = {{-h[a], h[a], h[a], -h[a]}, {-h[b], -h[b], h[b], h[b]}, 4}; ps[0] = r;
    for (int g = 0; n < N && g < 40; g++) { int bi = 0; float bw = -1; for (int i = 0; i < n; i++) { float x, y; pmid(&ps[i], &x, &y); float w = parea(&ps[i]) / (.25f + fabsf(x - ix) + fabsf(y - iy)); if (w > bw) { bw = w; bi = i; } } float x, y, q = rnd(0, PI); pmid(&ps[bi], &x, &y); Poly A, B; pcut(&ps[bi], &A, &B, x, y, cosf(q), sinf(q)); if (A.n < 3 || B.n < 3) continue; ps[bi] = A; ps[n++] = B; }
    for (int i = 0; i < n; i++) { Shard *k = &shards[shardAt++ % (NSHARD - NTINY)]; float x, y; pmid(&ps[i], &x, &y); float dx = x - ix, dy = y - iy, l = sqrtf(dx * dx + dy * dy) + .15f, f = 1 / (1 + l * 1.5f), sp = rnd(.8f, 2.6f) * f / l; k->n = ps[i].n; for (int j = 0; j < k->n; j++) { k->x[j] = ps[i].x[j] - x; k->y[j] = ps[i].y[j] - y; }
        k->r.x = ax[a]; k->r.y = ax[b]; k->r.z = ax[c]; k->p = add(s->p, add(mulf(ax[a], x), add(mulf(ax[b], y), mulf(ax[c], rnd(-1, 1) * h[c])))); k->v = add(add(mulf(ax[a], dx * sp), mulf(ax[b], dy * sp)), add(mulf(vel, .28f * f), v3(rnd(-.3f, .3f), rnd(-.3f, .3f), rnd(-.3f, .3f)))); k->w = mulf(v3(rnd(-1, 1), rnd(-1, 1), rnd(-1, 1)), 1 + 7 * f); k->h = h[c]; k->life = rnd(3, 4.5f); memcpy(k->c, s->c, 12); }
    glass_burst(s, at, vel, ps, n, ax[a], ax[b]);
}
static int nearest(int body, V3 p) { int r = -1; float bd = 1e9f; for (int s = bodies[body].first; s >= 0; s = shapes[s].next) { float d = shape_dist(&shapes[s], p, 0) - (shapes[s].glass ? 0 : .06f); if (d < bd) { bd = d; r = s; } } return r; }
static void hang(Body *k, int parent) { Body *q = &bodies[parent]; V3 ax = mv(&bodies[k->parent].r, k->paxis), an = add(bodies[k->parent].p, mv(&bodies[k->parent].r, k->anchor)); k->parent = parent; k->plp = mtv(&q->r, sub(k->p, q->p)); k->plr.x = mtv(&q->r, k->r.x); k->plr.y = mtv(&q->r, k->r.y); k->plr.z = mtv(&q->r, k->r.z); k->paxis = mtv(&q->r, ax); k->anchor = mtv(&q->r, sub(an, q->p)); k->pang = 0; }
static void refresh(int b) { // work out what still holds this body
    Body *o = &bodies[b]; int wasHeld = o->fixed || o->joints || o->parent >= 0; o->fixed = o->joints = 0; if (o->first < 0) { o->gone = 1; return; }
    for (int s = o->first; s >= 0; s = shapes[s].next) if (shapes[s].stat) o->fixed |= 1;
    for (int j = 0; j < NJOINT; j++) if (joints[j].used && !joints[j].broken && joints[j].a == b && joints[j].b < 0) { o->joints++; o->anchor = joints[j].anchor; o->axis = joints[j].axis; if (joints[j].type == 2) o->fixed |= 2; }
    if (wasHeld && !o->fixed && !o->joints && o->parent < 0) { o->awake = 1; o->hasMove = o->hasRot = 0; }
}
static void recentre(int b) { Body *o = &bodies[b]; V3 c = v3(0, 0, 0); int n = 0; for (int s = o->first; s >= 0; s = shapes[s].next) c = add(c, shapes[s].p), n++; if (!n) return; o->p = mulf(c, 1.f / n); o->rest = 0; for (int s = o->first; s >= 0; s = shapes[s].next) { Shape *q = &shapes[s]; q->lp = mtv(&o->r, sub(q->p, o->p)); o->rest = fmaxf(o->rest, fminf(q->s.x, fminf(q->s.y, q->s.z)) + len(q->lp) * .5f); } }
static void split(int b, int cut) {
    Body *o = &bodies[b]; static short id[96]; static unsigned char grp[96]; int n = 0;
    for (int j = 0; j < NJOINT; j++) { Joint *q = &joints[j]; if (!q->used || q->broken) continue; if (q->a == b && q->shape < 0) q->shape = nearest(b, q->anchor); if (q->b == b && q->shapeB < 0) q->shapeB = nearest(b, q->anchor); if (q->shape == cut || q->shapeB == cut) q->broken = 1; }
    for (short *t = &o->first; *t >= 0;) { if (*t == cut) *t = shapes[cut].next; else { if (n < 96) { id[n] = *t; grp[n++] = 255; } t = &shapes[*t].next; } }
    int ng = 0; for (int i = 0; i < n; i++) { if (grp[i] != 255) continue; static short st[96]; int sp = 0; st[sp++] = i; grp[i] = ng; while (sp) { int k = st[--sp]; for (int m = 0; m < n; m++) if (grp[m] == 255 && touching(&shapes[id[k]], &shapes[id[m]])) { grp[m] = ng; st[sp++] = m; } } ng++; }
    if (ng > 1) { int keep = -1; for (int i = 0; i < n && keep < 0; i++) if (shapes[id[i]].stat) keep = grp[i];
        for (int j = 0; j < NJOINT && keep < 0; j++) if (joints[j].used && !joints[j].broken) for (int i = 0; i < n; i++) if (joints[j].shape == id[i] || joints[j].shapeB == id[i]) keep = grp[i];
        if (keep < 0) keep = 0; int nb[96]; for (int g = 0; g < ng; g++) { nb[g] = b; if (g != keep) { int k = new_body(o->ob); if (k < 0) continue; nb[g] = k; short nx = bodies[k].next; bodies[k] = *o; bodies[k].next = nx; bodies[k].first = -1; bodies[k].anyBroken = 1; } }
        o->first = -1; for (int i = n - 1; i >= 0; i--) { Shape *q = &shapes[id[i]]; int k = nb[grp[i]]; q->body = k; q->next = bodies[k].first; bodies[k].first = id[i]; }
        for (int j = 0; j < NJOINT; j++) if (joints[j].used && !joints[j].broken) { if (joints[j].a == b) joints[j].a = shapes[joints[j].shape].body; if (joints[j].b == b) joints[j].b = shapes[joints[j].shapeB].body; }
        for (int g = 0; g < ng; g++) { Body *q = &bodies[nb[g]]; if (q->parent >= 0) { int ok = 0; for (int j = 0; j < NJOINT; j++) if (joints[j].used && !joints[j].broken && (joints[j].a == nb[g] || joints[j].b == nb[g]) && joints[j].b >= 0) ok = 1; if (!ok) { q->parent = -1; q->awake = 1; } } if (nb[g] != b) { int held = q->fixed || q->joints || q->hasMove || q->hasRot; refresh(nb[g]); if (held && !q->fixed && !q->joints && q->parent < 0) { q->hasMove = q->hasRot = 0; q->awake = 1; } if (!q->fixed && !q->joints && q->parent < 0) { q->awake = 1; q->hasMove = q->hasRot = 0; recentre(nb[g]); } } } }
    int held = o->fixed || o->joints || o->parent >= 0; refresh(b); if (held && !o->gone && !o->fixed && !o->joints && o->parent < 0) recentre(b);
    for (int c = obst[o->ob].firstBody; c >= 0; c = bodies[c].next) { Body *k = &bodies[c]; if (k->parent < 0) continue; int j, f = 0; for (j = 0; j < NJOINT; j++) { Joint *q = &joints[j]; if (!q->used || q->broken || q->b < 0) continue; int p = q->a == c ? q->b : q->b == c ? q->a : -1; if (p >= 0) { f = 1; if (p != k->parent) hang(k, p); break; } } if (!f) { k->parent = -1; k->awake = 1; recentre(c); } }
}
void break_shape(int i, V3 at, V3 vel, int quiet) {
    Shape *s = &shapes[i]; if (!s->live) return; int b = s->body; float big = s->s.x * s->s.y + s->s.y * s->s.z + s->s.x * s->s.z; if (s->p.z > camZ - 22) shatter(s, at, vel);
#ifdef AUTOTEST
    { extern int tbreak; if (camZ - s->p.z > 2.5f && camZ - s->p.z < 9 && tbreak < 0) tbreak = 0; }
#endif
    bodies[b].anyBroken = 1; split(b, i); s->live = 0; s->broken = 1; body_wake(b);
    if (!quiet) aud_playv(big > 1.2f ? "snd/breakable/glass_l" : big > .5f ? "snd/breakable/glass_pane" : big > .12f ? "snd/breakable/glass_m" : "snd/breakable/glass_s", 4, clampf(1.15f - (camZ - s->p.z) / 32, .25f, 1), rnd(.94f, 1.06f));
}
void body_wake(int b) { V3 p = bodies[b].p; for (int c = obst[bodies[b].ob].firstBody; c >= 0; c = bodies[c].next) { Body *k = &bodies[c]; if (c == b || k->awake || k->fixed || k->joints || k->parent >= 0 || k->hasMove || k->gone) continue; if (k->p.y > p.y + .05f && fabsf(k->p.x - p.x) < .45f && fabsf(k->p.z - p.z) < .5f && k->p.y - p.y < .6f) { k->awake = 1; k->w = v3(rnd(-1, 1), 0, rnd(-1, 1)); body_wake(c); } } }

/* ---- motion ---- */
static float step1(float a, float b, float m) { float d = b - a; return fabsf(d) <= m ? b : a + (d > 0 ? m : -m); }
static void body_step(int i, float dt) {
    Body *b = &bodies[i]; if (b->gone) return;
    if (b->parent >= 0) { Body *q = &bodies[b->parent]; if (dot(b->w, b->w) > 0) b->pang += dot(mtv(&q->r, b->w), b->paxis) * dt; M3 s = spin(b->paxis, b->pang), t = mm(&s, &b->plr); b->r = mm(&q->r, &t); b->p = add(q->p, mv(&q->r, add(b->anchor, mv(&s, sub(b->plp, b->anchor))))); }
    else if (b->ride && !b->awake && !b->fixed && bodies[b->ride - 1].used && !bodies[b->ride - 1].gone) b->p = add(bodies[b->ride - 1].p, b->rideAt);
    else if (b->hasMove || b->hasRot) {
        if (b->hasMove) { V3 d = sub(b->tp, b->p); float l = len(d), m = b->mspd * dt; if (l > 1e-5f) { V3 q = l <= m ? d : mulf(d, m / l); b->p = add(b->p, q); if (dt > 0) b->vel = mulf(q, 1 / dt); } else b->vel = v3(0, 0, 0); }
        if (b->hasRot) { if (b->hasRot == 1) { b->e = b->tr; b->hasRot = 2; } float m = b->rspd * dt; b->e = v3(step1(b->e.x, b->tr.x, m), step1(b->e.y, b->tr.y, m), step1(b->e.z, b->tr.z, m)); M3 e = euler(b->e); b->r = mm(&obst[b->ob].r, &e); }
        else turn(&b->r, b->w, dt);
    } else if (b->fixed) { if (!(b->fixed & 1)) return; else return; }
    else if (b->joints) { V3 c = v3(0, 0, 0); float m = 0; for (int s = b->first; s >= 0; s = shapes[s].next) { float k = shapes[s].glass ? 1 : 3; c = add(c, mulf(shapes[s].p, k)); m += k; } c = sub(mulf(c, 1 / fmaxf(m, 1)), b->anchor); V3 ax = b->axis; float along = dot(c, ax); c = sub(c, mulf(ax, along)); float r2 = dot(c, c), w = dot(b->w, ax);
        if (r2 > .02f) { w += dot(cross(c, v3(0, -gravity, 0)), ax) / fmaxf(r2, .08f) * dt; w *= 1 - .25f * dt; } b->w = mulf(ax, w); M3 q = spin(ax, w * dt); b->p = add(b->anchor, mv(&q, sub(b->p, b->anchor))); turn(&b->r, b->w, dt); }
    else if (b->awake) { b->vel.y -= gravity * dt; b->p = add(b->p, mulf(b->vel, dt)); turn(&b->r, b->w, dt); if (b->p.y < -14) { b->gone = 1; for (int s = b->first; s >= 0; s = shapes[s].next) shapes[s].live = 0, shapes[s].broken = 1; b->first = -1; return; }
        if (b->rest == 0) recentre(i); V3 n; float pen; if (b->p.z < camZ + 3 && boxes_hit(b->p, b->rest, &n, &pen)) { b->p = add(b->p, mulf(n, pen)); float vn = dot(b->vel, n); if (vn < 0) { int glass = 1; for (int s = b->first; s >= 0; s = shapes[s].next) if (!shapes[s].glass) glass = 0;
                if (vn < -3.2f) { if (glass) { int s = b->first; V3 at = b->p; while (s >= 0) { int nx = shapes[s].next; shapes[s].next = -1; b->first = s; break_shape(s, sub(at, mulf(n, b->rest)), mulf(b->vel, .3f), nx >= 0); s = nx; } b->gone = 1; b->first = -1; return; } aud_playv("snd/object/hit", 3, .5f, 1); }
                b->vel = add(mulf(sub(b->vel, mulf(n, vn)), .9f), mulf(n, -vn * .25f)); b->w = mulf(b->w, .8f); if (vn > -.6f) b->w = mulf(b->w, .8f); } } }
    else if (dot(b->w, b->w) > 0) turn(&b->r, b->w, dt); else return;
    body_place(i);
}
void world_step(float dt) {
    laserN = 0; for (int i = 0; i < NOB; i++) if (obst[i].used) ob_tick(i);
    for (int i = 0; i < NBODY; i++) if (bodies[i].used) body_step(i, dt);
    lua_gc(L, LUA_GCSTEP, 4);
}
void puff(V3 p, V3 v, float s0, float s1, float life, int tile, unsigned c) { if (quality < 2) return; Puff *q = &puffs[puffAt++ % NPUFF]; q->p = p; q->v = v; q->s0 = s0; q->s1 = s1; q->life = q->max = life; q->tile = tile; q->c = c; q->add = 0; q->g = 0; }
void shards_step(float dt) {
    for (int i = 0; i < NSHARD; i++) { Shard *s = &shards[i]; if (s->life <= 0) continue; s->life -= dt; s->v.y -= gravity * dt; s->p = add(s->p, mulf(s->v, dt)); turn(&s->r, s->w, dt); if (s->v.y < 0 && ((i ^ (int)(gTime * 30)) & 1)) { V3 n; float pen; if (boxes_hit(s->p, .02f, &n, &pen)) { s->p = add(s->p, mulf(n, pen)); float vn = dot(s->v, n); if (vn < 0) s->v = sub(mulf(s->v, .65f), mulf(n, vn * .9f)); s->w = mulf(s->w, .5f); } } }
    for (int i = 0; i < NPUFF; i++) if (puffs[i].life > 0) { puffs[i].life -= dt; puffs[i].v.y += puffs[i].g * dt; puffs[i].p = add(puffs[i].p, mulf(puffs[i].v, dt)); }
}

/* ---- drawing ---- */
#ifdef AUTOTEST
extern unsigned nSeg, nCall;
#define COUNT(n) (nSeg += (n), nCall++)
#else
#define COUNT(n)
#endif
int sideView;
#define GLASS_A .35f // how much brighter than its background the original's glass is
static void seg_draw(Place *p, int pass) { // pass 0 draws only the parts too near for fog
    Seg *s = &segs[p->seg]; int off = 0, run = 0, at = 0; ScePspFVector3 t = {p->x, 0, p->z}, k = {64, 64, 64}; int set = 0; float far = fogFar + 1;
    for (int i = 0; i <= 16; i++) { int n = i < 16 ? (int)s->slices[i] : 0, use = 0; if (n) { float a = camZ - (p->z - i * s->h->slice), b = i == 15 ? 99 : a + s->h->slice; use = b > -.5f && a < far && (pass ? b >= fogNear : b < fogNear); if (sideView) use = pass != 0; }
        if (use) { if (!run) at = off; run += n; } else if (run) { if (!set) { set = 1; sceGumLoadIdentity(); sceGumTranslate(&t); sceGumScale(&k); if (pass == 2) gfx_fog_matrix(v3(p->x, 0, p->z), 64); } COUNT(run); sceGumDrawArray(GU_TRIANGLES, GU_INDEX_16BIT | GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_3D, run, s->idx + at, s->vtx); run = 0; }
        off += n; }
}
void draw_segments(void) {
    sceGuDisable(GU_BLEND); gfx_bind(T_TILES); sceGuEnable(GU_FRAGMENT_2X); sceGumMatrixMode(GU_MODEL); sceGumPushMatrix(); sceGuTexScale(1, 1);
    for (int b = 0; b < (quality || sideView ? 3 : 2); b++) { if (b) gfx_fog(quality || sideView ? b : 3); for (int i = 0; i < NPLACE; i++) if (places[i].used && places[i].seg >= 0 && segs[places[i].seg].state == 2) seg_draw(&places[i], b); }
    gfx_fog(0); sceGumPopMatrix(); sceGumUpdateMatrix(); sceGuDisable(GU_FRAGMENT_2X); sceGuEnable(GU_BLEND);
}
void tile_uv(int t, float *q) { q[0] = (t & 7) / 8.f + .002f; q[1] = (t >> 3) / 8.f + .002f; q[2] = q[0] + .121f; q[3] = q[1] + .121f; }
static void quad(V3 p, V3 x, V3 y, const float *uv, unsigned c) { Vtx *v = gfx_alloc(6); if (!v) return; V3 a = sub(sub(p, x), y), b = sub(add(p, x), y), d = add(add(p, x), y), e = add(sub(p, x), y); Vtx q[4] = {{uv[0], uv[3], c, a.x, a.y, a.z}, {uv[2], uv[3], c, b.x, b.y, b.z}, {uv[2], uv[1], c, d.x, d.y, d.z}, {uv[0], uv[1], c, e.x, e.y, e.z}}; v[0] = q[0]; v[1] = q[1]; v[2] = q[2]; v[3] = q[0]; v[4] = q[2]; v[5] = q[3]; gfx_tris(v, 6, GU_TRIANGLES); }
extern float camRoll;
void billboard(int t, V3 p, float s, float u0, float v0, float u1, float v1, unsigned c) { gfx_bind(t); float uv[4] = {u0, v0, u1, v1}, a = cosf(camRoll), b = sinf(camRoll); quad(p, v3(a * s, b * s, 0), v3(-b * s, a * s, 0), uv, c); }

static inline float pow12(float x) { x *= x; x *= x; return x * x * x; }
static inline float pow70(float x) { float a = x * x, b = a * a, c = b * b; c *= c; c *= c; c *= c; return c * b * a; }
static int face_buf(const Shape *s, Vtx *tri, int *nt, Vtx *ln, int *nl, int glass, int edges) {
    const Mesh *m = &meshes[s->mesh]; V3 v[24], cam = v3(0, 1, camZ); static const V3 Ld = {-.35f, .8f, .49f}; float fog[24], sy[24], fc[24][3]; int nv = m->nv > 24 ? 24 : m->nv; float x, d;
    for (int i = 0; i < nv; i++) { v[i] = add(s->p, mv(&s->r, v3(m->v[i].x * s->s.x, m->v[i].y * s->s.y, m->v[i].z * s->s.z))); gfx_project(v[i], &x, &sy[i], &d); fog[i] = clampf(.05f * (d - 5), 0, 1); sy[i] = clampf(sy[i], 0, 272) / 272; for (int z = 0; z < 3; z++) fc[i][z] = clampf(mixf(fogHi[z], fogLo[z], sy[i]), 0, 1); }
    const unsigned char *q = m->fi; for (int f = 0; f < m->nf; q += m->fn[f], f++) { V3 n = mv(&s->r, v3(m->n[f].x / s->s.x, m->n[f].y / s->s.y, m->n[f].z / s->s.z)); int c = m->fn[f]; if (dot(n, sub(cam, v[q[0]])) <= 0) continue; n = norm(n);
        float l = dot(n, Ld), li, sp = pow12(clampf(dot(n, v3(-.2f, .3f, .93f)), 0, 1)) * .18f; li = glass ? .86f + .14f * l : .66f + .34f * clampf(l, -.4f, 1); unsigned col[24];
        float bs[3]; for (int z = 0; z < 3; z++) bs[z] = clampf(s->c[z] * li + sp, 0, 1) * 255;
        for (int k = 0; k < c; k++) { int i = q[k]; float g = fog[i], h = 1 - g; int w[3]; for (int z = 0; z < 3; z++) w[z] = (int)(bs[z] * h + (glass ? 255 : fc[i][z] * 255) * g); col[k] = 0xff000000u | w[2] << 16 | w[1] << 8 | w[0]; }
        for (int k = 1; k + 1 < c; k++) { int w[3] = {0, k, k + 1}; for (int z = 0; z < 3; z++) { V3 p = v[q[w[z]]]; Vtx o = {0, 0, col[w[z]], p.x, p.y, p.z}; tri[(*nt)++] = o; } }
        if (edges) { Vtx e[24]; for (int k = 0; k < c; k++) { int i = q[k]; Vtx o = {0, 0, 0xffffffu | (unsigned)((glass ? 107 : 41) * (1 - fog[i])) << 24, v[i].x, v[i].y, v[i].z}; e[k] = o; } for (int k = 0; k < c; k++) { ln[(*nl)++] = e[k]; ln[(*nl)++] = e[k + 1 < c ? k + 1 : 0]; } } }
    return 0;
}
/* Glass as in the original shader: the picture behind it, pushed aside by the way each face points, times the glass colour, plus shine and fog */
static int farther(const void *a, const void *b) { float d = shapes[*(short *)a].p.z - shapes[*(short *)b].p.z; return d < 0 ? -1 : d > 0; }
static int draw_glass_fast(const Shape *s) { // everything worked out in screen pixels, so a whole piece is one draw; 0 if it is too close to the eye for that
    const Mesh *m = &meshes[s->mesh]; V3 v[24]; const V3 cam = v3(0, 1, camZ), Ld = {-.34815531f, .34815531f, .87038828f}; float g[24], sx[24], sy[24], dp[24], fr[24][3], d, sc[3]; int nv = m->nv > 24 ? 24 : m->nv;
    for (int i = 0; i < nv; i++) { v[i] = add(s->p, mv(&s->r, v3(m->v[i].x * s->s.x, m->v[i].y * s->s.y, m->v[i].z * s->s.z))); if (!gfx_project(v[i], &sx[i], &sy[i], &d) || d < .25f || fabsf(sx[i]) > 1000 || fabsf(sy[i]) > 1000) return 0;
        float f = clampf(.05f * (d - 5), 0, 1), y = clampf(sy[i], 0, 272) / 272; g[i] = 1 - f; dp[i] = gfx_depth(d); for (int z = 0; z < 3; z++) fr[i][z] = mixf(fogHi[z], fogLo[z], y) * f; }
    int rip = quality > 1 && camZ - s->p.z < 12, nr = 0; Vtx *rt = rip ? gfx_alloc(18) : 0; int max = 0; for (int f = 0; f < m->nf; f++) max += (m->fn[f] - 2) * 3; Vtx *t = gfx_alloc(max * 2), *a = t + max; if (!t) return 1; int nt = 0, shine = 0; float dz = camZ - s->p.z, k0 = dz < .5f ? .6f : 1 / (1 + dz); for (int z = 0; z < 3; z++) sc[z] = s->c[z] * .5f;
    const unsigned char *q = m->fi; for (int f = 0; f < m->nf; q += m->fn[f], f++) { V3 n = mv(&s->r, v3(m->n[f].x / s->s.x, m->n[f].y / s->s.y, m->n[f].z / s->s.z)); int c = m->fn[f]; if (dot(n, sub(cam, v[q[0]])) <= 0) continue; n = norm(n); int face = rt && n.z > .8f && c == 4 && nr < 18;
        float li = clampf(.8f + .2f * dot(n, Ld), .8f, 1) + GLASS_A; n.z += .5f; n = norm(n); float l = dot(n, Ld), sp = pow70(clampf(l, 0, 1)), dx = n.x * k0 * 480, dy = -n.y * k0 * 272, x0 = 480, x1 = 0, y0 = 272, y1 = 0; Vtx A[24], B[24];
        for (int k = 0; k < c; k++) { x0 = fminf(x0, sx[q[k]]); x1 = fmaxf(x1, sx[q[k]]); y0 = fminf(y0, sy[q[k]]); y1 = fmaxf(y1, sy[q[k]]); } if (x1 <= 0 || x0 >= 480 || y1 <= 0 || y0 >= 272) continue;
        x0 = clampf(x0, 0, 479); x1 = clampf(x1, 0, 479); y0 = clampf(y0, 0, 271); y1 = clampf(y1, 0, 271); dx = clampf(dx, -x0, 479 - x1); dy = clampf(dy, -y0, 271 - y1);
        for (int k = 0; k < c; k++) { int i = q[k]; float w = li * g[i], e = sp * g[i]; Vtx o = {sx[i] + dx, sy[i] + dy, rgba(sc[0] * w, sc[1] * w, sc[2] * w, 1), sx[i], sy[i], dp[i]}; A[k] = o; o.c = rgba(clampf(fr[i][0] + e, 0, 1), clampf(fr[i][1] + e, 0, 1), clampf(fr[i][2] + e, 0, 1), 1); if (o.c & 0xffffff) shine = 1; B[k] = o; }
        for (int k = 1; k + 1 < c; k++) { t[nt] = A[0]; a[nt++] = B[0]; t[nt] = A[k]; a[nt++] = B[k]; t[nt] = A[k + 1]; a[nt++] = B[k + 1]; }
        if (face) for (int k = 1; k + 1 < c; k++) { int w3[3] = {0, k, k + 1}; for (int z = 0; z < 3; z++) { int i = q[w3[z]]; V3 lp = mtv(&s->r, sub(v[i], s->p)); Vtx o = {lp.x * 192, -lp.y * 192, rgba(1, 1, 1, clampf(1.3f * k0 * g[i], 0, .6f)), sx[i], sy[i], dp[i]}; rt[nr++] = o; } } }
    if (!nt) return 1; gfx_mirror(1); sceGuDisable(GU_BLEND); sceGuEnable(GU_FRAGMENT_2X); gfx_tris2d(t, nt); sceGuDisable(GU_FRAGMENT_2X); sceGuEnable(GU_BLEND); gfx_mirror(0);
    if (shine) { gfx_bind(-1); sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0xffffff, 0xffffff); sceGuDepthMask(1); gfx_tris2d(a, nt); sceGuDepthMask(0); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0); }
    if (nr) { gfx_bind(T_RIPPLE); sceGuTexWrap(GU_REPEAT, GU_REPEAT); sceGuDepthMask(1); gfx_tris2d(rt, nr); sceGuDepthMask(0); sceGuTexWrap(GU_CLAMP, GU_CLAMP); }
    return 1;
}
static void draw_glass(const Shape *s) {
    if (draw_glass_fast(s)) return;
    const Mesh *m = &meshes[s->mesh]; V3 v[24], cam = v3(0, 1, camZ); static const V3 Ld = {-.34815531f, .34815531f, .87038828f}; float fog[24], sx[24], sy[24], d; int nv = m->nv > 24 ? 24 : m->nv;
    for (int i = 0; i < nv; i++) { v[i] = add(s->p, mv(&s->r, v3(m->v[i].x * s->s.x, m->v[i].y * s->s.y, m->v[i].z * s->s.z))); if (!gfx_project(v[i], &sx[i], &sy[i], &d)) d = 0; fog[i] = clampf(.05f * (d - 5), 0, 1); }
    static Vtx add2[600]; int na = 0; gfx_mirror(1); sceGuDisable(GU_BLEND); sceGuEnable(GU_FRAGMENT_2X);
    const unsigned char *q = m->fi; for (int f = 0; f < m->nf; q += m->fn[f], f++) { V3 n = norm(mv(&s->r, v3(m->n[f].x / s->s.x, m->n[f].y / s->s.y, m->n[f].z / s->s.z))); int c = m->fn[f]; if (dot(n, sub(cam, v[q[0]])) <= 0) continue;
        float li = clampf(.8f + .2f * dot(n, Ld), .8f, 1) + GLASS_A; n.z += .5f; n = norm(n); float l = dot(n, Ld), sp = pow70(clampf(l, 0, 1)), dz = camZ - s->p.z, k0 = dz < .5f ? .6f : 1 / (1 + dz), dx = n.x * k0 * 480, dy = -n.y * k0 * 272, x0 = 480, x1 = 0, y0 = 272, y1 = 0;
        for (int k = 0; k < c; k++) { x0 = fminf(x0, sx[q[k]]); x1 = fmaxf(x1, sx[q[k]]); y0 = fminf(y0, sy[q[k]]); y1 = fmaxf(y1, sy[q[k]]); }
        x0 = clampf(x0, 0, 479); x1 = clampf(x1, 0, 479); y0 = clampf(y0, 0, 271); y1 = clampf(y1, 0, 271); dx = clampf(dx, -x0, 479 - x1); dy = clampf(dy, -y0, 271 - y1); gfx_mirror_shift(dx, dy);
        Vtx *t = gfx_alloc((c - 2) * 3); if (!t) break; int nt = 0;
        for (int k = 1; k + 1 < c; k++) { int w[3] = {0, k, k + 1}; for (int z = 0; z < 3; z++) { int i = q[w[z]]; float g = 1 - fog[i], y = clampf(sy[i], 0, 272) / 272; V3 p = v[i]; Vtx o = {0, 0, rgba(s->c[0] * li * g * .5f, s->c[1] * li * g * .5f, s->c[2] * li * g * .5f, 1), p.x, p.y, p.z}; t[nt++] = o;
            if (na < 600) { float e = sp * g; Vtx a = {0, 0, rgba(clampf(mixf(fogHi[0], fogLo[0], y) * fog[i] + e, 0, 1), clampf(mixf(fogHi[1], fogLo[1], y) * fog[i] + e, 0, 1), clampf(mixf(fogHi[2], fogLo[2], y) * fog[i] + e, 0, 1), 1), p.x, p.y, p.z}; add2[na++] = a; } } }
        gfx_tris(t, nt, GU_TRIANGLES); }
    sceGuDisable(GU_FRAGMENT_2X); sceGuEnable(GU_BLEND); gfx_mirror(0); na -= na % 3; Vtx *t = gfx_alloc(na); if (t && na) { memcpy(t, add2, na * sizeof(Vtx)); gfx_bind(-1); sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0xffffff, 0xffffff); sceGuDepthMask(1); gfx_tris(t, na, GU_TRIANGLES); sceGuDepthMask(0); }
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}
/* The steel balls: a round mirror of the screen, then the original's ball map over it */
void draw_ball(V3 p, float s, V3 tint, float f) {
    if (!quality) { billboard(T_CHROME, p, s, 0, 0, 1, 1, rgba(tint.x, tint.y, tint.z, f)); return; } // low quality: a painted ball
    Vtx *v = gfx_alloc(108), *w = gfx_alloc(6); float x, y, d; if (!v || !w || !gfx_project(p, &x, &y, &d)) return; float ca = cosf(camRoll), sa = sinf(camRoll); V3 X = v3(ca, sa, 0), Y = v3(-sa, ca, 0); int n = 0; unsigned c = rgba(tint.x, tint.y, tint.z, f);
    static float tb[108][4]; if (!tb[1][3]) for (int i = 0; i < 12; i++) { static const unsigned char o[9][2] = {{0, 0}, {1, 0}, {1, 1}, {1, 0}, {2, 0}, {2, 1}, {1, 0}, {2, 1}, {1, 1}}; for (int k = 0; k < 9; k++) { float a = (i + o[k][1]) * PI / 6, r = o[k][0] * .485f, nx = cosf(a) * r, ny = sinf(a) * r, il = 1 / sqrtf(nx * nx + ny * ny + 9); float *z = tb[i * 9 + k]; z[0] = nx * s; z[1] = ny * s; z[2] = nx * il * 240; z[3] = ny * il * 136 + 1e-6f; } } // every ball has the same size
    float bx = 240 + (x - 240) * .5f, by = 136 + (y - 136) * .5f; X = v3(ca, sa, 0); Y = v3(-sa, ca, 0);
    for (; n < 108; n++) { const float *z = tb[n]; Vtx t = {clampf(bx + z[2], 1, 478) / 512, clampf(by - z[3], 1, 270) / 512, c, p.x + ca * z[0] - sa * z[1], p.y + sa * z[0] + ca * z[1], p.z}; v[n] = t; }
    gfx_mirror(1); gfx_tris(v, n, GU_TRIANGLES); gfx_mirror(0); gfx_bind(T_BALL); sceGuDepthMask(1); sceGuBlendFunc(GU_ADD, GU_FIX, GU_ONE_MINUS_SRC_ALPHA, 0xffffff, 0); sceGuDepthFunc(GU_GEQUAL);
    static const signed char cn[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}}; for (int i = 0; i < 6; i++) { V3 q = add(p, add(mulf(X, cn[i][0] * s), mulf(Y, cn[i][1] * s))); Vtx t = {.5f + .5f * cn[i][0], .5f - .5f * cn[i][1], rgba(f, f, f, f), q.x, q.y, q.z}; w[i] = t; }
    gfx_tris(w, 6, GU_TRIANGLES); sceGuDepthMask(0); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}
static void draw_shapes(int glass) {
    static Vtx tri[900], ln[1200]; int nt = 0, nl = 0; gfx_bind(-1);
    static short vis[NSHAPE]; int nvis = 0; for (int i = 0; i < NSHAPE; i++) { Shape *s = &shapes[i]; if (!s->live || s->glass != glass || s->button) continue; float d = camZ - s->p.z; if (d < -s->rad || d > 25 + s->rad || !gfx_seen(s->p, s->rad)) continue; vis[nvis++] = i; }
    if (glass && quality) { if (nvis > 1) qsort(vis, nvis, sizeof *vis, farther); for (int i = 0; i < nvis; i++) draw_glass(&shapes[vis[i]]); return; }
    for (int i = 0; i <= nvis; i++) { if (i == nvis || nt > 760 || nl > 1000) { // flush
            if (nt) { Vtx *v = gfx_alloc(nt); if (v) { memcpy(v, tri, nt * sizeof(Vtx)); if (glass) { sceGuBlendFunc(GU_ADD, GU_FIX, GU_SRC_COLOR, 0x202020, 0); sceGuDepthMask(1); } else sceGuDisable(GU_BLEND); gfx_tris(v, nt, GU_TRIANGLES); sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0); sceGuDepthMask(0); } }
            if (nl) { Vtx *v = gfx_alloc(nl); if (v) { memcpy(v, ln, nl * sizeof(Vtx)); gfx_tris(v, nl, GU_LINES); } } nt = nl = 0; }
        if (i < nvis) { Shape *s = &shapes[vis[i]]; face_buf(s, tri, &nt, ln, &nl, glass, !s->noedge && camZ - s->p.z < 17 && (s->mesh != 1 || glass)); } }
}
// Broken pieces are still glass in the original: they bend and tint the picture behind them, flash when they face the light, and have thickness
static void draw_shards(void) {
    enum { MAX = 1800 }; int live = 0; for (int i = 0; i < NSHARD; i++) if (shards[i].life > 0 && shards[i].p.z < camZ - .3f) live += (shards[i].n - 2) * 3 + (shards[i].h > 0 ? shards[i].n * 6 : 0); if (!live) return; if (live > MAX) live = MAX;
    Vtx *t = gfx_alloc(live * 2), *a = t + live; if (!t) return; int nt = 0, shine = 0; const V3 cam = v3(0, 1, camZ), Ld = {-.34815531f, .34815531f, .87038828f};
    for (int i = 0; i < NSHARD; i++) { Shard *s = &shards[i]; if (s->life <= 0 || s->p.z >= camZ - .3f || !gfx_seen(s->p, .6f)) continue; int thick = quality && s->h > 0 && camZ - s->p.z < 12, c = s->n; if (nt + (c - 2) * 3 + (thick ? c * 6 : 0) > live) break;
        V3 n = s->r.z; if (dot(n, sub(cam, s->p)) < 0) n = mulf(n, -1); V3 v[16]; float sx[16], sy[16], dp[16], d = 0; int bad = 0; for (int k = 0; k < c * (thick ? 2 : 1); k++) { V3 p = add(s->p, add(mulf(s->r.x, s->x[k % c]), mulf(s->r.y, s->y[k % c]))); if (thick) p = add(p, mulf(n, k < c ? s->h : -s->h)); v[k] = p; if (!gfx_project(p, &sx[k], &sy[k], &d) || d < .25f || fabsf(sx[k]) > 1000 || fabsf(sy[k]) > 1000) { bad = 1; break; } dp[k] = gfx_depth(d); } if (bad) continue;
        float fog = clampf(.05f * (d - 5), 0, 1), g = 1 - fog, k0 = 1 / (1 + camZ - s->p.z), y = clampf(sy[0], 0, 272) / 272, fr[3]; for (int z = 0; z < 3; z++) fr[z] = mixf(fogHi[z], fogLo[z], y) * fog;
        for (int f = 0; f <= (thick ? c : 0); f++) { V3 m = n; int id[8], cn = c; if (f) { int e = f - 1, h = f < c ? f : 0; V3 x = sub(v[h], v[e]); m = norm(cross(x, n)); if (dot(m, sub(v[e], s->p)) < 0) m = mulf(m, -1); if (dot(m, sub(cam, v[e])) <= 0) continue; id[0] = e; id[1] = h; id[2] = h + c; id[3] = e + c; cn = 4; } else for (int k = 0; k < c; k++) id[k] = k;
            float li = (clampf(.8f + .2f * dot(m, Ld), .8f, 1) + GLASS_A) * g; m.z += .5f; m = norm(m); float sp = pow70(clampf(dot(m, Ld), 0, 1)) * g, dx = m.x * k0 * 480, dy = -m.y * k0 * 272; unsigned ct = rgba(s->c[0] * li * .5f, s->c[1] * li * .5f, s->c[2] * li * .5f, 1), ca = rgba(clampf(fr[0] + sp, 0, 1), clampf(fr[1] + sp, 0, 1), clampf(fr[2] + sp, 0, 1), 1); if (ca & 0xffffff) shine = 1;
            for (int k = 1; k + 1 < cn; k++) { int w[3] = {id[0], id[k], id[k + 1]}; for (int z = 0; z < 3; z++) { int q = w[z]; Vtx o = {clampf(sx[q] + dx, 0, 479), clampf(sy[q] + dy, 0, 271), ct, sx[q], sy[q], dp[q]}; t[nt] = o; o.c = ca; a[nt++] = o; } } } }
    if (!nt) return; sceGuDepthMask(0); if (quality) { gfx_mirror(1); sceGuDisable(GU_BLEND); sceGuEnable(GU_FRAGMENT_2X); } else { gfx_bind(-1); sceGuBlendFunc(GU_ADD, GU_FIX, GU_SRC_COLOR, 0x202020, 0); } gfx_tris2d(t, nt); sceGuDisable(GU_FRAGMENT_2X); sceGuEnable(GU_BLEND); if (quality) gfx_mirror(0);
    if (shine) { gfx_bind(-1); sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0xffffff, 0xffffff); sceGuDepthMask(1); gfx_tris2d(a, nt); sceGuDepthMask(0); } sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}
void draw_world(void) {
    draw_segments();
    sceGuDepthMask(1); for (int i = 0; i < NPLACE; i++) { Place *p = &places[i]; if (!p->used || p->seg < 0 || segs[p->seg].state != 2) continue; Seg *s = &segs[p->seg]; for (int k = 0; k < s->h->ndecal; k++) { Decal *d = &s->decal[k]; V3 q = add(d->p, v3(p->x, 0, p->z)); float ds = camZ - q.z; if (ds < .2f || ds > 25) continue; M3 r = euler(d->r); float uv[4], f = 1 - clampf(.05f * (ds - 5), 0, 1);
            if (d->tile < 0) { int t = -d->tile - 1; uv[0] = (t & 1) * .5f; uv[1] = (t >> 1) * .5f; uv[2] = uv[0] + .5f; uv[3] = uv[1] + .5f; gfx_bind(T_DOORS); } else { tile_uv(d->tile, uv); gfx_bind(T_SPRITES); } quad(add(q, mulf(r.z, .012f)), mulf(r.x, d->w), mulf(r.y, d->h), uv, d->tile < 0 ? gfx_fogged(d->c[0], d->c[1], d->c[2], d->c[3], q) : rgba(d->c[0], d->c[1], d->c[2], d->c[3] * f)); }
        for (int k = 0; k < s->h->npow && k < 32; k++) { static const signed char pt[5] = {1, 3, 4, 1, 0}; if (p->powGone >> k & 1) continue; V3 q = add(s->pow[k].p, v3(p->x, sinf(gTime * 2 + k) * .06f, p->z)); float ds = camZ - q.z; if (ds < .2f || ds > 25) continue; float uv[4]; tile_uv(pt[s->pow[k].kind], uv); billboard(T_SPRITES, q, .38f, uv[0], uv[1], uv[2], uv[3], rgba(1, 1, 1, 1 - clampf(.05f * (ds - 5), 0, 1))); } }
    for (int i = 0; i < NSHAPE; i++) if (shapes[i].live && shapes[i].button) { Shape *s = &shapes[i]; float ds = camZ - s->p.z, uv[4]; if (ds < .2f || ds > 25) continue; const M3 *r = &bodies[s->body].r; tile_uv(s->down ? 9 : 8, uv); gfx_bind(T_SPRITES); quad(add(s->p, mulf(r->z, .15f)), mulf(r->x, .5f), mulf(r->y, .5f), uv, rgba(1, 1, 1, 1 - clampf(.05f * (ds - 5), 0, 1))); } // the original's door button picture, dark once pressed
    sceGuDepthMask(0); draw_shapes(0); draw_shapes(1);
    sceGuDepthMask(1); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xffffff); for (int i = 0; i < NOB; i++) if (obst[i].used && obst[i].glow && !obst[i].cleared) { V3 q = obst[i].glowAt; float ds = camZ - q.z; if (ds < .4f || ds > 25) continue; float uv[4]; tile_uv(17, uv); billboard(T_SPRITES, q, .5f, uv[0], uv[1], uv[2], uv[3], rgba(1, 1, 1, .5f * (1 - clampf(.05f * (ds - 5), 0, 1)))); } sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    draw_shards(); gfx_bind(-1); sceGuDepthMask(1);
    for (int i = 0; i < laserN; i++) { V3 a = lasers[i].a, b = lasers[i].b; for (int k = 0; k < 2; k++) { Vtx *q = gfx_alloc(6); if (!q) break; float h = k ? .012f : .045f; unsigned c = k ? 0xffe0e0ff : 0x603020ff; V3 p[4] = {v3(a.x, a.y - h, a.z), v3(b.x, b.y - h, b.z), v3(b.x, b.y + h, b.z), v3(a.x, a.y + h, a.z)}; int w[6] = {0, 1, 2, 0, 2, 3}; for (int z = 0; z < 6; z++) { Vtx o = {0, 0, c, p[w[z]].x, p[w[z]].y, p[w[z]].z}; q[z] = o; } gfx_tris(q, 6, GU_TRIANGLES); } }
    for (int i = 0; i < NPUFF; i++) if (puffs[i].life > 0 && puffs[i].p.z < camZ) { Puff *p = &puffs[i]; float t = p->life / p->max, uv[4]; if (p->add) { tile_uv(p->tile >> 2, uv); float hx = (uv[2] - uv[0]) / 2, hy = (uv[3] - uv[1]) / 2; uv[0] += hx * (p->tile & 1); uv[1] += hy * (p->tile >> 1 & 1); uv[2] = uv[0] + hx; uv[3] = uv[1] + hy; sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xffffff); } else tile_uv(p->tile, uv); billboard(T_SPRITES, p->p, mixf(p->s1, p->s0, t), uv[0], uv[1], uv[2], uv[3], (p->c & 0xffffff) | (unsigned)((p->c >> 24) * t) << 24); if (p->add) sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0); }
    sceGuDepthMask(0);
}
