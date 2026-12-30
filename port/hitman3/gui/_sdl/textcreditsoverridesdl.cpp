// The credits drawn at the PC version's size (pc_hud_size; pchudsdl.h), kept out of
// the game source (port/overrides.json, docs/development/port/overrides.md).
//
// The PC lays its menus out in window pixels: a template's W and H are pixels,
// the window is centred (AlignMode Border, AlignH and AlignV Center), and a font
// texel is a window pixel (ZWINOBJ::CalcPosScale, PC 0x54f7d0, sizes from the draw
// buffer, the window). Every credits window (M13's CreditsMenu and
// CreditsEndMenu, the front end's CreditsMenu) has a 1024 x 768 template in its
// <Platform PC> block and the TextCredits element at (512, 155); the PS2 block has
// a 512 x 448 template and (256, 65). The port reads the PS2 blocks and scales
// the 512 x 448 picture to the window, so at 1024 x 768 the PC's 20-pixel credit
// lines (17-pixel font, LineSpace 3) were 34 pixels apart and the letters 1.7 to 2
// times the PC's. With the setting the text groups are scaled so that a font texel
// is a window pixel, and Update places the lines in window pixels as the PC does
// (ZTextCredits::Update, PC 0x67cd70, the same code as the PS2's 0x3c4a9c), from
// (512, 155) of a 1024 x 768 window centred in the 4:3 picture.
//
// Each function is a copy of the game's text whose changes test the setting, so
// with it off it is the PS2 code.
//
// The curtain behind the credits (CreditsBackground, a FadeGraphic at the window's
// top left) is 1024 x 768 in the PC installation and fills that window. At its own
// size in the 512 x 448 window only its top left quarter showed, and the menu
// scale moved and clipped that. ZFadeGraphic::Update fits it to the picture.
#include "hitman3/gui/menu/elements/textcredits.h"
#include "hitman3/gui/menu/elements/hm3graphic.h"
#include "hitman3/gui/_sdl/pchudsdl.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "engine/zwindows/xmlinterface/elements/navigator.h"
#include "engine/enginedata/gamedata.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/globals/globals.h"
#include "engine/zwindows/xmlinterface/system/menuelements.h"
#include "engine/zwindows/xmlinterface/system/xmlguisystem.h"
#include "engine/zstdlib/ccom.h"
#include "engine/zstdlib/zmath.h"
#include "engine/geomsbase/zgeom.h"
#include "engine/geomsbase/zsndobj.h"
#include "engine/audio/soundengine/sound.h"
#include "audiolib/audiotypes/audiotype_wave.h"
#include "engine/zwindows/xmlinterface/windows/windowinterface.h"
#include "engine/zwindows/interface.h"
#include "engine/enginedata/locale.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"

// The PC's credits window and element (every credits window's <Platform PC> block).
static const float PC_CREDITS_WINDOW_WIDTH = 1024.0f;
static const float PC_CREDITS_WINDOW_HEIGHT = 768.0f;
static const float PC_CREDITS_X = 512.0f;
static const float PC_CREDITS_Y = 155.0f;
// GetTextGroup's shadow sits one unit right of and below the text.
static const float CREDITS_SHADOW_OFFSET = 1.0f;

// The credit lines' scale (logical pixels per window pixel across and down),
// the logical position of window pixel 0 (fX, fY) as x fScaleX + fAddX and
// y fScaleY + fAddY, and where the PC's credits element is in window pixels from
// the 4:3 picture's top left. False without the setting or a window.
static bool PcCreditsLayout(float *pfScaleX, float *pfScaleY, float *pfAddX, float *pfAddY, float *pfX, float *pfY)
{
    if (!PortPcHudSize())
        return false;
    float fLeft, fWidth, fPixelsW, fPixelsH;
    if (!GpuHudArea(&fLeft, &fWidth, &fPixelsW, &fPixelsH))
        return false;
    const float fPcScaleX = fWidth / fPixelsW;
    const float fPcScaleY = static_cast<float>(GPU_TARGET_HEIGHT) / fPixelsH;
    // The PC centres the window in its picture; logical 0 is the 4:3 picture's
    // left edge. Whole pixels, as the PC's window position is.
    float fPictureW = static_cast<float>(GPU_TARGET_WIDTH) / fPcScaleX;
    float fWindowLeft = SDL_floorf((fPictureW - PC_CREDITS_WINDOW_WIDTH) * 0.5f);
    float fWindowTop = SDL_floorf((fPixelsH - PC_CREDITS_WINDOW_HEIGHT) * 0.5f);
    *pfX = fWindowLeft + PC_CREDITS_X;
    *pfY = fWindowTop + PC_CREDITS_Y;
    // The menus' camera may already draw the credits window at the PC's size
    // (PortPcMenuCameraScale: a menu unit to a window pixel, about the
    // picture's centre). Scaled again here, the credits came out at that
    // scale squared: a third of the PC's size in a 1440-pixel-high window.
    float fMenuX = 1.0f;
    float fMenuY = 1.0f;
    if (!PortPcMenuScale(&fMenuX, &fMenuY) || !(fMenuX > 0.0f) || !(fMenuY > 0.0f))
        fMenuX = fMenuY = 1.0f;
    const float fCentreX = static_cast<float>(GPU_TARGET_WIDTH) * 0.5f;
    const float fCentreY = static_cast<float>(GPU_TARGET_HEIGHT) * 0.5f;
    *pfScaleX = fPcScaleX / fMenuX;
    *pfScaleY = fPcScaleY / fMenuY;
    *pfAddX = fCentreX * (1.0f - 1.0f / fMenuX);
    *pfAddY = fCentreY * (1.0f - 1.0f / fMenuY);
    return true;
}

// A text group's text and shadow at a font texel per window pixel (or at the
// game's size), the shadow a window pixel off.
static void ScaleTextGroup(ZWINGROUP *pGroup, float fScaleX, float fScaleY)
{
    if (!pGroup)
        return;
    float v2Scale[2] = { fScaleX, fScaleY };
    uint32 lChild = 0;
    for (ZBaseGeom *pChild = pGroup->m_pGroupFirst; pChild; pChild = pChild->Next()) {
        if (!IsWinObj(pChild))
            continue;
        ZWINOBJ *pObject = static_cast<ZWINOBJ *>(pChild->m_pExtraGeom);
        pObject->SetScale(v2Scale, false);
        if (lChild++ == 1)
            pObject->SetPos(CREDITS_SHADOW_OFFSET * fScaleX, CREDITS_SHADOW_OFFSET * fScaleY, 0.0f);
    }
}

// Fits the curtain to the picture's height and centres it, as the PC shows it. The
// PC's fades to black at its sides and the Xbox 360's is 16:9, so neither needs more
// width in a wide window. The menu camera's scale (PortPcMenuCameraScale) is undone,
// so the UI scale changes the text only. A picture no taller than the 512 x 448
// screen keeps its size there. Only a picture of one ZWINOBJ is changed (the curtain is).
static void FitCreditsBackdrop(ZWINGROUP *pGroup)
{
    if (!pGroup || !pGroup->m_pBaseGeom)
        return;
    ZWINOBJ *pPicture = 0;
    for (ZBaseGeom *pChild = pGroup->m_pGroupFirst; pChild; pChild = pChild->Next()) {
        if (!IsWinObj(pChild))
            continue;
        if (pPicture)
            return;
        pPicture = static_cast<ZWINOBJ *>(pChild->m_pExtraGeom);
    }
    if (!pPicture || !(pPicture->m_v2Scale[0] > 0.0f) || !(pPicture->m_v2Scale[1] > 0.0f))
        return;
    // The bounds are half sizes times the scale (ZWINOBJ::CalcCenSize).
    const ZBaseGeom *pPictureGeom = pPicture->m_pBaseGeom;
    const float fWidth = 2.0f * pPictureGeom->Size()[0] / pPicture->m_v2Scale[0];
    const float fHeight = 2.0f * pPictureGeom->Size()[1] / pPicture->m_v2Scale[1];
    if (!(fWidth > 0.0f) || !(fHeight > 0.0f))
        return;
    const float fScreenW = static_cast<float>(GPU_TARGET_WIDTH);
    const float fScreenH = static_cast<float>(GPU_TARGET_HEIGHT);
    float v2Scale[2] = { 1.0f, 1.0f };
    if (fHeight > fScreenH + 1.0f) {
        // The 512 x 448 screen is displayed as 4:3; keep the source pixels square.
        v2Scale[1] = fScreenH / fHeight;
        v2Scale[0] = v2Scale[1] * (3.0f / 4.0f) * fScreenW / fScreenH;
    }
    float fMenuX = 1.0f;
    float fMenuY = 1.0f;
    if (PortPcMenuScale(&fMenuX, &fMenuY) && fMenuX > 0.0f && fMenuY > 0.0f) {
        v2Scale[0] /= fMenuX;
        v2Scale[1] /= fMenuY;
    }
    pPicture->SetScale(v2Scale, false);
    V3 vParent = { 0.0f, 0.0f, 0.0f };
    if (ZGROUP *pParent = pGroup->m_pBaseGeom->ParentGroup())
        pParent->GetPos(vParent);
    const float *pPicturePos = pPictureGeom->Pos();
    pGroup->SetPos((fScreenW - fWidth * v2Scale[0]) * 0.5f - vParent[0] - pPicturePos[0],
        (fScreenH - fHeight * v2Scale[1]) * 0.5f - vParent[1] - pPicturePos[1], 0.0f);
}

// Port copy of 0x003c04e8: ZFadeGraphic::Update (272 bytes) (src/hitman3/gui/menu/elements/hm3graphic.cpp)
void ZFadeGraphic::Update(bool bPushed)
{
    // Port: every frame, as the window's size and the UI scale can change.
    if (m_sGraphic == "CreditsBackground")
        FitCreditsBackdrop(GetGraphicGroup());
    uint8 iAlpha = 254;
    if (m_fElapsedTime < m_fFadeUpTime) {
        iAlpha = static_cast<uint8>(m_fElapsedTime / m_fFadeUpTime * 254.0f);
    } else {
        if (m_fOnScreenTime < 0.0f) {
            return;
        }
        float fFadeEnd = m_fFadeUpTime + m_fOnScreenTime;
        if (fFadeEnd < m_fElapsedTime) {
            if (m_fElapsedTime < fFadeEnd + m_fFadeDownTime) {
                iAlpha = static_cast<uint8>((1.0f - (m_fElapsedTime - fFadeEnd) / m_fFadeDownTime) * 254.0f);
            }
        }
        if (m_fFadeUpTime + m_fOnScreenTime + m_fFadeDownTime < m_fElapsedTime) {
            iAlpha = 0;
        }
    }
    Fade(GetGraphicGroup(), iAlpha);
    m_fElapsedTime += g_pSysInterface->m_fActualTimeDelta;
}

// Port copy of 0x003c4a9c: ZTextCredits::Update (1556 bytes) (src/hitman3/gui/menu/elements/textcredits.cpp)
void ZTextCredits::Update(bool bPushed)
{
    float fTime;
    float fLineNumber;
    int iLineNumber;
    float fPart;
    float fPartM1;
    if (m_iLineDistance == 0) {
        return;
    }
    // Port: the PC's size (pc_hud_size): the lines in window pixels.
    float fPcScaleX = 1.0f;
    float fPcScaleY = 1.0f;
    float fPcAddX = 0.0f;
    float fPcAddY = 0.0f;
    float fPcX = 0.0f;
    float fPcY = 0.0f;
    const bool bPcSize = PcCreditsLayout(&fPcScaleX, &fPcScaleY, &fPcAddX, &fPcAddY, &fPcX, &fPcY);
    m_fTime += g_pSysInterface->m_fActualTimeDelta / g_pSysInterface->Get_TimeMultiplier();
    fTime = bPushed ? 0.0f : m_fTime;
    if (m_fTime < 0.0f && !m_bScrollForward) {
        m_bScrollForward = true;
        m_fTime = -4.0f;
    }
    fTime = m_fTime;
    if (fTime < 0.0f) {
        fTime = 0.0f;
    }
    m_fFadeUp += g_pSysInterface->m_fActualTimeDelta / g_pSysInterface->Get_TimeMultiplier() * 0.5f;
    if (m_fFadeUp > 1.0f) {
        m_fFadeUp = 1.0f;
    }
    fLineNumber = fTime + fTime;
    iLineNumber = static_cast<int>(fLineNumber);
    fPart = fLineNumber - static_cast<float>(iLineNumber);
    fPartM1 = 1.0f - fPart;
    if (m_bStartCreditsM13 && !m_bCreditEndSend && m_pNotifyTarget != 0 &&
        static_cast<float>(m_iNumberOfLines) - static_cast<float>(m_iNumOfLinesInUse) * 4.75f < static_cast<float>(iLineNumber)) {
        m_bCreditEndSend = true;
        m_pNotifyTarget->SendCommand(g_pEngineData->RegisterZMsg("CreditsEnd", 0, 0, 0), 0, 0);
    }
    for (int i = 0; i < m_iNumOfLinesInUse; ++i) {
        int iLine = i + iLineNumber;
        bool bPastEnd = iLine > m_iNumberOfLines;
        iLine %= m_iNumberOfLines;
        zstring zsText = zstring(m_apLine[iLine], m_aiLineLength[iLine]);
        // Port: the PC's size, or back to the game's after it was switched off.
        ScaleTextGroup(m_pTextGroups[i], fPcScaleX, fPcScaleY);
        if (bPastEnd) {
            m_pTextGroups[i]->SetText("");
        } else if (!zsText.empty() && i + iLineNumber < m_iNumberOfLines) {
            float fFadeValue = 1.0f;
            if (i == 0) {
                fFadeValue = fPartM1;
            } else if (i == m_iNumOfLinesInUse - 1) {
                fFadeValue = fPart;
            }
            fFadeValue *= m_fFadeUp;
            bool bIsName = zsText[0] != '*';
            if (!bIsName) {
                zsText = zsText.substr(1);
            }
            m_pTextGroups[i]->SetAlpha(GetAlphaValue(bIsName ? 0xF6 : 0xB0, fFadeValue));
            m_pTextGroups[i]->SetText(zsText.c_str());
        } else {
            m_pTextGroups[i]->SetText("");
        }
        V3 vSize;
        m_pTextGroups[i]->GetSize(vSize);
        if (bPcSize) {
            // Port: the PC's sum in window pixels (m_iLineDistance is the font's
            // height and the line space, in texels, which are its pixels).
            int iPosX = static_cast<int>(fPcX - vSize[0] / fPcScaleX);
            int iPosY = static_cast<int>(fPcY + (static_cast<float>(i) + fPartM1) * static_cast<float>(m_iLineDistance));
            m_pTextGroups[i]->SetPos(static_cast<float>(iPosX) * fPcScaleX + fPcAddX, static_cast<float>(iPosY) * fPcScaleY + fPcAddY, 0.0f);
            continue;
        }
        int iPosX = static_cast<int>(m_v2TextStartPos[0] - vSize[0]);
        int iPosY = static_cast<int>(m_v2TextStartPos[1] + (static_cast<float>(i) + fPartM1) * static_cast<float>(m_iLineDistance));
        m_pTextGroups[i]->SetPos(static_cast<float>(iPosX), static_cast<float>(iPosY), 0.0f);
    }
    if (m_bEndCreditsM13 || m_bFrontEndCredits) {
        if (m_iNumberOfLines + 1 < iLineNumber) {
            uint8 Alpha;
            if (m_fFadeDownTime < 0.0f) {
                return;
            }
            if (m_fFadeDownTime == 0.0f) {
                SetAnimateAlphaRecur(g_pGameData->GetMenuElements()->GetXMLGUISystem()->GetCurrentWindowParent(), false);
            }
            Alpha = static_cast<uint8>((1.0f - m_fFadeDownTime * 0.5f) * 255.0f);
            FadeRecur(g_pGameData->GetMenuElements()->GetXMLGUISystem()->GetCurrentWindowParent(), Alpha);
            if (2.0f < m_fFadeDownTime) {
                if (m_bEndCreditsM13) {
                    GetHM3GameData()->GetLevelControl()->MissionCompleted();
                }
                if (m_bFrontEndCredits) {
                    CloseWindow(false);
                }
                m_fFadeDownTime = -1.0f;
            } else {
                m_fFadeDownTime += g_pSysInterface->ActualFrameTimeDelta();
            }
        }
    }
}

// Port copy of 0x003c55f0: ZTextCredits::ReleaseResources (528 bytes) (src/hitman3/gui/menu/elements/textcredits.cpp)
void ZTextCredits::ReleaseResources(ZResourceManager *pResourceManager)
{
    g_pGameData->GetMenuElements()->GetXMLGUISystem()->RemoveRecieveAllInput(this);
    for (int i = 0; i < 13; ++i) {
        // Port: the text groups go back to the resource manager's pool at the
        // game's size (pc_hud_size scaled them in Update).
        ScaleTextGroup(m_pTextGroups[i], 1.0f, 1.0f);
        pResourceManager->ReleaseTextGroup(m_pTextGroups[i]);
        m_pTextGroups[i] = 0;
    }
    ZGEOM *pCreditsMusic = ZGEOM::RefToPtr(CComRead(g_pEngineData->GetSceneCom(), "CreditsMusic"));
    if (pCreditsMusic) {
        ZSoundObject *pObject = static_cast<ZSNDOBJ *>(pCreditsMusic)->GetSoundObject();
        if (pObject) {
            pObject->SoundCon &= ~SOUNDCON_AutoDelete;
            pObject->SetFadeOut(3.0f, 0.0f, 0.0f);
        }
    }
    ZGEOM *pTitleMusic = ZGEOM::RefToPtr(CComRead(g_pEngineData->GetSceneCom(), "TitleMusic"));
    if (pTitleMusic) {
        ZSoundObject *pObject = static_cast<ZSNDOBJ *>(pTitleMusic)->GetSoundObject();
        if (pObject) {
            float titleMusicPausedTime = CComRead(g_pEngineData->GetSceneCom(), "TitleMusic_PausedTime");
            pObject->Start();
            pObject->SetVolumeAttenuation(0.0f, 0);
            const SWave *pWave = pObject->GetWave();
            float fDuration = 0.0f;
            if (pWave) {
                fDuration = pWave->m_fDuration;
            }
            if (0.0f < fDuration) {
                pObject->m_fStartOffset = fast_mod(titleMusicPausedTime, fDuration);
            } else {
                pObject->m_fStartOffset = 0.0f;
            }
            pObject->m_fTimeLeft -= titleMusicPausedTime;
            pObject->SoundCon &= ~SOUNDCON_Paused;
            pObject->SetFadeIn(3.0f, 0.0f, 1.0f);
        }
    }
}
