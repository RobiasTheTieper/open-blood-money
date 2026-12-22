// Why people react to 47. The scene scripts act on perception messages: what
// was seen or heard, how serious the person takes it and, for most sightings,
// the game's own reason. The last one of every person is kept for obm.ai.noticed
// and obm.dev.view, and a new one fires the noticed event.

#include "engine/mods/_sdl/modluavalues.h"
#include "engine/mods/_sdl/modhooks.h"
#include "external/j/jamout_hitman3/scriptc/headers/messages/perception.h"

namespace {
enum { MAX_NOTICES = 128 };
// The same thing reported again within this time is not news.
const float REPEAT_SECONDS = 3.0f;

SModNotice s_aNotices[MAX_NOTICES];

struct SReason {
    int32 lValue;
    const char *pszName;
};

const SReason s_aInfo[] = { { ePerceptionInfo_BODYNUDE, "stripped_body" }, { ePerceptionInfo_HITMANNEARBODY, "near_body" },
    { ePerceptionInfo_PICKLOCK, "picking_lock" }, { ePerceptionInfo_SNEAK, "sneaking" },
    { ePerceptionInfo_TRESPASS, "trespassing" }, { ePerceptionInfo_RUNNING, "running" },
    { ePerceptionInfo_ATTACKING, "attacking" }, { ePerceptionInfo_CHANGINGCLOTHES, "changing_clothes" },
    { ePerceptionInfo_DRAGGINGMALEBODY, "dragging_body" }, { ePerceptionInfo_DRAGGINGFEMALEBODY, "dragging_body" },
    { ePerceptionInfo_HASGUN, "holding_gun" }, { ePerceptionInfo_HASNONGUN, "holding_weapon" },
    { ePerceptionInfo_CLIMBLADDERWALLWINDOW, "climbing" }, { ePerceptionInfo_HELPREQUEST, "call_for_help" },
    { ePerceptionInfo_HIDDINGINCLOSET, "hiding" }, { ePerceptionInfo_BODYLYINGAROUND, "body" },
    { ePerceptionInfo_SUITCASELYINGAROUND, "item_left" }, { ePerceptionInfo_HMLOKINGTHROUGHKEYHOLE, "keyhole" },
    { ePerceptionInfo_NOTORIETY, "notoriety" }, { ePerceptionInfo_FIREARM, "gun_left" },
    { ePerceptionInfo_INTRUDING, "frisk_box" }, { ePerceptionInfo_BROKENCAMERA, "broken_camera" },
    { ePerceptionInfo_HMONELEVATORTOP, "elevator_roof" }, { ePerceptionInfo_DISGUISESUSPECTED, "disguise" },
    { ePerceptionInfo_HITMANTHROWING, "throwing" } };

const SReason s_aTypes[] = { { ePerceptionType_HitmanHidingInCloset, "hiding" }, { ePerceptionType_TargetVisible, "recognised" },
    { ePerceptionType_HitmanVisible, "seen" }, { ePerceptionType_HitmanHumanShield, "human_shield" },
    { ePerceptionType_HitmanIntrudedFriskBox, "frisk_box" }, { ePerceptionType_CoverBlown, "cover_blown" },
    { ePerceptionType_DenyHitmanAccess, "access_denied" }, { ePerceptionType_InvalidClothDeny, "wrong_clothes" },
    { ePerceptionType_FriskHitman, "frisk" }, { ePerceptionType_HitmanTrespasing, "trespassing" },
    { ePerceptionType_HitmanClimbing, "climbing" }, { ePerceptionType_CorpseVisible, "body" },
    { ePerceptionType_BloodTrail, "blood" }, { ePerceptionType_BloodStain, "blood" },
    { ePerceptionType_WeaponVisible, "weapon_left" }, { ePerceptionType_ItemVisible, "item_left" },
    { ePerceptionType_FightController_RequestAssistance, "call_for_help" }, { ePerceptionType_Sound_Shot, "gunshot" },
    { ePerceptionType_Sound_Pain, "scream" }, { ePerceptionType_Sound_Impact, "bullet_impact" },
    { ePerceptionType_Sound_Explosion, "explosion" }, { ePerceptionType_Sound_Die, "scream" },
    { ePerceptionType_Sound_Strangulated, "strangling" }, { ePerceptionType_Sound_SilentShot, "silenced_shot" },
    { ePerceptionType_Sound_CutThroat, "throat_cut" }, { ePerceptionType_Sound_Empty, "empty_gun" },
    { ePerceptionType_Sound_Moaning, "moaning" }, { ePerceptionType_Sound_FootStep, "footsteps" },
    { ePerceptionType_Sound_Distraction, "distraction" }, { ePerceptionType_Sound_HelpRequest, "call_for_help" },
    { ePerceptionType_Sound_Door, "door" }, { ePerceptionType_Sound_HitmanSuspicious, "warned" },
    { ePerceptionType_Sound_HitmanThreatening, "warned" }, { ePerceptionType_Radio_DeadBodyFound, "radio_body" },
    { ePerceptionType_Damage, "hurt" }, { ePerceptionType_BeingPushed, "pushed" } };

template <size_t N> const char *Find(const SReason (&aReasons)[N], int32 lValue)
{
    for (const SReason &Reason : aReasons)
        if (Reason.lValue == lValue)
            return Reason.pszName;
    return nullptr;
}

const char *Sense(int32 lType)
{
    if (lType > ePerceptionType_Sound_StartMarker && lType < ePerceptionType_Sound_EndMarker)
        return "hearing";
    if (lType == ePerceptionType_Radio_DeadBodyFound || lType == ePerceptionType_FightController_RequestAssistance)
        return "radio";
    if (lType == ePerceptionType_Damage || lType == ePerceptionType_BeingPushed)
        return "touch";
    return "sight";
}
} // namespace

const char *ModNoticeReason(const SModNotice &Notice)
{
    const char *pszReason = Find(s_aInfo, Notice.lInfo);
    return pszReason ? pszReason : Find(s_aTypes, Notice.lType);
}

const char *ModNoticeLevel(const SModNotice &Notice)
{
    static const char *const s_apszLevels[] = { "neutral", "interesting", "strange", "suspicious", "threatening", "dangerous" };
    return s_apszLevels[SDL_clamp(Notice.lLevel, 0, 5)];
}

const SModNotice *ModNoticeOf(REF rPerson)
{
    for (const SModNotice &Notice : s_aNotices)
        if (Notice.rPerson == rPerson && rPerson)
            return &Notice;
    return nullptr;
}

float ModNoticeAge(const SModNotice &Notice)
{
    return static_cast<float>(g_pSysInterface->FrameTime) - Notice.fTime;
}

void ModPushNotice(lua_State *L, const SModNotice &Notice)
{
    lua_createtable(L, 0, 9);
    SetStringField(L, "reason", ModNoticeReason(Notice));
    SetStringField(L, "sense", Sense(Notice.lType));
    SetStringField(L, "level", ModNoticeLevel(Notice));
    SetNumberField(L, "distance", Notice.fDistance);
    SetNumberField(L, "age", ModNoticeAge(Notice));
    SetNumberField(L, "x", Notice.vPos[0]);
    SetNumberField(L, "y", Notice.vPos[1]);
    SetNumberField(L, "z", Notice.vPos[2]);
    if (Notice.rSource && ModRefToGeom(Notice.rSource))
        SetIntegerField(L, "source", static_cast<lua_Integer>(Notice.rSource));
}

void ModNoticesReset()
{
    SDL_zeroa(s_aNotices);
}

// After the person's script has had the message, which is where a sound gets
// its level.
void PortModOnPerception(REF rPerson, const void *pMessage)
{
    const sPerception &What = *static_cast<const sPerception *>(pMessage);
    if (!g_ModLua.L || !g_pSysInterface || What.level <= eInterestlevel_Neutral)
        return;
    SModNotice Notice;
    Notice.rPerson = rPerson;
    Notice.rSource = What.source;
    Notice.lType = What.type;
    Notice.lInfo = What.info;
    Notice.lLevel = What.level;
    Notice.fDistance = What.distance;
    Notice.fTime = g_pSysInterface->FrameTime;
    Notice.vPos[0] = What.pos.x;
    Notice.vPos[1] = What.pos.y;
    Notice.vPos[2] = What.pos.z;
    // Points of interest and lost sight of 47 have no name: they are not about him.
    const char *pszReason = ModNoticeReason(Notice);
    ZGEOM *pPerson = ModRefToGeom(rPerson);
    if (!pszReason || !pPerson || !IsGeomType<ZHM3Actor>(pPerson) || IsGeomType<ZHitman3>(pPerson))
        return;
    SModNotice *pSlot = nullptr;
    for (SModNotice &Old : s_aNotices) {
        if (Old.rPerson == rPerson) {
            pSlot = &Old;
            break;
        }
        if (!pSlot || Old.fTime < pSlot->fTime)
            pSlot = &Old;
    }
    const bool bNews = pSlot->rPerson != rPerson || pSlot->lLevel < Notice.lLevel ||
        Notice.fTime - pSlot->fTime > REPEAT_SECONDS || ModNoticeReason(*pSlot) != pszReason;
    // What is still going on must not hide something worse from a moment ago.
    if (pSlot->rPerson == rPerson && pSlot->lLevel > Notice.lLevel && Notice.fTime - pSlot->fTime <= REPEAT_SECONDS)
        return;
    *pSlot = Notice;
    if (bNews)
        ModLuaQueueNotice(Notice);
}
