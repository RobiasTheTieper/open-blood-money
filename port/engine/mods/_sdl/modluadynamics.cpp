#include "engine/mods/_sdl/modluavalues.h"
#include "engine/fysix/rigidbody.h"
#include "engine/geomsbase/zgroup.h"
#include "engine/geomsbase/zstdobj.h"
#include "engine/globals/classinfo.h"
#include "engine/collision/old/zcollisionbaseold.h"
#include "engine/collision/old/zcollisionboxold.h"

// The solver and geometry allocator cannot safely re-enter scripts. Record
// values, never scene pointers, and dispatch after the engine update.
namespace {
enum class Kind { Removed,
    Contact,
    Finished,
    Interrupted };
struct Change {
    REF ref, other;
    Kind kind;
    int sequence;
    float point[3];
};
struct Queue {
    Change *data;
    int count, capacity;
    void append(Change event)
    {
        if (count == capacity) {
            int next = capacity ? capacity * 2 : 64;
            auto p = static_cast<Change *>(SDL_realloc(data, sizeof(Change) * next));
            if (!p)
                return;
            data = p;
            capacity = next;
        }
        data[count++] = event;
    }
};
Queue pending, dispatch;
struct Material {
    REF ref;
    float friction, restitution;
};
Material materials[256];
int materialCount;
void DropMaterial(REF ref)
{
    for (int i = 0; i < materialCount; i++)
        if (materials[i].ref == ref) {
            materials[i] = materials[--materialCount];
            return;
        }
}
}

// This runs inside the solver. Do not call Lua or allocate here.
void ModContactResponse(REF ref, float &friction, float &restitution)
{
    for (int i = 0; i < materialCount; i++) {
        if (materials[i].ref != ref)
            continue;
        friction = materials[i].friction;
        restitution = materials[i].restitution;
        return;
    }
}

void ModLuaEndMix(int sequence);
namespace Animation {
void ModNotifyAnimation(int32 sequence, bool interrupted)
{
    ModLuaEndMix(sequence);
    if (g_ModLua.L && g_ModLua.bSceneLoadedFired && ModLuaHasListeners("animation_ended"))
        pending.append({ 0, 0, interrupted ? Kind::Interrupted : Kind::Finished, sequence, {} });
}
}
void ModLuaRetireEntity(REF);
void ModNotifyRemoval(REF ref)
{
    if (g_ModLua.L && ref)
        ModLuaRetireEntity(ref);
    DropMaterial(ref);
    if (ref && g_ModLua.L && g_ModLua.bSceneLoadedFired && ModLuaHasListeners("entity_removed"))
        pending.append({ ref, 0, Kind::Removed, 0, {} });
}
void ModNotifyContact(REF ref, REF other, const float *point)
{
    if (ref && g_ModLua.L && g_ModLua.bSceneLoadedFired && ModLuaHasListeners("collision"))
        pending.append({ ref, other, Kind::Contact, 0, { point[0], point[1], point[2] } });
}
void ModLuaDynamicsReset()
{
    ModLuaRetireEntity(0);
    materialCount = 0;
    ModLuaEndMix(0);
    ModLuaReleaseObstacles(nullptr, false);
    SDL_free(pending.data);
    SDL_free(dispatch.data);
    pending = dispatch = {};
}
void ModLuaDynamicsFrame()
{
    lua_State *L = g_ModLua.L;
    auto old = dispatch;
    dispatch = pending;
    pending = old;
    for (int i = 0; i < dispatch.count; i++) {
        const Change &event = dispatch.data[i];
        if (event.kind == Kind::Finished || event.kind == Kind::Interrupted) {
            lua_pushinteger(L, event.sequence);
            lua_pushboolean(L, event.kind == Kind::Interrupted);
            FireEvent("animation_ended", 2);
            continue;
        }
        lua_pushinteger(L, event.ref);
        if (event.kind == Kind::Removed)
            FireEvent("entity_removed", 1);
        else {
            lua_pushinteger(L, event.other);
            for (float v : event.point)
                lua_pushnumber(L, v);
            FireEvent("collision", 5);
        }
    }
    dispatch.count = 0;
    char id[64];
    while (SoundModComplete(id, sizeof(id))) {
        lua_pushstring(L, id);
        FireEvent("audio_complete", 1);
    }
}

OBM_PRIVATE_MEMBER(ParticleStep, ConstrainedParticleSystem, float, m_fPrevTimeStep);
OBM_PRIVATE_MEMBER(BodyParticles, CRigidBody, ConstrainedParticleSystem, m_Particles);
OBM_PRIVATE_MEMBER(ContactMaterial, CRigidBody, uint32, m_iColiMaterialDescId);
OBM_PRIVATE_MEMBER(BodyStatus, CRigidBody, uint8, m_Status);

static CRigidBody *Body(ZBaseGeom *base)
{
    if (!base || !base->m_pExtraGeom)
        return nullptr;
    auto event = base->m_pExtraGeom->FindEvent(CRigidBody::NAME);
    if (!event)
        event = base->m_pExtraGeom->FindEvent("ZGEOM_QRigidBody");
    auto body = static_cast<CRigidBody *>(event);
    return body && (body->*OBM_PRIVATE(BodyStatus) & RIGIDBODY_Initialized) ? body : nullptr;
}

// Use the engine event factory so that destruction and save/load follow
// the same lifecycle as other simulated props. Never replace a level event.
static int RigidComponent(lua_State *L)
{
    auto node = CheckGeomArg(L, 1);
    if (!node || !node->Parent() || (node->GetRef() & STATIC_GEOM_REF))
        return 0;
    auto existing = node->FindEvent(CRigidBody::NAME);
    if (!existing)
        existing = node->FindEvent("ZGEOM_QRigidBody");
    if (!lua_isnoneornil(L, 2)) {
        auto ref = luaL_checkinteger(L, 2);
        if (!existing || existing->GetRef() != static_cast<REF>(ref))
            return 0;
        DropMaterial(node->GetRef());
        node->FreeEvent(existing);
        lua_pushboolean(L, true);
        return 1;
    }
    if (existing || IsGeomType<ZActor>(node) || (!IsGeomType<ZSTDOBJ>(node) && !IsGeomType<ZGROUP>(node)))
        return 0;
    auto event = node->AddEvent("ZGEOM_QRigidBody");
    if (!event)
        return 0;
    auto body = Body(node->m_pBaseGeom);
    if (!body || body != event) {
        node->FreeEvent(event);
        return 0;
    }
    body->SetRemoveAfterUse(false);
    lua_pushinteger(L, event->GetRef());
    return 1;
}

static int ContactResponse(lua_State *L)
{
    REF ref = luaL_checkinteger(L, 1);
    if (lua_isnoneornil(L, 2)) {
        DropMaterial(ref);
        lua_pushboolean(L, true);
        return 1;
    }
    float friction = static_cast<float>(ModCheckFinite(L, 2));
    float bounce = static_cast<float>(ModCheckFinite(L, 3));
    luaL_argcheck(L, friction >= 0 && friction <= 1, 2, "expected friction in [0,1]");
    luaL_argcheck(L, bounce >= 0 && bounce <= 1, 3, "expected restitution in [0,1]");
    if (!Body(ModRefToBaseGeom(ref))) {
        lua_pushboolean(L, false);
        return 1;
    }
    DropMaterial(ref);
    if (materialCount == int(SDL_arraysize(materials)))
        return luaL_error(L, "too many contact overrides");
    materials[materialCount++] = { ref, friction, bounce };
    lua_pushboolean(L, true);
    return 1;
}

// Use the last Verlet step (20 ms before the first tick). Translate particles by
// the same displacement so changing linear velocity preserves angular motion.
static int LuaRigidMotion(lua_State *L)
{
    auto body = Body(ModRefToBaseGeom(luaL_checkinteger(L, 1)));
    if (!body)
        return 0;
    auto &particles = body->*OBM_PRIVATE(BodyParticles);
    const float previous = particles.*OBM_PRIVATE(ParticleStep);
    const float step = previous > 0 ? previous : 0.02f;
    float velocity[3] = {}, mass = 0;
    for (int i = 1; i <= 4; ++i) {
        float x[3], v[3], old[3], m;
        particles.GetParticleValues(i, x, v, m, old);
        mass += m;
        for (int j = 0; j < 3; ++j)
            velocity[j] += (x[j] - old[j]) / (4 * step);
    }
    if (!lua_isnoneornil(L, 2)) {
        float delta[3];
        bool impulse = lua_toboolean(L, 5);
        if (impulse && !(mass > 0))
            return 0;
        for (int j = 0; j < 3; ++j) {
            float n = static_cast<float>(ModCheckFinite(L, j + 2));
            delta[j] = impulse ? n / mass : n - velocity[j];
        }
        SRigidBodyVelocity motion = {};
        motion.m_mMat[0] = motion.m_mMat[4] = motion.m_mMat[8] = 1;
        SDL_memcpy(motion.m_mOldMat, motion.m_mMat, sizeof(motion.m_mMat));
        float old[4][3];
        for (int i = 0; i < 4; i++)
            particles.GetParticleOldPos(i + 1, old[i]);
        body->SetVelocity(motion);
        for (int i = 0; i < 4; i++) {
            for (int j = 0; j < 3; ++j)
                old[i][j] -= delta[j] * step;
            particles.SetParticleOldPos(i + 1, old[i]);
        }
        for (int j = 0; j < 3; ++j)
            velocity[j] += delta[j];
    }
    for (float n : velocity)
        lua_pushnumber(L, n);
    lua_pushnumber(L, mass);
    return 4;
}

static int LuaSphereCast(lua_State *L)
{
    float a[3], b[3], delta[3], center[3], size[3], dims[3];
    float radius = static_cast<float>(ModCheckFinite(L, 7));
    luaL_argcheck(L, radius > 0, 7, "expected positive radius");
    float height = static_cast<float>(ModOptFinite(L, 8, radius));
    float depth = static_cast<float>(ModOptFinite(L, 9, radius));
    luaL_argcheck(L, height > 0 && depth > 0, 8, "expected positive extents");
    ModCheckPoint(L, 1, a);
    ModCheckPoint(L, 4, b);
    for (int j = 0; j < 3; ++j) {
        delta[j] = b[j] - a[j];
        center[j] = (a[j] + b[j]) * 0.5f;
        dims[j] = j == 0 ? radius : j == 1 ? height
                                           : depth;
        size[j] = SDL_fabsf(delta[j]) * 0.5f + dims[j] + 1;
    }
    auto collision = ZCollisionBase::s_pCollisionBase;
    if (!collision || !g_pEngineData || !g_pEngineData->m_pRoot)
        return 0;
    alignas(16) char data[65536];
    auto box = collision->LockCollisionBox(data, sizeof(data));
    if (!box)
        return 0;
    float identity[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
    box->SetBox(identity, center, size);
    box->GetStrips(0x20);
    ZSphereImpact hit = {};
    box->MovingSphereCollision(&hit, a, b, dims, delta);
    collision->UnlockCollisionBox(box);
    if (!hit.m_lNrActiveImpacts)
        return 0;
    const auto &contact = hit.m_ActiveImpacts[0];
    lua_createtable(L, 0, 7);
    lua_pushinteger(L, contact.m_pBaseGeom ? contact.m_pBaseGeom->GetRef() : 0);
    lua_setfield(L, -2, "ref");
    const char *names[] = { "x", "y", "z", "nx", "ny", "nz" };
    for (int j = 0; j < 6; ++j) {
        lua_pushnumber(L, j < 3 ? b[j] : contact.m_vNormal[j - 3]);
        lua_setfield(L, -2, names[j]);
    }
    return 1;
}

static ZGROUP *Parent(lua_State *L, int arg)
{
    if (!g_pEngineData || !g_pEngineData->m_pRoot)
        return nullptr;
    if (lua_isnoneornil(L, arg))
        return g_pEngineData->m_pRoot;
    auto base = ModRefToBaseGeom(luaL_checkinteger(L, arg));
    return base && IsGeomType<ZGROUP>(base) ? static_cast<ZGROUP *>(base->m_pExtraGeom) : nullptr;
}
static int LuaCreateNode(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    luaL_argcheck(L, *name && !SDL_strpbrk(name, "\\/"), 1, "expected node name");
    auto parent = Parent(L, 2);
    if (!parent)
        return 0;
    ZGEOM *node = nullptr;
    if (lua_isnoneornil(L, 3))
        node = parent->CreateGeom(name, ZGROUP::m_OldClassInfo.Type(), true);
    else {
        auto source = CheckGeomArg(L, 3);
        if (!source || !source->Parent())
            return 0;
        bool recursive = lua_toboolean(L, 4);
        // Attaching the copy below the source would make Duplicate visit its own output.
        if (recursive)
            for (auto p = parent; p; p = p->Parent())
                if (p == source)
                    return 0;
        node = source->Duplicate(parent, name, recursive);
    }
    if (!node)
        return 0;
    lua_pushinteger(L, node->GetRef());
    return 1;
}
static int LuaDestroyNode(lua_State *L)
{
    auto node = CheckGeomArg(L, 1);
    bool ok = node && node->Parent() && !(node->GetRef() & STATIC_GEOM_REF);
    if (ok)
        node->Delete();
    lua_pushboolean(L, ok);
    return 1;
}
static int LuaReparent(lua_State *L)
{
    auto node = CheckGeomArg(L, 1);
    auto parent = Parent(L, 2);
    bool ok = node && node->Parent() && parent;
    for (auto p = parent; ok && p; p = p->Parent())
        if (p == node)
            ok = false;
    if (ok && node->Parent() != parent) {
        float pos[3] = {};
        node->GetRootPoint(pos);
        parent->AttachGeom(node, true);
        MoveGeomWorldPos(node, pos);
    }
    lua_pushboolean(L, ok);
    return 1;
}
static int LuaComponents(lua_State *L)
{
    auto base = ModRefToBaseGeom(luaL_checkinteger(L, 1));
    if (!base)
        return 0;
    lua_createtable(L, 0, 5);
    if (auto body = Body(base)) {
        lua_pushinteger(L, body->*OBM_PRIVATE(ContactMaterial));
        lua_setfield(L, -2, "contact_material");
    }
    lua_pushboolean(L, Body(base) != nullptr);
    lua_setfield(L, -2, "rigid_body");
    lua_pushboolean(L, IsGeomType<ZGROUP>(base));
    lua_setfield(L, -2, "group");
    lua_pushboolean(L, IsGeomType<ZLNKOBJ>(base));
    lua_setfield(L, -2, "skeleton");
    auto node = base->m_pExtraGeom;
    lua_newtable(L);
    if (node && node->ChkEvents() && node->pExData) {
        auto &events = node->pExData->_Events;
        ZGeomEventListBuffers::ValueRun run;
        events.InitValueRun(run);
        REF ref = events.GetValueFromValueRun(run);
        int i = 0;
        while (!run.m_bFin) {
            auto e = ZEventBuffer::Instance().ConvEventRefToPtr(ref);
            if (e && e->EventName()) {
                lua_pushstring(L, e->EventName());
                lua_rawseti(L, -2, ++i);
            }
            events.NextValueRun(run);
            run.m_bRunRemove = false;
            ref = events.GetValueFromValueRun(run);
        }
    }
    lua_setfield(L, -2, "events");
    return 1;
}
static int LuaBoneLink(lua_State *L)
{
    auto child = ModRefToBaseGeom(luaL_checkinteger(L, 1));
    auto base = ModRefToBaseGeom(luaL_checkinteger(L, 2));
    int bone = static_cast<int>(luaL_checkinteger(L, 3));
    auto parent = base && IsGeomType<ZLNKOBJ>(base) ? static_cast<ZLNKOBJ *>(base->m_pExtraGeom) : nullptr;
    bool ok = child && child != base && parent && parent->GetBoneModifier() && bone > 0 && bone < 256 && parent->GetBoneNrFromId(bone) >= 0;
    if (ok && lua_isnoneornil(L, 4))
        parent->DetachBaseGeomFromBone(child, bone);
    else if (ok) {
        float m[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 }, p[3];
        for (int j = 0; j < 3; j++)
            p[j] = static_cast<float>(ModCheckFinite(L, 4 + j));
        ok = parent->AttachBaseGeomToBone(child, bone, m, p);
    }
    lua_pushboolean(L, ok);
    return 1;
}

static const luaL_Reg s_aDynamicsFunctions[] = OBM_REG_s_aDynamicsFunctions;
void ModLuaRegisterDynamics(lua_State *L)
{
    ModLuaAddNamespace(L, "world", s_aDynamicsFunctions);
}
