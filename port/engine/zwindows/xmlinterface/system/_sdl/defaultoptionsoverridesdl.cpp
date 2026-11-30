// The menu options' port behaviour for the PC version's fixes (Settings().bPcFixes,
// pc_fixes; docs/guide/enhancements.md, docs/development/pc-differences/README.md#classification).
// Kept out of the game source (port/overrides.json, docs/development/port/overrides.md).
#include "engine/zwindows/xmlinterface/system/defaultoptions.h"
#include "engine/audio/soundengine/useroptions.h"
#include "engine/system/sysinterface.h"
#include "engine/system/cconfiguration.h"
#include "engine/system/sysinput.h"
#include "openblood/crt.h"
#include "engine/system/_sdl/settingssdl.h"

// Port copy of 0x00224b58: ZDefaultOptions::SetOption (760 bytes) (src/engine/zwindows/xmlinterface/system/defaultoptions.cpp)
void ZDefaultOptions::SetOption(EDEFAULT_OPTIONS eOption, int iValue, int iPlayerNum)
{
    if (eOption == MouseSensitivity) {
        float fValue = static_cast<float>(iValue);
        fValue /= 5.0f;
        m_pConfiguration->SetMouseSpeed(fValue);
        return;
    }
    if (eOption == InvertVertical) {
        m_pConfiguration->SetInvertVertical(iValue != 0, iPlayerNum);
        return;
    }
    if (eOption == InvertHorizontal) {
        // Port: the PS2 passes the player number as the value
        // (defaultoptions.cpp line 111), so loading a profile's options clears
        // player 0's InvertHorizontal. The PC version (0x00569d40) passes the
        // value.
        if (Settings().bPcFixes)
            m_pConfiguration->SetInvertHorizontal(iValue != 0, iPlayerNum);
        else
            m_pConfiguration->SetInvertHorizontal(iPlayerNum, iPlayerNum);
        return;
    }
    if (eOption == Subtitles) {
        CConfiguration::m_bSubtitles = iValue != 0;
        return;
    }
    if (eOption == ShowBlood) {
        g_pSysInterface->m_bWantBlood = iValue != 0;
        m_pConfiguration->SetGenericOption("WantBlood", g_pSysInterface->m_bWantBlood);
        return;
    }
    if (eOption == Vibration) {
        int iOldValue = 0;
        if (!m_bLoadingOptions && m_bFeedback)
            iOldValue = GetOption(eOption, iPlayerNum);
        m_pConfiguration->SetGenericOption("VibrationMode", iValue != 0);
        if (!m_bLoadingOptions && m_bFeedback && iValue != 0 && iOldValue == 0) {
            SysInput::instance
                ->GetNthDevicePtr(SysInput::eGAMECONTROL_TYPE, SysInput::instance->m_iActiveController)
                ->StartHaptic(HE_BUMP_LARGE, 0.0f, 1.0f, true);
        }
        return;
    }
    if (static_cast<unsigned int>(eOption) < MouseSensitivity) {
        float fValue = static_cast<float>(iValue);
        m_pConfiguration->SetGenericOption(m_apszDefaultOptions[eOption], fValue);
        ZGroupPacked *pGroup = m_pAudioOptions->GetOptionParameters<GroupVolume>().FindGroup(m_pAudioGroupNames[eOption]);
        if (pGroup) {
            ZGroupPacked::ZValues values;
            values.VolumeAttenuation = 1.0f;
            values.Pitch = 0.0f;
            values.MaxChannels = 100;
            values = pGroup->GetValues();
            values.VolumeAttenuation = static_cast<uint8>(fValue) / 100.0f;
            pGroup->SetValues(values);
        }
    }
}
