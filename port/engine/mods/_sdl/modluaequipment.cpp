// Items, outfits and weapons for Lua: the scene's item templates and spawning
// them (obm.world), 47's inventory and outfit (obm.player), NPC outfits and
// weapons, and the cause of a death that actor_killed reports.

#include "engine/mods/_sdl/modluastate.h"
#include "hitman3/background/hm3hmas.h"

// --- Item classes ---

// What an item is, as a mod tells kill methods and loot apart.
const char *ModItemClassName(EHM3ItemType eType)
{
    switch (eType) {
    case eHM3CC_FiberWire_01:
        return "fiber_wire";
    case eHM3CC_Syringe_Poison_01:
    case eHM3CC_Syringe_HeartAttack_01:
    case eHM3CCSyringeHeartAttack:
    case eHM3Poison:
    case eHM3ItemPoison:
        return "poison";
    case eHM3CC_Syringe_Anastetic_01:
    case eHM3CloseCombatChloroform:
    case eHM3Rifle_Airrifle_Tranquilizer_01:
    case eHM3CC_StunGun_01:
    case eHM3ItemBottleEther:
        return "sedative";
    case eHM3RemoteBomb:
    case eHM3ItemPyroFlaskExplodes01:
        return "explosive";
    case eHM3CustomHardballer:
    case eHM3CustomHardballerPickup:
    case eHM3Gun_Browning_01:
    case eHM3Gun_DesertEagle_01:
    case eHM3Gun_HKusp_01:
    case eHM3Gun_HKusp_Silenced_01:
    case eHM3Gun_Mauser_01:
    case eHM3Gun_PropMauser_01:
    case eHM3Gun_NailGun_01:
    case eHM3Gun_SixShooter_01:
    case eHM3Gun_StubNosed_01:
    case eHM3Gun_Taurus_01:
    case eHM3Gun_Albino_01:
    case eHM3ItemGunMauser01:
    case eHM3GunSnubNosed01:
        return "pistol";
    case eHM3CustomSMG:
    case eHM3SMG_FamaeSAF_01:
    case eHM3SMG_MP5_01:
    case eHM3SMG_MP7_01:
    case eHM3SMG_RugerMP9_01:
    case eHM3SMG_SteyrTMP_01:
        return "smg";
    case eHM3CustomMG:
    case eHM3Rifle_Airrifle_01_unused:
    case eHM3Rifle_Enfield_01:
    case eHM3Rifle_FN2000_01:
    case eHM3Rifle_M14_01:
    case eHM3Rifle_SG552_01:
        return "rifle";
    case eHM3CustomSG:
    case eHM3Rifle_Remington_01:
        return "shotgun";
    case eHM3CustomSniper:
    case eHM3Sniper:
    case eHM3SniperRifle_Browning_01:
    case eHM3SniperRifle_Dragunov_01:
    case eHM3SniperRifle_SakoTRG_01:
        return "sniper";
    case eHM3CC_BaseballBat_01:
    case eHM3CC_FireExtinguisher_01:
    case eHM3CC_Knife_Bowie_01:
    case eHM3CC_Knife_Butterfly_01:
    case eHM3CC_Knife_Kitchen_01:
    case eHM3CC_Knife_Throwing_01:
    case eHM3CC_NailFile_01:
    case eHM3CC_Pens_01:
    case eHM3CC_PickAxe_01:
    case eHM3CC_Sword_Cane_01:
    case eHM3CC_Sword_Cane_03:
    case eHM3CC_Sword_Marine_01:
    case eHM3CC_HedgeCutter_01:
    case eHM3CC_PitchFork_01:
    case eHM3CloseCombatSword:
    case eHM3CloseCombatGolfclub:
    case eHM3CloseCombatKnife:
    case eHM3CCScythe01:
    case eHM3CCKnifeStiletto01:
    case eHM3CCKnifeMeatCleaver01:
    case eHM3CCHammer:
    case eHM3CCShovel:
    case eHM3ItemKnife:
    case eHM3CCScrewdriver01:
    case eHM3CCSwordCane02:
    case eHM3CC_BaseballBat_Used_01:
    case eHM3CC_FireExtinguisher_Used_01:
    case eHM3CC_Shovel_Used_01:
    case eHM3CC_Hammer_Used_01:
    case eHM3CC_HedgeCutter_Used_01:
    case eHM3CC_PickAxe_Used_01:
    case eHM3CC_Screwdriver_Used_01:
    case eHM3ItemDumbbell:
    case eHM3ItemNailFile:
        return "melee";
    case eHM3Lockpick:
    case eHM3EquipLockPick01:
    case eHM3EquipLockPick02:
    case eHM3EquipLockPick03:
        return "lockpick";
    case eHM3ItemCoin:
        return "coin";
    case eHM3RemoteControl:
        return "detonator";
    case eHM3Key:
    case eHM3M03KeycardLightControlRoom:
    case eHM3M11KeyStorage:
    case eHM3M11KeyCardElevator:
    case eHM3M11KeyOffice:
    case eHM3ItemKeyBoat:
    case eHM3ItemKeyCard:
    case eHM3ItemKeyCard_Cabin_01:
    case eHM3ItemKeyCard_Cabin_02:
    case eHM3ItemKeyCard_Cabin_03:
    case eHM3ItemKeyCard_Cabin_Master_01:
    case eHM3ItemKeyCard_Universal:
    case eHM3ItemKeyCard_WH:
    case eHM3ItemKeyCard_WH_Senior:
    case eHM3ItemKeyClinicCells:
    case eHM3ItemKeyClinicRoom:
    case eHM3ItemKeyCrew:
    case eHM3ItemKeyHelicopter:
    case eHM3ItemKeyMansion:
    case eHM3ItemKeyPoolHouse:
    case eHM3ItemKeySedanLuxury:
    case eHM3ItemKeyStorage01:
    case eHM3ItemKeyCardUniversal02:
    case eHM3ItemKeyCardHitman:
    case eHM3ItemKeyCardAfrikaaner:
    case eHM3ItemKeyCard_Rehab:
    case eHM3ItemKeyCard_RatClub:
    case eHM3ItemKeyCardScientist:
    case eHM3ItemKeyCardSamantha:
    case eHM3ItemKeyCardUniversal_03:
    case eHM3ItemKeyCardUniversal_02:
    case eHM3ItemKeyCardChemist_01:
    case eHM3ItemKeyCardUniversal_04:
    case eHM3ItemKeyCardRoom704:
    case eHM3ItemKeyCardRoom705:
    case eHM3ItemKeyCardRoom706:
    case eHM3ItemKeyCardRoom708:
    case eHM3ItemKeyCardRoom801:
    case eHM3ItemKeyCardRoom807:
        return "key";
    case eHM3Ammo_45ACP_01:
    case eHM3AmmoBlank:
    case eHM3Ammo_DartTranquilizer_01:
    case eHM3Ammo_Magnum_01:
    case eHM3AmmoNailGun:
    case eHM3Ammo_Pistol_01:
    case eHM3Ammo_Prop_Mauser_01:
    case eHM3Ammo_Rifle_01:
    case eHM3Ammo_ShotGun_01:
    case eHM3Ammo_SMG_01:
    case eHM3Ammo_Sniper_01:
    case eHM3AmmoCustomAssaultRifle:
    case eHM3AmmoCustomPistol:
    case eHM3AmmoCustomShotGun:
    case eHM3AmmoCustomSniper:
    case eHM3AmmoCustomSubMachineGun:
    case eHM3Ammo_Magnum_02:
    case eHM3ItemAirgunDarts:
        return "ammo";
    case eHM3ItemVestKevlar:
    case eHM3EquipGogglesNV01:
    case eHM3PainKillers:
    case eHM3Binoculars:
    case eHM3Adrenaline:
    case eHM3EquipKevlarVest01:
    case eHM3EquipFlakVest01:
    case eHM3EquipFlakVest02:
    case eHM3EquipBinocularsNV01:
    case eHM3EquipBinoculars02:
    case eHM3EquipSuitcaseFoilPadded:
        return "equipment";
    case eHM3FoodSausage:
    case eHM3FoodBurger01:
    case eHM3FoodBurger02:
    case eHM3FoodBottleBeer01:
    case eHM3FoodBottleBeer:
    case eHM3FoodGlassWhisky:
    case eHM3FoodBottleEmpty:
    case eHM3FoodBottleCoke:
    case eHM3FoodGlassEmpty:
    case eHM3FoodChickenLeg:
    case eHM3FoodChickenLeg01:
    case eHM3FoodGlassTim01:
    case eHM3ItemItemDonut:
    case eHM3Food_SteakCooked:
    case eHM3M11FoodGlassdrink:
    case eHM3M11Cake:
    case eHM3Pc09H_WeddingCake:
    case eHM3Pc09HWeddingCake:
        return "food";
    case eHM3NoType:
        return "none";
    default:
        if (eType >= eHM3M01Cello && eType <= eHM3M11KeyOffice)
            return "mission";
        if (eType >= eHM3ContainerBeerCase && eType <= eHM3ContainerGiftBox)
            return "container";
        if (eType >= eHM3FoodAphrodiciac && eType <= eHM3FoodSantaPort)
            return "food";
        return "other";
    }
}

// Ammunition templates are the engine's own class, without a game item type.
static const char *ClassOf(EHM3ItemType eType, const char *pszTemplate)
{
    const char *pszClass = ModItemClassName(eType);
    if ((SDL_strcmp(pszClass, "none") == 0 || SDL_strcmp(pszClass, "other") == 0) && pszTemplate &&
        SDL_strncasecmp(pszTemplate, "Ammo_", 5) == 0)
        return "ammo";
    return pszClass;
}

static EHM3ItemType ItemTypeOf(ZGEOM *pGeom)
{
    if (pGeom && IsGeomType<ZItem>(pGeom))
        pGeom = static_cast<ZItem *>(pGeom)->GetItemTemplate();
    return ZHM3Inventory::GetItemType(pGeom);
}

static const char *TemplateNameOf(ZGEOM *pGeom)
{
    if (pGeom && IsGeomType<ZItem>(pGeom))
        pGeom = static_cast<ZItem *>(pGeom)->GetItemTemplate();
    return pGeom ? BaseGeomName(pGeom->m_pBaseGeom) : "";
}

// Fields every item table has: ref, name, template, type and class.
void ModPushItemIdentity(lua_State *L, ZGEOM *pItem)
{
    const EHM3ItemType eType = ItemTypeOf(pItem);
    lua_pushinteger(L, static_cast<lua_Integer>(pItem->GetRef()));
    lua_setfield(L, -2, "ref");
    lua_pushstring(L, BaseGeomName(pItem->m_pBaseGeom));
    lua_setfield(L, -2, "name");
    lua_pushstring(L, TemplateNameOf(pItem));
    lua_setfield(L, -2, "template");
    lua_pushinteger(L, static_cast<lua_Integer>(eType));
    lua_setfield(L, -2, "type");
    lua_pushstring(L, ClassOf(eType, TemplateNameOf(pItem)));
    lua_setfield(L, -2, "class");
}

// The item templates the scene loads: its level items, weapons, equipment and
// ammunition groups, wherever they sit in the scene.
static ZItemTemplate *NextTemplate(const ZBaseGeom **ppBase)
{
    while (*ppBase) {
        ZGEOM *pGeom = (*ppBase)->m_pExtraGeom;
        g_pEngineData->m_pRoot->RecurGetNext(ppBase);
        if (pGeom && IsGeomType<ZItemTemplate>(pGeom))
            return static_cast<ZItemTemplate *>(pGeom);
    }
    return 0;
}

static ZItemTemplate *FindTemplate(const char *pszName)
{
    if (!g_pEngineData || !g_pEngineData->m_pRoot || !pszName || !pszName[0])
        return 0;
    const ZBaseGeom *pBase = g_pEngineData->m_pRoot->m_pBaseGeom;
    while (ZItemTemplate *pTemplate = NextTemplate(&pBase)) {
        if (SDL_strcasecmp(BaseGeomName(pTemplate->m_pBaseGeom), pszName) == 0)
            return pTemplate;
    }
    return 0;
}

// --- Outfits ---

static ZHM3HmAs *OutfitOf(REF rHmAs)
{
    ZGEOM *pGeom = ModRefToGeom(rHmAs);
    return pGeom && IsGeomType<ZHM3HmAs>(pGeom) ? static_cast<ZHM3HmAs *>(pGeom) : 0;
}

const char *ModOutfitName(REF rHmAs)
{
    ZHM3HmAs *pOutfit = OutfitOf(rHmAs);
    return pOutfit ? BaseGeomName(pOutfit->m_pBaseGeom) : "";
}

static ZHM3HmAs *FindOutfit(const char *pszName)
{
    if (!g_pEngineData || !g_pEngineData->m_pRoot)
        return 0;
    for (const ZBaseGeom *pBase = g_pEngineData->m_pRoot->m_pBaseGeom; pBase; g_pEngineData->m_pRoot->RecurGetNext(&pBase)) {
        ZGEOM *pGeom = pBase->m_pExtraGeom;
        if (pGeom && IsGeomType<ZHM3HmAs>(pGeom) && SDL_strcasecmp(BaseGeomName(pBase), pszName) == 0)
            return static_cast<ZHM3HmAs *>(pGeom);
    }
    return 0;
}

static void PushOutfit(lua_State *L, ZHM3HmAs *pOutfit, ZHitman3 *pHitman)
{
    lua_createtable(L, 0, 5);
    lua_pushinteger(L, static_cast<lua_Integer>(pOutfit->GetRef()));
    lua_setfield(L, -2, "ref");
    lua_pushstring(L, BaseGeomName(pOutfit->m_pBaseGeom));
    lua_setfield(L, -2, "name");
    lua_pushinteger(L, pOutfit->GetDisguiseGroup());
    lua_setfield(L, -2, "group");
    lua_pushinteger(L, static_cast<lua_Integer>(pOutfit->m_eDressQuality));
    lua_setfield(L, -2, "quality");
    lua_pushboolean(L, pHitman && pOutfit == pHitman->GetHMAsHM() ? 1 : 0);
    lua_setfield(L, -2, "suit");
}

static int LuaPlayerOutfit(lua_State *L)
{
    ZHM3GameData *pGame = HM3Game();
    ZHitman3 *pHitman = pGame ? pGame->GetHitman() : 0;
    if (!pHitman || !pHitman->GetCurrentSuit()) {
        lua_pushnil(L);
        return 1;
    }
    PushOutfit(L, pHitman->GetCurrentSuit(), pHitman);
    return 1;
}

// Every outfit the scene defines (47's own suit included).
static int LuaWorldOutfits(lua_State *L)
{
    lua_newtable(L);
    if (!g_pEngineData || !g_pEngineData->m_pRoot)
        return 1;
    ZHM3GameData *pGame = HM3Game();
    ZHitman3 *pHitman = pGame ? pGame->GetHitman() : 0;
    int lIndex = 1;
    for (const ZBaseGeom *pBase = g_pEngineData->m_pRoot->m_pBaseGeom; pBase; g_pEngineData->m_pRoot->RecurGetNext(&pBase)) {
        ZGEOM *pGeom = pBase->m_pExtraGeom;
        if (!pGeom || !IsGeomType<ZHM3HmAs>(pGeom))
            continue;
        PushOutfit(L, static_cast<ZHM3HmAs *>(pGeom), pHitman);
        lua_rawseti(L, -2, lIndex++);
    }
    return 1;
}

// set_disguise(ref): 47 takes the outfit at once. ref is an outfit
// (obm.world.outfits), or a person, whose outfit he takes; an outfit name
// works too.
static int LuaPlayerSetDisguise(lua_State *L)
{
    ZHM3GameData *pGame = HM3Game();
    ZHitman3 *pHitman = pGame ? pGame->GetHitman() : 0;
    ZHM3HmAs *pOutfit = 0;
    ZGEOM *pSource = 0;
    if (lua_type(L, 1) == LUA_TSTRING) {
        pOutfit = FindOutfit(lua_tostring(L, 1));
    } else {
        ZGEOM *pGeom = ModRefToGeom(luaL_checkinteger(L, 1));
        if (pGeom && IsGeomType<ZHM3HmAs>(pGeom)) {
            pOutfit = static_cast<ZHM3HmAs *>(pGeom);
        } else if (pGeom && IsGeomType<ZHM3Actor>(pGeom)) {
            pOutfit = OutfitOf(static_cast<ZHM3Actor *>(pGeom)->GetHitmanAs());
            pSource = pGeom;
        }
    }
    const bool bChanged = pHitman && pOutfit && !pHitman->IsChangingClothes();
    if (bChanged)
        pHitman->ChangeIntoNewClothes(pOutfit, pSource, false, 0, 0);
    lua_pushboolean(L, bChanged ? 1 : 0);
    return 1;
}

// --- Item templates and spawning ---

static int LuaWorldItemTemplates(lua_State *L)
{
    lua_newtable(L);
    if (!g_pEngineData || !g_pEngineData->m_pRoot)
        return 1;
    int lIndex = 1;
    const ZBaseGeom *pBase = g_pEngineData->m_pRoot->m_pBaseGeom;
    while (ZItemTemplate *pGeom = NextTemplate(&pBase)) {
        const EHM3ItemType eType = ZHM3Inventory::GetItemType(pGeom);
        lua_createtable(L, 0, 5);
        lua_pushinteger(L, static_cast<lua_Integer>(pGeom->GetRef()));
        lua_setfield(L, -2, "ref");
        lua_pushstring(L, BaseGeomName(pGeom->m_pBaseGeom));
        lua_setfield(L, -2, "name");
        lua_pushinteger(L, static_cast<lua_Integer>(eType));
        lua_setfield(L, -2, "type");
        lua_pushstring(L, ClassOf(eType, BaseGeomName(pGeom->m_pBaseGeom)));
        lua_setfield(L, -2, "class");
        lua_pushboolean(L, IsGeomType<ZItemTemplateWeapon>(pGeom) ? 1 : 0);
        lua_setfield(L, -2, "is_weapon");
        lua_rawseti(L, -2, lIndex++);
    }
    return 1;
}

// spawn_item(template, x, y, z [, yaw]): a new item lying in the world.
static int LuaWorldSpawnItem(lua_State *L)
{
    ZItemTemplate *pTemplate = FindTemplate(luaL_checkstring(L, 1));
    const float vPos[3] = { static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)),
        static_cast<float>(luaL_checknumber(L, 4)) };
    const float fYaw = static_cast<float>(luaL_optnumber(L, 5, 0.0)) * (3.14159265f / 180.0f);
    ZItem *pItem = pTemplate && g_pEngineData ? pTemplate->CreateItem(g_pEngineData->m_pRoot, ITEM_RESOURCE_ID, false, false) : 0;
    if (!pItem) {
        lua_pushnil(L);
        return 1;
    }
    const float fCos = SDL_cosf(fYaw);
    const float fSin = SDL_sinf(fYaw);
    const float m0[9] = { fCos, 0.0f, -fSin, 0.0f, 1.0f, 0.0f, fSin, 0.0f, fCos };
    pItem->SetState(IS_NORMAL, 0);
    pItem->Place(m0, vPos);
    lua_pushinteger(L, static_cast<lua_Integer>(pItem->GetRef()));
    return 1;
}

// --- 47's inventory ---

static int LuaPlayerInventory(lua_State *L)
{
    lua_newtable(L);
    ZHM3GameData *pGame = HM3Game();
    ZHitman3 *pHitman = pGame ? pGame->GetHitman() : 0;
    REFTAB *pInventory = pHitman && pHitman->InitInventoryPtr() ? pHitman->GetInventory() : 0;
    if (!pInventory)
        return 1;
    int lIndex = 1;
    RefRun Run;
    pInventory->RunInitNxtRef(&Run);
    for (REF rItem = pInventory->RunNxtRef(&Run); Run._RunPtr; rItem = pInventory->RunNxtRef(&Run)) {
        ZGEOM *pGeom = ModRefToGeom(rItem);
        if (!pGeom || !IsGeomType<ZItem>(pGeom))
            continue;
        lua_createtable(L, 0, 5);
        ModPushItemIdentity(L, pGeom);
        lua_rawseti(L, -2, lIndex++);
    }
    return 1;
}

static int LuaPlayerRemoveItem(lua_State *L)
{
    ZHM3GameData *pGame = HM3Game();
    ZHitman3 *pHitman = pGame ? pGame->GetHitman() : 0;
    const REF rItem = static_cast<REF>(luaL_checkinteger(L, 1));
    const bool bOwned = pHitman && pHitman->InitInventoryPtr() && pHitman->IsItemInInventory(rItem);
    if (bOwned) {
        pHitman->SendCommand(ZHM3Inventory::s_msgRemoveItemFromInventory, reinterpret_cast<void *>(rItem), 0);
    }
    lua_pushboolean(L, bOwned ? 1 : 0);
    return 1;
}

// --- NPC weapons ---

// set_actor_weapon(ref, template): the person's gun, before or after they
// have drawn one.
static int LuaWorldSetActorWeapon(lua_State *L)
{
    ZGEOM *pGeom = ModRefToGeom(luaL_checkinteger(L, 1));
    ZItemTemplate *pTemplate = FindTemplate(luaL_checkstring(L, 2));
    if (!pGeom || !IsGeomType<ZHM3Actor>(pGeom) || !pTemplate || !IsGeomType<ZItemTemplateWeapon>(pTemplate)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    ZHM3Actor *pActor = static_cast<ZHM3Actor *>(pGeom);
    pActor->SetWeaponTemplate(pTemplate->GetRef());
    if (pActor->flags.bits.m_bWeaponCreated) {
        ZGEOM *pOld = ModRefToGeom(pActor->GetWeapon());
        pActor->ResetWeapon();
        pActor->CreateWeapon();
        if (pOld && IsGeomType<ZItem>(pOld))
            static_cast<ZItem *>(pOld)->SetState(IS_HIDE, 0);
    }
    lua_pushboolean(L, 1);
    return 1;
}

// --- Cause of death ---

// The weapon the level control last credited with a death, per victim
// (ZHM3LevelControl::WeaponUsed: fiber wire, syringes, explosions and the
// level scripts' scripted kills).
struct SWeaponUsed {
    REF rVictim;
    REF rWeapon;
};
static SWeaponUsed s_aWeaponUsed[32];
static int32 s_lWeaponUsedNext = 0;
static int32 s_lFrameHeadShots = 0;

void PortModOnWeaponUsed(REF rWeapon, REF rVictim)
{
    for (int32 i = 0; i < static_cast<int32>(SDL_arraysize(s_aWeaponUsed)); i++) {
        if (s_aWeaponUsed[i].rVictim == rVictim) {
            s_aWeaponUsed[i].rWeapon = rWeapon;
            return;
        }
    }
    s_aWeaponUsed[s_lWeaponUsedNext].rVictim = rVictim;
    s_aWeaponUsed[s_lWeaponUsedNext].rWeapon = rWeapon;
    s_lWeaponUsedNext = (s_lWeaponUsedNext + 1) % static_cast<int32>(SDL_arraysize(s_aWeaponUsed));
}

void ModLuaEquipmentFrameBegin()
{
    s_lFrameHeadShots = ZHM3LevelControl::m_stats.lHeadShots;
}

void ModLuaEquipmentReset()
{
    SDL_zeroa(s_aWeaponUsed);
    s_lWeaponUsedNext = 0;
    s_lFrameHeadShots = ZHM3LevelControl::m_stats.lHeadShots;
}

// { cause, weapon, weapon_class, accident, by_47, headshot, disguise,
// disguise_suit }: cause is the weapon's class (fiber_wire, poison, pistol,
// melee, explosive...), "accident", or "unknown".
void ModPushKillInfo(lua_State *L, ZHM3Actor *pActor)
{
    ZGEOM *pWeapon = 0;
    for (int32 i = 0; i < static_cast<int32>(SDL_arraysize(s_aWeaponUsed)) && !pWeapon; i++) {
        if (s_aWeaponUsed[i].rVictim == pActor->GetRef())
            pWeapon = ModRefToGeom(s_aWeaponUsed[i].rWeapon);
    }
    if (!pWeapon)
        pWeapon = pActor->m_pLastDamageFromWeapon;
    const bool bAccident = pActor->IsAccidentKilled();
    const char *pszClass = pWeapon ? ModItemClassName(ItemTypeOf(pWeapon)) : "";
    ZHM3GameData *pGame = HM3Game();
    ZHitman3 *pHitman = pGame ? pGame->GetHitman() : 0;
    ZHM3HmAs *pSuit = pHitman ? pHitman->GetCurrentSuit() : 0;
    lua_createtable(L, 0, 8);
    lua_pushstring(L, bAccident ? "accident" : (pszClass[0] ? pszClass : "unknown"));
    lua_setfield(L, -2, "cause");
    lua_pushstring(L, pWeapon ? TemplateNameOf(pWeapon) : "");
    lua_setfield(L, -2, "weapon");
    lua_pushstring(L, pszClass);
    lua_setfield(L, -2, "weapon_class");
    lua_pushboolean(L, bAccident ? 1 : 0);
    lua_setfield(L, -2, "accident");
    lua_pushboolean(L, bAccident || pActor->flags.bits.m_bLastDamageWeaponOwnerIsHitman ? 1 : 0);
    lua_setfield(L, -2, "by_47");
    lua_pushboolean(L, ZHM3LevelControl::m_stats.lHeadShots > s_lFrameHeadShots ? 1 : 0);
    lua_setfield(L, -2, "headshot");
    lua_pushstring(L, pSuit ? BaseGeomName(pSuit->m_pBaseGeom) : "");
    lua_setfield(L, -2, "disguise");
    lua_pushboolean(L, pHitman && pSuit == pHitman->GetHMAsHM() ? 1 : 0);
    lua_setfield(L, -2, "disguise_suit");
}

static const luaL_Reg s_aObmWorldEquipmentFunctions[] = {
    { "outfits", LuaWorldOutfits },
    { "item_templates", LuaWorldItemTemplates },
    { "spawn_item", LuaWorldSpawnItem },
    { "set_actor_weapon", LuaWorldSetActorWeapon },
    { 0, 0 }
};

static const luaL_Reg s_aObmPlayerEquipmentFunctions[] = {
    { "outfit", LuaPlayerOutfit },
    { "set_disguise", LuaPlayerSetDisguise },
    { "inventory", LuaPlayerInventory },
    { "remove_item", LuaPlayerRemoveItem },
    { 0, 0 }
};

void ModLuaRegisterEquipment(lua_State *L)
{
    ModLuaAddNamespace(L, "world", s_aObmWorldEquipmentFunctions);
    ModLuaAddNamespace(L, "player", s_aObmPlayerEquipmentFunctions);
}
