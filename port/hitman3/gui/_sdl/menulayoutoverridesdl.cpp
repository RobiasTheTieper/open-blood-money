// The menus' PC layout (pc_layout; pclayoutsdl.h), kept out of the game source
// (port/overrides.json, docs/development/port/overrides.md): the briefing screens'
// rows, columns and line widths and the inventory description's width. Each function
// is a copy of the game's text whose changes test PortPcLayout(), so with the
// setting off it is the PS2 code. Setup is the key function of ZHM3Objectives,
// ZHM3ObjectivesBrief and ZHM3BriefingDetail, so those are members of port
// subclasses under the game members' names (portoverride.h).
//
// ZHM3BriefingDetail::Setup, ZHM3TrainingInfo::Invalidate and
// ZHM3InventoryMenu::UpdateItemView take the PC's numbers only at the Original PC
// scale (GpuOriginalUiScale). The details column (x + 258), the 10 slider lines and
// the 540-wide training hints belong to the PC's own briefing windows
// (PortPcMenuOriginalLayout): in the disc's they run past the DETAILS panel, the
// screen's edge and the 460-wide training window
// (docs/development/port/enhancements.md).
//
// The Xbox 360's own pages (PortMenuIsXenonPage) are laid out for a shorter screen. The
// places the game's code adds to them are fitted to that disc's artwork here.
#include "hitman3/gui/menu/elements/briefingmenu.h"
#include "hitman3/gui/menu/elements/inventorymenu.h"
#include "hitman3/gui/menu/elements/textslider.h"
#include "hitman3/gui/menu/elements/upgradeinfo.h"
#include "hitman3/gui/menu/elements/weaponupgradeselector.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "hitman3/levelcontrol/levellinking.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/characters/hm3items.h"
#include "hitman3/gui/guitool.h"
#include "hitman3/gui/infodisplay.h"
#include "hitman3/gui/osd.h"
#include "hitman3/gui/osdsound.h"
#include "engine/geomsextend/zitem.h"
#include "engine/enginedata/gamedata.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/enginedata/locale.h"
#include "engine/globals/globals.h"
#include "engine/zwindows/xmlinterface/system/menuelements.h"
#include "engine/zwindows/xmlinterface/system/xmlguisystem.h"
#include "engine/zwindows/xmlinterface/system/resourcemanager.h"
#include "engine/zwindows/xmlinterface/windows/windowinterface.h"
#include "engine/zwindows/zbutton.h"
#include "engine/zwindows/interface.h"
#include "engine/zwindows/zlineobj.h"
#include "engine/zwindows/winsys.h"
#include "engine/zstdlib/ccom.h"
#include "engine/geomsbase/zgroup.h"
#include "engine/geomsbase/zcamera.h"
#include "engine/drawing/renderbase.h"
#include "engine/audio/soundengine/sound.h"
#include "engine/system/sysinterface.h"
#include "engine/zstdlib/zmath.h"
#include "openblood/crt.h"
#include "engine/system/_sdl/portoverride.h"
#include "engine/zwindows/xmlinterface/readers/_sdl/pcmenublockssdl.h"
#include "hitman3/gui/_sdl/pchudsdl.h"
#include "hitman3/gui/_sdl/pclayoutsdl.h"
#include "engine/system/_sdl/touchcontrolssdl.h"

// The copied game code below switches on enums without every value, as the game does.
#pragma GCC diagnostic ignored "-Wswitch"

typedef ZWINGROUP *PortWinGroups6[6];
OBM_PRIVATE_MEMBER(ObjectivesText, ZHM3Objectives, PortWinGroups6, m_apObjectiveText);
OBM_PRIVATE_MEMBER(ObjectivesCompletedText, ZHM3Objectives, PortWinGroups6, m_apCompletedText);
OBM_PRIVATE_MEMBER(ObjectivesArrow, ZHM3Objectives, PortWinGroups6, m_apArrow);
OBM_PRIVATE_MEMBER(ObjectivesParent, ZHM3Objectives, ZWINGROUP *, m_pParent);
OBM_PRIVATE_MEMBER(ObjectivesResourceManager, ZHM3Objectives, ZResourceManager *, m_pResourceManager);
OBM_PRIVATE_MEMBER(ObjectivesDefaultPos, ZHM3Objectives, V2, m_v2DefaultPos);
OBM_PRIVATE_MEMBER(ObjectivesBriefText, ZHM3ObjectivesBrief, PortWinGroups6, m_apObjectiveText);
OBM_PRIVATE_MEMBER(ObjectivesBriefParent, ZHM3ObjectivesBrief, ZWINGROUP *, m_pParent);
OBM_PRIVATE_MEMBER(ObjectivesBriefResourceManager, ZHM3ObjectivesBrief, ZResourceManager *, m_pResourceManager);
OBM_PRIVATE_MEMBER(BriefingDetailWhoOrWhat, ZHM3BriefingDetail, ZWINGROUP *, m_pWhoOrWhat);
OBM_PRIVATE_MEMBER(BriefingDetailPic, ZHM3BriefingDetail, ZWINGROUP *, m_pPic);
OBM_PRIVATE_MEMBER(BriefingDetailDetails, ZHM3BriefingDetail, ZWINGROUP *, m_pDetails);
OBM_PRIVATE_MEMBER(HintDetailText, ZHM3HintDetail, ZWINGROUP *, m_pText);

// The Xbox 360's own briefing page (PortPcMenuXenonBriefing), in menu units. Its
// XENON blocks give the panels and the titles; the places the game's code adds to
// them are fitted to those panels here. Its text has 15 units a line.
static const int32 XENON_ROW_SPACING = 15;
// The objectives' panel is 132 to 508, and a banner is 126 wide.
static const float XENON_COMPLETED_COLUMN = 257.0f;

struct PortHM3Objectives : ZHM3Objectives {
    ZGUIElementLink PortSetup(float *v2Pos, ZResourceManager *pResourceManager, ZWINGROUP *pParent)
        OBM_SYMBOL(_ZN14ZHM3Objectives5SetupEPfP16ZResourceManagerP9ZWINGROUP);
};

struct PortHM3ObjectivesBrief : ZHM3ObjectivesBrief {
    ZGUIElementLink PortSetup(float *v2Pos, ZResourceManager *pResourceManager, ZWINGROUP *pParent)
        OBM_SYMBOL(_ZN19ZHM3ObjectivesBrief5SetupEPfP16ZResourceManagerP9ZWINGROUP);
};

struct PortHM3BriefingDetail : ZHM3BriefingDetail {
    ZGUIElementLink PortSetup(float *v2Pos, ZResourceManager *pResourceManager, ZWINGROUP *pParent)
        OBM_SYMBOL(_ZN18ZHM3BriefingDetail5SetupEPfP16ZResourceManagerP9ZWINGROUP);
};

struct PortHM3HintDetail : ZHM3HintDetail {
    ZGUIElementLink PortSetup(float *v2Pos, ZResourceManager *pResourceManager, ZWINGROUP *pParent)
        OBM_SYMBOL(_ZN14ZHM3HintDetail5SetupEPfP16ZResourceManagerP9ZWINGROUP);
};

// The width to set for a text that breaks at lWidth units. Outside the PC's own windows
// the game takes 0.8 of what is set (FormatText, interfaceoverridesdl.cpp).
static int32 FullLineWidth(int32 lWidth)
{
    return PortPcMenuOriginalLayout() ? lWidth : (lWidth * 5 + 2) / 4;
}

// The PC fonts need slightly tighter spacing to fit the 325-unit briefing
// panel. GetLineObj resets this on reuse, including for the shadow.
static void FitBriefingColumn(ZWINGROUP *group)
{
    for (ZBaseGeom *child = group->m_pGroupFirst; child; child = child->Next()) {
        if (IsGeomType<ZCHAROBJ>(child))
            static_cast<ZCHAROBJ *>(child->m_pExtraGeom)->SetSpacingAdd(-1);
    }
}

// Port copy of 0x003cd754: ZHM3Objectives::Setup (1448 bytes) (src/hitman3/gui/menu/elements/briefingmenu.cpp)
//
// PC 0x00684b40: rows 18 apart (PS2 16), the objectives 8 to the right and the
// "Completed" column 220 from them (PS2 205). The arrow stays 20 left and 12 up
// from that column on both.
ZGUIElementLink PortHM3Objectives::PortSetup(float *v2Pos, ZResourceManager *pResourceManager, ZWINGROUP *pParent)
{
    ZGUIElementLink ElementLink = ZNavigator::Setup(v2Pos, pResourceManager, pParent);
    ZLevelLinking *pLevelLinking = GetHM3GameData()->GetLevelLinking();
    ZHM3BriefingControl *pControl = GetHM3GameData()->GetBriefingControl();
    ZWINGROUP **m_apObjectiveText = this->*OBM_PRIVATE(ObjectivesText);
    ZWINGROUP **m_apCompletedText = this->*OBM_PRIVATE(ObjectivesCompletedText);
    ZWINGROUP **m_apArrow = this->*OBM_PRIVATE(ObjectivesArrow);
    ZWINGROUP *&m_pParent = this->*OBM_PRIVATE(ObjectivesParent);
    ZResourceManager *&m_pResourceManager = this->*OBM_PRIVATE(ObjectivesResourceManager);
    float *m_v2DefaultPos = this->*OBM_PRIVATE(ObjectivesDefaultPos);
    // Port: the PC layout's row spacing, indent and column.
    const bool bPcLayout = PortPcLayout();
    const bool bXenon = PortPcMenuXenonBriefing();
    // The PC's columns are its own window's; in the disc's narrower one they run
    // past the panel.
    const bool fitColumns = !bXenon && bPcLayout && (!PortPcMenuOriginalLayout() || TouchControlsActive());
    const int32 lRowSpacing = bXenon ? XENON_ROW_SPACING : bPcLayout ? 18
                                                                     : 16;
    zstring szLocaleKey;
    zstring szTmp;
    V2 v2OffsetPos;
    m_pParent = pParent;
    m_pResourceManager = pResourceManager;
    float fYOffset = bXenon ? -15.0f : -44.0f;
    v2copy(m_v2DefaultPos, v2Pos);
    ZColorSet *pColorSetGreen = g_pGameData->GetMenuElements()->GetColorSet("Green");
    ZColorSet *pColorSetWhite = g_pGameData->GetMenuElements()->GetColorSet("White");
    g_pGameData->GetMenuElements()->GetColorSet("UltraWhite");
    int j = 0;
    for (int i = 0; i < 6; i++) {
        if (pControl->ObjectiveExists(i + 1, false)) {
            v2OffsetPos[0] = bPcLayout && !fitColumns ? 8.0f : 0.0f;
            v2OffsetPos[1] = fYOffset + static_cast<float>(j * lRowSpacing);
            j++;
            V2 v2LocalPos;
            v2add(v2LocalPos, v2Pos, v2OffsetPos);
            m_apObjectiveText[i] = pResourceManager->GetTextGroup(v2LocalPos, pColorSetGreen, m_pParent, 1 << ZWINOBJ::TYPE_Background, ZResourceManager::FT_MENU, true, ZResourceManager::ELEFT);
            v2LocalPos[0] += bXenon ? XENON_COMPLETED_COLUMN : bPcLayout && !fitColumns ? 220.0f
                                                                                        : 205.0f;
            m_apCompletedText[i] = pResourceManager->GetTextGroup(v2LocalPos, pColorSetWhite, m_pParent, 1 << ZWINOBJ::TYPE_Background, ZResourceManager::FT_MENU, true, ZResourceManager::ELEFT);
            if (fitColumns) {
                FitBriefingColumn(m_apObjectiveText[i]);
                FitBriefingColumn(m_apCompletedText[i]);
            }
            if (!*pControl->GetChangedObjectivePath(i + 1) && !*pControl->GetChangedObjectiveText(i + 1)) {
                szLocaleKey.format("/%s/MissionObjectives/%d/Objective", pLevelLinking->GetCurrentLevelName(), i + 1);
                szTmp = g_pEngineData->m_pLocaleResources->GetResourceText("", szLocaleKey.c_str());
            } else {
                if (*pControl->GetChangedObjectivePath(i + 1)) {
                    szLocaleKey.format("/%s/MissionObjectives/%s/Objective", pLevelLinking->GetCurrentLevelName(), pControl->GetChangedObjectivePath(i + 1));
                    szTmp = g_pEngineData->m_pLocaleResources->GetResourceText("", szLocaleKey.c_str());
                }
                if (*pControl->GetChangedObjectiveText(i + 1)) {
                    szTmp = pControl->GetChangedObjectiveText(i + 1);
                }
            }
            zstring szResult;
            setlocale(0, "danish");
            GetHM3GameData()->ZStringToUpper(szResult, szTmp.c_str());
            setlocale(0, "C");
            m_apObjectiveText[i]->SetText(szResult.c_str());
            v2LocalPos[0] -= 20.0f;
            v2LocalPos[1] -= 12.0f;
            if (pControl->IsObjectiveCompleted(i + 1)) {
                m_apArrow[i] = m_pResourceManager->GetGraphic(v2LocalPos, pColorSetWhite, m_pParent, "BriefingCompletedArrow*", ZResourceManager::ELEFT, -1);
                m_apCompletedText[i]->SetText(g_pEngineData->m_pLocaleResources->GetResourceText("AllLevels/Interface", "Completed"));
            } else {
                m_apArrow[i] = m_pResourceManager->GetGraphic(v2LocalPos, pColorSetWhite, m_pParent, "BriefingNotCompletedArrow*", ZResourceManager::ELEFT, -1);
                m_apCompletedText[i]->SetText(g_pEngineData->m_pLocaleResources->GetResourceText("AllLevels/Interface", "NotCompleted"));
            }
        } else {
            m_apArrow[i] = 0;
        }
    }
    return ElementLink;
}

// Port copy of 0x003cddd8: ZHM3ObjectivesBrief::Setup (768 bytes) (src/hitman3/gui/menu/elements/briefingmenu.cpp)
//
// PC 0x00685040: the list starts at y - 35 (PS2 - 37) with rows 18 apart (PS2 16);
// x is 155 on both.
ZGUIElementLink PortHM3ObjectivesBrief::PortSetup(float *v2Pos, ZResourceManager *pResourceManager, ZWINGROUP *pParent)
{
    ZGUIElementLink ElementLink = ZNavigator::Setup(v2Pos, pResourceManager, pParent);
    ZLevelLinking *pLevelLinking = GetHM3GameData()->GetLevelLinking();
    ZHM3BriefingControl *pControl = GetHM3GameData()->GetBriefingControl();
    ZWINGROUP **m_apObjectiveText = this->*OBM_PRIVATE(ObjectivesBriefText);
    ZWINGROUP *&m_pParent = this->*OBM_PRIVATE(ObjectivesBriefParent);
    ZResourceManager *&m_pResourceManager = this->*OBM_PRIVATE(ObjectivesBriefResourceManager);
    // Port: the PC layout's start and row spacing, or the Xbox 360 page's.
    const bool bPcLayout = PortPcLayout();
    const bool bXenon = PortPcMenuXenonBriefing();
    const int32 lRowSpacing = bXenon ? XENON_ROW_SPACING : bPcLayout ? 18
                                                                     : 16;
    zstring szLocaleKey;
    zstring szTmp;
    V2 v2OffsetPos;
    m_pParent = pParent;
    m_pResourceManager = pResourceManager;
    float fXOffset = bXenon ? 75.0f : 155.0f;
    float fYOffset = bXenon ? -11.0f : bPcLayout ? -35.0f
                                                 : -37.0f;
    ZColorSet *pColorSetGreen = g_pGameData->m_pMenuElements->GetColorSet("Green");
    int j = 0;
    for (int i = 0; i < 6; i++) {
        if (pControl->ObjectiveExists(i + 1, false)) {
            v2OffsetPos[0] = fXOffset;
            v2OffsetPos[1] = fYOffset + static_cast<float>(j * lRowSpacing);
            j++;
            V2 v2LocalPos;
            v2add(v2LocalPos, v2Pos, v2OffsetPos);
            m_apObjectiveText[i] = pResourceManager->GetTextGroup(v2LocalPos, pColorSetGreen, m_pParent, 1 << ZWINOBJ::TYPE_Background, ZResourceManager::FT_MENU, true, ZResourceManager::ECENTER);
            szLocaleKey.format("/%s/MissionObjectives/%d/Objective", pLevelLinking->GetCurrentLevelName(), i + 1);
            szTmp = g_pEngineData->m_pLocaleResources->GetResourceText("", szLocaleKey.c_str());
            zstring szResult;
            setlocale(0, "danish");
            GetHM3GameData()->ZStringToUpper(szResult, szTmp.c_str());
            setlocale(0, "C");
            m_apObjectiveText[i]->SetText(szResult.c_str());
        }
    }
    return ElementLink;
}

// Port copy of 0x003ce2c8: ZHM3InfoList::Setup (1092 bytes) (src/hitman3/gui/menu/elements/briefingmenu.cpp)
//
// PC 0x00685370: the list is at x + 70 (the short list at x + 10; PS2 x + 0), starts
// at y - 55 (the short list at y - 46; PS2 - 55 and - 45), has rows 18 apart (PS2
// 16) and lines 260 wide (PS2 330, of which the game takes 0.8). Its x belongs to its
// own window. The capitals go through zstring::to_upper, which pc_fixes replaces
// (zstringoverridesdl.cpp).
ZGUIElementLink ZHM3InfoList::Setup(float *v2Pos, ZResourceManager *pResourceManager, ZWINGROUP *pParent)
{
    ZGUIElementLink ElementLink = ZNavigator::Setup(v2Pos, pResourceManager, pParent);
    ZStackArrayInsert<30, ZInfoDisplay::sInfoStruct, TIMETYPE> infoHistory = GetHM3GameData()->GetOSD()->GetInfoDisplay()->m_InfoHistory;
    float fYOffset = -55.0f;
    // Port: the PC layout's column, start, row spacing and line width, or the Xbox
    // 360 page's.
    const bool bPcLayout = PortPcLayout();
    const bool bXenon = PortPcMenuXenonBriefing();
    const int32 lRowSpacing = bXenon ? XENON_ROW_SPACING : bPcLayout ? 18
                                                                     : 16;
    const bool bPcWindow = PortPcMenuOriginalLayout();
    const float fXOffset = bXenon ? (m_bShortList ? 8.0f : 38.0f) : !bPcWindow ? 0.0f
        : m_bShortList                                                         ? 10.0f
                                                                               : 70.0f;
    GetHM3GameData()->GetOSD()->GetInfoDisplay()->ShowExclamationMark(false, 10.0f, false);
    GetHM3GameData()->GetOSD()->GetInfoDisplay()->ShowTickoffMark(false, 10.0f);
    if (m_bShortList) {
        fYOffset = bPcLayout ? -46.0f : -45.0f;
    }
    if (bXenon)
        fYOffset = m_bShortList ? -18.0f : -32.0f;
    int8 i = 0;
    uint8 iCurrentInfoIdx = 0;
    for (; i < (m_bShortList && infoHistory.Count() != 0 ? 4 : 13); i++) {
        if (iCurrentInfoIdx == infoHistory.Count())
            break;
        V2 v2OffsetPos;
        v2OffsetPos[0] = fXOffset;
        v2OffsetPos[1] = fYOffset + static_cast<float>(i * lRowSpacing);
        V2 v2LocalPos;
        v2add(v2LocalPos, v2Pos, v2OffsetPos);
        ZInfoDisplay::sInfoStruct infoStruct = infoHistory[iCurrentInfoIdx];
        ZColorSet *pColorSet;
        switch (infoStruct.eType) {
        case ZInfoDisplay::IT_Info:
            pColorSet = g_pGameData->GetMenuElements()->GetColorSet("Info");
            break;
        case ZInfoDisplay::IT_Hint:
            pColorSet = g_pGameData->GetMenuElements()->GetColorSet("Hint");
            break;
        default:
            pColorSet = g_pGameData->GetMenuElements()->GetColorSet("Warning");
            break;
        }
        m_apInfoText[iCurrentInfoIdx] = pResourceManager->GetTextGroup(v2LocalPos, pColorSet, pParent, 1 << ZWINOBJ::TYPE_Background, ZResourceManager::FT_MENU, true, ZResourceManager::ELEFT);
        m_apInfoText[iCurrentInfoIdx]->SetLineSpacing(-8);
        SetLineWidth(m_apInfoText[iCurrentInfoIdx], bXenon ? FullLineWidth(350) : bPcWindow ? 260
                                                                                            : 330);
        zstring szTmp = infoStruct.pText;
        szTmp.to_upper();
        m_apInfoText[iCurrentInfoIdx]->SetText(szTmp.c_str());
        int8 iNumLines = GetNumberOfLines(m_apInfoText[iCurrentInfoIdx]);
        if (iNumLines >= 2 && iNumLines <= 4) {
            if (m_bShortList && 4 - iNumLines < i) {
                m_apInfoText[iCurrentInfoIdx]->SetText("");
            }
            i += iNumLines - 1;
        }
        iCurrentInfoIdx++;
    }
    return ElementLink;
}

// Port copy of 0x003cefd8: ZHM3BriefingDetail::Setup (1912 bytes) (src/hitman3/gui/menu/elements/briefingmenu.cpp)
//
// PC 0x00686c30: in the PC's own window the details column is 258 to the right
// (PS2 218), the text beside a picture has 10 lines (PS2 9), and the text and the
// line over it are 2 further left.
ZGUIElementLink PortHM3BriefingDetail::PortSetup(float *v2Pos, ZResourceManager *pResourceManager, ZWINGROUP *pParent)
{
    ZGUIElementLink ElementLink = IGUIElement::Setup(v2Pos, pResourceManager, pParent);
    ZLevelLinking *pLevelLinking = GetHM3GameData()->GetLevelLinking();
    ZHM3BriefingControl *pControl = GetHM3GameData()->GetBriefingControl();
    ZWINGROUP *&m_pWhoOrWhat = this->*OBM_PRIVATE(BriefingDetailWhoOrWhat);
    ZWINGROUP *&m_pPic = this->*OBM_PRIVATE(BriefingDetailPic);
    ZWINGROUP *&m_pDetails = this->*OBM_PRIVATE(BriefingDetailDetails);
    // Port: the numbers of the PC's own briefing window.
    const bool bPcWindow = PortPcMenuOriginalLayout();
    // Port: the Xbox 360 page has room for 8 lines under a picture, and its DETAILS
    // panel starts at 470.
    const bool bXenon = PortPcMenuXenonBriefing();
    zstring szLocaleKey;
    zstring szPictureName;
    zstring szObjectiveNumber;
    zstring szTmp;
    bool bM04Hack = pLevelLinking->GetCurrentLevelName() && strcmp(pLevelLinking->GetCurrentLevelName(), "M04") == 0;
    V2 v2LocalPos;
    V2 v2WhoOrWhatPos;
    v2copy(v2LocalPos, v2Pos);
    ZColorSet *pColorSetGreen = g_pGameData->GetMenuElements()->GetColorSet("Green");
    ZColorSet *pColorSetYellow = g_pGameData->GetMenuElements()->GetColorSet("Yellow");
    szObjectiveNumber = g_pGameData->GetMenuElements()->GetXMLGUISystem()->GetTopWindow()->GetTopSubWindow()->GetName();
    int iObjectiveNum = atoi(szObjectiveNumber.c_str());
    if (*pControl->GetChangedObjectivePath(iObjectiveNum)) {
        szObjectiveNumber = pControl->GetChangedObjectivePath(iObjectiveNum);
    }
    if (bM04Hack && (iObjectiveNum == 2 || iObjectiveNum == 5 || iObjectiveNum == 6)) {
        szPictureName = szObjectiveNumber;
    } else {
        szPictureName.format("%sPicture", szObjectiveNumber.c_str());
    }
    v2LocalPos[0] += 4.0f;
    v2LocalPos[1] -= 8.0f;
    m_pPic = pResourceManager->GetGraphic(v2LocalPos, m_pColorSet, pParent, szPictureName.c_str(), ZResourceManager::ELEFT, -1);
    if (bPcWindow)
        v2LocalPos[0] -= 2.0f;
    if (m_pPic) {
        v2LocalPos[1] += 98.0f;
    } else {
        v2LocalPos[1] += 32.0f;
    }
    v2copy(v2WhoOrWhatPos, v2LocalPos);
    if (m_pPic) {
        v2WhoOrWhatPos[0] += 80.0f;
    }
    v2WhoOrWhatPos[1] -= 20.0f;
    m_pWhoOrWhat = pResourceManager->GetTextGroup(v2WhoOrWhatPos, pColorSetGreen, pParent, 1 << ZWINOBJ::TYPE_Background, ZResourceManager::FT_MENU, true, ZResourceManager::ELEFT);
    if (*pControl->GetChangedObjectivePath(iObjectiveNum)) {
        szLocaleKey.format("%s/MissionObjectives/%s/WhoOrWhat", pLevelLinking->GetCurrentLevelName(), pControl->GetChangedObjectivePath(iObjectiveNum));
    } else {
        szLocaleKey.format("%s/MissionObjectives/%d/WhoOrWhat", pLevelLinking->GetCurrentLevelName(), iObjectiveNum);
    }
    if (g_pEngineData->m_pLocaleResources->HasResource(szLocaleKey.c_str())) {
        szTmp = g_pEngineData->m_pLocaleResources->GetResourceText("", szLocaleKey.c_str());
        szTmp.to_upper();
        m_pWhoOrWhat->SetText(szTmp.c_str());
    }
    szLocaleKey.format("/%s/MissionObjectives/%s/ObjectiveDetail", pLevelLinking->GetCurrentLevelName(), szObjectiveNumber.c_str());
    if (m_pTextSlider) {
        m_pTextSlider->SetColorSet(pColorSetYellow);
        m_pTextSlider->Setup(v2LocalPos, pResourceManager, pParent);
        if (m_pPic) {
            m_pTextSlider->SetMaxNumOfLinesInUse(bXenon ? 8 : bPcWindow ? 10
                                                                        : 9);
        } else {
            m_pTextSlider->SetMaxNumOfLinesInUse(12);
        }
        m_pTextSlider->SetText(g_pEngineData->m_pLocaleResources->GetResourceText("", szLocaleKey.c_str()));
    }
    szTmp = AppendDetail(szObjectiveNumber.c_str(), "Height");
    szTmp += AppendDetail(szObjectiveNumber.c_str(), "Weight");
    szTmp += AppendDetail(szObjectiveNumber.c_str(), "Hair");
    szTmp += AppendDetail(szObjectiveNumber.c_str(), "Age");
    v2LocalPos[0] = v2Pos[0] + (bXenon ? 291.0f : bPcWindow ? 258.0f
                                                            : 218.0f);
    v2LocalPos[1] = v2Pos[1] + 28.0f;
    m_pDetails = pResourceManager->GetTextGroup(v2LocalPos, pColorSetGreen, pParent, 1 << ZWINOBJ::TYPE_Background, ZResourceManager::FT_MENU, true, ZResourceManager::ELEFT);
    if (!szTmp.empty()) {
        szTmp.to_upper();
        m_pDetails->SetLineSpacing(-5);
        m_pDetails->SetText(szTmp.c_str());
    }
    return ElementLink;
}

// Port copy of 0x003d0568: ZHM3HintDetail::Setup (916 bytes) (src/hitman3/gui/menu/elements/briefingmenu.cpp)
//
// The line width is the game's 200 except on the Xbox 360's page, whose text has
// 250 (the Width="500" of its other texts).
ZGUIElementLink PortHM3HintDetail::PortSetup(float *v2Pos, ZResourceManager *pResourceManager, ZWINGROUP *pParent)
{
    ZGUIElementLink ElementLink = IGUIElement::Setup(v2Pos, pResourceManager, pParent);
    ZLevelLinking *pLevelLinking = GetHM3GameData()->GetLevelLinking();
    ZWINGROUP *&m_pText = this->*OBM_PRIVATE(HintDetailText);
    zstring szLocaleKey;
    zstring szIntelNumber;
    zstring szTmp;
    V2 v2LocalPos;
    v2LocalPos[0] = v2Pos[0] + 2.0f;
    v2LocalPos[1] = v2Pos[1] + 5.0f;
    ZColorSet *pColorSetYellow = g_pGameData->m_pMenuElements->GetColorSet("Yellow");
    m_pText = pResourceManager->GetTextGroup(v2LocalPos, pColorSetYellow, pParent, 1 << ZWINOBJ::TYPE_Background, ZResourceManager::FT_TEXT, true, ZResourceManager::ELEFT);
    szIntelNumber = g_pGameData->GetMenuElements()->GetXMLGUISystem()->GetTopWindow()->GetTopSubWindow()->GetName();
    const char *pStr = szIntelNumber.c_str();
    while (pStr && *pStr && (*pStr < '0' || '9' < *pStr))
        pStr++;
    int lIntelNumber = atoi(pStr);
    if (!pLevelLinking->IsIntelBought(static_cast<char>(lIntelNumber)))
        szLocaleKey = "/AllLevels/Interface/BuyIntel";
    else
        szLocaleKey.format("/%s/MissionObjectives/Hints/%s", pLevelLinking->GetCurrentLevelName(), szIntelNumber.c_str());
    // Port: the text's width on the Xbox 360's page.
    SetLineWidth(m_pText, PortPcMenuXenonBriefing() ? FullLineWidth(250) : 200);
    SetLineSpace(m_pText, -5);
    m_pText->SetText(g_pEngineData->m_pLocaleResources->GetResourceText("", szLocaleKey.c_str()));
    return ElementLink;
}

// Port copy of 0x003d1758: ZHM3TrainingInfo::Invalidate (792 bytes) (src/hitman3/gui/menu/elements/briefingmenu.cpp)
//
// PC 0x00685e10: the hint is 540 wide (PS2 480) in the PC's own 640-wide window.
void ZHM3TrainingInfo::Invalidate()
{
    ZColorSet *pColorSetWhite = g_pGameData->GetMenuElements()->GetColorSet("White");
    ZStackArrayInsert<30, ZInfoDisplay::sInfoStruct, TIMETYPE> infoHistory = GetHM3GameData()->GetOSD()->GetInfoDisplay()->m_InfoHistory;
    ReleaseResources(m_pResourceManager);
    if (infoHistory.m_lNrEntries) {
        GetHM3GameData()->GetOSD()->GetInfoDisplay()->ShowExclamationMark(false, 10.0f, false);
        GetHM3GameData()->GetOSD()->GetInfoDisplay()->ShowTickoffMark(false, 10.0f);
        ZInfoDisplay::sInfoStruct infoStruct = infoHistory[GetHM3GameData()->GetBriefingControl()->m_iCurrentHint];
        if (infoStruct.iSRef) {
            m_iSoundToPlay = infoStruct.iSRef;
            m_iSoundDelay = 5;
        } else {
            m_iSoundToPlay = 0;
        }
        int i = 0;
        GetHM3GameData()->GetOSD()->EnableOSDElement(infoStruct.eActiveOsdElement);
        V2 v2HeaderPos;
        char pHeader[64];
        char pText[1024];
        v2HeaderPos[0] = m_v2DefaultPos[0] + 18.0f;
        v2HeaderPos[1] = m_v2DefaultPos[1] - 24.0f;
        while (infoStruct.pText[i] != '\n') {
            pHeader[i] = infoStruct.pText[i];
            i++;
            if (infoStruct.pText[i] == '\n' || !(i < 63))
                break;
        }
        pHeader[i] = 0;
        i++;
        if (i < 64) {
            zstring szUpper;
            m_pHeader = m_pResourceManager->GetTextGroup(v2HeaderPos, pColorSetWhite, m_pParent, 1 << ZWINOBJ::TYPE_Background, ZResourceManager::FT_MENU, true, ZResourceManager::ELEFT);
            GetHM3GameData()->ZStringToUpper(szUpper, pHeader);
            m_pHeader->SetText(szUpper.c_str());
            m_pHeader->SetLineSpacing(-7);
            strcpy(pText, infoStruct.pText + i);
        } else {
            strcpy(pText, infoStruct.pText);
        }
        m_pInfoText = m_pResourceManager->GetTextGroup(m_v2DefaultPos, pColorSetWhite, m_pParent, 1 << ZWINOBJ::TYPE_Background, ZResourceManager::FT_MENU, true, ZResourceManager::ELEFT);
        // Port: the width in the PC's own training window.
        SetLineWidth(m_pInfoText, PortPcMenuOriginalLayout() ? 540 : 480);
        m_pInfoText->SetLineSpacing(-7);
        m_pInfoText->SetText(pText);
    }
}

// Port copy of 0x003ca44c: ZHM3InventoryMenu::UpdateItemView (1180 bytes) (src/hitman3/gui/menu/elements/inventorymenu.cpp)
//
// The items turn lower the more lines the picture has, as the panel under them keeps
// its size in pixels. The PS2's picture always has 448.
void ZHM3InventoryMenu::UpdateItemView()
{
    V3 p0;
    V3 p1;
    V3 v0;
    M33 m0;
    float fCamY = 50.0f;
    // Port: the lines of the PC's picture when the panel is drawn at its size.
    float fLines = static_cast<float>(g_pSysInterface->m_lResolution[1]);
    PortPcInventoryLines(&fLines);
    float fResolutionOffset = (fLines - 448.0f) / 30.0f + -5.0f;
    zmath::vset(p0, 0.0f, fCamY, 140.0f);
    zmath::vset(p1, 0.0f, fResolutionOffset, 0.0f);
    vsub(v0, p1, p0);
    vnorm(v0);
    createmat(m0, v0, 0);
    if (m_pItemViewCamera) {
        m_pItemViewCamera->SetMatPos(m0, p0);
        m_pItemViewCamera->SetFOV(fCamY);
    }
    float fStep = static_cast<float>(g_pSysInterface->m_fActualTime - m_fSwitchTime) * 0.8f;
    if (m_lDir != 0) {
        for (uint32 i = 0; i < m_InventoryEntryList.Count(); i++) {
            sInventoryEntry *pEntry = &m_InventoryEntryList[i];
            int32 lDirSign = (m_lDir > 0) ? 1 : -1;
            pEntry->m_fCurrentAngle += lDirSign * fStep;
            if (m_lDir > 0 && pEntry->m_fNextAngle <= pEntry->m_fCurrentAngle || m_lDir < 0 && pEntry->m_fCurrentAngle <= pEntry->m_fNextAngle) {
                for (uint32 j = 0; j < m_InventoryEntryList.Count(); j++) {
                    V3 vSize;
                    V3 vCen;
                    pEntry = &m_InventoryEntryList[j];
                    pEntry->m_fCurrentAngle = pEntry->m_fNextAngle;
                    CalcCurrentPosition(pEntry->m_v3Position, m_fRadius, pEntry->m_fNextAngle);
                    if (pEntry->m_p3DItem) {
                        ZGUITool::GetCenSize(pEntry->m_p3DItem, vCen, vSize);
                        vsub(pEntry->m_v3Position, vCen);
                        pEntry->m_p3DItem->SetPos(pEntry->m_v3Position);
                    }
                }
                m_lDir -= lDirSign;
                m_bTurning = false;
                m_fLastFrame = g_pSysInterface->m_fActualTime;
                break;
            }
            CalcCurrentPosition(pEntry->m_v3Position, m_fRadius, pEntry->m_fCurrentAngle);
            if (pEntry->m_p3DItem) {
                V3 vSize;
                V3 vCen;
                ZGUITool::GetCenSize(pEntry->m_p3DItem, vCen, vSize);
                vsub(pEntry->m_v3Position, vCen);
                pEntry->m_p3DItem->SetPos(pEntry->m_v3Position);
            }
        }
        if (!m_bTurning && m_lDir != 0)
            SpinCircle(true);
    } else {
        float fElapsed = g_pSysInterface->m_fActualTime - m_fLastFrame;
        sInventoryEntry *pEntry = &m_InventoryEntryList[m_lCurrentFocused];
        m_fLastFrame = g_pSysInterface->m_fActualTime;
        V3 vRotX;
        vreset(vRotX);
        if (pEntry->m_p3DItem) {
            if (m_lCurrentFocused != m_lOldFocused) {
                pEntry->m_p3DItem->GetMat(m_RotMat);
                m_lOldFocused = m_lCurrentFocused;
            }
            zmath::vset(vRotX, 0.0f, fElapsed, 0.0f);
            mrot(m_RotMat, vRotX);
            pEntry->m_p3DItem->SetMat(m_RotMat);
        }
    }
    if (!m_pItemViewCamera->IsActive())
        m_pItemViewCamera->ActivateCam();
}

// Port copy of 0x003cac28: ZHM3InventoryMenu::UpdateItemInfo (2712 bytes) (src/hitman3/gui/menu/elements/inventorymenu.cpp)
//
// PC 0x006815f0: the item description is 300 wide (PS2 360), at the same (76, 36).
void ZHM3InventoryMenu::UpdateItemInfo()
{
    // ZHM3InventoryMenu::CalculateItemPositions skips m_fCurrentAngle for the
    // eHM3SECancel entry, leaving uninitialized stack bytes (e.g. 0xcdcdcdcd =
    // -4.316e+08f). In SpinCircle, garbage + fAdd == garbage in float32, so
    // UpdateItemView hits m_fCurrentAngle <= m_fNextAngle on the first frame
    // and snaps the carousel instead of animating. Setup calls UpdateItemInfo
    // right after InitInventoryList before setting m_bInitialized.
    if (!m_bInitialized) {
        const uint32 lCount = m_InventoryEntryList.Count();
        for (uint32 i = 0; i < lCount; i++) {
            sInventoryEntry &Entry = m_InventoryEntryList[i];
            if (Entry.m_eSpecEntry == eHM3SECancel) {
                const uint32 lOffset = (i + lCount - m_lCurrentFocused) % lCount;
                Entry.m_fCurrentAngle = 6.2831855f / lCount * lOffset + 1.5707964f;
                Entry.m_fNextAngle = Entry.m_fCurrentAngle;
            }
        }
    }
    sInventoryEntry *pEntry = 0;
    if (m_InventoryEntryList.Count() != 0) {
        pEntry = &m_InventoryEntryList[m_lCurrentFocused];
    }
    if (!pEntry) {
        return;
    }
    bool bIsShootingWeapon = ZHM3ItemTool::IsShootingWeapon(pEntry->m_eItemType);
    bool bHasDescription = false;
    zstring szLocale;
    zstring szType;
    const char *pszAllLevelsItems = "AllLevels/Items/";
    const char *pszAllLevelsInterface = "AllLevels/Interface/";
    for (int i = 0; i < NUM_OF_TEXTOBJ; i++) {
        m_apText[i]->SetText("");
        if (i >= AMMOLEFT) {
            m_apTypeText[i - AMMOLEFT]->SetText("");
        }
        m_pDescription->SetText("");
    }
    ZHM3ItemWeapon *pWeapon = 0;
    if (bIsShootingWeapon) {
        if (IsGeomType<ZHM3ItemWeapon>(pEntry->m_pItem)) {
            pWeapon = static_cast<ZHM3ItemWeapon *>(pEntry->m_pItem);
        }
    }
    for (int i = 0; i < NUM_OF_TEXTOBJ; i++) {
        szLocale.clean();
        switch (i) {
        case ITEMNAME:
            if (pEntry->m_eSpecEntry == eHM3SECancel) {
                szLocale.format("%s%s", pszAllLevelsInterface, "Cancel");
            } else {
                szLocale.format("%s%s/%s", pszAllLevelsItems, ZHM3ItemTool::GetHM3ItemName(pEntry->m_eItemType), "Shortname");
                if (!g_pEngineData->m_pLocaleResources->HasResource(szLocale.c_str())) {
                    szLocale.format("%s%s/%s", pszAllLevelsItems, ZHM3ItemTool::GetHM3ItemName(pEntry->m_eItemType), "Longname");
                }
            }
            break;
        case ITEMELABORATION:
            V3 pos;
            GetRightPosOfTextGroup(m_apText[ITEMNAME], pos, 5);
            m_apText[i]->SetPos(pos);
            if (pEntry->m_eSpecEntry == eHM3SEHolster) {
                szLocale.format("%s%s", pszAllLevelsInterface, "Holster");
            } else if (pEntry->m_eSpecEntry == eHM3SEUse) {
                szLocale.format("%s%s", pszAllLevelsInterface, "Use");
            } else if (pEntry->m_eSpecEntry == eHM3SESuitCase && IsGeomType<ZHM3ItemContainer>(pEntry->m_pItem)) {
                ZHM3ItemContainer *pContainer = static_cast<ZHM3ItemContainer *>(pEntry->m_pItem);
                const REFTAB *pRtContainedItems = pContainer->GetContainedItems();
                if (pRtContainedItems && pRtContainedItems->Count() != 0) {
                    szLocale.format("%s%s", pszAllLevelsInterface, "Unpack");
                }
            } else {
                szLocale.format("%s%s/%s", pszAllLevelsItems, ZHM3ItemTool::GetHM3ItemName(pEntry->m_eItemType), "Type");
                if (!g_pEngineData->m_pLocaleResources->HasResource(szLocale.c_str())) {
                    szLocale.clean();
                }
            }
            break;
        case AMMOLEFT:
            szLocale.format("%s%s/%s", pszAllLevelsItems, ZHM3ItemTool::GetHM3ItemName(pEntry->m_eItemType), "Description");
            if (g_pEngineData->m_pLocaleResources->HasResource(szLocale.c_str())) {
                bHasDescription = true;
            } else {
                szType.clean();
                szLocale.clean();
                if (pWeapon) {
                    szType.format("%s%s", pszAllLevelsInterface, "AmmoLeft");
                    int32 iNumAmmo = 0;
                    ZHM3ItemWeapon *pWeapon = static_cast<ZHM3ItemWeapon *>(pEntry->m_pItem);
                    ZHM3ItemAmmo *pAmmo = GetHM3GameData()->GetHitman()->GetInventoryAmmoFor(pWeapon);
                    if (pAmmo) {
                        iNumAmmo = pAmmo->GetNrProjectiles();
                    }
                    ZHitman3 *pHitman = GetHM3GameData()->GetHitman();
                    if (pHitman->IsDualWeaponsEquipped()) {
                        pWeapon = static_cast<ZHM3ItemWeapon *>(pHitman->GetRHandWeapon());
                        ZHM3ItemWeapon *pLeft = static_cast<ZHM3ItemWeapon *>(pHitman->GetLHandWeapon());
                        if (pWeapon) {
                            iNumAmmo += pWeapon->GetProjectilesInMagazine();
                        }
                        if (pLeft) {
                            iNumAmmo += pLeft->GetProjectilesInMagazine();
                        }
                    } else {
                        iNumAmmo += pWeapon->GetProjectilesInMagazine();
                    }
                    szLocale.format("%d", iNumAmmo);
                } else {
                    if (pEntry->m_eItemType == eHM3NoType) {
                        bHasDescription = false;
                    } else {
                        szLocale.format("%s%s/%s", pszAllLevelsItems, ZHM3ItemTool::GetHM3ItemName(pEntry->m_eItemType), "Longname");
                        if (g_pEngineData->m_pLocaleResources->HasResource(szLocale.c_str())) {
                            bHasDescription = true;
                        }
                    }
                }
            }
            break;
        case AMMO:
            szType.format("%s%s", pszAllLevelsInterface, "AmmoType");
            if (ZHM3ItemTool::IsCustomWeapon(pEntry->m_eItemType)) {
                ZWeaponUpgradeUtils upgradeUtils;
                EUpgradeType upgradeType;
                bool bFirst = true;
                while (upgradeUtils.GetNextEnabledUpgrade(pEntry->m_eItemType, upgradeType, bFirst)) {
                    bFirst = false;
                    if (striwcmp(upgradeUtils.UpgradeTypeToName(upgradeType), "Ammo*") != 0) {
                        continue;
                    }
                    szLocale.format("%s%s/%s", pszAllLevelsItems, ZHM3ItemTool::GetHM3ItemName(pEntry->m_eItemType), upgradeUtils.UpgradeTypeToName(upgradeType));
                    break;
                }
            }
            if (szLocale.empty()) {
                szLocale.format("%s%s/%s", pszAllLevelsItems, ZHM3ItemTool::GetHM3ItemName(pEntry->m_eItemType), "Caliber");
            }
            break;
        case CAPACITY:
            szType.format("%s%s", pszAllLevelsInterface, "Capacity");
            if (pWeapon) {
                if (pWeapon->GetAmmoTemplate()) {
                    szLocale.format("%d", pWeapon->GetProjectilesPerMagazine());
                }
            }
            break;
        case LENGTH:
            szType.format("%s%s", pszAllLevelsInterface, "Length");
            szLocale.format("%s%s/%s", pszAllLevelsItems, ZHM3ItemTool::GetHM3ItemName(pEntry->m_eItemType), "Length");
            break;
        case WEIGHT:
            szType.format("%s%s", pszAllLevelsInterface, "Weight");
            szLocale.format("%s%s/%s", pszAllLevelsItems, ZHM3ItemTool::GetHM3ItemName(pEntry->m_eItemType), "Weight");
            break;
        case CONCEALABLE:
            szType.format("%s%s", pszAllLevelsInterface, "Concealable");
            if (pWeapon->GetItemTemplate()->GetItemSize() == ITEMSIZE_SMALL) {
                szLocale.format("%s%s", pszAllLevelsInterface, "Yes");
            } else {
                szLocale.format("%s%s", pszAllLevelsInterface, "No");
            }
            break;
        case TWOHANDED:
            szType.format("%s%s", pszAllLevelsInterface, "TwoHanded");
            if (pWeapon->GetItemTemplate()->GetItemHands() == IH_TWOHANDED || ZHM3ItemTool::GetHM3Type(pEntry->m_pItem) == eHM3CustomHardballerPickup) {
                szLocale.format("%s%s", pszAllLevelsInterface, "Yes");
            } else {
                szLocale.format("%s%s", pszAllLevelsInterface, "No");
            }
            break;
        }
        if (i >= AMMOLEFT && bIsShootingWeapon && !bHasDescription) {
            V3 pos;
            if (!szType.empty()) {
                m_apTypeText[i - AMMOLEFT]->SetText(g_pEngineData->m_pLocaleResources->GetResourceText("", szType.c_str()));
            } else {
                m_apTypeText[i - AMMOLEFT]->SetText("");
            }
            GetRightPosOfTextGroup(m_apTypeText[i - AMMOLEFT], pos, 5);
            m_apText[i]->SetPos(pos);
        }
        if (!szLocale.empty()) {
            if (bHasDescription) {
                V2 v2OffsetPos;
                V2 v2LocalPos;
                v2OffsetPos[0] = 76.0f;
                v2OffsetPos[1] = 36.0f;
                v2add(v2LocalPos, m_v2DefaultPos, v2OffsetPos);
                // Port: the PC layout's width.
                SetLineWidth(m_pDescription, PortPcLayout() ? FullLineWidth(300) : 360);
                SetLineSpace(m_pDescription, -4);
                m_pDescription->SetPos(v2LocalPos[0], v2LocalPos[1], 0.0f);
                if (pEntry->m_eItemType == eHM3Binoculars) {
                    sSuitcaseItem suitcaseItem;
                    if (GetHM3GameData()->GetLevelLinking()->GetSuitcaseItem(pEntry->m_eItemType, suitcaseItem) && (suitcaseItem.lUpgradeMask & (1 << IU_IMPROVED_BINOCULAR_OPTICS))) {
                        zstring szUpgrade;
                        szUpgrade.clean();
                        szUpgrade.format("%s%s/%s", pszAllLevelsItems, "Equip_ImprovedBinocularOptics", "Description");
                        if (g_pEngineData->m_pLocaleResources->HasResource(szUpgrade.c_str())) {
                            szLocale = szUpgrade;
                        }
                    }
                }
                m_pDescription->SetText(g_pEngineData->m_pLocaleResources->GetResourceText("", szLocale.c_str()));
            } else {
                m_apText[i]->SetText(g_pEngineData->m_pLocaleResources->GetResourceText("", szLocale.c_str()));
            }
        } else {
            m_apText[i]->SetText("");
        }
        if (i < AMMOLEFT) {
            continue;
        }
        if (bHasDescription || !bIsShootingWeapon) {
            break;
        }
    }
}

void LowerPrio(ZWINGROUP *pWingroup, uint8 iLower);

// Port copy of 0x003c77a8: ZUpgradeSelector::SWeaponUpgrade::Setup (760 bytes) (src/hitman3/gui/menu/elements/weaponupgradeselector.cpp)
//
// The number and the tier's squares show through openings in the artwork. The Xbox
// 360's are closer to the picture.
void ZUpgradeSelector::SWeaponUpgrade::Setup(float *v2Pos, zstring Background, zstring Icon,
    ZResourceManager *pResourceManager, ZWINGROUP *pParent, zstring Tier, bool bAddRedOverlay)
{
    const bool bXenon = PortPcMenuXenonPremiss();
    if (!m_pParent) {
        m_pParent = pResourceManager->GetWingroup(pParent);
        V3 v3Pos;
        zmath::vset(v3Pos, v2Pos[0], v2Pos[1]);
        m_pParent->SetPos(v3Pos);
    }
    ZColorSet ColorSet;
    if (!m_pText) {
        V2 v2TextPos = { bXenon ? 50.0f : 52.0f, bXenon ? 9.0f : -2.0f };
        m_pText = pResourceManager->GetTextGroup(v2TextPos, &ColorSet, m_pParent, 1 << ZWINOBJ::TYPE_Normal,
            ZResourceManager::FT_MENU, false, ZResourceManager::ECENTER);
        for (ZBaseGeom *pBaseGeom = m_pText->m_pGroupFirst; pBaseGeom; pBaseGeom = pBaseGeom->Next()) {
            ZGEOM *pGeom = pBaseGeom->m_pExtraGeom;
            if (IsGeomType<ZLINEOBJ>(pGeom))
                static_cast<ZWINOBJ *>(pGeom)->SetPriority(8);
        }
        LowerPrio(m_pText, 6);
    } else {
        m_pText->Hide(false);
    }
    V2 v2ObjPos = { 0.0f, 0.0f };
    pResourceManager->ReleaseGraphic(m_apGraphic[BACKGROUND]);
    pResourceManager->ReleaseGraphic(m_apGraphic[ICON]);
    pResourceManager->ReleaseGraphic(m_apGraphic[TIER]);
    pResourceManager->ReleaseGraphic(m_apGraphic[RED_OVERLAY]);
    m_apGraphic[BACKGROUND] = pResourceManager->GetGraphic(v2ObjPos, &ColorSet, m_pParent, Background.c_str(),
        ZResourceManager::ELEFT, -1);
    LowerPrio(m_apGraphic[BACKGROUND], 7);
    m_apGraphic[ICON] = pResourceManager->GetGraphic(v2ObjPos, &ColorSet, m_pParent, Icon.c_str(),
        ZResourceManager::ELEFT, -1);
    LowerPrio(m_apGraphic[ICON], 7);
    if (!m_apGraphic[FRAME]) {
        m_apGraphic[FRAME] = pResourceManager->GetGraphic(v2ObjPos, &ColorSet, m_pParent, "FrameGray*",
            ZResourceManager::ELEFT, -1);
    }
    LowerPrio(m_apGraphic[FRAME], 9);
    m_apGraphic[RED_OVERLAY] = 0;
    if (bAddRedOverlay) {
        m_apGraphic[RED_OVERLAY] = pResourceManager->GetGraphic(v2ObjPos, &ColorSet, m_pParent, "RedOverlay*",
            ZResourceManager::ELEFT, -1);
    }
    LowerPrio(m_apGraphic[RED_OVERLAY], 9);
    v2ObjPos[1] = bXenon ? 52.0f : 63.0f;
    v2ObjPos[0] = 22.0f;
    m_apGraphic[TIER] = pResourceManager->GetGraphic(v2ObjPos, &ColorSet, m_pParent, Tier.c_str(),
        ZResourceManager::ELEFT, -1);
    LowerPrio(m_apGraphic[TIER], 7);
}

// Port copy of 0x003c5a80: ZUpgradeInfo::Setup (1088 bytes) (src/hitman3/gui/menu/elements/upgradeinfo.cpp)
//
// Below the name the lines are three quarters as far apart on the Xbox 360's page: the
// price is then on the dotted line of its artwork.
ZGUIElementLink ZUpgradeInfo::Setup(float *v2Pos, ZResourceManager *pResourceManager, ZWINGROUP *pParent)
{
    m_pResourceManager = pResourceManager;
    m_pParent = pResourceManager->GetWingroup(pParent);
    m_pParent->SetPos(v2Pos[0], v2Pos[1], 0.0f);

    V2 av2Pos[NUM_OF_TEXTOBJ];
    av2Pos[NAME][0] = 60.0f;
    av2Pos[NAME][1] = 30.0f;
    av2Pos[DESCRIPTION_HEADER][0] = static_cast<float>(m_iUpgradeInfoOffset);
    av2Pos[DESCRIPTION_HEADER][1] = 30.0f;
    av2Pos[TIER][0] = 410.0f;
    av2Pos[TIER][1] = 30.0f;
    av2Pos[INFO1][0] = static_cast<float>(m_iUpgradeInfoOffset);
    av2Pos[INFO1][1] = 53.0f;
    av2Pos[INFO2][0] = static_cast<float>(m_iUpgradeInfoOffset);
    av2Pos[INFO2][1] = 73.0f;
    av2Pos[INF03][0] = static_cast<float>(m_iUpgradeInfoOffset);
    av2Pos[INF03][1] = 93.0f;
    av2Pos[INFO4][0] = static_cast<float>(m_iUpgradeInfoOffset);
    av2Pos[INFO4][1] = 113.0f;
    av2Pos[INFO5][0] = static_cast<float>(m_iUpgradeInfoOffset);
    av2Pos[INFO5][1] = 133.0f;
    av2Pos[INFO6][0] = static_cast<float>(m_iUpgradeInfoOffset);
    av2Pos[INFO6][1] = 133.0f;
    av2Pos[INFO7][0] = 110.0f;
    av2Pos[INFO7][1] = 90.0f;
    if (PortPcMenuXenonPremiss()) {
        for (V2 &v2Text : av2Pos)
            v2Text[1] = 30.0f + (v2Text[1] - 30.0f) * 0.75f;
    }

    for (int i = 0; i < NUM_OF_TEXTOBJ; ++i) {
        ZColorSet *pColorSet = m_pColorSet;
        ZResourceManager::EAlignment eAlignment = ZResourceManager::ELEFT;
        if (i < static_cast<unsigned int>(INFO1))
            pColorSet = m_pHeaderColorSet;
        if (i == INFO7) {
            pColorSet = m_pNonBuyableColorSet;
            eAlignment = ZResourceManager::ECENTER;
        }
        m_apText[i] = pResourceManager->GetTextGroup(av2Pos[i], pColorSet, m_pParent, 1 << ZWINOBJ::TYPE_Normal, m_eFontType, m_bShadow, eAlignment);
    }

    m_iUpgradeInFocus = m_pUpgradeInterface->m_iFocus;
    m_iUpgradeState = m_pUpgradeInterface->m_pWeaponUpgrade->GetState(m_iUpgradeInFocus);

    zstring s3dGroup = m_pUpgradeInterface->m_pWeaponUpgrade->Get3dGroup();
    REF rGroup = CComRead(g_pEngineData->GetSceneCom(), s3dGroup.c_str());
    m_pUpgradeGroup = static_cast<ZGROUP *>(ZGEOM::RefToPtr(rGroup));
    m_pUpgradeCam = m_pResourceManager->GetMenu3DCam();

    V3 v3ParentPos;
    pParent->GetPos(v3ParentPos);
    V2 v2ViewPortPos = {
        v3ParentPos[0] + v2Pos[0] + m_v2ViewPortPos[0],
        v3ParentPos[1] + v2Pos[1] + m_v2ViewPortPos[1],
    };
    m_pUpgradeCam->SetViewPort(v2ViewPortPos, m_v2ViewPortSize);
    m_pUpgradeCam->ClearBackground(m_bShowViewSpace);
    m_pUpgradeCam->m_pCamera->GetPos(m_v3CamPos);
    m_pUpgradeCam->m_pCamera->GetMat(m_v3CamM33);

    m_apText[INFO7]->SetText(g_pEngineData->m_pLocaleResources->GetResourceText("AllLevels/Interface", "NotAvailable"));
    zstring sText;
    g_pGameData->InsertIconsInText(sText, g_pEngineData->m_pLocaleResources->GetResourceText("AllLevels/Interface", "UpgradeDescription"), false);
    m_apText[DESCRIPTION_HEADER]->SetText(sText.c_str());

    SetupTextGraphic();

    return ZGUIElementLink(400.0f, 150.0f);
}

// The training hint's PREVIOUS and NEXT. Their window releases their buttons
// back to the resource manager's pool before it closes, so the focus can stay
// on a pooled button whose control id still names the element; the next menu
// key (scrolling the inventory after closing the hint) then reaches the
// element with no button. Port: a released element ignores the key.
//
// Both receive every key (ZNavigator::readParams, pcmouseoverridesdl.cpp). A
// controller's Left and Right step through the hints whatever has the focus, as
// on the consoles. The arrow keys move the focus instead, unless nothing has it:
// a controller's step to the last hint clears it. Select steps for the button in
// focus only, with every device: a finger sends it while the controller's
// controls are in use.
static bool TrainingHintStep(IGUIElement *pButton, eZWUserEvents eEvent, eZWUserEvents eDirection)
{
    IGUIElement *pFocus = GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->GetElementInFocus();
    if (eEvent == eZW_SELECT)
        return pFocus == pButton;
    return eEvent == eDirection && (g_pSysInterface->m_bUseGameController || !pFocus);
}

// Port copy of 0x003d0cc4: ZHM3TrainingPrev::Click (336 bytes) (src/hitman3/gui/menu/elements/briefingmenu.cpp)
void ZHM3TrainingPrev::Click(eZWUserEvents eEvent, int32 iSubCommand, ZXMLGUISystem *pGUI)
{
    if (!m_pButton || !m_pButton->IsEnabled())
        return;
    ZStackArrayInsert<30, ZInfoDisplay::sInfoStruct, TIMETYPE> infoHistory = GetHM3GameData()->GetOSD()->GetInfoDisplay()->m_InfoHistory;
    if (!TrainingHintStep(this, eEvent, eZW_LEFT))
        return;
    if (++ZHM3NextPrev::m_iCurrentIdx == static_cast<int32>(infoHistory.m_lNrEntries) - 1) {
        GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->SetFocus();
        m_pButton->Disable();
        ZHM3NextPrev::m_bNextTakeFocus = true;
    }
    m_iOldIdx = ZHM3NextPrev::m_iCurrentIdx;
    GetHM3GameData()->GetBriefingControl()->SetCurrentHint(ZHM3NextPrev::m_iCurrentIdx);
    GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->GetTopWindow()->Invalidate();
}

// Port copy of 0x003d1094: ZHM3TrainingNext::Click (240 bytes) (src/hitman3/gui/menu/elements/briefingmenu.cpp)
void ZHM3TrainingNext::Click(eZWUserEvents eEvent, int32 iSubCommand, ZXMLGUISystem *pGUI)
{
    if (!m_pButton || !m_pButton->IsEnabled())
        return;
    if (!TrainingHintStep(this, eEvent, eZW_RIGHT))
        return;
    if (--ZHM3NextPrev::m_iCurrentIdx == 0) {
        GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->SetFocus();
        m_pButton->Disable();
        ZHM3NextPrev::m_bPrevTakeFocus = true;
    }
    m_iOldIdx = ZHM3NextPrev::m_iCurrentIdx;
    GetHM3GameData()->GetBriefingControl()->SetCurrentHint(ZHM3NextPrev::m_iCurrentIdx);
    GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->GetTopWindow()->Invalidate();
}
