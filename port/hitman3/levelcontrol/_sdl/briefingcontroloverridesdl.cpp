// The voice of the briefing (port/overrides.json, docs/development/port/overrides.md):
// a standalone level's own recordings instead of the scene's.
#include "hitman3/levelcontrol/briefingcontrol.h"
#include "engine/enginedata/enginedatabase.h"
#include "hitman3/hitman3/hm3gamedata.h"
#include "engine/enginedata/locale.h"
#include "engine/audio/soundengine/sound.h"
#include "engine/zstdlib/ccom.h"
#include "engine/geomsbase/zgroup.h"
#include "engine/geomsbase/zroom.h"
#include "engine/system/sysinterface.h"
#include "engine/mods/_sdl/modfront.h"

// Port copy of 0x00404790: ZHM3BriefingControl::Update (468 bytes) (src/hitman3/levelcontrol/briefingcontrol.cpp)
void ZHM3BriefingControl::Update()
{
    if (!m_iSpeaking) {
        return;
    }
    // Port: a level's own recordings.
    if (ModFrontHasVoice()) {
        if (!ModFrontVoicePlaying())
            m_iSpeaking = 0;
        return;
    }
    if (m_iSpeaking >= 2) {
        m_iSpeaking = m_iSpeaking - 1;
        if (m_iSpeaking != 1) {
            return;
        }
        m_aiSoundRefs[0] = g_pEngineData->m_pRoot->AddSound2d(m_aiSoundRefs[m_iCurrentSpeechIdx]);
        ZSoundObject *pSource = g_pEngineData->SRefToPtr(m_aiSoundRefs[0]);
        if (pSource) {
            g_pEngineData->GetSceneCom()->SetVal("MissionBriefing", m_aiSoundRefs[0], CCOM_TYPE_INT32);
            pSource->m_dwPriority = 8;
            pSource->m_fDelay = 1.0f;
        }
    }
    if (m_aiSoundRefs[m_iCurrentSpeechIdx] != 0) {
        ZSoundObject *pSource = g_pEngineData->SRefToPtr(m_aiSoundRefs[m_iCurrentSpeechIdx]);
        if (pSource) {
            return;
        }
        m_iCurrentSpeechIdx = m_iCurrentSpeechIdx + 1;
        if (!m_aiSoundRefs[m_iCurrentSpeechIdx]) {
            return;
        }
        m_aiSoundRefs[m_iCurrentSpeechIdx] = g_pEngineData->m_pRoot->AddSound2d(m_aiSoundRefs[m_iCurrentSpeechIdx]);
        m_fStartTime = g_pSysInterface->m_fActualTime;
        pSource = g_pEngineData->SRefToPtr(m_aiSoundRefs[m_iCurrentSpeechIdx]);
        if (pSource) {
            g_pEngineData->GetSceneCom()->SetVal("MissionBriefing", m_aiSoundRefs[m_iCurrentSpeechIdx], CCOM_TYPE_INT32);
            pSource->m_dwPriority = 8;
            pSource->m_fDelay = 1.0f;
        }
    } else {
        m_iSpeaking = 0;
    }
}

// Port copy of 0x0040541c: ZHM3BriefingControl::PlaySpeech (548 bytes) (src/hitman3/levelcontrol/briefingcontrol.cpp)
void ZHM3BriefingControl::PlaySpeech(bool bForcePlay)
{
    if (bForcePlay) {
        m_bSpoken = false;
    }
    if (m_iSpeaking || m_bSpoken) {
        if (m_iSpeaking) {
            m_bSpoken = true;
        }
        return;
    }
    int8 i = 0;
    for (; i < 11; i++) {
        m_aiSoundRefs[i] = 0;
    }
    m_iCurrentSpeechIdx = 0;
    m_bSpoken = true;
    if (!g_pSysInterface->m_pSoundDll) {
        return;
    }
    // Port: a level's own recordings.
    if (ModFrontHasVoice()) {
        ModFrontPlayVoice(0);
        m_iSpeaking = 1;
        return;
    }
    zstring szNum;
    zstring szResourcename;
    i = 1;
    bool bFound = true;
    do {
        Resource Res;
        if (i < 10) {
            szNum.format("0%d", i);
        } else {
            szNum.format("%d", i);
        }
        szResourcename.format("%s/MissionBriefing/%s_MB_%sD",
            GetHM3GameData()->GetLevelLinking()->GetCurrentLevelName(),
            GetHM3GameData()->GetLevelLinking()->GetCurrentLevelName(),
            szNum.c_str());
        if (g_pEngineData->m_pLocaleResources->HasResource(szResourcename.c_str())) {
            g_pEngineData->m_pLocaleResources->GetResource(szResourcename.c_str(), &Res);
            m_aiSoundRefs[i - 1] = Res.GetSoundResourceId();
            i++;
        } else {
            bFound = false;
        }
    } while (i < 12 && bFound);
    if (m_aiSoundRefs[0]) {
        m_fStartTime = g_pSysInterface->m_fActualTime;
        m_iSpeaking = 3;
    }
}

// Port copy of 0x00405640: ZHM3BriefingControl::StopSpeech (124 bytes) (src/hitman3/levelcontrol/briefingcontrol.cpp)
void ZHM3BriefingControl::StopSpeech()
{
    // Port: a level's own recordings.
    if (m_iSpeaking && ModFrontHasVoice())
        ModFrontStopVoice();
    m_iSpeaking = 0;
    for (int32 i = 0; m_aiSoundRefs[i]; i++) {
        ZSoundObject *pSound = g_pEngineData->SRefToPtr(m_aiSoundRefs[i]);
        if (pSound) {
            pSound->Stop();
            delete pSound;
        }
        m_aiSoundRefs[i] = 0;
    }
}
