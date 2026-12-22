#include "engine/debug/_sdl/debugserversdl.h"
#include "engine/mods/_sdl/modlualibrary.h"
#include "engine/mods/_sdl/modluastate.h"
#include "engine/mods/_sdl/modworld.h"
#include "engine/system/_sdl/sysinputsdl.h"
#include "engine/mods/_sdl/modluainstinct.h"
#include "engine/system/_sdl/portstring.h"

struct SActionInReach {
    int32 lAction;
    float fDistance;
    float vPos[3];
};

static bool ActionBefore(const SActionInReach &A, const SActionInReach &B)
{
    const int32 lA = g_ModLua.aActions[A.lAction].lPriority, lB = g_ModLua.aActions[B.lAction].lPriority;
    return lA != lB ? lA > lB : A.fDistance < B.fDistance;
}

// Keeps the best actions for the game's menu, the best first. The menu runs all
// entries of one name together, so of two alike it gets the better one.
static void AddActionInReach(SActionInReach *paReach, int *plReach, const SActionInReach &New)
{
    int lAt = 0, lCount = *plReach;
    while (lAt < lCount && !ActionBefore(New, paReach[lAt])) {
        if (!SDL_strcasecmp(g_ModLua.aActions[paReach[lAt].lAction].szLabel, g_ModLua.aActions[New.lAction].szLabel))
            return;
        lAt++;
    }
    for (int i = lAt; i < lCount; i++) {
        if (!SDL_strcasecmp(g_ModLua.aActions[paReach[i].lAction].szLabel, g_ModLua.aActions[New.lAction].szLabel)) {
            SDL_memmove(paReach + i, paReach + i + 1, sizeof(*paReach) * (lCount - i - 1));
            lCount--;
            break;
        }
    }
    if (lAt >= MOD_WORLD_OFFERS)
        return;
    lCount = SDL_min(lCount, MOD_WORLD_OFFERS - 1);
    SDL_memmove(paReach + lAt + 1, paReach + lAt, sizeof(*paReach) * (lCount - lAt));
    paReach[lAt] = New;
    *plReach = lCount + 1;
}

static void RunAction(SModContextAction &A, const char *pszWhat)
{
    if (!PushCallback(g_ModLua.L, A.Callback))
        return;
    // The callback may unregister the action, so it gets a copy of the id.
    char szId[sizeof(A.szId)];
    SDL_strlcpy(szId, A.szId, sizeof(szId));
    lua_pushstring(g_ModLua.L, szId);
    CallCallback(g_ModLua.L, &A.Callback, 1, 0, pszWhat);
}

void ModLuaStepSystems(float fDt, ZHitman3 *pHitman)
{
    g_ModLua.lNearestAction = -1;
    SActionInReach aReach[MOD_WORLD_OFFERS];
    int lReach = 0;
    if (pHitman && !pHitman->IsDead()) {
        float vP[3] = { 0, 0, 0 };
        pHitman->GetRootPoint(vP);
        if (ModPropsResolveCollision(vP, 38.0f))
            MoveGeomWorldPos(pHitman, vP);

        for (int32 i = 0; i < g_ModLua.lModCount; ++i) {
            auto &mod = g_ModLua.aMods[i];
            if (!mod.bRecordingGhost || !mod.pRecFrames)
                continue;
            mod.fRecTimer += fDt;
            mod.fRecAccum += fDt;
            if (mod.fRecAccum >= 0.1f && mod.lRecCount < MOD_LUA_MAX_GHOST_FRAMES) {
                mod.fRecAccum = 0.0f;
                SGhostFrame &F = mod.pRecFrames[mod.lRecCount++];
                F.fTime = mod.fRecTimer;
                F.x = vP[0];
                F.y = vP[1];
                F.z = vP[2];
            }
        }

        // The actions in reach: those of the game's menu together, and of the
        // others, which have their own prompt, the best one.
        const bool bCanAct = HudGameHudShown();
        float fBestDist = 1e9f;
        M33 mHitman;
        V3 vHitman;
        pHitman->GetRootTM(mHitman, vHitman);
        for (int32 i = 0; i < MOD_LUA_MAX_ACTIONS; i++) {
            SModContextAction &A = g_ModLua.aActions[i];
            if (!A.bActive || !A.bEnabled || !bCanAct)
                continue;
            float ax = A.vPos[0], ay = A.vPos[1], az = A.vPos[2];
            if (A.rGeom) {
                ZGEOM *pG = ModRefToGeom(A.rGeom);
                if (!pG)
                    continue;
                float vg[3] = { 0, 0, 0 };
                pG->GetRootPoint(vg);
                ax = vg[0];
                ay = vg[1];
                az = vg[2];
            }
            float dx = vP[0] - ax, dy = vP[1] - ay, dz = vP[2] - az;
            float d = SDL_sqrtf(dx * dx + dy * dy + dz * dz);
            if (d > A.fRadius)
                continue;
            // What 47 stands on he is not turned away from.
            const float fFlat = SDL_sqrtf(dx * dx + dz * dz);
            if (A.fFacing > -1.0f && fFlat > 30.0f && (dx * mHitman[0] + dz * mHitman[2]) / fFlat < A.fFacing)
                continue;
            if (A.lBinding == MOD_ACTION_MENU) {
                AddActionInReach(aReach, &lReach, { i, d, { ax, ay, az } });
                continue;
            }
            const int32 lBest = g_ModLua.lNearestAction;
            if (lBest < 0 || A.lPriority > g_ModLua.aActions[lBest].lPriority || (A.lPriority == g_ModLua.aActions[lBest].lPriority && d < fBestDist)) {
                fBestDist = d;
                g_ModLua.lNearestAction = i;
            }
        }
        SModWorldOffer aOffers[MOD_WORLD_OFFERS];
        for (int i = 0; i < lReach; i++) {
            const SModContextAction &A = g_ModLua.aActions[aReach[i].lAction];
            aOffers[i].slot = aReach[i].lAction;
            aOffers[i].label = A.szLabel;
            SDL_memcpy(aOffers[i].position, aReach[i].vPos, sizeof(aOffers[i].position));
        }
        ModWorldOfferActions(aOffers, lReach);
        // The one chosen from the menu since the last frame.
        for (SModContextAction &A : g_ModLua.aActions) {
            if (A.bActive && A.bEnabled && A.bFired && A.lBinding == MOD_ACTION_MENU) {
                RunAction(A, "native action");
                break;
            }
        }
        if (g_ModLua.lNearestAction >= 0) {
            SModContextAction &A = g_ModLua.aActions[g_ModLua.lNearestAction];
            const bool bDown = A.lBinding >= 0 ? g_ModLua.aabBindingDown[A.lMod][A.lBinding] : g_ModLua.abPrevKeys[A.Key];
            const bool bPressed = A.lBinding >= 0 ? g_ModLua.aabBindingPressed[A.lMod][A.lBinding] : g_ModLua.abJustPressed[A.Key];
            if (!bDown) {
                A.fHeld = 0;
                A.bFired = false;
            } else if (bPressed || A.fHeld > 0) {
                A.fHeld += fDt;
            }
            if (!A.bFired && (A.fHold > 0 ? A.fHeld >= A.fHold : bPressed)) {
                A.bFired = true;
                RunAction(A, "action");
            }
        }
    } else {
        ModWorldOfferActions(0, 0);
    }

    for (int32 i = 0; i < MOD_LUA_MAX_ACTIONS; i++) {
        if (i != g_ModLua.lNearestAction) {
            g_ModLua.aActions[i].fHeld = 0;
            g_ModLua.aActions[i].bFired = false;
        }
    }

    // Update Ghost playbacks.
    for (int32 i = 0; i < MOD_LUA_MAX_GHOSTS; i++) {
        SModGhost &G = g_ModLua.aGhosts[i];
        if (!G.bActive || !G.bPlayback || !G.pFrames || G.lFrameCount < 2)
            continue;
        G.fPlayTime += fDt;
        float fEnd = G.pFrames[G.lFrameCount - 1].fTime;
        if (fEnd > 0.0f && G.fPlayTime > fEnd)
            G.fPlayTime = G.bLoop ? SDL_fmodf(G.fPlayTime, fEnd) : fEnd;
        int32 k = 0;
        while (k + 1 < G.lFrameCount && G.pFrames[k + 1].fTime < G.fPlayTime)
            k++;
        if (k + 1 < G.lFrameCount) {
            float dtSeg = G.pFrames[k + 1].fTime - G.pFrames[k].fTime;
            float u = dtSeg > 0.0001f ? SDL_clamp((G.fPlayTime - G.pFrames[k].fTime) / dtSeg, 0.0f, 1.0f) : 0.0f;
            G.vPos[0] = G.pFrames[k].x + (G.pFrames[k + 1].x - G.pFrames[k].x) * u;
            G.vPos[1] = G.pFrames[k].y + (G.pFrames[k + 1].y - G.pFrames[k].y) * u;
            G.vPos[2] = G.pFrames[k].z + (G.pFrames[k + 1].z - G.pFrames[k].z) * u;
        }
    }
    // Draw an avatar for every active ghost (replays and co-op players).
    for (int32 i = 0; i < MOD_LUA_MAX_GHOSTS; i++) {
        SModGhost &G = g_ModLua.aGhosts[i];
        if (!G.bActive)
            continue;
        float mdx = G.vPos[0] - G.vPrevPos[0];
        float mdz = G.vPos[2] - G.vPrevPos[2];
        float mdist = SDL_sqrtf(mdx * mdx + mdz * mdz);
        if (mdist > 0.5f && mdist < 400.0f) {
            G.fYaw = SDL_atan2f(mdx, mdz);
            G.fStride += mdist * 0.06f;
        }
        G.vPrevPos[0] = G.vPos[0];
        G.vPrevPos[1] = G.vPos[1];
        G.vPrevPos[2] = G.vPos[2];
        ModDraw3DAvatar(G.vPos[0], G.vPos[1], G.vPos[2], G.fYaw, G.fStride, 0x1a1c22, G.lRgb, G.bHoldingGun);
    }

    // Update 3D physics projectiles.
    for (int32 i = 0; i < MOD_LUA_MAX_PROJECTILES; i++) {
        SModProjectile &P = g_ModLua.aProjectiles[i];
        if (!P.bActive)
            continue;
        char szProp[32];
        ModProjectilePropId(i, szProp, sizeof(szProp));
        P.fLife -= fDt;
        if (P.fLife <= 0.0f) {
            if (P.lOnHitRef != LUA_NOREF)
                luaL_unref(g_ModLua.L, LUA_REGISTRYINDEX, P.lOnHitRef);
            if (P.szGlb[0])
                ModPropsRemove(szProp);
            SDL_zero(P);
            P.lOnHitRef = LUA_NOREF;
            continue;
        }
        P.vVel[1] += P.fGravity * fDt;
        float vNext[3] = {
            P.vPos[0] + P.vVel[0] * fDt,
            P.vPos[1] + P.vVel[1] * fDt,
            P.vPos[2] + P.vVel[2] * fDt
        };
        float vHit[3], vNorm[3], fHitDist = 0.0f;
        REF rHit = 0;
        char szHitName[128] = "";
        bool bHitActor = false;
        if (PerformWorldRaycast(P.vPos, vNext, vHit, vNorm, &fHitDist, &rHit, szHitName, sizeof(szHitName), &bHitActor)) {
            P.vPos[0] = vHit[0] + vNorm[0] * 4.0f;
            P.vPos[1] = vHit[1] + vNorm[1] * 4.0f;
            P.vPos[2] = vHit[2] + vNorm[2] * 4.0f;
            if (P.lOnHitRef != LUA_NOREF) {
                char szModId[sizeof(P.szModId)];
                SDL_strlcpy(szModId, P.szModId, sizeof(szModId));
                lua_rawgeti(g_ModLua.L, LUA_REGISTRYINDEX, P.lOnHitRef);
                lua_createtable(g_ModLua.L, 0, 7);
                lua_pushstring(g_ModLua.L, P.szId);
                lua_setfield(g_ModLua.L, -2, "id");
                lua_pushnumber(g_ModLua.L, vHit[0]);
                lua_setfield(g_ModLua.L, -2, "x");
                lua_pushnumber(g_ModLua.L, vHit[1]);
                lua_setfield(g_ModLua.L, -2, "y");
                lua_pushnumber(g_ModLua.L, vHit[2]);
                lua_setfield(g_ModLua.L, -2, "z");
                lua_pushinteger(g_ModLua.L, static_cast<lua_Integer>(rHit));
                lua_setfield(g_ModLua.L, -2, "ref");
                lua_pushstring(g_ModLua.L, szHitName);
                lua_setfield(g_ModLua.L, -2, "name");
                lua_pushboolean(g_ModLua.L, bHitActor ? 1 : 0);
                lua_setfield(g_ModLua.L, -2, "is_actor");
                const uint32 lSerial = P.lSerial;
                CallScoped(g_ModLua.L, 1, 0, szModId, "projectile.on_hit", P.bLevel);
                // The handler may have cleared the projectiles, and may have
                // spawned a new one into this slot.
                if (!P.bActive || P.lSerial != lSerial)
                    continue;
            }
            if (P.fBounce > 0.02f && !bHitActor) {
                float dot = P.vVel[0] * vNorm[0] + P.vVel[1] * vNorm[1] + P.vVel[2] * vNorm[2];
                P.vVel[0] = (P.vVel[0] - 2.0f * dot * vNorm[0]) * P.fBounce;
                P.vVel[1] = (P.vVel[1] - 2.0f * dot * vNorm[1]) * P.fBounce;
                P.vVel[2] = (P.vVel[2] - 2.0f * dot * vNorm[2]) * P.fBounce;
            } else {
                if (P.lOnHitRef != LUA_NOREF)
                    luaL_unref(g_ModLua.L, LUA_REGISTRYINDEX, P.lOnHitRef);
                if (P.szGlb[0])
                    ModPropsRemove(szProp);
                SDL_zero(P);
                P.lOnHitRef = LUA_NOREF;
                continue;
            }
        } else {
            SDL_memcpy(P.vPos, vNext, 12);
        }
        if (P.szGlb[0])
            ModPropsSpawn(szProp, P.szGlb, P.vPos[0], P.vPos[1], P.vPos[2], 0, g_ModLua.fSceneElapsed * 240.0f, 0, 0.35f, false);
        else
            ModDraw3DSphere(P.vPos[0], P.vPos[1], P.vPos[2], P.fRadius, P.lRgb, 0.92f, false);
    }

    // Enforcers build suspicion while 47 is in their sight cone; allies follow him.
    if (pHitman && !pHitman->IsDead()) {
        float vHp[3] = { 0, 0, 0 };
        pHitman->GetRootPoint(vHp);
        for (int32 i = 0; i < MOD_LUA_MAX_AI_TAGS; i++) {
            SModAiTag &T = g_ModLua.aAiTags[i];
            if (!T.bActive)
                continue;
            ZGEOM *pG = ModRefToGeom(T.rActor);
            if (!pG || !IsGeomType<ZHM3Actor>(pG)) {
                T.bActive = false;
                continue;
            }
            ZHM3Actor *pA = static_cast<ZHM3Actor *>(pG);
            if (pA->IsDead()) {
                T.bActive = false;
                continue;
            }
            float vAp[3] = { 0, 0, 0 };
            pA->GetRootPoint(vAp);
            float dx = vHp[0] - vAp[0], dy = vHp[1] - vAp[1], dz = vHp[2] - vAp[2];
            float dist = SDL_sqrtf(dx * dx + dz * dz);
            if (T.bAlly && dist > 165.0f && dist < 2400.0f) {
                float step = SDL_min(dist - 140.0f, 195.0f * fDt);
                vAp[0] += (dx / dist) * step;
                vAp[1] += dy * SDL_min(1.0f, fDt * 4.0f);
                vAp[2] += (dz / dist) * step;
                MoveGeomWorldPos(pA, vAp);
            } else if (T.bEnforcer) {
                float m[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
                pA->GetRootMat(m);
                bool bSeeing = false;
                if (dist > 10.0f && dist < 850.0f) {
                    float dot = (dx * m[6] + dz * m[8]) / dist;
                    if (dot > 0.55f)
                        bSeeing = true;
                }
                T.fSuspicion = SDL_clamp(T.fSuspicion + (bSeeing ? 0.42f : -0.25f) * fDt, 0.0f, 1.0f);
            }
        }
    }

    // Draw subtle 3D glowing globes/beams for active dynamic point/spot lights.
    for (int32 i = 0; i < MOD_LUA_MAX_DYN_LIGHTS; i++) {
        const SModDynamicLight &L = g_ModLua.aDynLights[i];
        if (!L.bActive || L.bSurface)
            continue;
        uint32 rgb = (static_cast<uint32>(SDL_clamp(L.vColor[0], 0.0f, 1.0f) * 255.0f) << 16) |
            (static_cast<uint32>(SDL_clamp(L.vColor[1], 0.0f, 1.0f) * 255.0f) << 8) |
            static_cast<uint32>(SDL_clamp(L.vColor[2], 0.0f, 1.0f) * 255.0f);
        if (L.bSpot)
            ModDraw3DCone(L.vPos[0], L.vPos[1], L.vPos[2], L.vDir[0], L.vDir[1], L.vDir[2], L.fRadius * 0.45f, 24.0f, rgb, 0.22f, false);
        else
            ModDraw3DSphere(L.vPos[0], L.vPos[1], L.vPos[2], 12.0f, rgb, 0.75f, false);
    }

    // Update custom AI patrols.
    for (int32 i = 0; i < MOD_LUA_MAX_PATROLS; i++) {
        SModPatrol &P = g_ModLua.aPatrols[i];
        if (!P.bActive || P.lPointCount < 2)
            continue;
        ZGEOM *pG = ModRefToGeom(P.rActor);
        if (!pG || !IsGeomType<ZHM3Actor>(pG)) {
            P.bActive = false;
            continue;
        }
        ZHM3Actor *pActor = static_cast<ZHM3Actor *>(pG);
        if (pActor->IsDead()) {
            P.bActive = false;
            continue;
        }
        if (P.fWaitTimer > 0.0f) {
            P.fWaitTimer -= fDt;
            continue;
        }
        float vCur[3] = { 0, 0, 0 };
        pActor->GetRootPoint(vCur);
        const float *pDst = P.avPoints[P.lCurrent];
        float dx = pDst[0] - vCur[0], dy = pDst[1] - vCur[1], dz = pDst[2] - vCur[2];
        float d = SDL_sqrtf(dx * dx + dz * dz);
        if (d < 25.0f) {
            P.fWaitTimer = P.afWait[P.lCurrent];
            P.lCurrent = (P.lCurrent + 1) % P.lPointCount;
        } else {
            float step = SDL_min(d, P.fSpeed * fDt);
            vCur[0] += (dx / d) * step;
            vCur[1] += dy * SDL_min(1.0f, fDt * 4.0f);
            vCur[2] += (dz / d) * step;
            MoveGeomWorldPos(pActor, vCur);
        }
    }
}
