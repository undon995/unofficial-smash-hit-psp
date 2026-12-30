#pragma once
#include "common.h"
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

/* Level data as written by the converter */
typedef struct { char magic[4]; float sx, sy, sz, slice; int nv, ni, nbox, nobs, ndecal, npow, strsz, pad; char fill[16]; } SegHead; // 64 bytes
typedef struct { V3 p, h; } Box;
typedef struct { V3 p, r; unsigned str, np; } ObDef;
typedef struct { V3 p, r; float w, h, c[4]; int tile; float blend; } Decal;
typedef struct { V3 p; int kind; } PowDef;
typedef struct { char name[48]; int size; } SegInfo;
typedef struct Seg { int info; volatile int state; int refs; SegHead *h; void *vtx; unsigned *slices; unsigned short *idx; Box *box; ObDef *obs; Decal *decal; PowDef *pow; char *str; } Seg; // state 0 free 1 loading 2 ready 3 failed

typedef struct { int nv, nf; V3 *v; unsigned char *fn; unsigned char *fi; V3 *n; float *d; char name[14]; float rad; } Mesh;

typedef struct Shape {
    short next, body, ob, mesh; V3 s, lp; M3 lr; V3 p; M3 r; float rad; float c[3];
    unsigned char live, broken, glass, stat, cat, mask, button, down, noedge;
} Shape;
typedef struct Body {
    short next, first, ob, parent; unsigned char used, anyBroken, hasMove, hasRot, awake, fixed, joints, gone;
    V3 p, vel, w, tp, tr, e; M3 r; float mspd, rspd;   // e: euler angles while the script drives rotation
    V3 anchor, axis, plp; M3 plr; V3 paxis; float pang; float rest; short ride; V3 rideAt; // ride: 1 + the moving body this one stands on
} Body;
typedef struct { short a, b, shape, shapeB, ob; unsigned char used, broken, type; V3 anchor, axis; } Joint; // type 0 hinge 1 ball 2 rope 3 slider
typedef struct Obst { short next, firstBody; unsigned char used, cleared, dead, hit, score, laserHit; int env, tick; V3 p; M3 r; int place; V3 scoreAt, glowAt; int glow; float z0; const char *par; int np; char type[20]; } Obst;

typedef struct { short used, seg, room; float z; int nextOb; unsigned powGone; float x; } Place;
typedef struct { float z0, z1, fogLo[3], fogHi[3], grav, rot; char music[16]; int level, idx; short used; } Room;

extern lua_State *L;
extern Seg segs[]; extern Place places[]; extern Room rooms[];
extern Obst obst[]; extern Body bodies[]; extern Shape shapes[];
#define NSEG 16
#define NPLACE 48
#define NROOM 4
#define NOB 80
#define NBODY 360
#define NSHAPE 1100
#define NJOINT 260
#define SEGOF(p) (&segs[(p)->seg])

extern float gTime, camZ, camSpeed, gravity, shakeT; extern int curOb;

/* world.c */
void world_boot(void); void world_reset(void);
int  world_request(const char *name);
void world_step(float dt);
void world_spawn(void);
void mesh_boot(void); int mesh_find(const char *n);
int  touch_shape(const Shape *s, V3 p, float r, V3 *n, float *pen);
int  raycast(V3 a, V3 b, int mask, V3 *hit);
void break_shape(int s, V3 at, V3 vel, int quiet);
void ob_free(int i); void body_wake(int b);
void shards_step(float dt); void draw_world(void);
void draw_ball(V3 p, float s, V3 tint, float f);
void puff(V3 p, V3 v, float s0, float s1, float life, int tile, unsigned c);
extern int laserN; typedef struct { V3 a, b; int ob; } Laser; extern Laser lasers[24];
int  room_run(const char *type, const char *params, float z0, int level, int idx);
void script_boot(void); void ob_init(int i); void ob_tick(int i);
void on_clear(int ob);
int new_body(int ob); int new_shape(int body);
V3 ob_world(const Obst *o, V3 p); M3 euler(V3 e);
extern Joint joints[];
void body_place(int b); void drop_places(void); void draw_segments(void); int world_ready(float ahead); int boxes_hit(V3 p, float r, V3 *n, float *pen);
extern SegInfo *info; extern float *infoLen; extern Mesh meshes[]; extern int nInfo;
void room_colors(float z, float dt); void billboard(int t, V3 p, float s, float u0, float v0, float u1, float v1, unsigned c); void tile_uv(int tile, float *uv);
