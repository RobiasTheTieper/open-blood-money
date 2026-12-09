// The menu options' port behaviour for the PC version's fixes (Settings().bPcFixes,
// pc_fixes; docs/guide/enhancements.md, docs/development/pc-differences/README.md#classification).
// Kept out of the game source (port/overrides.json, docs/development/port/overrides.md).
#include "engine/zwindows/xmlinterface/system/defaultoptions.h"
#include "engine/audio/soundengine/useroptions.h"
#include "engine/system/sysinterface.h"
#include "engine/system/cconfiguration.h"
#include "engine/system/sysinput.h"
#include "engine/system/_sdl/activecontrollersdl.h"
#include "openblood/crt.h"
#include "engine/system/_sdl/settingssdl.h"

// The PC Sound menu's EAX toggle (frontend.xml, Option "UseEAX"). The PC keeps
// it as option 5 of its ZDefaultOptions, before MouseSensitivity
// (docs/development/pc-differences/gui-and-input.md); the port answers it with
// the room reverb, which recreates the PC's EAX 3 room environments, and keeps
// it in obm.config.json (game.reverb) rather than in the profile's options.
static bool IsEaxOption(const char *pszOption)
{
    return pszOption && strcmp(pszOption, "UseEAX") == 0;
}

// Port copy of 0x00224a1c: ZDefaultOptions::GetOptionValue (96 bytes) (src/engine/zwindows/xmlinterface/system/defaultoptions.cpp)
int ZDefaultOptions::GetOptionValue(const char *pszOption, int iPlayerNum)
{
    // Port: UseEAX is the room reverb.
    if (IsEaxOption(pszOption))
        return Settings().lReverb == REVERB_ROOM ? 1 : 0;
    EDEFAULT_OPTIONS option = GetEnum(pszOption);
    if (option != NumOfDefaultOptions)
        return GetOption(option, iPlayerNum);
    return 0;
}

// Port copy of 0x00224a7c: ZDefaultOptions::SetOptionValue (108 bytes) (src/engine/zwindows/xmlinterface/system/defaultoptions.cpp)
void ZDefaultOptions::SetOptionValue(const char *pszOption, int iValue, int iPlayerNum)
{
    // Port: UseEAX switches the room reverb and saves the configuration.
    if (IsEaxOption(pszOption)) {
        const int32 lReverb = iValue != 0 ? REVERB_ROOM : REVERB_OFF;
        if (Settings().lReverb != lReverb) {
            Settings().lReverb = lReverb;
            SettingsSave();
        }
        return;
    }
    EDEFAULT_OPTIONS option = GetEnum(pszOption);
    if (option != NumOfDefaultOptions)
        SetOption(option, iValue, iPlayerNum);
}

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
            PortActiveController()->StartHaptic(HE_BUMP_LARGE, 0.0f, 1.0f, true);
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
