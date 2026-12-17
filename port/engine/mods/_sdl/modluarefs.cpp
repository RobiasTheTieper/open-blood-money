#include "engine/mods/_sdl/modluastate.h"

OBM_PRIVATE_MEMBER(MemoryManagerBlocks, ZFixedSizeMemoryManagerBase, const uint32, m_NumberOfBlocks);
OBM_PRIVATE_MEMBER(MemoryManagerIds, ZFixedSizeMemoryManagerBase, int16 *, m_ID);

// Whether a block index names an allocated block (a free block's id is negative).
static bool IsAllocatedIndex(ZFixedSizeMemoryManagerBase *pManager, uint32 lIndex)
{
    return lIndex < pManager->*OBM_PRIVATE(MemoryManagerBlocks) && (pManager->*OBM_PRIVATE(MemoryManagerIds))[lIndex] >= 0;
}

// A reference from Lua as an object, or 0. Both kinds are checked against the
// geometry buffer before they are resolved: a static reference names its block
// directly, and a dynamic one must name an allocated block too, because
// ZFixedSizeMemoryManagerBase::REF2Ptr compares the block's id with the
// reference's generation cut to int16, so a forged reference whose generation
// truncates to a free block's negative id would resolve to that free block.
ZBaseGeom *ModRefToBaseGeom(lua_Integer lRef)
{
    if (lRef <= 0 || lRef > 0xffffffffll || !ZGeomBuffer::m_Instance || !ZGeomBuffer::m_Instance->m_BaseGeomMemoryManager)
        return 0;
    ZFixedSizeMemoryManagerBase *pManager = ZGeomBuffer::m_Instance->m_BaseGeomMemoryManager;
    const REF rRef = static_cast<REF>(lRef);
    if (rRef & STATIC_GEOM_REF) {
        const uint32 lOffset = static_cast<uint32>(rRef & STATIC_GEOM_REF_OFFSET_MASK);
        if (!IsAllocatedIndex(pManager, lOffset / STATIC_GEOM_REF_STRIDE))
            return 0;
    } else {
        const uint32 lBlocks = pManager->*OBM_PRIVATE(MemoryManagerBlocks);
        if (!lBlocks || !IsAllocatedIndex(pManager, (static_cast<uint32>(rRef) - 1) % lBlocks))
            return 0;
    }
    return ZBaseGeom::RefToPtr(rRef);
}

ZGEOM *ModRefToGeom(lua_Integer lRef)
{
    ZBaseGeom *pBase = ModRefToBaseGeom(lRef);
    return pBase ? pBase->GetGeom() : 0;
}

ZGEOM *CheckGeomArg(lua_State *L, int lArg)
{
    return ModRefToGeom(luaL_checkinteger(L, lArg));
}

lua_Number ModCheckFinite(lua_State *L, int lArg)
{
    const lua_Number fValue = luaL_checknumber(L, lArg);
    luaL_argcheck(L, ModIsFinite(fValue) && SDL_fabs(fValue) <= FLT_MAX, lArg, "finite engine number expected");
    return fValue;
}

lua_Number ModOptFinite(lua_State *L, int lArg, lua_Number fDefault)
{
    return lua_isnoneornil(L, lArg) ? fDefault : ModCheckFinite(L, lArg);
}
