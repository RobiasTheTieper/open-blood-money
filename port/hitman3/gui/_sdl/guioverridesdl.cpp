// The GUI's port behaviour: the PC version's weapon quick keys and cheat menu key.
// Kept out of the game source (port/overrides.json, docs/development/port/overrides.md).
#include "engine/geomsextend/zfactoryproducer.h"
#include "hitman3/gui/gui.h"
#include "engine/eventsbase/postfilter.h"
#include "engine/serializerlib/serializerstream.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "hitman3/gui/osd.h"
#include "hitman3/gui/osdsound.h"
#include "hitman3/gui/ingamemenus.h"
#include "hitman3/characters/zhitman3.h"
#include "engine/enginedata/gamedata.h"
#include "engine/zwindows/xmlinterface/system/menuelements.h"
#include "engine/zwindows/xmlinterface/system/xmlguisystem.h"
#include "engine/zwindows/xmlinterface/windows/windowinterface.h"
#include "engine/globals/globals.h"
#include "engine/system/sysinput.h"
#include "hitman3/gui/menu/elements/inventorymenu.h"
#include "hitman3/camera/hm3camera.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/audio/soundengine/sound.h"
#include "engine/system/_sdl/inputportsdl.h"
#include "hitman3/gui/_sdl/menuportsdl.h"
#include "engine/mods/_sdl/modlua.h"
#include "engine/system/actions_new.h"
#include "engine/system/_sdl/portoverride.h"

// The copied game code below switches on enums without every value, as the game does.
#pragma GCC diagnostic ignored "-Wswitch"

// Port copy of ZGui::ClassFrameUpdate (src/hitman3/gui/gui.cpp, 0x003b5350).
void ZGui::ClassFrameUpdate()
{
    ZOSD *pOSD = GetHM3GameData()->GetOSD();
    if (!pOSD) {
        return;
    }
    static bool s_bPrevEsc = false;
    const bool bEscNow = InputVideoSkipKey();
    const bool bEscPressed = bEscNow && !s_bPrevEsc;
    s_bPrevEsc = bEscNow;
    UpdateBackSkip();
    pOSD->ForceUpdateEntryList();
    if (m_pPF && m_pPFSet && m_fPFBlending != 0.0f) {
        if (m_fPFBlending > 0.0f) {
            m_fPFBlend += g_pSysInterface->m_fActualTimeDelta * 5.0f;
            if (m_fPFBlend >= 1.0f) {
                m_fPFBlend = 1.0f;
                m_fPFBlending = 0.0f;
            }
        } else {
            m_fPFBlend -= g_pSysInterface->m_fActualTimeDelta * 5.0f;
            if (m_fPFBlend <= 0.0f) {
                m_fPFBlend = 0.0f;
                m_fPFBlending = 0.0f;
            }
        }
        m_pPFSet->SetfPriorityBlend(m_fPFBlend);
        if (g_pEngineData->IsPaused()) {
            m_pPF->FrameUpdate();
        }
    }
    // Port: allow pressing Esc (or Start on controller) while 47 is dying
    // (last-stand slow-mo OR post-death ragdoll/cutscene) to immediately open
    // the pause / mission-failed menu and restart without waiting.
    ZHitman3 *pHitman = GetHM3GameData()->GetHitman();
    if (pHitman && (pHitman->m_bDeathSequenceActive || pHitman->IsDead()) && !m_bOutgameMenus) {
        if (MenusClosed()) {
            UpdateMenusClosedActions();
            const bool bOpen = g_pSysInterface->m_bUseGameController ? IngameMenu() : bEscPressed;
            if (bOpen) {
                SysInput::instance->ResetTables(false);
                if (pHitman->IsDead()) {
                    g_pSysInterface->Reset_TimeMultiplier_Lock();
                    g_pSysInterface->Set_TimeMultiplier(1.0f);
                    if (ZHM3LevelControl *pLevelControl = GetHM3GameData()->GetLevelControl()) {
                        pLevelControl->MissionFailed("AllLevels/Interface/MissionFailed/HitmanDied");
                    }
                } else {
                    g_pEngineData->PauseScene(true);
                    MenuOpened(true, eHM3IngameMenu);
                    GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->ActivateMenu("IngameMenu", true);
                }
                SkipNextIngameMenu();
            }
        } else {
            UpdateMenusOpenActions();
            if (m_sUIState.bIngameMenuOpen && IngameMenu() && g_pSysInterface->m_bUseGameController) {
                GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->CloseWindow(true);
                g_pEngineData->PauseScene(false);
            }
        }
        return;
    }
    if (GetHM3GameData()->GetHitman()->IsInCutsequence() ||
        (GetHM3GameData()->GetHitman()->IsDoingLinkActions() &&
            !GetHM3GameData()->GetHitman()->IsIngameMenusAllowed())) {
        if (GetHM3GameData()->GetHitman()->IsReloadingOnProgress()) {
            if (MenusClosed()) {
                UpdateMenusClosedActions();
                if (ActionMenuFast()) {
                    ZActionMenuBase::sActionEntry AEntry = pOSD->ActionFast();
                    if (AEntry.m_eActionType == ZHM3ActionControl::eOpenDoor || AEntry.m_eActionType == ZHM3ActionControl::eCloseDoor) {
                        GetHM3GameData()->GetHitman()->SetCurrentAction(static_cast<ZHM3ActionControl::EHM3Action>(AEntry.m_eActionType));
                        GetHM3GameData()->GetHitman()->SetCurrentZAction(AEntry.pAction);
                        GetHM3GameData()->GetHitman()->SetCurrentActionObject(AEntry.pActionObject);
                        GetHM3GameData()->GetHitman()->ActOnCurrentAction();
                    }
                }
            }
        }
        m_bWasInCutSequence = true;
        return;
    }
    if (m_bWasInCutSequence) {
        m_bWasInCutSequence = false;
        m_vMenuClosedTimeInDisabledMode = m_fMenuClosedTime = g_pSysInterface->m_fActualTime;
    }
    if (!IsPauseGameAllowed()) {
        return;
    }
    if (m_bDisabled) {
        if (m_vMenuClosedTimeInDisabledMode != 0.0f && m_vMenuClosedTimeInDisabledMode + 0.4f < g_pSysInterface->m_fActualTime) {
            m_vMenuClosedTimeInDisabledMode = 0.0f;
        }
        if (m_vMenuClosedTimeInDisabledMode != 0.0f) {
            return;
        }
        if (IsMapOpen() && ConsumeSkipDialog()) {
            pOSD->ShowMap(false);
            return;
        }
        if (GetHM3GameData()->GetHitman()->IsInCloset() ||
            GetHM3GameData()->GetHitman()->IsKeyholeCamera()) {
            if (MenusClosed()) {
                UpdateMenusClosedActions();
                if (IngameMenu()) {
                    g_pEngineData->PauseScene(true);
                    MenuOpened(true, eHM3IngameMenu);
                    GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->ActivateMenu("IngameMenu", true);
                } else if (Briefing()) {
                    if (static_cast<REF>(CComRead(g_pEngineData->GetSceneCom(), "BriefingMenu"))) {
                        g_pEngineData->PauseScene(true);
                        if (GetHM3GameData()->GetLevelLinking()->GetCurrentLevelName() &&
                            !strcmp(GetHM3GameData()->GetLevelLinking()->GetCurrentLevelName(), "M00")) {
                            GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->ActivateMenu("TrainingBriefing", true);
                            GetHM3GameData()->GetBriefingControl()->SetCurrentHint(0);
                        } else {
                            GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->ActivateMenu("MissionBriefing", true);
                        }
                        MenuOpened(true, eHM3BriefingMenu);
                    }
                } else if (MapOpen() && !GetHM3GameData()->GetHitman()->IsKeyholeCamera() && !m_bMapDisabled) {
                    pOSD->ShowMap(true);
                    pOSD->DrawOSD(false, false, false);
                } else if (ActionMenuOpen()) {
                    if (pOSD->ShowActionMenu(true)) {
                        m_sUIState.bActionMenuOpen = true;
                    }
                } else if (ActionMenuFast()) {
                    ZActionMenuBase::sActionEntry AEntry = pOSD->ActionFast();
                    if (AEntry.m_eActionType != ZHM3ActionControl::eCancel) {
                        if (AEntry.m_eActionType == ZHM3ActionControl::eExitKeyhole || AEntry.m_eActionType == ZHM3ActionControl::eExitCloset) {
                            ZHitman3 *pHitman = GetHM3GameData()->GetHitman();
                            pHitman->SetCurrentAction(static_cast<ZHM3ActionControl::EHM3Action>(AEntry.m_eActionType));
                            pHitman->SetCurrentZAction(AEntry.pAction);
                            pHitman->SetCurrentActionObject(AEntry.pActionObject);
                            if (!pHitman->ActOnCurrentAction()) {
                                if (pHitman->GetCurrentZAction())
                                    pHitman->OperateObject(pHitman->GetCurrentZAction());
                            }
                        }
                    }
                }
            } else {
                UpdateMenusOpenActions();
                if (m_sUIState.bBriefingOpen) {
                    if (Briefing()) {
                        if (strcmp(GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->GetTopWindow()->GetName(), "MissionBriefing")) {
                            MenuOpened(false, eHM3BriefingMenu);
                        }
                        GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->CloseWindow(true);
                        g_pEngineData->PauseScene(false);
                    }
                }
                if (m_sUIState.bActionMenuOpen) {
                    if (ActionMenuClose()) {
                        ZActionMenuBase::sActionEntry AEntry = pOSD->ActionGetFocused();
                        if (AEntry.m_eActionType != ZHM3ActionControl::eCancel) {
                            if (AEntry.m_eActionType == ZHM3ActionControl::eExitKeyhole || AEntry.m_eActionType == ZHM3ActionControl::eExitCloset) {
                                ZHitman3 *pHitman = GetHM3GameData()->GetHitman();
                                pHitman->SetCurrentAction(static_cast<ZHM3ActionControl::EHM3Action>(AEntry.m_eActionType));
                                pHitman->SetCurrentZAction(AEntry.pAction);
                                pHitman->SetCurrentActionObject(AEntry.pActionObject);
                                if (!pHitman->ActOnCurrentAction()) {
                                    if (pHitman->GetCurrentZAction())
                                        pHitman->OperateObject(pHitman->GetCurrentZAction());
                                }
                            }
                        }
                        m_sUIState.bActionMenuOpen = false;
                        pOSD->ShowActionMenu(false);
                    } else if (MenuDown()) {
                        pOSD->ActionMenuDown();
                    } else if (MenuUp()) {
                        pOSD->ActionMenuUp();
                    }
                }
                if (m_sUIState.bIngameMenuOpen) {
                    if (IngameMenu()) {
                        GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->CloseWindow(true);
                        g_pEngineData->PauseScene(false);
                    }
                }
            }
            m_fMenuClosedTime = g_pSysInterface->m_fActualTime;
        }
        return;
    }
    if (m_fMenuClosedTime != 0.0f && m_fMenuClosedTime + 0.4f < g_pSysInterface->m_fActualTime) {
        m_fMenuClosedTime = 0.0f;
    }
    if (m_fMenuClosedTime != 0.0f) {
        return;
    }
    if (m_bOutgameMenus) {
        return;
    }
    bool bIsTRCOpen = GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->IsTRCWindowOpen();
    if (MenusClosed()) {
        UpdateMenusClosedActions();
        if (Holster() && !m_bInventoryDisabled) {
            m_pInventoryMenu->Holster();
        } else if (InventoryMenuOpen() && !m_bInventoryDisabled && !GetHM3GameData()->GetHitman()->IsDoingLinkActions()) {
            if (HasOtherThanAmmo()) {
                MenuOpened(true, eHM3InventoryMenu);
                GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->ActivateMenu("InventoryMenu", true);
            }
        } else if (PickupFast() && !GetHM3GameData()->GetHitman()->IsDoingLinkActions()) {
            ZAction *pAction = pOSD->PickupFast();
            if (pAction) {
                GetHM3GameData()->GetHitman()->OperateObject(pAction);
            }
        } else if (ActionMenuFast() && !GetHM3GameData()->GetHitman()->IsDoingLinkActions() &&
            g_pSysInterface->FrameTime > m_fContMenuCloseTime + 0.5f) {
            m_fContMenuCloseTime = 0.0f;
            ZActionMenuBase::sActionEntry AEntry = pOSD->ActionFast();
            if (AEntry.m_eActionType != ZHM3ActionControl::eCancel) {
                ZHitman3 *pHitman = GetHM3GameData()->GetHitman();
                if (AEntry.m_eActionType == ZHM3ActionControl::ePlaceItem || AEntry.m_eActionType == ZHM3ActionControl::eRetrieveItem) {
                    bool bPlaceAction = AEntry.m_eActionType != ZHM3ActionControl::eRetrieveItem;
                    if (pOSD->ShowContainerMenu(true, bPlaceAction, static_cast<ZItemContainer *>(AEntry.pActionObject))) {
                        pOSD->SetDisplayedContainerAction(AEntry.pAction);
                        m_sUIState.bContainerMenuOpen = true;
                        m_fContMenuOpenTime = g_pSysInterface->FrameTime;
                    } else {
                        m_sUIState.bContainerMenuOpen = false;
                        pOSD->SetDisplayedContainerAction(0);
                    }
                } else if (AEntry.m_eActionType == ZHM3ActionControl::ePlace || AEntry.m_eActionType == ZHM3ActionControl::eRetrieve) {
                    pHitman->SetCurrentAction(static_cast<ZHM3ActionControl::EHM3Action>(AEntry.m_eActionType));
                    pHitman->SetCurrentZAction(0);
                    pHitman->SetCurrentActionObject(0);
                    pHitman->SetItemContainer(static_cast<ZItemContainer *>(AEntry.pActionObject));
                    pHitman->SetPlaceRetrieveItem(AEntry.pExtra);
                    pHitman->ActOnCurrentAction();
                } else {
                    pHitman->SetCurrentAction(static_cast<ZHM3ActionControl::EHM3Action>(AEntry.m_eActionType));
                    pHitman->SetCurrentZAction(AEntry.pAction);
                    pHitman->SetCurrentActionObject(AEntry.pActionObject);
                    if (!pHitman->ActOnCurrentAction()) {
                        if (pHitman->GetCurrentZAction())
                            pHitman->OperateObject(pHitman->GetCurrentZAction());
                    }
                }
            }
        } else if (PickupMenuOpen() && !GetHM3GameData()->GetHitman()->IsDoingLinkActions()) {
            if (pOSD->ShowPickupMenu(true)) {
                m_sUIState.bPickupOpen = true;
            }
        } else if (MapOpen() && GetHM3GameData()->GetHitman()->IsIngameMenusAllowed() && !m_bMapDisabled) {
            pOSD->ShowMap(true);
            pOSD->DrawOSD(false, false, false);
        } else if (Briefing()) {
            if (static_cast<REF>(CComRead(g_pEngineData->GetSceneCom(), "BriefingMenu"))) {
                g_pEngineData->PauseScene(true);
                MenuOpened(true, eHM3BriefingMenu);
                if (GetHM3GameData()->GetLevelLinking()->GetCurrentLevelName() &&
                    !strcmp(GetHM3GameData()->GetLevelLinking()->GetCurrentLevelName(), "M00")) {
                    GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->ActivateMenu("TrainingBriefing", true);
                    GetHM3GameData()->GetBriefingControl()->SetCurrentHint(0);
                } else {
                    GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->ActivateMenu("MissionBriefing", true);
                }
            }
        } else if (IngameMenu()) {
            g_pEngineData->PauseScene(true);
            MenuOpened(true, eHM3IngameMenu);
            GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->ActivateMenu("IngameMenu", true);
        } else if (ActionMenuOpen() && !GetHM3GameData()->GetHitman()->IsDoingLinkActions() &&
            g_pSysInterface->FrameTime > m_fContMenuCloseTime + 0.5f) {
            if (pOSD->ShowActionMenu(true)) {
                m_sUIState.bActionMenuOpen = true;
            }
        } else if (m_menusClosed.m_bCheatsMenu) {
            // Port: the cheat menu is the built-in cheats mod's.
            PortModCheatMenuRequested();
        } else {
            PortWeaponQuickKey(PortWeaponCycle());
        }
        return;
    }
    UpdateMenusOpenActions();
    if (m_sUIState.bInventoryOpen) {
        if (!bIsTRCOpen) {
            if (InventoryMenuClose() || m_pInventoryMenu->GetForcedCancel()) {
                GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->CloseWindow(true);
            }
        } else {
            m_pInventoryMenu->SetForcedCancel();
        }
        return;
    }
    if (m_sUIState.bPickupOpen && !bIsTRCOpen) {
        if (PickupMenuClose()) {
            ZActionMenuBase::sActionEntry entry = pOSD->PickupGetFocused();
            if (entry.pAction) {
                GetHM3GameData()->GetHitman()->OperateObject(entry.pAction);
            }
            pOSD->ShowPickupMenu(false);
            m_sUIState.bPickupOpen = false;
        } else if (MenuDown()) {
            pOSD->PickupDown();
        } else if (MenuUp()) {
            pOSD->PickupUp();
        }
        return;
    }
    if (m_sUIState.bMapOpen && !bIsTRCOpen) {
        if (MapClose()) {
            pOSD->ShowMap(false);
        }
        return;
    }
    if (m_sUIState.bBriefingOpen && Briefing() && !bIsTRCOpen) {
        if (strcmp(GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->GetTopWindow()->GetName(), "MissionBriefing") &&
            strcmp(GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->GetTopWindow()->GetName(), "TrainingBriefing")) {
            MenuOpened(false, eHM3BriefingMenu);
        }
        GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->CloseWindow(true);
        g_pEngineData->PauseScene(false);
        return;
    }
    if (m_sUIState.bIngameMenuOpen && IngameMenu() && !bIsTRCOpen) {
        // Port: on PC keyboard/mouse, Escape is bound to ZW_CANCEL (which pops
        // one submenu at a time and closes the top-level IngameMenu on keydown),
        // so ignore IngameMenu's fasttap release to avoid double-popping.
        // On a gamepad, Start still closes the pause menu directly.
        if (g_pSysInterface->m_bUseGameController) {
            GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->CloseWindow(true);
            g_pEngineData->PauseScene(false);
        }
        return;
    }
    if (m_sUIState.bActionMenuOpen && !m_sUIState.bContainerMenuOpen) {
        if (ActionMenuClose() || bIsTRCOpen) {
            if (!bIsTRCOpen) {
                ZHitman3 *pHitman = GetHM3GameData()->GetHitman();
                ZActionMenuBase::sActionEntry AEntry = pOSD->ActionGetFocused();
                if (AEntry.m_eActionType != ZHM3ActionControl::eCancel) {
                    if (AEntry.m_eActionType == ZHM3ActionControl::ePlaceItem || AEntry.m_eActionType == ZHM3ActionControl::eRetrieveItem) {
                        bool bPlaceAction = AEntry.m_eActionType != ZHM3ActionControl::eRetrieveItem;
                        if (pOSD->ShowContainerMenu(true, bPlaceAction, static_cast<ZItemContainer *>(AEntry.pActionObject))) {
                            m_sUIState.bContainerMenuOpen = true;
                            pOSD->SetDisplayedContainerAction(AEntry.pAction);
                            m_fContMenuOpenTime = g_pSysInterface->FrameTime;
                            m_sUIState.bActionMenuOpen = false;
                            pOSD->ShowActionMenu(false);
                        } else {
                            m_sUIState.bContainerMenuOpen = false;
                            pOSD->SetDisplayedContainerAction(0);
                        }
                        return;
                    } else if (AEntry.m_eActionType == ZHM3ActionControl::ePlace || AEntry.m_eActionType == ZHM3ActionControl::eRetrieve) {
                        pHitman->SetCurrentAction(static_cast<ZHM3ActionControl::EHM3Action>(AEntry.m_eActionType));
                        pHitman->SetCurrentZAction(0);
                        pHitman->SetCurrentActionObject(0);
                        pHitman->SetItemContainer(static_cast<ZItemContainer *>(AEntry.pActionObject));
                        pHitman->SetPlaceRetrieveItem(AEntry.pExtra);
                        pHitman->ActOnCurrentAction();
                    } else {
                        pHitman->SetCurrentAction(static_cast<ZHM3ActionControl::EHM3Action>(AEntry.m_eActionType));
                        pHitman->SetCurrentZAction(AEntry.pAction);
                        pHitman->SetCurrentActionObject(AEntry.pActionObject);
                        if (!pHitman->ActOnCurrentAction()) {
                            if (pHitman->GetCurrentZAction())
                                pHitman->OperateObject(pHitman->GetCurrentZAction());
                        }
                    }
                } else {
                    g_pGameData->GetAudioOSDInterface().StopCurrentSound();
                    g_pGameData->GetAudioOSDInterface().PlaySound(OSDSND_Cancel);
                }
            }
            m_sUIState.bActionMenuOpen = false;
            pOSD->ShowActionMenu(false);
        } else if (MenuDown()) {
            pOSD->ActionMenuDown();
        } else if (MenuUp()) {
            pOSD->ActionMenuUp();
        }
        return;
    }
    if (m_sUIState.bContainerMenuOpen) {
        if (bIsTRCOpen) {
            ForceCloseContainerMenu(pOSD);
            return;
        }
        if (PickupFast()) {
            ZAction *pAction = pOSD->PickupFast();
            if (pAction) {
                pOSD->SetForceCloseContainerMenu(true);
                GetHM3GameData()->GetHitman()->OperateObject(pAction);
            }
        }
        if (ContainerMenuClose() && g_pSysInterface->FrameTime > m_fContMenuOpenTime + 0.5f) {
            ZHitman3 *pHitman = GetHM3GameData()->GetHitman();
            ZContainerMenu::sContainerEntry CEntry = pOSD->ContainerGetFocused();
            if (CEntry.m_eActionType != ZHM3ActionControl::eCancel) {
                pHitman->SetCurrentAction(static_cast<ZHM3ActionControl::EHM3Action>(CEntry.m_eActionType));
                pHitman->SetCurrentZAction(0);
                pHitman->SetCurrentActionObject(0);
                pHitman->SetItemContainer(CEntry.pItemContainer);
                pHitman->SetPlaceRetrieveItem(CEntry.pItem);
                pHitman->ActOnCurrentAction();
            }
            m_fContMenuOpenTime = 0.0f;
            m_fContMenuCloseTime = g_pSysInterface->FrameTime;
            m_sUIState.bContainerMenuOpen = false;
            pOSD->ShowContainerMenu(false, true, 0);
            pOSD->SetDisplayedContainerAction(0);
            if (m_sUIState.bActionMenuOpen) {
                m_sUIState.bActionMenuOpen = false;
                pOSD->ShowActionMenu(false);
            }
        } else if (pOSD->GetForceCloseContainerMenu()) {
            ForceCloseContainerMenu(pOSD);
        } else if (MenuDown()) {
            pOSD->ContainerMenuDown();
        } else if (MenuUp()) {
            pOSD->ContainerMenuUp();
        }
    }
}

// The GUI's key table with the PC version's map: the weapon quick keys take 1 to
// 7, so the pause without OSD moves to 8. Port copy of GuiControl (src/hitman3/gui/zguiinputcontrol.cpp).
const char *GuiControl =
    "HMControl={CycleInventory=tap(kb,i);"
    "Holster=fasttap(ms,right);"
    "IMOSanitycheck=tap(ms,right);"
    "InventoryMenuOpen=holddown(ms,right);"
    "InventoryMenuClose=release(ms,right);"
    "MenuRight=tap(kb,right);"
    "MenuLeft=tap(kb,left);"
    "MenuUp=|tap(ms,wheelup) tap(kb,up);"
    "MenuDown=|tap(ms,wheeldown) tap(kb,down);"
    "Stick1h=ana(gc,leftx);"
    "Stick1v=ana(gc,lefty);"
    "PickupFast=fasttap(kb,spc);"
    "PickupMenuOpen=holddown(kb,spc);"
    "PickupMenuClose=release(kb,spc);"
    "ActionMenuFast=fasttap(kb,e);"
    "ActionMenuOpen=holddown(kb,e);"
    "ActionMenuClose=release(kb,e);"
    "IngameMenu=fasttap(kb,esc);"
    // The PC version's map: the weapon quick keys take 1 to 7, so the pause
    // without OSD moves to 8.
    "PauseNoOSD=fasttap(kb,8);"
    "CycleCCs=tap(kb,1);"
    "CyclePistols=tap(kb,2);"
    "CycleSmgs=tap(kb,3);"
    "CycleAssaultRifles=tap(kb,4);"
    "CycleSnipers=tap(kb,5);"
    "CycleBinoculars=tap(kb,6);"
    "CycleCoins=tap(kb,7);"
    "CheatsMenu=fasttap(kb,c);"
    "CheatsMenuGC=seq(tap(gc,left1),tap(gc,right1),tap(gc,right2));"
    "Briefing=tap(kb,b);"
    "Map=tap(kb,m);"
    "Back=tap(kb,esc);"
    "Accept=tap(kb,e);"
    "Enter=tap(kb,return);"
    "MouseClick=tap(ms,left);"
    "ContainerMenuClose=release(kb,e);"
    "ScopeHolster=release(ms,right);"
    "};";

// The PC version's weapon quick keys.
static Action::ZHandle a_aWeaponCycles[] = {
    Action::ZHandle("CycleCCs"),
    Action::ZHandle("CyclePistols"),
    Action::ZHandle("CycleSmgs"),
    Action::ZHandle("CycleAssaultRifles"),
    Action::ZHandle("CycleSnipers"),
    Action::ZHandle("CycleBinoculars"),
    Action::ZHandle("CycleCoins"),
};

// The PC version's quick key tapped this frame, 0 (melee) to 6 (coin), or 7.
int32 PortWeaponCycle()
{
    for (int32 i = 0; i != static_cast<int32>(sizeof(a_aWeaponCycles) / sizeof(a_aWeaponCycles[0])); i++) {
        if (a_aWeaponCycles[i].Digital())
            return i;
    }
    return 7;
}
