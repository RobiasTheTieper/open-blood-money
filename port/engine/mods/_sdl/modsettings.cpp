#include "engine/mods/_sdl/modinternal.h"
#include "engine/system/_sdl/settingssdl.h"

using namespace ModInternal;

// Copies at most lMaxBytes bytes of pszIn without splitting a UTF-8 sequence
// and without control characters.
static void CopySettingString(char *pszOut, size_t lOutSize, const char *pszIn, int32 lMaxBytes)
{
    size_t lLimit = static_cast<size_t>(lMaxBytes);
    if (lLimit + 1 > lOutSize)
        lLimit = lOutSize - 1;
    size_t lOut = 0;
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(pszIn ? pszIn : ""); *p;) {
        size_t lSeq = 1;
        if (*p >= 0xf0)
            lSeq = 4;
        else if (*p >= 0xe0)
            lSeq = 3;
        else if (*p >= 0xc0)
            lSeq = 2;
        bool bComplete = true;
        for (size_t k = 1; k < lSeq; k++) {
            if ((p[k] & 0xc0) != 0x80) {
                bComplete = false;
                break;
            }
        }
        if (!bComplete || (*p >= 0x80 && *p < 0xc0)) {
            p++;
            continue;
        }
        if (*p < 0x20 || *p == 0x7f) {
            p++;
            continue;
        }
        if (lOut + lSeq > lLimit)
            break;
        SDL_memcpy(pszOut + lOut, p, lSeq);
        lOut += lSeq;
        p += lSeq;
    }
    pszOut[lOut] = 0;
}

// The launcher's Settings tabs a setting may name ("tab").
static const char *const s_apszSettingTabs[] = { "display", "graphics", "audio", "gameplay", "controls", "files" };

void ModInternal::ParseSetting(const SModJson *pItem, SModSettingDef &Def, const char *pszKey, SModInfo *pMod)
{
    SDL_zero(Def);
    SDL_strlcpy(Def.szKey, pszKey, sizeof(Def.szKey));
    SDL_strlcpy(Def.szLabel, ModJsonString(pItem, "label", pszKey), sizeof(Def.szLabel));
    SDL_strlcpy(Def.szHelp, ModJsonString(pItem, "help", ""), sizeof(Def.szHelp));
    const char *pszTab = ModJsonString(pItem, "tab", "");
    if (pszTab[0]) {
        for (size_t t = 0; t < SDL_arraysize(s_apszSettingTabs); t++) {
            if (SDL_strcasecmp(pszTab, s_apszSettingTabs[t]) == 0)
                SDL_strlcpy(Def.szTab, s_apszSettingTabs[t], sizeof(Def.szTab));
        }
        if (!Def.szTab[0])
            AppendNotice(pMod, "Unknown settings tab \"%s\"; the setting stays on the mod's card", pszTab);
    }
    SDL_strlcpy(Def.szGroup, ModJsonString(pItem, "group", ""), sizeof(Def.szGroup));
    SDL_strlcpy(Def.szRequires, ModJsonString(pItem, "requires", ""), sizeof(Def.szRequires));
    Def.bHidden = ModJsonBool(pItem, "hidden", false);
    const char *pszType = ModJsonString(pItem, "type", "bool");
    if (SDL_strcasecmp(pszType, "int") == 0) {
        Def.eType = MOD_SETTING_INT;
        Def.dDefaultNum = ModJsonNumber(pItem, "default", 0.0);
        Def.dMin = ModJsonNumber(pItem, "min", 0.0);
        Def.dMax = ModJsonNumber(pItem, "max", 100.0);
        Def.dStep = ModJsonNumber(pItem, "step", 1.0);
    } else if (SDL_strcasecmp(pszType, "float") == 0) {
        Def.eType = MOD_SETTING_FLOAT;
        Def.dDefaultNum = ModJsonNumber(pItem, "default", 1.0);
        Def.dMin = ModJsonNumber(pItem, "min", 0.0);
        Def.dMax = ModJsonNumber(pItem, "max", 10.0);
        Def.dStep = ModJsonNumber(pItem, "step", 0.1);
    } else if (SDL_strcasecmp(pszType, "choice") == 0) {
        Def.eType = MOD_SETTING_CHOICE;
        const SModJson *pChoices = ModJsonGet(pItem, "choices");
        if (pChoices && pChoices->eType == MOD_JSON_ARRAY) {
            for (uint32 c = 0; c < pChoices->lCount && Def.lChoiceCount < MOD_MAX_SETTING_CHOICES; c++) {
                if (pChoices->ppItems[c]->eType == MOD_JSON_STRING && pChoices->ppItems[c]->pszValue)
                    SDL_strlcpy(Def.aszChoices[Def.lChoiceCount++], pChoices->ppItems[c]->pszValue, sizeof(Def.aszChoices[0]));
            }
        }
        const char *pszDefChoice = ModJsonString(pItem, "default", "");
        Def.lDefaultChoice = 0;
        for (int32 c = 0; c < Def.lChoiceCount; c++) {
            if (SDL_strcasecmp(Def.aszChoices[c], pszDefChoice) == 0) {
                Def.lDefaultChoice = c;
                break;
            }
        }
        Def.lValueChoice = Def.lDefaultChoice;
    } else if (SDL_strcasecmp(pszType, "string") == 0) {
        Def.eType = MOD_SETTING_STRING;
        const double dMaxLength = ModJsonNumber(pItem, "max_length", MOD_SETTING_STRING_MAX);
        Def.lMaxLength = MOD_SETTING_STRING_MAX;
        if (dMaxLength >= 1.0 && dMaxLength < MOD_SETTING_STRING_MAX)
            Def.lMaxLength = static_cast<int32>(dMaxLength);
        CopySettingString(Def.szDefaultStr, sizeof(Def.szDefaultStr), ModJsonString(pItem, "default", ""), Def.lMaxLength);
        SDL_strlcpy(Def.szValueStr, Def.szDefaultStr, sizeof(Def.szValueStr));
    } else if (SDL_strcasecmp(pszType, "action") == 0) {
        Def.eType = MOD_SETTING_ACTION;
    } else {
        Def.eType = MOD_SETTING_BOOL;
        Def.bDefaultBool = ModJsonBool(pItem, "default", false);
        Def.bValueBool = Def.bDefaultBool;
        // "choices" on a bool: the names of off and on, which the launcher
        // shows as a choice ("Classic", "Modern") instead of a toggle.
        const SModJson *pNames = ModJsonGet(pItem, "choices");
        if (pNames && pNames->eType == MOD_JSON_ARRAY && pNames->lCount == 2 && pNames->ppItems[0]->eType == MOD_JSON_STRING &&
            pNames->ppItems[1]->eType == MOD_JSON_STRING && pNames->ppItems[0]->pszValue && pNames->ppItems[1]->pszValue) {
            for (int32 c = 0; c < 2; c++)
                SDL_strlcpy(Def.aszChoices[c], pNames->ppItems[c]->pszValue, sizeof(Def.aszChoices[0]));
            Def.lChoiceCount = 2;
        }
    }
    if (Def.eType == MOD_SETTING_INT || Def.eType == MOD_SETTING_FLOAT) {
        if (!(Def.dMin <= Def.dMax)) {
            Def.dMin = 0.0;
            Def.dMax = 0.0;
        }
        Def.dDefaultNum = SDL_clamp(Def.dDefaultNum, Def.dMin, Def.dMax);
        if (!(Def.dDefaultNum == Def.dDefaultNum))
            Def.dDefaultNum = Def.dMin;
        Def.dValueNum = Def.dDefaultNum;
    }
}

static SDL_Scancode ParseKeyName(const char *pszName)
{
    if (!pszName || !pszName[0] || SDL_strcasecmp(pszName, "none") == 0)
        return SDL_SCANCODE_UNKNOWN;
    return SDL_GetScancodeFromName(pszName);
}

// "bindings": [ { "id", "label", "help", "key", "key2", "pad" } ].
void ModInternal::ParseBindings(const SModJson *pBindings, SModInfo *pOut)
{
    if (!pBindings || pBindings->eType != MOD_JSON_ARRAY)
        return;
    for (uint32 i = 0; i < pBindings->lCount && pOut->lBindingCount < MOD_MAX_BINDINGS; i++) {
        const SModJson *pItem = pBindings->ppItems[i];
        if (!pItem || pItem->eType != MOD_JSON_OBJECT)
            continue;
        const char *pszId = ModJsonString(pItem, "id", "");
        if (!ModIdIsValid(pszId)) {
            AppendNotice(pOut, "A binding's id \"%s\" is not valid (use a-z 0-9 _ . -); it is left out", pszId);
            continue;
        }
        SModBindingDef &Def = pOut->aBindings[pOut->lBindingCount++];
        SDL_zero(Def);
        SDL_strlcpy(Def.szId, pszId, sizeof(Def.szId));
        SDL_strlcpy(Def.szLabel, ModJsonString(pItem, "label", pszId), sizeof(Def.szLabel));
        SDL_strlcpy(Def.szHelp, ModJsonString(pItem, "help", ""), sizeof(Def.szHelp));
        Def.aDefaultKeys[0] = ParseKeyName(ModJsonString(pItem, "key", ""));
        Def.aDefaultKeys[1] = ParseKeyName(ModJsonString(pItem, "key2", ""));
        Def.lDefaultPad = SettingsParseGamepadBind(ModJsonString(pItem, "pad", "none"), GAMEPAD_BIND_NONE);
        for (int32 k = 0; k < MOD_BINDING_KEYS; k++)
            Def.aKeys[k] = Def.aDefaultKeys[k];
        Def.lPad = Def.lDefaultPad;
    }
}

// Reads mod.json. Returns false with the reason in pszError when the package
// cannot be used; pOut then still holds what could be read for the card.
void ModInternal::LoadModSettings(SModInfo *pMod)
{
    if (!pMod || (pMod->lSettingCount == 0 && pMod->lBindingCount == 0))
        return;
    const SModJson *pMods = SettingsModsJson();
    const SModJson *pConfigs = pMods ? ModJsonGet(pMods, "configs") : 0;
    const SModJson *pRoot = pConfigs ? ModJsonGet(pConfigs, pMod->szId) : 0;
    if (!pRoot || pRoot->eType != MOD_JSON_OBJECT)
        return;
    for (int32 i = 0; i < pMod->lSettingCount; i++) {
        SModSettingDef &Def = pMod->aSettings[i];
        const SModJson *pVal = ModJsonGet(pRoot, Def.szKey);
        if (!pVal)
            continue;
        if (Def.eType == MOD_SETTING_BOOL && pVal->eType == MOD_JSON_BOOL) {
            Def.bValueBool = pVal->bValue;
        } else if ((Def.eType == MOD_SETTING_INT || Def.eType == MOD_SETTING_FLOAT) && pVal->eType == MOD_JSON_NUMBER) {
            if (pVal->fValue == pVal->fValue)
                Def.dValueNum = SDL_clamp(pVal->fValue, Def.dMin, Def.dMax);
        } else if (Def.eType == MOD_SETTING_CHOICE && pVal->eType == MOD_JSON_STRING && pVal->pszValue) {
            for (int32 c = 0; c < Def.lChoiceCount; c++) {
                if (SDL_strcasecmp(Def.aszChoices[c], pVal->pszValue) == 0) {
                    Def.lValueChoice = c;
                    break;
                }
            }
        } else if (Def.eType == MOD_SETTING_STRING && pVal->eType == MOD_JSON_STRING && pVal->pszValue) {
            CopySettingString(Def.szValueStr, sizeof(Def.szValueStr), pVal->pszValue, Def.lMaxLength);
        }
    }
    // The player's keys for the mod's bindings: "_bindings": { id: { key, key2, pad } }.
    const SModJson *pBindings = ModJsonGet(pRoot, "_bindings");
    for (int32 i = 0; pBindings && pBindings->eType == MOD_JSON_OBJECT && i < pMod->lBindingCount; i++) {
        SModBindingDef &Def = pMod->aBindings[i];
        const SModJson *pBinding = ModJsonGet(pBindings, Def.szId);
        if (!pBinding || pBinding->eType != MOD_JSON_OBJECT)
            continue;
        const char *pszKey = ModJsonString(pBinding, "key", 0);
        if (pszKey)
            Def.aKeys[0] = ParseKeyName(pszKey);
        const char *pszKey2 = ModJsonString(pBinding, "key2", 0);
        if (pszKey2)
            Def.aKeys[1] = ParseKeyName(pszKey2);
        const char *pszPad = ModJsonString(pBinding, "pad", 0);
        if (pszPad)
            Def.lPad = SettingsParseGamepadBind(pszPad, GAMEPAD_BIND_NONE);
    }
}

static SModJson *BuildSingleModConfigJson(const SModInfo *pMod)
{
    SModJson *pRoot = ModJsonNewObject();
    if (!pRoot)
        return 0;
    for (int32 i = 0; i < pMod->lSettingCount; i++) {
        const SModSettingDef &Def = pMod->aSettings[i];
        if (Def.eType == MOD_SETTING_BOOL)
            ModJsonObjectSet(pRoot, Def.szKey, ModJsonNewBool(Def.bValueBool));
        else if (Def.eType == MOD_SETTING_INT || Def.eType == MOD_SETTING_FLOAT)
            ModJsonObjectSet(pRoot, Def.szKey, ModJsonNewNumber(Def.dValueNum));
        else if (const char *pszChoice = ModManagerSettingChoiceText(&Def))
            ModJsonObjectSet(pRoot, Def.szKey, ModJsonNewString(pszChoice));
        else if (Def.eType == MOD_SETTING_STRING)
            ModJsonObjectSet(pRoot, Def.szKey, ModJsonNewString(Def.szValueStr));
    }
    if (pMod->lBindingCount > 0) {
        SModJson *pBindings = ModJsonNewObject();
        for (int32 i = 0; i < pMod->lBindingCount; i++) {
            const SModBindingDef &Def = pMod->aBindings[i];
            SModJson *pBinding = ModJsonNewObject();
            ModJsonObjectSet(pBinding, "key", ModJsonNewString(Def.aKeys[0] != SDL_SCANCODE_UNKNOWN ? SDL_GetScancodeName(Def.aKeys[0]) : "none"));
            ModJsonObjectSet(pBinding, "key2", ModJsonNewString(Def.aKeys[1] != SDL_SCANCODE_UNKNOWN ? SDL_GetScancodeName(Def.aKeys[1]) : "none"));
            ModJsonObjectSet(pBinding, "pad", ModJsonNewString(SettingsGamepadBindName(Def.lPad)));
            ModJsonObjectSet(pBindings, Def.szId, pBinding);
        }
        ModJsonObjectSet(pRoot, "_bindings", pBindings);
    }
    return pRoot;
}

SModJson *ModInternal::BuildModsJson(bool bForSave)
{
    const SModJson *pPrev = SettingsModsJson();
    SModJson *pRoot = ModJsonNewObject();
    if (!pRoot)
        return 0;
    if (s_Mods.bSafeMode && pPrev && pPrev->eType == MOD_JSON_OBJECT) {
        // In safe mode, user mods were not scanned; preserve their saved order/enabled/gamemode.
        ModJsonObjectSet(pRoot, "active_gamemode", ModJsonNewString(ModJsonString(pPrev, "active_gamemode", "")));
        const SModJson *pPrevOrder = ModJsonGet(pPrev, "order");
        const SModJson *pPrevEnabled = ModJsonGet(pPrev, "enabled");
        ModJsonObjectSet(pRoot, "order", pPrevOrder ? ModJsonClone(pPrevOrder) : ModJsonNewArray());
        ModJsonObjectSet(pRoot, "enabled", pPrevEnabled ? ModJsonClone(pPrevEnabled) : ModJsonNewArray());
    } else {
        ModJsonObjectSet(pRoot, "active_gamemode", ModJsonNewString(bForSave ? s_Mods.szStoredGamemode : s_Mods.szActiveGamemode));
        SModJson *pOrder = ModJsonNewArray();
        SModJson *pEnabled = ModJsonNewArray();
        for (int32 i = 0; i < s_Mods.lModCount; i++) {
            if (s_Mods.aMods[i].bError || s_Mods.aMods[i].bBuiltin)
                continue;
            ModJsonArrayPush(pOrder, ModJsonNewString(s_Mods.aMods[i].szId));
            if (bForSave ? s_Mods.aMods[i].bStoredEnabled : s_Mods.aMods[i].bEnabled)
                ModJsonArrayPush(pEnabled, ModJsonNewString(s_Mods.aMods[i].szId));
        }
        ModJsonObjectSet(pRoot, "order", pOrder);
        ModJsonObjectSet(pRoot, "enabled", pEnabled);
    }
    const SModJson *pPrevConfigs = pPrev ? ModJsonGet(pPrev, "configs") : 0;
    SModJson *pConfigs = (pPrevConfigs && pPrevConfigs->eType == MOD_JSON_OBJECT) ? ModJsonClone(pPrevConfigs) : ModJsonNewObject();
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        const SModInfo &Mod = s_Mods.aMods[i];
        if (Mod.bError || (Mod.lSettingCount == 0 && Mod.lBindingCount == 0) || !ModIdIsValid(Mod.szId))
            continue;
        SModJson *pModObj = BuildSingleModConfigJson(&Mod);
        if (pModObj)
            ModJsonObjectSet(pConfigs, Mod.szId, pModObj);
    }
    ModJsonObjectSet(pRoot, "configs", pConfigs);
    return pRoot;
}

static bool SaveModSettings(const SModInfo *pMod)
{
    return pMod && s_Mods.bInitialized && (pMod->lSettingCount || pMod->lBindingCount) && SettingsSaveMods();
}

void ModInternal::LoadConfig()
{
    const SModJson *pRoot = SettingsModsJson();
    if (!pRoot || pRoot->eType != MOD_JSON_OBJECT)
        return;
    SDL_strlcpy(s_Mods.szActiveGamemode, ModJsonString(pRoot, "active_gamemode", ""), sizeof(s_Mods.szActiveGamemode));

    // Apply load order first.
    const SModJson *pOrder = ModJsonGet(pRoot, "order");
    if (pOrder && pOrder->eType == MOD_JSON_ARRAY) {
        // The built-in mods keep their places at the front.
        int32 lNextSlot = s_Mods.lBuiltinCount;
        for (uint32 i = 0; i < pOrder->lCount && lNextSlot < s_Mods.lModCount; i++) {
            const SModJson *pItem = pOrder->ppItems[i];
            if (pItem->eType != MOD_JSON_STRING || !pItem->pszValue || !pItem->pszValue[0])
                continue;
            for (int32 j = lNextSlot; j < s_Mods.lModCount; j++) {
                if (!s_Mods.aMods[j].bError && SDL_strcasecmp(s_Mods.aMods[j].szId, pItem->pszValue) == 0) {
                    if (j != lNextSlot) {
                        SModInfo Temp = s_Mods.aMods[j];
                        for (int32 k = j; k > lNextSlot; k--)
                            s_Mods.aMods[k] = s_Mods.aMods[k - 1];
                        s_Mods.aMods[lNextSlot] = Temp;
                    }
                    lNextSlot++;
                    break;
                }
            }
        }
    }

    // Apply enabled flags.
    const SModJson *pEnabled = ModJsonGet(pRoot, "enabled");
    if (pEnabled && pEnabled->eType == MOD_JSON_ARRAY) {
        for (uint32 i = 0; i < pEnabled->lCount; i++) {
            const SModJson *pItem = pEnabled->ppItems[i];
            if (pItem->eType != MOD_JSON_STRING || !pItem->pszValue)
                continue;
            const int32 j = FindModIndex(pItem->pszValue);
            if (j >= 0 && !s_Mods.aMods[j].bBuiltin)
                s_Mods.aMods[j].bEnabled = true;
        }
    }
}

int32 ModManagerSettingCount(int32 lModIndex)
{
    if (lModIndex < 0 || lModIndex >= s_Mods.lModCount)
        return 0;
    return s_Mods.aMods[lModIndex].lSettingCount;
}

const SModSettingDef *ModManagerSettingGet(int32 lModIndex, int32 lSettingIndex)
{
    if (lModIndex < 0 || lModIndex >= s_Mods.lModCount)
        return 0;
    const SModInfo &Mod = s_Mods.aMods[lModIndex];
    if (lSettingIndex < 0 || lSettingIndex >= Mod.lSettingCount)
        return 0;
    return &Mod.aSettings[lSettingIndex];
}

static SModSettingDef *SettingAt(int32 lModIndex, int32 lSettingIndex, SModInfo **ppMod)
{
    if (lModIndex < 0 || lModIndex >= s_Mods.lModCount)
        return 0;
    SModInfo &Mod = s_Mods.aMods[lModIndex];
    if (lSettingIndex < 0 || lSettingIndex >= Mod.lSettingCount)
        return 0;
    *ppMod = &Mod;
    return &Mod.aSettings[lSettingIndex];
}

bool ModManagerSettingSetBool(int32 lModIndex, int32 lSettingIndex, bool bValue)
{
    SModInfo *pMod = 0;
    SModSettingDef *pDef = SettingAt(lModIndex, lSettingIndex, &pMod);
    if (!pDef)
        return false;
    const auto previous = pDef->bValueBool;
    pDef->bValueBool = bValue;
    if (!SaveModSettings(pMod)) {
        pDef->bValueBool = previous;
        return false;
    }
    // A built-in mod's toggle turns the mod on or off (from the next start for
    // its scripts).
    if (pMod->bBuiltin && IsToggle(*pMod, pDef->szKey))
        RecomputeActivation();
    return true;
}

bool ModManagerSettingSetNumber(int32 lModIndex, int32 lSettingIndex, double dValue)
{
    SModInfo *pMod = 0;
    SModSettingDef *pDef = SettingAt(lModIndex, lSettingIndex, &pMod);
    if (!pDef || !(dValue == dValue))
        return false;
    const auto previous = pDef->dValueNum;
    pDef->dValueNum = SDL_clamp(dValue, pDef->dMin, pDef->dMax);
    if (!SaveModSettings(pMod)) {
        pDef->dValueNum = previous;
        return false;
    }
    return true;
}

// A built-in mod's action setting carries a "preset": the values it gives
// built-in mods' settings ({ mod id: { key: value } }). Pressing it applies
// them once; the player can change any of them after. Read from mod.json
// again, as it happens only on a player's press.
static bool ApplyActionPreset(const SModInfo *pMod, const SModSettingDef *pDef)
{
    if (!pMod->bBuiltin)
        return false;
    SModPackage *pPackage = ModPackageOpen(pMod->szPath);
    if (!pPackage)
        return false;
    size_t lSize = 0;
    void *pData = ModPackageReadFile(pPackage, "mod.json", &lSize);
    ModPackageClose(pPackage);
    if (!pData)
        return false;
    SModJson *pRoot = ModJsonParse(static_cast<const char *>(pData), lSize);
    SDL_free(pData);
    const SModJson *pSettings = ModJsonGet(pRoot, "settings");
    const SModJson *pPreset = 0;
    for (uint32 i = 0; pSettings && pSettings->eType == MOD_JSON_ARRAY && i < pSettings->lCount && !pPreset; i++) {
        const SModJson *pItem = pSettings->ppItems[i];
        if (pItem->eType == MOD_JSON_OBJECT && SDL_strcasecmp(ModJsonString(pItem, "key", ""), pDef->szKey) == 0)
            pPreset = ModJsonGet(pItem, "preset");
    }
    const bool bApplied = pPreset && pPreset->eType == MOD_JSON_OBJECT;
    for (uint32 m = 0; bApplied && m < pPreset->lCount; m++) {
        const char *pszModId = pPreset->pMembers[m].pszKey;
        const SModJson *pValues = pPreset->pMembers[m].pValue;
        const int32 lTarget = FindModIndex(pszModId);
        if (lTarget < 0 || !s_Mods.aMods[lTarget].bBuiltin || pValues->eType != MOD_JSON_OBJECT)
            continue;
        for (uint32 v = 0; v < pValues->lCount; v++) {
            const char *pszKey = pValues->pMembers[v].pszKey;
            const SModJson *pValue = pValues->pMembers[v].pValue;
            if (pValue->eType == MOD_JSON_BOOL)
                ModManagerSetSettingByKey(pszModId, pszKey, pValue->bValue, 0.0, 0, 0);
            else if (pValue->eType == MOD_JSON_NUMBER)
                ModManagerSetSettingByKey(pszModId, pszKey, false, pValue->fValue, 0, 1);
            else if (pValue->eType == MOD_JSON_STRING)
                ModManagerSetSettingByKey(pszModId, pszKey, false, 0.0, pValue->pszValue, 2);
        }
    }
    ModJsonFree(pRoot);
    return bApplied;
}

bool ModManagerSettingActivate(int32 lModIndex, int32 lSettingIndex)
{
    SModInfo *pMod = 0;
    SModSettingDef *pDef = SettingAt(lModIndex, lSettingIndex, &pMod);
    if (!pDef || pDef->eType != MOD_SETTING_ACTION)
        return false;
    return ApplyActionPreset(pMod, pDef);
}

bool ModManagerActivateByKey(const char *pszModId, const char *pszKey)
{
    const int32 lMod = pszModId && pszKey ? FindModIndex(pszModId) : -1;
    for (int32 s = 0; lMod >= 0 && s < s_Mods.aMods[lMod].lSettingCount; s++) {
        if (SDL_strcasecmp(s_Mods.aMods[lMod].aSettings[s].szKey, pszKey) == 0)
            return ModManagerSettingActivate(lMod, s);
    }
    return false;
}

bool ModManagerSettingSetChoice(int32 lModIndex, int32 lSettingIndex, int32 lChoice)
{
    SModInfo *pMod = 0;
    SModSettingDef *pDef = SettingAt(lModIndex, lSettingIndex, &pMod);
    if (!pDef || pDef->lChoiceCount <= 0)
        return false;
    const auto previous = pDef->lValueChoice;
    pDef->lValueChoice = SDL_clamp(lChoice, 0, pDef->lChoiceCount - 1);
    if (!SaveModSettings(pMod)) {
        pDef->lValueChoice = previous;
        return false;
    }
    if (pMod->bBuiltin && IsToggle(*pMod, pDef->szKey))
        RecomputeActivation();
    return true;
}

bool ModManagerSettingSetString(int32 lModIndex, int32 lSettingIndex, const char *pszValue)
{
    SModInfo *pMod = 0;
    SModSettingDef *pDef = SettingAt(lModIndex, lSettingIndex, &pMod);
    if (!pDef || pDef->eType != MOD_SETTING_STRING)
        return false;
    char previous[sizeof(pDef->szValueStr)];
    SDL_strlcpy(previous, pDef->szValueStr, sizeof(previous));
    CopySettingString(pDef->szValueStr, sizeof(pDef->szValueStr), pszValue, pDef->lMaxLength);
    if (!SaveModSettings(pMod)) {
        SDL_strlcpy(pDef->szValueStr, previous, sizeof(pDef->szValueStr));
        return false;
    }
    return true;
}

const SModSettingDef *ModManagerFindSetting(const char *pszModId, const char *pszKey)
{
    if (!pszModId || !pszKey)
        return 0;
    const int32 i = FindModIndex(pszModId);
    if (i < 0)
        return 0;
    for (int32 s = 0; s < s_Mods.aMods[i].lSettingCount; s++) {
        if (SDL_strcasecmp(s_Mods.aMods[i].aSettings[s].szKey, pszKey) == 0)
            return &s_Mods.aMods[i].aSettings[s];
    }
    return 0;
}

const char *ModManagerSettingChoiceText(const SModSettingDef *pDef)
{
    if (!pDef || pDef->eType != MOD_SETTING_CHOICE || pDef->lValueChoice < 0 || pDef->lValueChoice >= pDef->lChoiceCount)
        return 0;
    return pDef->aszChoices[pDef->lValueChoice];
}

bool ModManagerSettingChoiceIs(const char *pszModId, const char *pszKey, const char *pszChoice)
{
    const char *pszValue = ModManagerSettingChoiceText(ModManagerFindSetting(pszModId, pszKey));
    return pszValue && SDL_strcasecmp(pszValue, pszChoice) == 0;
}

bool BuiltinModOption(const char *modId, const char *key)
{
    const SModSettingDef *setting = ModManagerFindSetting(modId, key);
    return setting && setting->eType == MOD_SETTING_BOOL && setting->bValueBool;
}

static bool SettingRequirementMet(const SModInfo &Mod, const char *pszRequires)
{
    if (!pszRequires || !pszRequires[0])
        return true;
    const char *pszEq = SDL_strchr(pszRequires, '=');
    if (!pszEq) {
        const SModSettingDef *pRequired = ModManagerFindSetting(Mod.szId, pszRequires);
        return !pRequired || pRequired->eType != MOD_SETTING_BOOL || pRequired->bValueBool;
    }
    char szKey[48];
    const size_t lKey = static_cast<size_t>(pszEq - pszRequires);
    if (lKey == 0 || lKey >= sizeof(szKey))
        return true;
    SDL_memcpy(szKey, pszRequires, lKey);
    szKey[lKey] = 0;
    const char *pszExpected = pszEq + 1;
    const SModSettingDef *pRequired = ModManagerFindSetting(Mod.szId, szKey);
    if (!pRequired)
        return true;
    if (const char *pszChoice = ModManagerSettingChoiceText(pRequired))
        return SDL_strcasecmp(pszChoice, pszExpected) == 0;
    if (pRequired->eType == MOD_SETTING_STRING)
        return SDL_strcasecmp(pRequired->szValueStr, pszExpected) == 0;
    if (pRequired->eType == MOD_SETTING_BOOL) {
        const bool bWant = SDL_strcasecmp(pszExpected, "true") == 0 || SDL_strcmp(pszExpected, "1") == 0;
        return pRequired->bValueBool == bWant;
    }
    return true;
}

bool ModManagerSettingEnabled(int32 lModIndex, int32 lSettingIndex)
{
    const SModSettingDef *pDef = ModManagerSettingGet(lModIndex, lSettingIndex);
    if (!pDef)
        return false;
    const SModInfo &Mod = s_Mods.aMods[lModIndex];
    // An action sets other mods' settings, so it works while its own mod is
    // off (such as HUD style's defaults with the Original HUD).
    const bool bToggle = Mod.bBuiltin && (IsToggle(Mod, pDef->szKey) || pDef->eType == MOD_SETTING_ACTION);
    if (Mod.bBuiltin && !bToggle && !BuiltinToggledOn(Mod))
        return false;
    return SettingRequirementMet(Mod, pDef->szRequires);
}

bool ModManagerSettingVisible(int32 lModIndex, int32 lSettingIndex)
{
    const SModSettingDef *pDef = ModManagerSettingGet(lModIndex, lSettingIndex);
    if (!pDef || pDef->bHidden)
        return false;
    if (!pDef->szRequires[0] || !SDL_strchr(pDef->szRequires, '='))
        return true;
    return SettingRequirementMet(s_Mods.aMods[lModIndex], pDef->szRequires);
}

bool ModManagerSetSettingByKey(const char *pszModId, const char *pszKey, bool bBoolVal, double dNumVal, const char *pszStrVal, int32 lKind)
{
    if (!pszModId || !pszKey)
        return false;
    const int32 i = FindModIndex(pszModId);
    if (i < 0)
        return false;
    for (int32 s = 0; s < s_Mods.aMods[i].lSettingCount; s++) {
        SModSettingDef &Def = s_Mods.aMods[i].aSettings[s];
        if (SDL_strcasecmp(Def.szKey, pszKey) != 0)
            continue;
        if (Def.eType == MOD_SETTING_BOOL && lKind == 0)
            return ModManagerSettingSetBool(i, s, bBoolVal);
        if ((Def.eType == MOD_SETTING_INT || Def.eType == MOD_SETTING_FLOAT) && lKind == 1)
            return ModManagerSettingSetNumber(i, s, dNumVal);
        if (Def.eType == MOD_SETTING_STRING && lKind == 2 && pszStrVal)
            return ModManagerSettingSetString(i, s, pszStrVal);
        if (Def.eType == MOD_SETTING_CHOICE && lKind == 2 && pszStrVal) {
            for (int32 c = 0; c < Def.lChoiceCount; c++) {
                if (SDL_strcasecmp(Def.aszChoices[c], pszStrVal) == 0)
                    return ModManagerSettingSetChoice(i, s, c);
            }
        }
        return false;
    }
    return false;
}

int32 ModManagerBindingCount(int32 lModIndex)
{
    if (lModIndex < 0 || lModIndex >= s_Mods.lModCount)
        return 0;
    return s_Mods.aMods[lModIndex].lBindingCount;
}

const SModBindingDef *ModManagerBindingGet(int32 lModIndex, int32 lBindingIndex)
{
    if (lModIndex < 0 || lModIndex >= s_Mods.lModCount)
        return 0;
    const SModInfo &Mod = s_Mods.aMods[lModIndex];
    if (lBindingIndex < 0 || lBindingIndex >= Mod.lBindingCount)
        return 0;
    return &Mod.aBindings[lBindingIndex];
}

const SModBindingDef *ModManagerFindBinding(const char *pszModId, const char *pszBindingId)
{
    if (!pszModId || !pszBindingId)
        return 0;
    const int32 i = FindModIndex(pszModId);
    if (i < 0)
        return 0;
    for (int32 b = 0; b < s_Mods.aMods[i].lBindingCount; b++) {
        if (SDL_strcasecmp(s_Mods.aMods[i].aBindings[b].szId, pszBindingId) == 0)
            return &s_Mods.aMods[i].aBindings[b];
    }
    return 0;
}

static SModBindingDef *BindingAt(int32 lModIndex, int32 lBindingIndex)
{
    return const_cast<SModBindingDef *>(ModManagerBindingGet(lModIndex, lBindingIndex));
}

void ModManagerBindingsClearKey(SDL_Scancode Key)
{
    if (Key == SDL_SCANCODE_UNKNOWN)
        return;
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        SModInfo &Mod = s_Mods.aMods[i];
        bool bChanged = false;
        for (int32 b = 0; b < Mod.lBindingCount; b++) {
            for (int32 k = 0; k < MOD_BINDING_KEYS; k++) {
                if (Mod.aBindings[b].aKeys[k] == Key) {
                    Mod.aBindings[b].aKeys[k] = SDL_SCANCODE_UNKNOWN;
                    bChanged = true;
                }
            }
        }
        if (bChanged)
            SaveModSettings(&Mod);
    }
}

void ModManagerBindingsClearPad(int32 lPad)
{
    if (lPad == GAMEPAD_BIND_NONE)
        return;
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        SModInfo &Mod = s_Mods.aMods[i];
        bool bChanged = false;
        for (int32 b = 0; b < Mod.lBindingCount; b++) {
            if (Mod.aBindings[b].lPad == lPad) {
                Mod.aBindings[b].lPad = GAMEPAD_BIND_NONE;
                bChanged = true;
            }
        }
        if (bChanged)
            SaveModSettings(&Mod);
    }
}

void ModManagerBindingSetKey(int32 lModIndex, int32 lBindingIndex, int32 lSlot, SDL_Scancode Key)
{
    SModBindingDef *pDef = BindingAt(lModIndex, lBindingIndex);
    if (!pDef || lSlot < 0 || lSlot >= MOD_BINDING_KEYS)
        return;
    pDef->aKeys[lSlot] = Key;
    SaveModSettings(&s_Mods.aMods[lModIndex]);
}

void ModManagerBindingSetPad(int32 lModIndex, int32 lBindingIndex, int32 lPad)
{
    SModBindingDef *pDef = BindingAt(lModIndex, lBindingIndex);
    if (!pDef)
        return;
    pDef->lPad = lPad;
    SaveModSettings(&s_Mods.aMods[lModIndex]);
}

void ModManagerBindingsReset()
{
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        SModInfo &Mod = s_Mods.aMods[i];
        if (Mod.lBindingCount == 0)
            continue;
        for (int32 b = 0; b < Mod.lBindingCount; b++) {
            for (int32 k = 0; k < MOD_BINDING_KEYS; k++)
                Mod.aBindings[b].aKeys[k] = Mod.aBindings[b].aDefaultKeys[k];
            Mod.aBindings[b].lPad = Mod.aBindings[b].lDefaultPad;
        }
        SaveModSettings(&Mod);
    }
}
