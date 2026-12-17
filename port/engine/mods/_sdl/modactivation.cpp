#include "engine/mods/_sdl/modinternal.h"
#include "engine/system/_sdl/settingssdl.h"

using namespace ModInternal;

bool ModInternal::IsToggle(const SModInfo &Mod, const char *pszKey)
{
    for (int32 t = 0; t < Mod.lToggleCount; t++) {
        if (SDL_strcasecmp(pszKey, Mod.aszToggles[t]) == 0)
            return true;
    }
    return false;
}

// Whether a mod is a candidate before dependencies and conflicts are looked at.
// A built-in mod runs while one of its toggle settings is on (bool true, or
// choice index > 0 such as HUD style != Original; always, without a toggle).
bool ModInternal::BuiltinToggledOn(const SModInfo &Mod)
{
    bool bAnyToggle = false;
    for (int32 s = 0; s < Mod.lSettingCount; s++) {
        if (!IsToggle(Mod, Mod.aSettings[s].szKey))
            continue;
        const SModSettingDef &Def = Mod.aSettings[s];
        if (Def.eType == MOD_SETTING_BOOL) {
            if (Def.bValueBool)
                return true;
        } else if (Def.eType == MOD_SETTING_CHOICE) {
            if (Def.lValueChoice > 0)
                return true;
        } else {
            return true;
        }
        bAnyToggle = true;
    }
    return !bAnyToggle;
}

// Whether a gamemode mod can run: a built-in one toggled on, or an enabled
// installed one.
bool ModInternal::GamemodeUsable(const SModInfo &Mod)
{
    if (Mod.bError || !Mod.bHasGamemode)
        return false;
    if (Mod.bBuiltin)
        return BuiltinToggledOn(Mod);
    return !s_Mods.bSafeMode && Mod.bEnabled;
}

// A gamemode Quick Play offers: a main-menu one has its own entry instead.
bool ModInternal::GamemodeAvailable(const SModInfo &Mod)
{
    return GamemodeUsable(Mod) && !Mod.bMenuGamemode;
}

static bool IsSelected(const SModInfo &Mod)
{
    if (Mod.bError)
        return false;
    // A main-menu gamemode runs only for a game started from its entry.
    if (Mod.bHasGamemode && Mod.bMenuGamemode)
        return !s_Mods.bSafeMode && GamemodeUsable(Mod) && SDL_strcasecmp(Mod.szGamemodeId, s_Mods.szLaunchGamemode) == 0;
    if (Mod.bHasGamemode && s_Mods.szLaunchGamemode[0])
        return false;
    if (Mod.bBuiltin) {
        if (!BuiltinToggledOn(Mod))
            return false;
        // Built-in gamemode mods only run while
        // selected as the active mutually exclusive gamemode.
        if (Mod.bHasGamemode)
            return !s_Mods.bSafeMode && SDL_strcasecmp(Mod.szGamemodeId, s_Mods.szActiveGamemode) == 0;
        return true;
    }
    if (s_Mods.bSafeMode || !Mod.bEnabled)
        return false;
    // Gamemode mods only run when selected as the active mutually exclusive gamemode.
    if (Mod.bHasGamemode)
        return SDL_strcasecmp(Mod.szGamemodeId, s_Mods.szActiveGamemode) == 0;
    return true;
}

static void UpdateSaveFolder()
{
    s_Mods.szSaveFolder[0] = 0;
    const SModInfo *pMode = ModManagerActiveGamemodeMod();
    if (pMode && pMode->bSeparateSave && ModIdIsValid(pMode->szGamemodeId))
        SDL_snprintf(s_Mods.szSaveFolder, sizeof(s_Mods.szSaveFolder), "mod_saves/%s/", pMode->szGamemodeId);
}

// Decides which mods are active and in what order: a mod whose dependency is
// missing or inactive, or that names an enabled mod as a conflict, stays off
// with the reason on its card, and the rest are ordered dependencies first,
// otherwise keeping the user's order. Mods in a dependency cycle stay off.
void ModInternal::RecomputeActivation()
{
    bool abActive[MOD_MAX_COUNT];
    bool abSelected[MOD_MAX_COUNT];
    const int32 lCount = s_Mods.lModCount;
    for (int32 i = 0; i < lCount; i++) {
        SModInfo &Mod = s_Mods.aMods[i];
        SDL_strlcpy(Mod.szWarning, Mod.szNotice, sizeof(Mod.szWarning));
        abSelected[i] = IsSelected(Mod);
        abActive[i] = abSelected[i];
    }
    for (int32 i = 0; i < lCount; i++) {
        SModInfo &Mod = s_Mods.aMods[i];
        for (int32 c = 0; abActive[i] && c < Mod.lConflictCount; c++) {
            const int32 j = FindModIndex(Mod.aszConflicts[c]);
            if (j >= 0 && j != i && abSelected[j]) {
                abActive[i] = false;
                SDL_snprintf(Mod.szWarning, sizeof(Mod.szWarning), "Not loaded: conflicts with %s", s_Mods.aMods[j].szName);
            }
        }
    }
    // Turning one mod off can strand mods that depend on it.
    for (bool bChanged = true; bChanged;) {
        bChanged = false;
        for (int32 i = 0; i < lCount; i++) {
            SModInfo &Mod = s_Mods.aMods[i];
            for (int32 d = 0; abActive[i] && d < Mod.lDependencyCount; d++) {
                const int32 j = FindModIndex(Mod.aszDependencies[d]);
                const char *pszReason = 0;
                if (j < 0)
                    pszReason = "Not loaded: missing dependency %s";
                else if (!s_Mods.aMods[j].bEnabled && !s_Mods.aMods[j].bBuiltin)
                    pszReason = "Not loaded: dependency %s is disabled";
                else if (!abActive[j])
                    pszReason = "Not loaded: dependency %s is not active";
                if (pszReason) {
                    abActive[i] = false;
                    bChanged = true;
                    SDL_snprintf(Mod.szWarning, sizeof(Mod.szWarning), pszReason, Mod.aszDependencies[d]);
                }
            }
        }
    }
    // Stable topological order: repeatedly take the first mod in the user's
    // order whose dependencies are all placed.
    bool abPlaced[MOD_MAX_COUNT];
    SDL_zeroa(abPlaced);
    s_Mods.lActiveOrderCount = 0;
    for (;;) {
        int32 lNext = -1, fallback = -1;
        for (int32 i = 0; i < lCount && lNext < 0; i++) {
            if (!abActive[i] || abPlaced[i])
                continue;
            bool bReady = true;
            const SModInfo &Mod = s_Mods.aMods[i];
            for (int32 d = 0; d < Mod.lDependencyCount && bReady; d++) {
                const int32 j = FindModIndex(Mod.aszDependencies[d]);
                bReady = j >= 0 && abPlaced[j];
            }
            if (bReady && fallback < 0)
                fallback = i;
            for (int32 j = 0; bReady && j < lCount; ++j) {
                if (!abActive[j] || abPlaced[j] || j == i)
                    continue;
                const auto &other = s_Mods.aMods[j];
                bReady &= SDL_strcmp(other.szId, Mod.szLuaLibrary) != 0;
                for (int32 k = 0; k < other.lBeforeCount; ++k)
                    bReady &= SDL_strcmp(other.aszBefore[k], Mod.szId) != 0;
                for (int32 k = 0; k < Mod.lAfterCount; ++k)
                    bReady &= SDL_strcmp(Mod.aszAfter[k], other.szId) != 0;
                for (int32 k = 0; k < Mod.lOptionalCount; ++k)
                    bReady &= SDL_strcmp(Mod.aszOptional[k], other.szId) != 0;
            }
            if (bReady)
                lNext = i;
        }
        // A cycle of soft ordering preferences cannot disable a valid mod.
        if (lNext < 0)
            lNext = fallback;
        if (lNext < 0)
            break;
        abPlaced[lNext] = true;
        s_Mods.alActiveOrder[s_Mods.lActiveOrderCount++] = lNext;
    }
    for (int32 i = 0; i < lCount; i++) {
        SModInfo &Mod = s_Mods.aMods[i];
        if (abActive[i] && !abPlaced[i]) {
            abActive[i] = false;
            SDL_strlcpy(Mod.szWarning, "Not loaded: circular dependency", sizeof(Mod.szWarning));
        }
        Mod.bActive = abActive[i];
    }
    UpdateSaveFolder();
    InvalidateVfsCache();
}

void ModInternal::ValidateActiveGamemode()
{
    if (!s_Mods.szActiveGamemode[0])
        return;
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        const SModInfo &Mod = s_Mods.aMods[i];
        if (GamemodeAvailable(Mod) && SDL_strcasecmp(Mod.szGamemodeId, s_Mods.szActiveGamemode) == 0)
            return;
    }
    s_Mods.szActiveGamemode[0] = 0;
}
