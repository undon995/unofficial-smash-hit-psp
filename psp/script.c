/* The mg* functions the original room and obstacle scripts call */
#include "game.h"
lua_State *L; int curOb;
static struct { int glass, stat, cat, mask, noedge; float c[3], dens; V3 scale; } st;
static const char *parStr; static int parN;       // packed "key\0value\0" list
static float roomZ; static int curRoom = -1;
static float fl(lua_State *l, int i, float d) { return (float)luaL_optnumber(l, i, d); }
static const char *par(const char *k) { const char *p = parStr; for (int i = 0; i < parN; i++) { const char *v = p + strlen(p) + 1; if (!strcmp(p, k)) return v; p = v + strlen(v) + 1; } return 0; }
#define FN(n) static int n(lua_State *l)
#define OB (&obst[curOb])
static int bodyArg(lua_State *l, int i) { int b = (int)luaL_optnumber(l, i, 0) - 1; return b >= 0 && b < NBODY && bodies[b].used && bodies[b].ob == curOb ? b : -1; }
static int shapeArg(lua_State *l, int i) { int s = (int)luaL_optnumber(l, i, 0) - 1; return s >= 0 && s < NSHAPE && shapes[s].ob == curOb ? s : -1; }

FN(getFloat) { const char *v = par(luaL_checkstring(l, 1)); char *e; if (v) { float f = strtof(v, &e); if (e != v) { lua_pushnumber(l, f); return 1; } } lua_pushnumber(l, fl(l, 2, 0)); return 1; }
FN(getInt) { const char *v = par(luaL_checkstring(l, 1)); char *e; if (v) { float f = strtof(v, &e); if (e != v) { lua_pushinteger(l, (int)f); return 1; } } lua_pushinteger(l, (int)fl(l, 2, 0)); return 1; }
FN(getBool) { const char *v = par(luaL_checkstring(l, 1)); lua_pushboolean(l, v ? !strcmp(v, "true") || !strcmp(v, "1") : lua_toboolean(l, 2)); return 1; }
FN(getString) { const char *v = par(luaL_checkstring(l, 1)); lua_pushstring(l, v ? v : luaL_optstring(l, 2, "")); return 1; }
FN(getColor) { const char *v = par(luaL_checkstring(l, 1)); float c[3] = {fl(l, 2, 1), fl(l, 3, 1), fl(l, 4, 1)}; if (v) sscanf(v, "%f %f %f", c, c + 1, c + 2); for (int i = 0; i < 3; i++) lua_pushnumber(l, c[i]); return 3; }
FN(rndFloat) { lua_pushnumber(l, rnd(fl(l, 1, 0), fl(l, 2, 1))); return 1; }
FN(rndInt) { int a = (int)fl(l, 1, 0), b = (int)fl(l, 2, 1); lua_pushinteger(l, a + rand() % (b - a + 1 > 0 ? b - a + 1 : 1)); return 1; }
FN(mgtime) { lua_pushnumber(l, gTime); return 1; }
FN(getBeat) { lua_pushinteger(l, (int)floorf(aud_music_time() / (17.4f / 32) + fl(l, 1, 0))); return 1; }
FN(nop) { return 0; }

/* rooms */
FN(segment) {
    float z = fl(l, 2, 0); int i = world_request(luaL_checkstring(l, 1)); if (i < 0) { logf_("no segment %s", lua_tostring(l, 1)); lua_pushnumber(l, 16); return 1; }
       for (int k = 0; k < NPLACE; k++) if (!places[k].used) { Place p = {1, -1 - i, curRoom, roomZ + z, 0, 0, 0}; places[k] = p; break; }
    lua_pushnumber(l, infoLen[i]); return 1;
}
FN(length) { rooms[curRoom].z1 = roomZ - fl(l, 1, 0); return 0; }
FN(fogColor) { for (int i = 0; i < 3; i++) { rooms[curRoom].fogLo[i] = fl(l, 1 + i, 1); rooms[curRoom].fogHi[i] = fl(l, 4 + i, 1); } return 0; }
FN(music) { if (curRoom >= 0) snprintf(rooms[curRoom].music, 16, "%s", luaL_checkstring(l, 1)); return 0; }
FN(gravityF) { if (curRoom >= 0) rooms[curRoom].grav = fl(l, 1, 1); return 0; }
FN(setRotation) { if (curRoom >= 0) rooms[curRoom].rot = fl(l, 1, 0); return 0; }

/* materials */
FN(material) { const char *m = luaL_checkstring(l, 1); st.glass = !strcmp(m, "glass"); st.dens = st.glass ? 1 : 2; if (!st.glass) st.c[0] = st.c[1] = st.c[2] = strcmp(m, "door") ? .8f : .6f; return 0; }
FN(color) { for (int i = 0; i < 3; i++) st.c[i] = fl(l, 1 + i, 1); return 0; }
FN(stat) { st.stat = (int)fl(l, 1, 0); return 0; }
FN(category) { st.cat = (int)fl(l, 1, 1); return 0; }
FN(maskF) { st.mask = (int)fl(l, 1, 127); return 0; }
FN(hideEdges) { st.noedge = lua_toboolean(l, 1); return 0; }
FN(shapeScale) { float x = fl(l, 1, 1); st.scale = v3(x, fl(l, 2, x), fl(l, 3, x)); return 0; }

static int rayBody = -1; // the moving piece the last ray of a crystal found
FN(createBody) { int b = new_body(curOb); if (b < 0) { lua_pushinteger(l, 0); return 1; } Body *o = &bodies[b]; V3 p = v3(fl(l, 1, 0), fl(l, 2, 0), fl(l, 3, 0)); o->e = v3(fl(l, 4, 0), fl(l, 5, 0), fl(l, 6, 0));
    M3 e = euler(o->e); o->r = mm(&OB->r, &e); o->p = ob_world(OB, p); o->tp = p; o->tr = o->e; if (rayBody >= 0) { o->ride = rayBody + 1; o->rideAt = sub(o->p, bodies[rayBody].p); rayBody = -1; } lua_pushinteger(l, b + 1); return 1; }
static int mkShape(lua_State *l, int bi, int mesh, V3 s, int a) {
    int b = bodyArg(l, bi), i = b < 0 ? -1 : new_shape(b); if (i < 0) { lua_pushinteger(l, 0); return 1; } Shape *q = &shapes[i];
    q->lp = v3(fl(l, a, 0), fl(l, a + 1, 0), fl(l, a + 2, 0)); q->lr = euler(v3(fl(l, a + 3, 0), fl(l, a + 4, 0), fl(l, a + 5, 0)));
    if (mesh == 0 && s.y > 8) { q->lp.y += s.y - 5; s.y = 5; } // very long poles would fall outside the PSP's drawing range
    q->mesh = mesh; q->s = s; q->glass = st.glass; q->stat = st.stat; q->cat = st.cat; q->mask = st.mask; q->noedge = st.noedge; for (int k = 0; k < 3; k++) q->c[k] = st.c[k];
    V3 m = v3(0, 0, 0); for (int k = 0; k < meshes[mesh].nv; k++) { V3 v = meshes[mesh].v[k]; m.x = fmaxf(m.x, fabsf(v.x)); m.y = fmaxf(m.y, fabsf(v.y)); m.z = fmaxf(m.z, fabsf(v.z)); }
    q->rad = len(v3(m.x * s.x, m.y * s.y, m.z * s.z)); if (st.stat) bodies[b].fixed = 1; body_place(b); lua_pushinteger(l, i + 1); return 1;
}
FN(createBox) { return mkShape(l, 1, 0, v3(fl(l, 2, .5f), fl(l, 3, .5f), fl(l, 4, .5f)), 5); }
FN(createCylinder) { float r = fl(l, 2, .5f); return mkShape(l, 1, 1, v3(fl(l, 3, .5f), r, r), 4); }
FN(createMesh) { int m = mesh_find(luaL_checkstring(l, 2)); if (m < 0) { logf_("no mesh %s", lua_tostring(l, 2)); m = 0; } return mkShape(l, 1, m, st.scale, 3); }
FN(createButton) { V3 p = ob_world(OB, v3(fl(l, 1, 0), fl(l, 2, 0), fl(l, 3, 0))); int b = new_body(curOb), s = b < 0 ? -1 : new_shape(b); if (s < 0) { lua_pushinteger(l, 0); return 1; }
    bodies[b].p = p; bodies[b].r = OB->r; bodies[b].fixed = 1; Shape *q = &shapes[s]; q->mesh = 1; q->s = v3(.05f, .45f, .45f); q->lr = euler(v3(0, PI / 2, 0)); q->rad = .5f; q->stat = 1; q->button = 1; q->c[0] = 1; q->c[1] = .25f; q->c[2] = .15f; q->cat = 1; q->mask = 127;
    body_place(b); lua_pushinteger(l, s + 1); return 1; }
FN(isButtonDown) { int s = shapeArg(l, 1); lua_pushboolean(l, s >= 0 && shapes[s].down); return 1; }

/* joints */
static int joint(lua_State *l, int type) {
    int a = bodyArg(l, 1), b = bodyArg(l, 2), i; if (a < 0) { a = b; b = -1; } for (i = 0; i < NJOINT && joints[i].used; i++); if (i == NJOINT || a < 0) { lua_pushinteger(l, 0); return 1; }
    Joint *j = &joints[i]; memset(j, 0, sizeof *j); j->used = 1; j->type = type; j->a = a; j->b = b; j->ob = curOb; j->anchor = ob_world(OB, v3(fl(l, 3, 0), fl(l, 4, 0), fl(l, 5, 0)));
    j->axis = type == 2 ? ob_world(OB, v3(fl(l, 6, 0), fl(l, 7, 0), fl(l, 8, 0))) : mv(&OB->r, norm(v3(fl(l, 6, 0), fl(l, 7, 0), fl(l, 8, 1)))); j->shape = j->shapeB = -1; // nearest shape is picked when needed
    if (b >= 0 && type < 2) { // hang the later body from the one that is anchored
        int c = bodies[a].fixed || bodies[a].joints || a < b ? b : a, p = c == a ? b : a; Body *k = &bodies[c], *q = &bodies[p];
        if (k->parent < 0 && q->parent != c) { k->parent = p; k->plp = mtv(&q->r, sub(k->p, q->p)); M3 t = {mtv(&q->r, k->r.x), mtv(&q->r, k->r.y), mtv(&q->r, k->r.z)}; k->plr = t; k->paxis = mtv(&q->r, j->axis); k->anchor = mtv(&q->r, sub(j->anchor, q->p)); k->pang = 0; }
    } else { Body *k = &bodies[a]; k->joints++; k->anchor = j->anchor; k->axis = j->axis; if (type == 2) k->fixed |= 2; }
    lua_pushinteger(l, i + 1); return 1;
}
FN(hinge) { return joint(l, 0); }
FN(ball) { return joint(l, 1); }
FN(rope) { return joint(l, 2); }
FN(slider) { return joint(l, 3); }
FN(jointBodies) { int i = (int)fl(l, 1, 0) - 1; if (i < 0 || i >= NJOINT || !joints[i].used || joints[i].broken) lua_pushinteger(l, -(i + 2)); else lua_pushinteger(l, joints[i].a + 1); lua_pushinteger(l, 0); return 2; }
FN(isConnected) { int a = bodyArg(l, 1), b = bodyArg(l, 2), ok = 0; for (int i = 0; i < NJOINT; i++) if (joints[i].used && !joints[i].broken && ((joints[i].a == a && joints[i].b == b) || (joints[i].a == b && joints[i].b == a))) ok = 1; lua_pushboolean(l, ok); return 1; }

/* motion */
FN(moveF) { int b = bodyArg(l, 1); if (b < 0) return 0; Body *o = &bodies[b]; V3 p = v3(fl(l, 2, 0), fl(l, 3, 0), fl(l, 4, 0)); o->hasMove = 1; o->tp = ob_world(OB, p); o->mspd = fl(l, 6, 12); return 0; }
FN(rotateF) { int b = bodyArg(l, 1); if (b < 0) return 0; Body *o = &bodies[b]; o->tr = v3(fl(l, 2, 0), fl(l, 3, 0), fl(l, 4, 0)); if (!o->hasRot && o->ob >= 0) o->hasRot = 1; o->rspd = fl(l, 6, 12); return 0; }
FN(releaseMotion) { int b = bodyArg(l, 1); if (b >= 0) { bodies[b].hasMove = bodies[b].hasRot = 0; if (!bodies[b].fixed) bodies[b].awake = 1; } return 0; }
FN(setVel) { int b = bodyArg(l, 1); if (b >= 0) { bodies[b].vel = mv(&OB->r, v3(fl(l, 2, 0), fl(l, 3, 0), fl(l, 4, 0))); bodies[b].awake = 1; } return 0; }
FN(setAngVel) { int b = bodyArg(l, 1); if (b >= 0) bodies[b].w = mv(&OB->r, v3(fl(l, 2, 0), fl(l, 3, 0), fl(l, 4, 0))); return 0; }
FN(getPos) { int b = bodyArg(l, 1); V3 p = b < 0 ? v3(0, 0, 0) : mtv(&OB->r, sub(bodies[b].p, OB->p)); lua_pushnumber(l, p.x); lua_pushnumber(l, p.y); lua_pushnumber(l, p.z); return 3; }
FN(getRot) { int b = bodyArg(l, 1); V3 p = b < 0 ? v3(0, 0, 0) : bodies[b].e; lua_pushnumber(l, p.x); lua_pushnumber(l, p.y); lua_pushnumber(l, p.z); return 3; }

/* queries */
FN(shapeBody) { int s = shapeArg(l, 1); lua_pushinteger(l, s < 0 ? 0 : shapes[s].broken ? -(s + 2) : shapes[s].body + 1); return 1; }
FN(shapeBroken) { int s = shapeArg(l, 1); lua_pushboolean(l, s < 0 || shapes[s].broken); return 1; }
FN(bodyBroken) { int b = bodyArg(l, 1); lua_pushboolean(l, b < 0 || bodies[b].anyBroken); return 1; }
FN(containsPoint) { int b = bodyArg(l, 1), in = 0; V3 p = ob_world(OB, v3(fl(l, 2, 0), fl(l, 3, 0), fl(l, 4, 0))); if (b >= 0 && !bodies[b].anyBroken) in = 1; else if (b >= 0) for (int s = bodies[b].first; s >= 0; s = shapes[s].next) { V3 n; float d; if (shapes[s].glass && touch_shape(&shapes[s], p, .3f, &n, &d)) in = 1; } lua_pushboolean(l, in); return 1; }
FN(clearF) { if (!OB->cleared) { OB->cleared = 1; on_clear(curOb); } return 0; }
FN(isCleared) { lua_pushboolean(l, OB->cleared); return 1; }
FN(canPass) { int any = 0; for (int b = OB->firstBody; b >= 0; b = bodies[b].next) for (int s = bodies[b].first; s >= 0; s = shapes[s].next) { V3 n; float d; if (touch_shape(&shapes[s], v3(0, 1, shapes[s].p.z), .3f, &n, &d)) any = 1; } lua_pushboolean(l, !any); return 1; }
FN(score) { OB->score = (int)fl(l, 1, 3); OB->scoreAt = ob_world(OB, v3(fl(l, 2, 0), fl(l, 3, 0), fl(l, 4, 0))); return 0; }
FN(glowF) { OB->glow = 1; OB->glowAt = ob_world(OB, v3(fl(l, 1, 0), fl(l, 2, 0), fl(l, 3, 0))); return 0; }
FN(camDist) { lua_pushnumber(l, camZ - OB->p.z); return 1; }
FN(camPos) { V3 p = mtv(&OB->r, sub(v3(0, 1, camZ), OB->p)); lua_pushnumber(l, p.x); lua_pushnumber(l, p.y); lua_pushnumber(l, p.z); return 3; }
FN(camSpd) { lua_pushnumber(l, camSpeed); return 1; }
FN(ray) { V3 a = ob_world(OB, v3(fl(l, 1, 0), fl(l, 2, 0), fl(l, 3, 0))), b = ob_world(OB, v3(fl(l, 4, 0), fl(l, 5, 0), fl(l, 6, 0))), h = b; extern int rayHit; int up = !strncmp(OB->type, "score", 5), r = raycast(a, b, up ? 255 : (int)fl(l, 7, 1), &h); if (up && r) rayBody = rayHit; h = mtv(&OB->r, sub(h, OB->p));
    if (r) lua_pushinteger(l, 0); else lua_pushnil(l); lua_pushnumber(l, h.x); lua_pushnumber(l, h.y); lua_pushnumber(l, h.z); return 4; }
FN(createSound) { lua_pushinteger(l, aud_find(luaL_checkstring(l, 1))); return 1; }
FN(playSound) { aud_play((int)fl(l, 1, -1), 1, 1, 0); return 0; }
FN(cameraShake) { shakeT = fl(l, 1, .5f); return 0; }
FN(smoke) { puff(ob_world(OB, v3(fl(l, 1, 0), fl(l, 2, 0), fl(l, 3, 0))), v3(fl(l, 4, 0), fl(l, 5, 0), fl(l, 6, 0)), .15f, .7f, 1.2f, 20, 0x60ffffff); return 0; }
FN(laserF) { if (laserN < 24) { Laser *q = &lasers[laserN++]; q->a = ob_world(OB, v3(fl(l, 1, 0), fl(l, 2, 0), fl(l, 3, 0))); q->b = add(q->a, mulf(mv(&OB->r, v3(fl(l, 4, 0), fl(l, 5, 0), fl(l, 6, 0))), 30)); q->ob = curOb; raycast(q->a, q->b, 1, &q->b); } return 0; }
static int egg; FN(mgGet) { const char *k = luaL_checkstring(l, 1); if (!strcmp(k, "level.egg")) lua_pushfstring(l, "%d", egg); else lua_pushstring(l, "0"); return 1; }
FN(mgSet) { if (!strcmp(luaL_checkstring(l, 1), "level.egg")) egg = (int)fl(l, 2, 0); return 0; }

static const luaL_Reg api[] = {{"mgGetFloat", getFloat}, {"mgGetInt", getInt}, {"mgGetBool", getBool}, {"mgGetString", getString}, {"mgGetColor", getColor}, {"mgRndFloat", rndFloat}, {"mgRndInt", rndInt}, {"mgTime", mgtime}, {"mgGetBeat", getBeat},
    {"mgSegment", segment}, {"mgLength", length}, {"mgFogColor", fogColor}, {"mgMusic", music}, {"mgGravity", gravityF}, {"mgSetRotation", setRotation}, {"mgReverb", nop}, {"mgEcho", nop}, {"mgLowPass", nop}, {"mgParticles", nop}, {"mgSetDifficulty", nop}, {"mgRandomize", nop}, {"mgObstacle", nop},
    {"mgMaterial", material}, {"mgColor", color}, {"mgStatic", stat}, {"mgCategory", category}, {"mgMask", maskF}, {"mgHideEdges", hideEdges}, {"mgShapeScale", shapeScale}, {"mgShapeChamfer", nop}, {"mgRoundness", nop}, {"mgForceLimit", nop}, {"mgDensity", nop}, {"mgTexture", nop}, {"mgGlow", glowF},
    {"mgCreateBody", createBody}, {"mgCreateBox", createBox}, {"mgCreateCylinder", createCylinder}, {"mgCreateMesh", createMesh}, {"mgCreateButton", createButton}, {"mgIsButtonDown", isButtonDown},
    {"mgCreateHingeJoint", hinge}, {"mgCreateBallJoint", ball}, {"mgCreateRope", rope}, {"mgCreateSliderJoint", slider}, {"mgGetJointBodies", jointBodies}, {"mgIsConnected", isConnected},
    {"mgMove", moveF}, {"mgRotate", rotateF}, {"mgReleaseMotion", releaseMotion}, {"mgSetVel", setVel}, {"mgSetAngVel", setAngVel}, {"mgGetPos", getPos}, {"mgGetRot", getRot},
    {"mgGetShapeBody", shapeBody}, {"mgShapeIsBroken", shapeBroken}, {"mgBodyIsBroken", bodyBroken}, {"mgBodyContainsPoint", containsPoint}, {"mgClear", clearF}, {"mgIsCleared", isCleared}, {"mgCanPass", canPass}, {"mgScore", score},
    {"mgCameraDistance", camDist}, {"mgGetCameraPos", camPos}, {"mgGetCameraSpeed", camSpd}, {"mgRaycast", ray}, {"mgCreateSound", createSound}, {"mgPlaySound", playSound}, {"mgCameraShake", cameraShake}, {"mgSmoke", smoke}, {"mgLaser", laserF}, {"mgGet", mgGet}, {"mgSet", mgSet}, {0, 0}};

static void preload(const char *sub) { // read every script now, so none is fetched from the memory stick in the middle of play
    char p[96], n[96]; snprintf(p, 96, "data/lua/%s", sub); SceUID d = sceIoDopen(p); if (d < 0) return; SceIoDirent en, *e = &en; memset(e, 0, sizeof en); lua_getfield(L, LUA_REGISTRYINDEX, "chunks");
    while (sceIoDread(d, e) > 0) { snprintf(n, 96, "%s/%s", sub, e->d_name); for (char *q = n; *q; q++) if (*q >= 'A' && *q <= 'Z') *q += 32; char *x = strstr(n, ".lua"); if (!x) { if (e->d_name[0] != '.') preload(n); continue; }
        snprintf(p, 96, "data/lua/%s", n); *x = 0; if (luaL_loadfile(L, p)) { logf_("%s", lua_tostring(L, -1)); lua_pop(L, 1); } else lua_setfield(L, -2, n); }
    sceIoDclose(d); lua_pop(L, 1);
}
void script_boot(void) { L = luaL_newstate(); luaL_openlibs(L); for (const luaL_Reg *r = api; r->name; r++) { lua_pushcfunction(L, r->func); lua_setglobal(L, r->name); } lua_newtable(L); lua_setfield(L, LUA_REGISTRYINDEX, "chunks"); preload("rooms"); preload("obstacles"); }

// Runs a script file in its own environment and leaves that environment on the stack
static int run(const char *file, const char *pre) {
    lua_newtable(L); int env = lua_gettop(L); lua_newtable(L); lua_pushglobaltable(L); lua_setfield(L, -2, "__index"); lua_setmetatable(L, env);
    for (int i = pre ? 0 : 1; i < 2; i++) { const char *n = i ? file : pre; char p[96];
        lua_getfield(L, LUA_REGISTRYINDEX, "chunks"); lua_getfield(L, -1, n);
        if (!lua_isfunction(L, -1)) { lua_pop(L, 1); snprintf(p, 96, "data/lua/%s.lua", n); if (luaL_loadfile(L, p)) { logf_("%s", lua_tostring(L, -1)); lua_settop(L, env - 1); return 0; } lua_pushvalue(L, -1); lua_setfield(L, -3, n); }
        lua_remove(L, -2); luaL_loadstring(L, ""); lua_upvaluejoin(L, -2, 1, -1, 1); lua_pop(L, 1); /* a fresh variable slot, or this run would swap the variables of every earlier obstacle that uses the same script */ lua_pushvalue(L, env); lua_setupvalue(L, -2, 1); if (lua_pcall(L, 0, 0, 0)) { logf_("%s", lua_tostring(L, -1)); lua_settop(L, env - 1); return 0; } }
    lua_settop(L, env); return 1;
}
static int call(int env, const char *fn) { lua_getfield(L, env, fn); if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return 1; } if (lua_pcall(L, 0, 0, 0)) { logf_("%s: %s", fn, lua_tostring(L, -1)); lua_pop(L, 1); return 0; } return 1; }

int room_run(const char *type, const char *params, float z0, int level, int idx) { // params "k=v k=v"
    static char pk[200]; int n = 0; char *o = pk; for (const char *p = params; *p && o < pk + 180;) { while (*p == ' ') p++; if (!*p) break; while (*p && *p != '=') *o++ = *p++; *o++ = 0; if (*p) p++; while (*p && *p != ' ') *o++ = *p++; *o++ = 0; n++; }
    int r; for (r = 0; r < NROOM && rooms[r].used; r++); if (r == NROOM) return -1;
    Room *q = &rooms[r]; memset(q, 0, sizeof *q); q->used = 1; q->z0 = z0; q->z1 = z0 - 100; q->grav = 1; q->level = level; q->idx = idx;
    curRoom = r; roomZ = z0; parStr = pk; parN = n; int top = lua_gettop(L); char f[64]; snprintf(f, 64, "rooms/%s", type); if (run(f, "rooms/include")) call(lua_gettop(L), "init"); lua_settop(L, top); curRoom = -1; return r;
}
static void resetSt(void) { memset(&st, 0, sizeof st); st.cat = 1; st.mask = 127; st.scale = v3(1, 1, 1); st.c[0] = st.c[1] = st.c[2] = 1; }
void ob_init(int i) {
    Obst *o = &obst[i]; curOb = i; rayBody = -1; parStr = o->par; parN = o->np; resetSt(); int top = lua_gettop(L); char f[64]; snprintf(f, 64, "obstacles/%s", o->type); o->env = LUA_NOREF;
    if (run(f, 0)) { int ok = call(lua_gettop(L), "init"); lua_getfield(L, -1, "tick"); o->tick = ok && lua_isfunction(L, -1); lua_pop(L, 1); o->env = luaL_ref(L, LUA_REGISTRYINDEX); } lua_settop(L, top);
    int m = 0, any = 0; for (int b = o->firstBody; b >= 0; b = bodies[b].next) for (int s = bodies[b].first; s >= 0; s = shapes[s].next) any++, m += shapes[s].mask; if (any && !m) o->hit = 1;
}
void ob_tick(int i) { Obst *o = &obst[i]; if (!o->tick) return; curOb = i; parStr = o->par; parN = o->np; int top = lua_gettop(L); lua_rawgeti(L, LUA_REGISTRYINDEX, o->env); if (!call(top + 1, "tick")) o->tick = 0; lua_settop(L, top); }
