// People and 47 for Lua: turning them to a heading (obm.world.set_yaw), the
// animations of a person (obm.ai.play_anim, release, anims) and patrols that
// walk with the game's pathfinder (obm.ai.set_patrol with pathfind).

#include "engine/mods/_sdl/modluastate.h"
#include "engine/mods/_sdl/modluaswap.h"
#include "engine/animation/animation.h"
#include "engine/zstdlib/zanimtemplatenames.h"
#include "engine/ScriptInterfaces/moveset.h"
#include "engine/ScriptInterfaces/v3.h"

int Zactor__Movetoposq(REF Ref, v3 pos, float speed, eMoveSet moveSetID, int moveState);

enum {
    ACTORS_MAX_LOCKS = 64,
    // obm.ai.anims lists at most this many names.
    ACTORS_MAX_ANIM_NAMES = 4096,
    // Zactor__Movetoposq's move states (modluanav.cpp, obm.ai.go_to).
    ACTORS_WALK_STATE = 1,
    ACTORS_RUN_STATE = 2
};

// A pathfinding patrol is at a point within this many units of it, on the
// ground plane, and its path is asked for again this often while the actor
// has none (its own script took it elsewhere, or the route was blocked).
static const float PATROL_ARRIVE_DISTANCE = 60.0f;
static const float PATROL_RETRY_SECONDS = 2.0f;

static const float DEG_TO_RAD = 3.14159265f / 180.0f;

static ZHM3Actor *PersonOf(ZGEOM *pGeom)
{
    if (!pGeom || IsGeomType<ZHitman3>(pGeom) || !IsGeomType<ZHM3Actor>(pGeom))
        return 0;
    return static_cast<ZHM3Actor *>(pGeom);
}

// --- Facing ---

bool ModSetGeomYaw(ZGEOM *pGeom, float fDegrees)
{
    if (!pGeom || !pGeom->m_pBaseGeom || !ModIsFinite(fDegrees))
        return false;
    float m0[9];
    float p0[3];
    ZActor *pActor = 0;
    if (IsGeomType<ZHitman3>(pGeom)) {
        static_cast<ZHitman3 *>(pGeom)->GetRootTM(m0, p0);
    } else if (IsGeomType<ZActor>(pGeom) && pGeom->m_pBaseGeom->ParentGroup() && static_cast<ZActor *>(pGeom)->GetBoid()) {
        pActor = static_cast<ZActor *>(pGeom);
        pActor->GetActorRootTM(m0, p0);
    } else if (IsGeomType<ZActor>(pGeom)) {
        return false;
    } else {
        pGeom->GetRootTM(m0, p0);
    }
    // The ground direction the body faces now, as the pause map draws it
    // (the model's -Z): the turn is the difference to the heading asked for,
    // applied to the root matrix as Zactor__Turnactor turns a person.
    float vHere[3] = { 0.0f, 0.0f, 0.0f };
    float vAhead[3] = { 0.0f, 0.0f, -100.0f };
    pGeom->GetRootPoint(vHere);
    pGeom->GetRootPoint(vAhead);
    const float fX = vAhead[0] - vHere[0];
    const float fZ = vAhead[2] - vHere[2];
    if (fX * fX + fZ * fZ < 1e-6f)
        return false;
    const float fTurn = fDegrees * DEG_TO_RAD - SDL_atan2f(fX, fZ);
    const float fCos = SDL_cosf(fTurn);
    const float fSin = SDL_sinf(fTurn);
    const float mTurn[9] = { fCos, 0.0f, -fSin, 0.0f, 1.0f, 0.0f, fSin, 0.0f, fCos };
    float m1[9];
    for (int32 r = 0; r < 3; r++) {
        for (int32 c = 0; c < 3; c++)
            m1[r * 3 + c] = m0[r * 3] * mTurn[c] + m0[r * 3 + 1] * mTurn[3 + c] + m0[r * 3 + 2] * mTurn[6 + c];
    }
    if (pActor)
        pActor->MoveToMatPos(m1, p0);
    else if (IsGeomType<ZHitman3>(pGeom))
        static_cast<ZHitman3 *>(pGeom)->MoveToMatPos(m1, p0);
    else
        pGeom->SetRootTM(m1, p0);
    return true;
}

// Set world heading without discarding the object's existing tilt or scale.
static int LuaWorldSetYaw(lua_State *L)
{
    ZGEOM *pGeom = ModRefToGeom(luaL_checkinteger(L, 1));
    const float fDegrees = static_cast<float>(ModCheckFinite(L, 2));
    lua_pushboolean(L, ModSetGeomYaw(pGeom, fDegrees) ? 1 : 0);
    return 1;
}

// --- Animations ---

// The people obm.ai.play_anim's lock holds: their scripts do not update, and
// their position is locked (Zactor__Lockmovement).
// A seat or bed can be solid. During an authored interaction the feet
// follow the clip's root motion, not the top surface of the furniture.
struct ActorLock {
    char owner[64];
    REF actor;
    bool anchored, restoreGround;
};
static ActorLock s_locks[ACTORS_MAX_LOCKS];

bool ModLuaActorLocked(REF rActor, bool anchoredOnly)
{
    if (!rActor)
        return false;
    for (int32 i = 0; i < ACTORS_MAX_LOCKS; i++) {
        if (s_locks[i].actor == rActor)
            return !anchoredOnly || s_locks[i].anchored;
    }
    return false;
}

static bool LockActor(ZHM3Actor *pActor, bool anchor)
{
    const REF rActor = pActor->GetRef();
    int32 lFree = -1;
    for (int32 i = 0; i < ACTORS_MAX_LOCKS; i++) {
        if (s_locks[i].actor == rActor)
            return true;
        if (!s_locks[i].actor && lFree < 0)
            lFree = i;
    }
    if (lFree < 0)
        return false;
    auto &slot = s_locks[lFree];
    SDL_strlcpy(slot.owner, g_ModLua.szCurrentModId, sizeof(slot.owner));
    slot.actor = rActor;
    slot.anchored = anchor;
    slot.restoreGround = anchor && pActor->ZActor::flags.bits.m_bShootIntoGround;
    if (s_locks[lFree].restoreGround)
        pActor->SetShootIntoGround(false);
    pActor->ZActor::flags.bits.m_bPositionLock = true;
    if (pActor->m_Path.GetSize() > 0)
        pActor->CancelPathWhenPossible();
    return true;
}

static bool UnlockActor(REF rActor)
{
    bool bFound = false;
    bool restoreGround = false;
    for (int32 i = 0; i < ACTORS_MAX_LOCKS; i++) {
        if (s_locks[i].actor == rActor) {
            restoreGround = s_locks[i].restoreGround;
            s_locks[i] = {};
            bFound = true;
            break;
        }
    }
    ZHM3Actor *pActor = PersonOf(ModRefToGeom(rActor));
    if (bFound && pActor) {
        pActor->ZActor::flags.bits.m_bPositionLock = false;
        if (restoreGround && !pActor->IsDead())
            pActor->SetShootIntoGround(true);
    }
    return bFound;
}

// The animation of that name in the actor's collection ("/UpperBody/Yawn"), or
// a mod's ("animations/knock.anm"), which every human skeleton can play. 0 when
// there is none.
static Animation::Header *FindAnim(ZHM3Actor *pActor, const char *pszName)
{
    if (Animation::Header *pAnim = ModAnimationFind(pszName)) {
        Animation::Model *pModel = pActor->GetAnimationModel();
        return pModel && pModel->m_Valid && !pModel->m_State ? 0 : pAnim;
    }
    ZAnimVariationHandle Handle;
    Handle.iIndex = -1;
    if (pActor->GetAnimVariationHandle(Handle, pszName) <= 0 || Handle.iIndex < 0)
        return 0;
    return pActor->GetAnimHeaderFromVariation(Handle);
}

// The animation clock runs at 25 frames per second, independently of
// the rendering rate. Use the actual actor's clip for timed transitions.
static int LuaAiAnimInfo(lua_State *L)
{
    ZHM3Actor *actor = PersonOf(ModRefToGeom(luaL_checkinteger(L, 1)));
    const char *name = luaL_checkstring(L, 2);
    Animation::Header *clip = actor ? FindAnim(actor, name) : 0;
    if (!clip)
        return 0;
    lua_createtable(L, 0, 2);
    lua_pushnumber(L, clip->Length() * 0.04);
    lua_setfield(L, -2, "duration");
    lua_pushboolean(L, clip->IsUpperBody());
    lua_setfield(L, -2, "upper_body");
    return 1;
}

// play_anim(ref, name [, opts]): true, or false and why.
static int LuaAiPlayAnim(lua_State *L)
{
    ZHM3Actor *pActor = PersonOf(ModRefToGeom(luaL_checkinteger(L, 1)));
    const char *pszName = luaL_checkstring(L, 2);
    bool bUpperBody = false;
    bool bLoop = false;
    bool bMirror = false;
    bool bLock = false;
    bool anchor = false;
    float fSpeed = 1.0f;
    float fFrom = 0.0f;
    float fTo = -1.0f;
    if (!lua_isnoneornil(L, 3)) {
        luaL_checktype(L, 3, LUA_TTABLE);
        lua_getfield(L, 3, "upper_body");
        bUpperBody = lua_toboolean(L, -1) != 0;
        lua_getfield(L, 3, "loop");
        bLoop = lua_toboolean(L, -1) != 0;
        lua_getfield(L, 3, "mirror");
        bMirror = lua_toboolean(L, -1) != 0;
        lua_getfield(L, 3, "lock");
        bLock = lua_toboolean(L, -1) != 0;
        lua_getfield(L, 3, "anchor");
        anchor = lua_toboolean(L, -1) != 0;
        lua_pop(L, 5);
        ModReadFloatField(L, 3, "speed", &fSpeed);
        ModReadFloatField(L, 3, "from", &fFrom);
        ModReadFloatField(L, 3, "to", &fTo);
        luaL_argcheck(L, ModIsFinite(fSpeed) && ModIsFinite(fFrom) && ModIsFinite(fTo), 3, "speed, from and to must be finite");
    }
    if (!pActor || pActor->IsDead() || !pActor->GetAnimationModel()) {
        lua_pushboolean(L, 0);
        lua_pushstring(L, "not a living person");
        return 2;
    }
    Animation::Header *pAnim = FindAnim(pActor, pszName);
    if (!pAnim) {
        lua_pushboolean(L, 0);
        lua_pushfstring(L, "the person has no animation '%s' (obm.ai.anims lists them)", pszName);
        return 2;
    }
    const float fLast = static_cast<float>(pAnim->m_Frames - 1);
    if (fTo < 0.0f)
        fTo = fLast;
    if (fFrom < 0.0f || fFrom > fTo || fTo > fLast) {
        lua_pushboolean(L, 0);
        lua_pushfstring(L, "from and to must lie in 0..%d", static_cast<int>(fLast));
        return 2;
    }
    if (ModLuaActorLocked(pActor->GetRef(), true) || (anchor && ModLuaActorLocked(pActor->GetRef()))) {
        lua_pushboolean(L, 0);
        lua_pushstring(L, "actor is already using an animation");
        return 2;
    }
    const bool newLock = bLock && !ModLuaActorLocked(pActor->GetRef());
    if (newLock && !LockActor(pActor, anchor)) {
        lua_pushboolean(L, 0);
        lua_pushstring(L, "too many people are locked");
        return 2;
    }
    int32 sequence = 0;
    if (bUpperBody) {
        // As Zhm3Actor__Playscriptubanim and Playscriptubanimloop do.
        if (!pActor->SetScriptUBAnimToPlay(pAnim, fSpeed, bMirror)) {
            if (newLock)
                UnlockActor(pActor->GetRef());
            lua_pushboolean(L, 0);
            lua_pushstring(L, "not an upper-body animation");
            return 2;
        }
        pActor->ZActor::flags.bits.m_bScriptUBAnimLoop = bLoop;
    } else {
        uint32 lMode = ANIMCON_StopMatching;
        if (bLoop)
            lMode |= ANIMCON_Loop;
        if (bMirror)
            lMode |= ANIMCON_Mirror;
        sequence = pActor->PlayAnimSegment(pAnim, lMode, fFrom, fTo, fSpeed > 0.0f ? fSpeed : 1.0f);
        if (!sequence) {
            if (newLock)
                UnlockActor(pActor->GetRef());
            lua_pushboolean(L, 0);
            lua_pushstring(L, "the animation did not start");
            return 2;
        }
    }
    // Transfer an existing lock only after its replacement actually started.
    if (bLock && !newLock)
        for (auto &slot : s_locks)
            if (slot.actor == pActor->GetRef())
                SDL_strlcpy(slot.owner, g_ModLua.szCurrentModId, sizeof(slot.owner));
    lua_pushboolean(L, 1);
    if (!sequence)
        return 1;
    lua_pushnil(L);
    lua_pushinteger(L, sequence);
    return 3;
}

// A mixer applies only to its exact engine sequence. The animation updater
// runs outside Lua, so keep copies of validated scalar settings here.
namespace {
struct StateMix {
    int sequence;
    float weight;
    int mask;
    uint64 changed;
    float pose[64];
};
StateMix mixes[128];
int mixCount;
StateMix *FindMix(int sequence)
{
    for (int i = 0; i < mixCount; i++)
        if (mixes[i].sequence == sequence)
            return &mixes[i];
    return nullptr;
}
}
void ModLuaEndMix(int sequence)
{
    if (!sequence) {
        mixCount = 0;
        return;
    }
    if (auto mix = FindMix(sequence))
        *mix = mixes[--mixCount];
}
namespace Animation {
bool ModHasMix(int sequence) { return mixCount && FindMix(sequence); }
int ModBlendState(int sequence, ZHumanState *before, ZHumanState *state, int states)
{
    auto mix = FindMix(sequence);
    if (!mix)
        return states;
    int selected = states & mix->mask;
    for (int i = 0; i < eStates; ++i) {
        if (!((states >> i) & 1))
            continue;
        int first = ZHumanState::m_FloatStart[i];
        for (int j = first; j < first + ZHumanState::m_FloatCount[i] && j < 64; ++j)
            if (j >= 0 && (mix->changed & (uint64(1) << j)))
                state->m_Floats[j] = mix->pose[j];
        if (!(selected & (1 << i)) || mix->weight == 0) {
            int start = ZHumanState::m_QuatStart[i];
            if (ZHumanState::m_QuatCount[i] > 0)
                SDL_memcpy(state->m_Quats + start, before->m_Quats + start, sizeof(Q4) * ZHumanState::m_QuatCount[i]);
            if (ZHumanState::m_FloatCount[i] > 0)
                SDL_memcpy(state->m_Floats + first, before->m_Floats + first, sizeof(float) * ZHumanState::m_FloatCount[i]);
        }
    }
    if (mix->weight > 0 && mix->weight < 1)
        state->Blend(before, mix->weight, selected);
    return mix->weight > 0 ? selected : 0;
}
}

// Read the actual engine clip rather than estimating completion from wall time.
static int LuaAnimationClip(lua_State *L)
{
    auto actor = PersonOf(ModRefToGeom(luaL_checkinteger(L, 1)));
    const bool byId = lua_isinteger(L, 2);
    const auto id = byId ? lua_tointeger(L, 2) : 0;
    const char *name = byId ? nullptr : luaL_checkstring(L, 2);
    const bool set = !lua_isnoneornil(L, 3);
    const float seconds = static_cast<float>(ModOptFinite(L, 3, 0));
    luaL_argcheck(L, seconds >= 0 && seconds <= FLT_MAX / 25, 3, "invalid transition duration");
    auto model = actor ? actor->GetAnimationModel() : nullptr;
    if (model) {
        auto header = name ? FindAnim(actor, name) : nullptr;
        for (auto &clip : model->m_ActiveAnims) {
            if ((clip.mode & Animation::ePlayMode) && clip.header && (byId ? clip.sequenceId == id : clip.header == header)) {
                if (!lua_isnoneornil(L, 4)) {
                    StateMix next = {};
                    next.sequence = clip.sequenceId;
                    next.weight = static_cast<float>(ModCheckFinite(L, 4));
                    luaL_argcheck(L, next.weight >= 0 && next.weight <= 1, 4, "expected weight in [0,1]");
                    lua_Integer mask = luaL_optinteger(L, 5, 511);
                    luaL_argcheck(L, mask >= 0 && mask <= 511, 5, "invalid state mask");
                    next.mask = int(mask);
                    if (!lua_isnoneornil(L, 6)) {
                        luaL_checktype(L, 6, LUA_TTABLE);
                        lua_pushnil(L);
                        while (lua_next(L, 6)) {
                            auto k = luaL_checkinteger(L, -2);
                            luaL_argcheck(L, k >= 1 && k <= 64, 6, "pose channel out of bounds");
                            next.changed |= uint64(1) << (k - 1);
                            next.pose[k - 1] = static_cast<float>(ModCheckFinite(L, -1));
                            lua_pop(L, 1);
                        }
                    }
                    StateMix *slot = FindMix(next.sequence);
                    if (!slot && mixCount < int(SDL_arraysize(mixes)))
                        slot = &mixes[mixCount++];
                    if (!slot)
                        return luaL_error(L, "animation mixer full");
                    *slot = next;
                }
                if (set)
                    clip.blend = seconds * 25.0f;
                lua_pushnumber(L, clip.frame);
                lua_pushnumber(L, clip.blend / 25.0f);
                lua_pushinteger(L, clip.sequenceId);
                lua_pushinteger(L, clip.header->m_Frames - 1);
                return 4;
            }
        }
    }
    return 0;
}

// With a clip name, also stop that specific locked animation. Never
// stop unrelated full-body animations (especially an AI interruption).
static int LuaAiRelease(lua_State *L)
{
    const REF rActor = static_cast<REF>(luaL_checkinteger(L, 1));
    const char *name = luaL_optstring(L, 2, 0);
    // A replacement may need to drop only the shared movement lock while
    // preserving the newly started upper-body animation.
    if (!name && lua_toboolean(L, 4)) {
        lua_pushboolean(L, UnlockActor(rActor));
        return 1;
    }
    bool bReleased = ModLuaActorLocked(rActor);
    ZHM3Actor *pActor = PersonOf(ModRefToGeom(rActor));
    const auto sequence = luaL_optinteger(L, 3, 0);
    Animation::Header *clip = !sequence && name && pActor ? FindAnim(pActor, name) : 0;
    if (sequence) {
        auto model = pActor ? pActor->GetAnimationModel() : nullptr;
        bool found = false;
        if (model)
            for (auto &anim : model->m_ActiveAnims)
                if (anim.sequenceId == sequence && (anim.mode & Animation::ePlayMode)) {
                    clip = anim.header;
                    pActor->StopAnim(&anim);
                    found = true;
                    break;
                }
        if (found && clip && clip->IsUpperBody()) {
            pActor->ZActor::flags.bits.m_bScriptUBAnimLoop = false;
            pActor->StopScriptUBAnimPlay();
        }
        if (found && lua_toboolean(L, 4))
            UnlockActor(rActor);
        lua_pushboolean(L, found);
        return 1;
    }
    if (clip && clip->IsFullBody()) {
        Animation::Model *model = pActor->GetAnimationModel();
        if (model && model->m_Valid)
            for (Animation::ActiveAnimation &anim : model->m_ActiveAnims)
                if (anim.header == clip && (anim.mode & Animation::ePlayMode))
                    pActor->StopAnim(&anim);
    }
    if (pActor && (!name || (clip && clip->IsUpperBody())) && pActor->ZActor::flags.bits.m_bScriptUBAnimLoop) {
        pActor->ZActor::flags.bits.m_bScriptUBAnimLoop = false;
        pActor->StopScriptUBAnimPlay();
        bReleased = true;
    }
    UnlockActor(rActor);
    lua_pushboolean(L, bReleased ? 1 : 0);
    return 1;
}

OBM_PRIVATE_MEMBER(LinkAnimNames, ZLNKOBJ, ZAnimTemplatesNames, m_TemplateNames);
OBM_PRIVATE_MEMBER(AnimNamesBuffer, ZAnimTemplatesNames, const SAnimTemplateNames *, m_pBuffer);

// anims(ref [, filter]): the names of the animations the person can play,
// sorted, those containing filter (ignoring case) when given.
static int LuaAiObserve(lua_State *L)
{
    ZHM3Actor *pActor = PersonOf(ModRefToGeom(luaL_checkinteger(L, 1)));
    if (!pActor)
        return 0;
    lua_createtable(L, 0, 9);
    lua_pushinteger(L, pActor->GetVariantId());
    lua_setfield(L, -2, "variant");
    lua_pushinteger(L, pActor->m_pBaseGeom->GetPrimHandle());
    lua_setfield(L, -2, "mesh");
    lua_pushstring(L, ModOutfitName(pActor->m_rHitmanAs));
    lua_setfield(L, -2, "outfit");
    lua_pushboolean(L, pActor->flags.bits.m_bWearingClothes);
    lua_setfield(L, -2, "clothed");
    lua_pushboolean(L, pActor->IsSittingPosition());
    lua_setfield(L, -2, "sitting");
    ZItem *pLeft = pActor->GetLHandItem();
    ZItem *pRight = pActor->GetRHandItem();
    if (pLeft) {
        lua_pushinteger(L, pLeft->GetRef());
        lua_setfield(L, -2, "left_hand");
    }
    if (pRight) {
        lua_pushinteger(L, pRight->GetRef());
        lua_setfield(L, -2, "right_hand");
    }
    lua_newtable(L);
    Animation::Model *pModel = pActor->GetAnimationModel();
    if (pModel && pModel->m_Valid) {
        int32 i = 1;
        for (const Animation::ActiveAnimation &Anim : pModel->m_ActiveAnims) {
            if (!(Anim.mode & Animation::ePlayMode) || !Anim.header || !Anim.header->m_Name)
                continue;
            lua_pushstring(L, Anim.header->m_Name);
            lua_rawseti(L, -2, i++);
        }
    }
    lua_setfield(L, -2, "animations");
    return 1;
}

struct SAnimNames {
    lua_State *L;
    const char *pszFilter;
};

static void AddAnimName(void *pUser, const char *pszName)
{
    const SAnimNames &Names = *static_cast<SAnimNames *>(pUser);
    if (Names.pszFilter[0] && !SDL_strcasestr(pszName, Names.pszFilter))
        return;
    lua_pushstring(Names.L, pszName);
    lua_rawseti(Names.L, -2, static_cast<lua_Integer>(lua_rawlen(Names.L, -2)) + 1);
}

static int LuaAiAnims(lua_State *L)
{
    ZHM3Actor *pActor = PersonOf(ModRefToGeom(luaL_checkinteger(L, 1)));
    const char *pszFilter = luaL_optstring(L, 2, "");
    if (!pActor) {
        lua_pushnil(L);
        return 1;
    }
    lua_newtable(L);
    SAnimNames ModNames = { L, pszFilter };
    ModAnimationsVisit(AddAnimName, &ModNames);
    const ZAnimTemplatesNames &Names = pActor->*OBM_PRIVATE(LinkAnimNames);
    const SAnimTemplateNames *pBuffer = Names.*OBM_PRIVATE(AnimNamesBuffer);
    if (!pBuffer || pBuffer->iCount <= 0)
        return 1;
    const char *pNames = reinterpret_cast<const char *>(pBuffer) + sizeof(SAnimTemplateNames) + pBuffer->iCount * sizeof(SAnimTemplateNameEntry);
    int32 lIndex = static_cast<int32>(lua_rawlen(L, -1)) + 1;
    const int32 lEnd = lIndex + ACTORS_MAX_ANIM_NAMES;
    for (int32 i = 0; i < pBuffer->iCount && lIndex < lEnd; i++) {
        const char *pszName = pNames + pBuffer->aEntries[i].iNameOffset;
        if (pszFilter[0] && !SDL_strcasestr(pszName, pszFilter))
            continue;
        ZAnimVariationHandle Handle;
        Handle.iIndex = pBuffer->aEntries[i].iTemplateId;
        if (!pActor->GetAnimHeaderFromVariation(Handle))
            continue;
        lua_pushstring(L, pszName);
        lua_rawseti(L, -2, lIndex++);
    }
    return 1;
}

// --- Patrols with the pathfinder ---

struct SPathPatrol {
    REF rActor;
    float avPoints[MOD_LUA_MAX_PATROL_PTS][3];
    float afWait[MOD_LUA_MAX_PATROL_PTS];
    int32 lPointCount;
    int32 lCurrent;
    float fWaitTimer;
    // Seconds until the path to the current point is asked for again.
    float fRetryTimer;
    bool bRun;
};

static SPathPatrol s_aPathPatrols[MOD_LUA_MAX_PATROLS];

bool ModLuaSetPathPatrol(REF rActor, const float (*avPoints)[3], const float *afWait, int32 lCount, bool bRun)
{
    if (!rActor || lCount < 2)
        return false;
    int32 lSlot = -1;
    for (int32 i = 0; i < MOD_LUA_MAX_PATROLS; i++) {
        if (s_aPathPatrols[i].rActor == rActor) {
            lSlot = i;
            break;
        }
        if (!s_aPathPatrols[i].rActor && lSlot < 0)
            lSlot = i;
    }
    if (lSlot < 0)
        return false;
    SPathPatrol &P = s_aPathPatrols[lSlot];
    SDL_zero(P);
    P.rActor = rActor;
    P.lPointCount = SDL_min(lCount, static_cast<int32>(MOD_LUA_MAX_PATROL_PTS));
    for (int32 i = 0; i < P.lPointCount; i++) {
        P.avPoints[i][0] = avPoints[i][0];
        P.avPoints[i][1] = avPoints[i][1];
        P.avPoints[i][2] = avPoints[i][2];
        P.afWait[i] = afWait[i];
    }
    P.bRun = bRun;
    return true;
}

void ModLuaClearPathPatrol(REF rActor)
{
    for (int32 i = 0; i < MOD_LUA_MAX_PATROLS; i++) {
        if (s_aPathPatrols[i].rActor == rActor)
            SDL_zero(s_aPathPatrols[i]);
    }
}

static void UpdatePathPatrol(SPathPatrol &P, float fDt)
{
    ZHM3Actor *pActor = PersonOf(ModRefToGeom(P.rActor));
    if (!pActor || pActor->IsDead()) {
        SDL_zero(P);
        return;
    }
    // Asleep, unconscious or in a cut sequence: the patrol waits.
    if (pActor->GetActorState() != ZActor::ACTORSTATE_AWAKE || !pActor->GetBoid() || ModLuaActorLocked(P.rActor) ||
        !g_pEngineData->m_pPathfinder4Data)
        return;
    if (P.fWaitTimer > 0.0f) {
        P.fWaitTimer -= fDt;
        if (P.fWaitTimer > 0.0f)
            return;
        P.lCurrent = (P.lCurrent + 1) % P.lPointCount;
        P.fRetryTimer = 0.0f;
    }
    const float *pTarget = P.avPoints[P.lCurrent];
    float vHere[3] = { 0.0f, 0.0f, 0.0f };
    pActor->GetRootPoint(vHere);
    const float fDx = pTarget[0] - vHere[0];
    const float fDz = pTarget[2] - vHere[2];
    if (fDx * fDx + fDz * fDz < PATROL_ARRIVE_DISTANCE * PATROL_ARRIVE_DISTANCE) {
        if (pActor->m_Path.GetSize() > 0)
            pActor->CancelPathWhenPossible();
        // A wait of 0 still moves on next frame.
        P.fWaitTimer = SDL_max(P.afWait[P.lCurrent], 0.001f);
        return;
    }
    if (pActor->m_Path.GetSize() > 0) {
        // Walking: to the point, or somewhere the actor's own script sent it.
        P.fRetryTimer = SDL_max(P.fRetryTimer, 0.0f);
        return;
    }
    P.fRetryTimer -= fDt;
    if (P.fRetryTimer > 0.0f)
        return;
    P.fRetryTimer = PATROL_RETRY_SECONDS;
    // The call obm.ai.go_to makes, with the actor's own move set.
    const int32 lMoveSet = pActor->m_Locomotion.m_MoveSetNr;
    const eMoveSet eSet = lMoveSet >= 0 && lMoveSet < eMoveSet_eMoveSetEnd ? static_cast<eMoveSet>(lMoveSet) : eMoveSet_NORMAL;
    v3 Pos = { pTarget[0], pTarget[1], pTarget[2] };
    Zactor__Movetoposq(pActor->GetRef(), Pos, 1.0f, eSet, P.bRun ? ACTORS_RUN_STATE : ACTORS_WALK_STATE);
}

void ModLuaActorsFrame(float fDt)
{
    for (int32 i = 0; i < MOD_LUA_MAX_PATROLS; i++) {
        if (s_aPathPatrols[i].rActor)
            UpdatePathPatrol(s_aPathPatrols[i], fDt);
    }
    // A locked person who died is let go.
    for (int32 i = 0; i < ACTORS_MAX_LOCKS; i++) {
        const REF actor = s_locks[i].actor;
        ZHM3Actor *pActor = actor ? PersonOf(ModRefToGeom(actor)) : 0;
        if (actor && (!pActor || pActor->IsDead()))
            UnlockActor(actor);
    }
}

void ModLuaActorsReset()
{
    // The people go with the scene; on a reload of the mods in a scene they
    // are let go.
    const bool bLoaded = g_pEngineData && g_pEngineData->m_pScene && g_pEngineData->m_pScene->m_Loaded;
    for (int32 i = 0; i < ACTORS_MAX_LOCKS && bLoaded; i++) {
        if (s_locks[i].actor)
            UnlockActor(s_locks[i].actor);
    }
    SDL_zeroa(s_locks);
    SDL_zeroa(s_aPathPatrols);
}

static const luaL_Reg s_aObmWorldActorFunctions[] = OBM_REG_s_aObmWorldActorFunctions;

static const luaL_Reg s_aObmAiActorFunctions[] = OBM_REG_s_aObmAiActorFunctions;

void ModLuaRegisterActors(lua_State *L)
{
    ModLuaAddNamespace(L, "world", s_aObmWorldActorFunctions);
    ModLuaAddNamespace(L, "ai", s_aObmAiActorFunctions);
}

void ModLuaReleaseLocks(const char *id, bool swap)
{
    for (auto &slot : s_locks) {
        if (!slot.actor)
            continue;
        if (swap)
            SwapLuaOwner(slot.owner, sizeof(slot.owner), id);
        else if (!SDL_strcmp(slot.owner, id))
            UnlockActor(slot.actor);
    }
}
