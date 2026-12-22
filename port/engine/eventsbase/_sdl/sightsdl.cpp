#include "engine/eventsbase/_sdl/sightsdl.h"
#include "engine/eventsbase/checkvisible.h"
#include "hitman3/hitman3/hm3gamedata.h"

// A friend of ZCheckVisible (port/patches/game/engine-eventsbase.patch).
struct PortSight {
    static bool Read(ZCheckVisible &Check, uint32 lIndex, SSight &Sight)
    {
        if (lIndex >= Check.m_iNumSeers)
            return false;
        ZCheckVisible::SSeer &Seer = Check.m_Seers[lIndex];
        Sight.pSeer = Seer.pSeer;
        Check.GetSeerPosDir(Sight.vPos, Sight.vDir, Seer.pSeer, Seer.vOffset, (Seer.lFlag & SEERFLAG_CtrlLnkObj) != 0);
        Sight.fRange = Seer.fVisionRange * Check.m_fVisionDistMultiplier;
        Sight.fCone = Seer.fVisionCone;
        Sight.bBlind = Seer.bDisabled;
        ZHM3GameData *pGame = GetHM3GameData();
        ZGEOM *pHitman = pGame ? ZGEOM::RefToPtr(pGame->m_rHitman) : 0;
        const SeeableID id = pHitman ? Check.FindSeeableID(pHitman) : ZCheckVisible::NOID;
        Sight.bSees47 = id < ZCheckVisible::MAX_SEEABLES && Seer.Objects[id].GetVisible();
        return true;
    }
};

bool SightOfSeer(uint32 lIndex, SSight &Sight)
{
    return ZCheckVisible::m_pCheckVisible && PortSight::Read(*ZCheckVisible::m_pCheckVisible, lIndex, Sight);
}
