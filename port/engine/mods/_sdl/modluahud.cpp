#include "engine/mods/_sdl/modglb.h"
// HUD primitives, snapshots and the per-frame draw pass.

#include "engine/mods/_sdl/modluastate.h"
#include "engine/mods/_sdl/modworld.h"
#include "engine/system/_sdl/sysinputsdl.h"
#include "hitman3/gui/_sdl/hudanchorsdl.h"
#include "engine/zstdlib/zmath.h"
#include "engine/zstdlib/ccom.h"
#include "engine/drawing/old/_sdl/renderdllsdl.h"
#include "engine/drawing/old/_sdl/rendersdl.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "engine/drawing/old/_sdl/primhandlesdl.h"
#include "engine/drawing/old/_sdl/texturesdl.h"
#include "engine/pathfinder4/pf4runtime.h"
#include "engine/system/_sdl/touchcontrolssdl.h"
#include "hitman3/gui/spritecreator.h"
#include "hitman3/gui/_sdl/itemsilhouettesdl.h"

// --- HUD Drawing API (only draws inside hud_draw) ---

static bool HudDrawing()
{
    return g_ModLua.bInHudDraw && g_ModLua.pHudDrawList;
}

static int LuaHudSize(lua_State *L)
{
    const float fPixels = ImGui::GetCurrentContext() ? ImGui::GetIO().DisplayFramebufferScale.y : 1.0f;
    const bool bTouch = TouchControlsActive();
    lua_createtable(L, 0, bTouch ? 10 : 9);
    lua_pushnumber(L, g_ModLua.HudPicture.fWidth);
    lua_setfield(L, -2, "w");
    lua_pushnumber(L, g_ModLua.HudPicture.fHeight);
    lua_setfield(L, -2, "h");
    lua_pushnumber(L, g_ModLua.HudPicture.fInsetX);
    lua_setfield(L, -2, "inset_x");
    lua_pushnumber(L, g_ModLua.HudPicture.fInsetY);
    lua_setfield(L, -2, "inset_y");
    lua_pushnumber(L, g_ModLua.HudPicture.fScale);
    lua_setfield(L, -2, "scale");
    lua_pushboolean(L, bTouch);
    lua_setfield(L, -2, "touch");
    if (bTouch) {
        lua_pushboolean(L, TouchControlsTablet());
        lua_setfield(L, -2, "touch_tablet");
    }
    lua_pushboolean(L, Settings().bTouchLeftHanded);
    lua_setfield(L, -2, "left_handed");
    // One screen pixel in HUD units, for snapping shapes to whole pixels.
    lua_pushnumber(L, fPixels > 0.0f ? 1.0f / fPixels : 1.0f);
    lua_setfield(L, -2, "pixel");
    // One Android dp in HUD units: the display's scale (its pixel density
    // times the desktop's content scale) stands for Android's dpi / 160.
    SDL_Window *pWindow = GpuWindow();
    const float fDisplayScale = pWindow ? SDL_GetWindowDisplayScale(pWindow) : 0.0f;
    lua_pushnumber(L, (fDisplayScale > 0.0f ? fDisplayScale : 1.0f) / (fPixels > 0.0f ? fPixels : 1.0f));
    lua_setfield(L, -2, "dp");
    return 1;
}

// obm.hud.weapon_icon(x, y, w, h [, template, alpha]): the right-hand item's
// HUD sprite, or the named item template's (a holstered weapon's).
static int LuaHudWeaponIcon(lua_State *L)
{
    const float x = ModCheckFinite(L, 1), y = ModCheckFinite(L, 2);
    const float width = ModCheckFinite(L, 3), height = ModCheckFinite(L, 4);
    const char *pszTemplate = luaL_optstring(L, 5, 0);
    const float fAlpha = static_cast<float>(ModOptFinite(L, 6, 1.0));
    ZHitman3 *player = ModHitman();
    if (!player || (!pszTemplate && !player->GetRHandItem()) || !g_ModLua.bInHudDraw || width <= 0 || height <= 0)
        return 0;
    const EHM3ItemType type = pszTemplate ? ZHM3ItemTool::GetHM3Type(pszTemplate) : ZHM3ItemTool::GetHM3Type(player->GetRHandItem());
    EOSD_SPRITE_ID id = ZHM3ItemTool::GetHM3OSDSpriteID(type);
    ZOSD *osd = HM3Game()->GetOSD();
    if (!osd || static_cast<unsigned>(id) >= SI_NUM_OF_SPRITES || id == SI_NOSPRITE)
        return 0;
    // CreateSprites uses the scene's sprite creator when present and the
    // OSD's own registered textures on PC levels without one.
    ZGEOM *geom = ZGEOM::RefToPtr(CComRead(g_pEngineData->GetSceneCom(), "rSpriteCreator"));
    uint32 textureId = geom && IsGeomType<ZSpriteCreator>(geom) ? static_cast<ZSpriteCreator *>(geom)->GetSpriteTextureId(id) : osd->GetSpriteTextureId(id);
    ZRenderDllSDL *renderer = static_cast<ZRenderDllSDL *>(g_pRenderDll);
    ZTextureBase *atlas = textureId ? renderer->GetTexture(textureId) : nullptr;
    if (!atlas || !atlas->GetSizeX() || !atlas->GetSizeY())
        return 0;
    bool linear;
    SDL_GPUTexture *texture = TextureForDraw(&renderer->m_pRender->m_DrawList, atlas, &linear);
    if (texture) {
        // The PC sprite sheets include transparent registration margins. Fit
        // the visible silhouette so a short pistol and a long rifle both center.
        if (texture != g_ModLua.weaponIconTexture) {
            g_ModLua.weaponIconTexture = texture;
            g_ModLua.weaponIconUV = { 0, 0, 1, 1 };
            STextureImageSDL image;
            uint8 *pixels = TextureDecodeImage(atlas, &image);
            if (pixels) {
                uint32 left = image.lWidth, top = image.lHeight, right = 0, bottom = 0;
                for (uint32 row = 0; row < image.lHeight; ++row) {
                    for (uint32 col = 0; col < image.lWidth; ++col) {
                        if (pixels[(row * image.lWidth + col) * 4 + 3] > 16) {
                            left = SDL_min(left, col);
                            top = SDL_min(top, row);
                            right = SDL_max(right, col + 1);
                            bottom = SDL_max(bottom, row + 1);
                        }
                    }
                }
                if (left < right && top < bottom)
                    g_ModLua.weaponIconUV = { float(left) / image.lWidth, float(top) / image.lHeight,
                        float(right - left) / image.lWidth, float(bottom - top) / image.lHeight };
                SDL_free(pixels);
            }
        }
        const SDL_FRect &uv = g_ModLua.weaponIconUV;
        float w = atlas->GetSizeX() * uv.w, h = atlas->GetSizeY() * uv.h;
        float scale = SDL_min(width / w, height / h) * 0.5f;
        ImVec2 center(x + g_ModLua.HudPicture.fX, y + g_ModLua.HudPicture.fY);
        g_ModLua.pHudDrawList->AddImage((ImTextureID)(intptr_t)texture,
            ImVec2(center.x - w * scale, center.y - h * scale), ImVec2(center.x + w * scale, center.y + h * scale),
            ImVec2(uv.x, uv.y), ImVec2(uv.x + uv.w, uv.y + uv.h), HudColor(0xffffff, fAlpha));
    }
    lua_pushboolean(L, texture != nullptr);
    return 1;
}

// obm.hud.item_silhouette(x, y, w, h [, template, alpha]): a white side view
// of the held item's own model centred on x, y and fitted to the box, or of
// the named template's once it has been held. True when drawn.
static int LuaHudItemSilhouette(lua_State *L)
{
    const float x = ModCheckFinite(L, 1), y = ModCheckFinite(L, 2);
    const float width = ModCheckFinite(L, 3), height = ModCheckFinite(L, 4);
    const char *pszTemplate = luaL_optstring(L, 5, 0);
    const float fAlpha = static_cast<float>(ModOptFinite(L, 6, 1.0));
    ZHitman3 *player = ModHitman();
    if (!player || !g_ModLua.bInHudDraw || width <= 0 || height <= 0) {
        lua_pushboolean(L, 0);
        return 1;
    }
    // The held item's own parts when it is the one asked for.
    ZItem *pItem = player->GetRHandItem();
    if (pItem && pszTemplate) {
        ZItemTemplate *pTemplate = pItem->GetItemTemplate();
        if (!pTemplate || SDL_strcmp(pTemplate->m_pBaseGeom->Name(), pszTemplate) != 0)
            pItem = 0;
    }
    if (!pItem && !pszTemplate) {
        lua_pushboolean(L, 0);
        return 1;
    }
    // Made at the size it shows, in framebuffer pixels.
    const ImVec2 &Scale = ImGui::GetIO().DisplayFramebufferScale;
    const float sx = Scale.x > 0.0f ? Scale.x : 1.0f, sy = Scale.y > 0.0f ? Scale.y : 1.0f;
    const SItemSilhouetteSDL *pImage = ItemSilhouette(g_pModLuaGpuDevice, pItem, pszTemplate, width * sx, height * sy);
    if (!pImage) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const float w = pImage->lWidth / sx, h = pImage->lHeight / sy;
    const ImVec2 Centre(x + g_ModLua.HudPicture.fX, y + g_ModLua.HudPicture.fY);
    g_ModLua.pHudDrawList->AddImage((ImTextureID)(intptr_t)pImage->pTexture, ImVec2(Centre.x - w * 0.5f, Centre.y - h * 0.5f),
        ImVec2(Centre.x + w * 0.5f, Centre.y + h * 0.5f), ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), HudColor(0xffffff, fAlpha));
    lua_pushboolean(L, 1);
    lua_pushnumber(L, w);
    lua_pushnumber(L, h);
    return 3;
}

// The Reprisal radar draws its notched disc in disjoint screen rectangles.
// Project the floor once per view and reuse the visible polygons.
struct RadarPolygon {
    int start, count;
    ImVec2 min, max;
    ImU32 color;
};

struct RadarFloorplan {
    ImVector<ImVec2> points;
    ImVector<RadarPolygon> polygons;
    bool mapGeometry;

    void Draw(ImDrawList *list, ImU32 color) const
    {
        const ImVec2 min = list->GetClipRectMin(), max = list->GetClipRectMax();
        const ImDrawListFlags flags = list->Flags;
        // Adjacent triangles share edges. Feathering them leaves visible seams.
        if (mapGeometry)
            list->Flags &= ~ImDrawListFlags_AntiAliasedFill;
        for (const RadarPolygon &poly : polygons) {
            if (poly.min.x > max.x || poly.max.x < min.x || poly.min.y > max.y || poly.max.y < min.y)
                continue;
            const ImU32 fill = mapGeometry ? (poly.color & ~IM_COL32_A_MASK) | (color & IM_COL32_A_MASK) : color;
            list->AddConvexPolyFilled(points.Data + poly.start, poly.count, fill);
        }
        list->Flags = flags;
    }
};

static void AddRadarPolygon(RadarFloorplan &plan, const ImVec2 *pts, int vertices, ImU32 color)
{
    RadarPolygon poly = { plan.points.Size, vertices, pts[0], pts[0], color };
    plan.points.resize(poly.start + vertices);
    SDL_memcpy(plan.points.Data + poly.start, pts, vertices * sizeof(ImVec2));
    for (int i = 1; i < vertices; ++i) {
        poly.min.x = SDL_min(poly.min.x, pts[i].x);
        poly.min.y = SDL_min(poly.min.y, pts[i].y);
        poly.max.x = SDL_max(poly.max.x, pts[i].x);
        poly.max.y = SDL_max(poly.max.y, pts[i].y);
    }
    plan.polygons.push_back(poly);
}

// Clip the radar disc against a map triangle or navigation cell. Starting with the
// disc also covers large rooms whose corners all lie beyond the radar rim.
static void AddRadarCell(RadarFloorplan &plan, const ImVec2 *cell, int count, const ImVec2 *disc, ImU32 color = 0)
{
    if (count < 3)
        return;
    ImVec2 buffers[2][32 + 256];
    SDL_memcpy(buffers[0], disc, 32 * sizeof(ImVec2));
    int vertices = 32, buffer = 0;
    float area = 0;
    for (int i = 0, j = count - 1; i < count; j = i++)
        area += (cell[j].x - cell[0].x) * (cell[i].y - cell[0].y) -
            (cell[j].y - cell[0].y) * (cell[i].x - cell[0].x);
    if (SDL_fabsf(area) < 0.01f)
        return;
    for (int i = 0, j = count - 1; i < count && vertices >= 3; j = i++) {
        const ImVec2 &origin = cell[j];
        float dx = cell[i].x - origin.x, dy = cell[i].y - origin.y;
        int output = 0;
        ImVec2 prev = buffers[buffer][vertices - 1];
        float last = dx * (prev.y - origin.y) - dy * (prev.x - origin.x);
        for (int k = 0; k < vertices; ++k) {
            const ImVec2 &pt = buffers[buffer][k];
            float side = dx * (pt.y - origin.y) - dy * (pt.x - origin.x);
            if ((last < 0 && side > 0) || (last > 0 && side < 0)) {
                float t = last / (last - side);
                buffers[1 - buffer][output++] = ImVec2(prev.x + (pt.x - prev.x) * t, prev.y + (pt.y - prev.y) * t);
            }
            if ((area > 0 && side >= 0) || (area < 0 && side <= 0))
                buffers[1 - buffer][output++] = pt;
            prev = pt;
            last = side;
        }
        buffer = 1 - buffer;
        vertices = output;
    }
    if (vertices < 3)
        return;
    AddRadarPolygon(plan, buffers[buffer], vertices, color);
}

static int LuaHudFloorplan(lua_State *L)
{
    const float cx = ModCheckFinite(L, 1) + g_ModLua.HudPicture.fX;
    const float cy = ModCheckFinite(L, 2) + g_ModLua.HudPicture.fY;
    const float radius = ModCheckFinite(L, 3), range = ModCheckFinite(L, 4);
    const ImU32 color = HudColor(luaL_checkinteger(L, 5), ModOptFinite(L, 6, 1));
    // Where 47 sits relative to the disc's centre, for a radar that looks ahead.
    const float ox = static_cast<float>(ModOptFinite(L, 7, 0)), oy = static_cast<float>(ModOptFinite(L, 8, 0));
    const bool useMap = lua_toboolean(L, 9) != 0;
    ZHitman3 *player = ModHitman();
    V3 forward, right, origin;
    if (!g_ModLua.bInHudDraw || !player || radius < 1 ||
        radius > 512 || range < 1 || !ModLuaCameraAxes(forward, right))
        return 0;
    player->GetWorldPosition(origin);
    PF4RunTime::ZData *data = static_cast<PF4RunTime::ZData *>(g_pEngineData->m_pPathfinder4Data);
    static RadarFloorplan plan;
    static int frame = -1;
    static const PF4RunTime::ZData *lastData;
    const float view[] = { cx, cy, radius, range, ox, oy, origin[0], origin[1], origin[2],
        forward[0], forward[2], right[0], right[2], useMap ? 1.0f : 0.0f };
    static float lastView[SDL_arraysize(view)];
    if (frame == ImGui::GetFrameCount() && data == lastData && SDL_memcmp(lastView, view, sizeof(view)) == 0) {
        plan.Draw(g_ModLua.pHudDrawList, color);
        return 0;
    }
    frame = ImGui::GetFrameCount();
    lastData = data;
    SDL_memcpy(lastView, view, sizeof(view));
    plan.points.resize(0);
    plan.polygons.resize(0);
    const float scale = radius / range;
    const float fr = SDL_sqrtf(forward[0] * forward[0] + forward[2] * forward[2]);
    const float rr = SDL_sqrtf(right[0] * right[0] + right[2] * right[2]);
    if (fr < 0.0001f || rr < 0.0001f)
        return 0;
    ImVec2 disc[32];
    for (int i = 0; i < 32; ++i) {
        const float angle = i * (6.2831853f / 32);
        disc[i] = ImVec2(cx + radius * SDL_cosf(angle), cy + radius * SDL_sinf(angle));
    }
    // Reject a polygon if every vertex lies beyond the same side of the
    // disc's bounding box. Keep rooms that span the whole disc.
    auto project = [&](float x, float z, int &outside) {
        const float dx = x - origin[0], dz = z - origin[2];
        const float u = (dx * right[0] + dz * right[2]) * scale / rr + ox;
        const float v = -(dx * forward[0] + dz * forward[2]) * scale / fr + oy;
        outside &= (u < -radius) | ((u > radius) << 1) | ((v < -radius) << 2) | ((v > radius) << 3);
        return ImVec2(cx + u, cy + v);
    };
    int32 count = 0;
    const SMapFloorTriangle *floor = useMap ? MapFloorTriangles(&count) : nullptr;
    plan.mapGeometry = count > 0;
    if (plan.mapGeometry) {
        // Most of a large map lies beyond the disc.
        const float reach = (radius + SDL_fabsf(ox) + SDL_fabsf(oy)) / scale;
        for (int i = 0; i < count; ++i) {
            const float far = reach + floor[i].reach;
            if (SDL_fabsf(floor[i].xz[0][0] - origin[0]) > far || SDL_fabsf(floor[i].xz[0][1] - origin[2]) > far)
                continue;
            ImVec2 points[3];
            int outside = 15;
            for (int j = 0; j < 3; ++j)
                points[j] = project(floor[i].xz[j][0], floor[i].xz[j][1], outside);
            if (outside)
                continue;
            // Most triangles of a detailed plan lie wholly on the disc.
            bool inside = true;
            for (const ImVec2 &p : points)
                inside &= (p.x - cx) * (p.x - cx) + (p.y - cy) * (p.y - cy) < 0.99f * radius * radius;
            if (inside)
                AddRadarPolygon(plan, points, 3, HudColor(floor[i].rgb, 1));
            else
                AddRadarCell(plan, points, 3, disc, HudColor(floor[i].rgb, 1));
        }
        plan.Draw(g_ModLua.pHudDrawList, color);
        return 0;
    }
    PF4::ZLocation loc;
    if (!data || !data->MapLocation(origin, loc) || loc.Graph() < 0 || loc.Graph() >= data->GraphCount())
        return 0;
    const auto &graph = data->m_pGraphs[loc.Graph()];
    for (int i = 0; i < graph.m_iComponents; ++i) {
        const auto &cell = data->m_pComponents[graph.m_iFirstComponent + i];
        ImVec2 points[256];
        int outside = 15;
        float lowest = 1e30f, highest = -1e30f;
        for (int j = 0; j < cell.m_Corners; ++j) {
            const auto &v = data->m_pVertices[data->m_pCorners[cell.m_FirstCorner + j].m_iVertex];
            points[j] = project(v.m_kPos[0], v.m_kPos[1], outside);
            lowest = SDL_min(lowest, v.m_fHeight);
            highest = SDL_max(highest, v.m_fHeight);
        }
        if (outside || !MapFloorHeightVisible(origin[1], lowest, highest))
            continue;
        AddRadarCell(plan, points, cell.m_Corners, disc);
    }
    plan.Draw(g_ModLua.pHudDrawList, color);
    return 0;
}

static int LuaHudRect(lua_State *L)
{
    if (!HudDrawing())
        return 0;
    float x = static_cast<float>(ModCheckFinite(L, 1)) + g_ModLua.HudPicture.fX;
    float y = static_cast<float>(ModCheckFinite(L, 2)) + g_ModLua.HudPicture.fY;
    float w = static_cast<float>(ModCheckFinite(L, 3));
    float h = static_cast<float>(ModCheckFinite(L, 4));
    uint32 lRgb = static_cast<uint32>(luaL_checkinteger(L, 5));
    float fAlpha = static_cast<float>(ModOptFinite(L, 6, 1.0));
    g_ModLua.pHudDrawList->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), HudColor(lRgb, fAlpha));
    return 0;
}

static int LuaHudRectOutline(lua_State *L)
{
    if (!HudDrawing())
        return 0;
    float x = static_cast<float>(ModCheckFinite(L, 1)) + g_ModLua.HudPicture.fX;
    float y = static_cast<float>(ModCheckFinite(L, 2)) + g_ModLua.HudPicture.fY;
    float w = static_cast<float>(ModCheckFinite(L, 3));
    float h = static_cast<float>(ModCheckFinite(L, 4));
    uint32 lRgb = static_cast<uint32>(luaL_checkinteger(L, 5));
    float fAlpha = static_cast<float>(ModOptFinite(L, 6, 1.0));
    float fThick = static_cast<float>(ModOptFinite(L, 7, 1.5));
    g_ModLua.pHudDrawList->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), HudColor(lRgb, fAlpha), 0.0f, 0, fThick);
    return 0;
}

static int LuaHudBand(lua_State *L)
{
    if (!HudDrawing())
        return 0;
    float x = static_cast<float>(ModCheckFinite(L, 1)) + g_ModLua.HudPicture.fX;
    float y = static_cast<float>(ModCheckFinite(L, 2)) + g_ModLua.HudPicture.fY;
    float w = static_cast<float>(ModCheckFinite(L, 3));
    float h = static_cast<float>(ModCheckFinite(L, 4));
    float fAlpha = static_cast<float>(ModOptFinite(L, 5, 1.0));
    float fRule = SDL_max(1.5f, g_ModLua.HudPicture.fHeight * 0.0025f);
    HudBand(g_ModLua.pHudDrawList, ImVec2(x, y), ImVec2(x + w, y + h), fRule, fAlpha);
    return 0;
}

// A HUD text call's font: true or nil for the condensed face, false for the
// body face, or one of them by name ("condensed", "body", "heavy").
static ImFont *LuaHudFontArg(lua_State *L, int lIndex)
{
    if (lua_isinteger(L, lIndex)) {
        auto font = ModLuaFont(lua_tointeger(L, lIndex));
        luaL_argcheck(L, font, lIndex, "unknown font");
        return font;
    }
    if (lua_isnoneornil(L, lIndex))
        return HudCondensed();
    if (lua_type(L, lIndex) == LUA_TSTRING) {
        const char *pszName = lua_tostring(L, lIndex);
        if (!SDL_strcmp(pszName, "condensed"))
            return HudCondensed();
        if (!SDL_strcmp(pszName, "body"))
            return HudBody();
        if (!SDL_strcmp(pszName, "heavy"))
            return HudHeavy();
        luaL_argerror(L, lIndex, "expected \"condensed\", \"body\" or \"heavy\"");
        return 0;
    }
    return lua_toboolean(L, lIndex) ? HudCondensed() : HudBody();
}

static int LuaHudText(lua_State *L)
{
    if (!HudDrawing())
        return 0;
    float x = static_cast<float>(ModCheckFinite(L, 1)) + g_ModLua.HudPicture.fX;
    float y = static_cast<float>(ModCheckFinite(L, 2)) + g_ModLua.HudPicture.fY;
    float fSize = static_cast<float>(ModCheckFinite(L, 3));
    uint32 lRgb = static_cast<uint32>(luaL_checkinteger(L, 4));
    float fAlpha = static_cast<float>(ModCheckFinite(L, 5));
    const char *pszText = luaL_checkstring(L, 6);
    ImFont *pFont = LuaHudFontArg(L, 7);
    bool bShadow = lua_isnoneornil(L, 8) ? true : (lua_toboolean(L, 8) != 0);
    if (bShadow)
        HudText(g_ModLua.pHudDrawList, pFont, fSize, ImVec2(x + 1.0f, y + 1.0f), HudColor(HUD_BLACK, 0.75f * fAlpha), pszText);
    HudText(g_ModLua.pHudDrawList, pFont, fSize, ImVec2(x, y), HudColor(lRgb, fAlpha), pszText);
    return 0;
}

static int LuaHudTextSize(lua_State *L)
{
    float fSize = static_cast<float>(ModCheckFinite(L, 1));
    const char *pszText = luaL_checkstring(L, 2);
    ImFont *pFont = ImGui::GetCurrentContext() ? LuaHudFontArg(L, 3) : nullptr;
    ImVec2 Sz = pFont ? HudTextSize(pFont, fSize, pszText) : ImVec2(0, 0);
    lua_pushnumber(L, Sz.x);
    lua_pushnumber(L, Sz.y);
    return 2;
}

static int LuaHudIconTarget(lua_State *L)
{
    if (!HudDrawing())
        return 0;
    float x = static_cast<float>(ModCheckFinite(L, 1)) + g_ModLua.HudPicture.fX;
    float y = static_cast<float>(ModCheckFinite(L, 2)) + g_ModLua.HudPicture.fY;
    float fSize = static_cast<float>(ModCheckFinite(L, 3));
    float fAlpha = static_cast<float>(ModOptFinite(L, 4, 1.0));
    HudIconTarget(g_ModLua.pHudDrawList, ImVec2(x, y), fSize, fAlpha);
    return 0;
}

static int LuaHudWorldToScreen(lua_State *L)
{
    float vWorld[3] = {
        static_cast<float>(ModCheckFinite(L, 1)),
        static_cast<float>(ModCheckFinite(L, 2)),
        static_cast<float>(ModCheckFinite(L, 3))
    };
    float fU = 0.0f, fV = 0.0f, fDepth = 0.0f;
    if (!HighlightProject(vWorld, &fU, &fV, &fDepth) || fU < 0.0f || fU > 1.0f || fV < 0.0f || fV > 1.0f) {
        lua_pushnil(L);
        lua_pushnil(L);
        lua_pushboolean(L, 0);
        return 3;
    }
    lua_pushnumber(L, g_ModLua.HudPicture.ProjectX(fU));
    lua_pushnumber(L, g_ModLua.HudPicture.ProjectY(fV));
    lua_pushboolean(L, 1);
    return 3;
}

int32 ModHudElementIndex(const char *pszName)
{
    static const char *const s_apszElements[MOD_HUD_COUNT] = { "health", "weapon", "compass", "crosshair", "info", "actions", "rating" };
    for (int32 i = 0; i < MOD_HUD_COUNT; i++) {
        if (SDL_strcasecmp(pszName, s_apszElements[i]) == 0)
            return i;
    }
    return -1;
}

static int LuaHudSetVanillaVisible(lua_State *L)
{
    const char *pszElem = luaL_checkstring(L, 1);
    bool bHidden = !lua_toboolean(L, 2);
    if (SDL_strcasecmp(pszElem, "all") == 0) {
        for (int32 i = 0; i < MOD_HUD_COUNT; i++)
            g_ModLua.abHudHidden[i] = bHidden;
    } else {
        const int32 lElement = ModHudElementIndex(pszElem);
        if (lElement >= 0)
            g_ModLua.abHudHidden[lElement] = bHidden;
    }
    return 0;
}

static int LuaHudLine(lua_State *L)
{
    if (!HudDrawing())
        return 0;
    float x1 = static_cast<float>(ModCheckFinite(L, 1)) + g_ModLua.HudPicture.fX;
    float y1 = static_cast<float>(ModCheckFinite(L, 2)) + g_ModLua.HudPicture.fY;
    float x2 = static_cast<float>(ModCheckFinite(L, 3)) + g_ModLua.HudPicture.fX;
    float y2 = static_cast<float>(ModCheckFinite(L, 4)) + g_ModLua.HudPicture.fY;
    uint32 lRgb = static_cast<uint32>(luaL_checkinteger(L, 5));
    float fAlpha = static_cast<float>(ModOptFinite(L, 6, 1.0));
    float fThick = static_cast<float>(ModOptFinite(L, 7, 1.5));
    g_ModLua.pHudDrawList->AddLine(ImVec2(x1, y1), ImVec2(x2, y2), HudColor(lRgb, fAlpha), fThick);
    return 0;
}

static int LuaHudCircle(lua_State *L)
{
    if (!HudDrawing())
        return 0;
    float cx = static_cast<float>(ModCheckFinite(L, 1)) + g_ModLua.HudPicture.fX;
    float cy = static_cast<float>(ModCheckFinite(L, 2)) + g_ModLua.HudPicture.fY;
    float r = static_cast<float>(ModCheckFinite(L, 3));
    uint32 lRgb = static_cast<uint32>(luaL_checkinteger(L, 4));
    float fAlpha = static_cast<float>(ModOptFinite(L, 5, 1.0));
    bool bFilled = lua_isnoneornil(L, 6) ? true : (lua_toboolean(L, 6) != 0);
    float fThick = static_cast<float>(ModOptFinite(L, 7, 1.5));
    // 0 lets ImGui pick the segment count from the radius.
    int lSegments = static_cast<int>(SDL_clamp(luaL_optinteger(L, 8, 0), 0, 512));
    if (bFilled)
        g_ModLua.pHudDrawList->AddCircleFilled(ImVec2(cx, cy), r, HudColor(lRgb, fAlpha), lSegments);
    else
        g_ModLua.pHudDrawList->AddCircle(ImVec2(cx, cy), r, HudColor(lRgb, fAlpha), lSegments, fThick);
    return 0;
}

// The game picture for HUD calls made outside hud_draw (layout questions).
static SHudPicture CurrentPicture()
{
    if (g_ModLua.bInHudDraw || !ImGui::GetCurrentContext())
        return g_ModLua.HudPicture;
    SHudPicture Picture;
    HudGetPicture(&Picture);
    return Picture;
}

static ImVec2 HudPoint(lua_State *L, int lX)
{
    return ImVec2(static_cast<float>(ModCheckFinite(L, lX)) + g_ModLua.HudPicture.fX,
        static_cast<float>(ModCheckFinite(L, lX + 1)) + g_ModLua.HudPicture.fY);
}

// obm.hud.game_hud_shown(): whether the game's own HUD is up (not in menus,
// the pause map, cutscenes or the pause, and 47 is in the scene).
static int LuaHudGameHudShown(lua_State *L)
{
    lua_pushboolean(L, HudGameHudShown() ? 1 : 0);
    return 1;
}

// obm.hud.logical_to_screen(x, y): a point of the game's 512 x 448 logical
// screen (the PS2 HUD's coordinates; in widescreen they run past 0 and 512)
// in HUD pixels.
static int LuaHudLogicalToScreen(lua_State *L)
{
    const SHudPicture Picture = CurrentPicture();
    const ImVec2 At = HudLogicalToScreen(Picture, static_cast<float>(ModCheckFinite(L, 1)), static_cast<float>(ModCheckFinite(L, 2)));
    lua_pushnumber(L, At.x - Picture.fX);
    lua_pushnumber(L, At.y - Picture.fY);
    return 2;
}

// obm.hud.place(w, h [, corner]): where a mod's box goes so that mods' boxes
// do not overlap: each corner keeps a stack that starts clear of the game's
// own HUD there and grows away from the corner, one box after another in the
// order the mods draw (their load order). The stacks start empty each frame.
enum {
    HUD_CORNER_TOP_LEFT = 0,
    HUD_CORNER_TOP_RIGHT,
    HUD_CORNER_BOTTOM_LEFT,
    HUD_CORNER_BOTTOM_RIGHT,
    HUD_CORNER_COUNT
};
static const char *const s_apszHudCorners[HUD_CORNER_COUNT] = { "top_left", "top_right", "bottom_left", "bottom_right" };
// Where each corner's stack starts, in the game's 512 x 448 logical pixels
// (the side edge; the corner HUD moves out by the edge shift in widescreen):
// under the action hints at the top left, under the compass at the top
// right, and over the health display and the weapon display at the bottom.
static const float s_afHudCornerX[HUD_CORNER_COUNT] = { 22.0f, 471.0f, 22.0f, 471.0f };
static const float s_afHudCornerY[HUD_CORNER_COUNT] = { 92.0f, 38.0f, 380.0f, 380.0f };
static float s_afHudCornerUsed[HUD_CORNER_COUNT];

static int LuaHudPlace(lua_State *L)
{
    const float fW = SDL_max(0.0f, static_cast<float>(ModCheckFinite(L, 1)));
    const float fH = SDL_max(0.0f, static_cast<float>(ModCheckFinite(L, 2)));
    const char *pszCorner = luaL_optstring(L, 3, "top_right");
    int32 lCorner = -1;
    for (int32 i = 0; i != HUD_CORNER_COUNT; i++) {
        if (SDL_strcmp(pszCorner, s_apszHudCorners[i]) == 0)
            lCorner = i;
    }
    if (lCorner < 0)
        return luaL_argerror(L, 3, "top_left, top_right, bottom_left or bottom_right");
    const bool bLeft = lCorner == HUD_CORNER_TOP_LEFT || lCorner == HUD_CORNER_BOTTOM_LEFT;
    const bool bTop = lCorner == HUD_CORNER_TOP_LEFT || lCorner == HUD_CORNER_TOP_RIGHT;
    const SHudPicture Picture = CurrentPicture();
    const float fEdge = PortHudEdgeShift();
    const ImVec2 At = HudLogicalToScreen(Picture, s_afHudCornerX[lCorner] + (bLeft ? -fEdge : fEdge), s_afHudCornerY[lCorner]);
    float x = At.x - Picture.fX - (bLeft ? 0.0f : fW);
    float y = At.y - Picture.fY;
    y = bTop ? y + s_afHudCornerUsed[lCorner] : y - s_afHudCornerUsed[lCorner] - fH;
    // Only boxes drawn this frame take room.
    if (g_ModLua.bInHudDraw)
        s_afHudCornerUsed[lCorner] += fH + Picture.fHeight * 0.012f;
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    return 2;
}

// obm.hud.edge_shift(): how far, in logical pixels, the game's corner HUD
// elements move out with the launcher's widescreen HUD anchoring (0 when off).
static int LuaHudEdgeShift(lua_State *L)
{
    lua_pushnumber(L, PortHudEdgeShift());
    return 1;
}

// obm.hud.preview(): true in test captures with OPENBLOOD_HUD_PREVIEW=1, when
// HUD mods should show their warnings whatever the game state.
static int LuaHudPreview(lua_State *L)
{
    lua_pushboolean(L, SDL_getenv("OPENBLOOD_HUD_PREVIEW") ? 1 : 0);
    return 1;
}

// obm.hud.arc(x, y, radius, from, to, rgb [, alpha [, thickness [, segments]]]):
// a stroked arc; angles in degrees, 0 to the right and growing clockwise.
static int LuaHudArc(lua_State *L)
{
    if (!HudDrawing())
        return 0;
    const ImVec2 Centre = HudPoint(L, 1);
    const float fRadius = static_cast<float>(ModCheckFinite(L, 3));
    const float fFrom = static_cast<float>(ModCheckFinite(L, 4)) * (3.14159265f / 180.0f);
    const float fTo = static_cast<float>(ModCheckFinite(L, 5)) * (3.14159265f / 180.0f);
    const uint32 lRgb = static_cast<uint32>(luaL_checkinteger(L, 6));
    const float fAlpha = static_cast<float>(ModOptFinite(L, 7, 1.0));
    const float fThickness = static_cast<float>(ModOptFinite(L, 8, 1.5));
    const int lSegments = static_cast<int>(SDL_clamp(luaL_optinteger(L, 9, 32), 1, 512));
    g_ModLua.pHudDrawList->PathArcTo(Centre, fRadius, fFrom, fTo, lSegments);
    g_ModLua.pHudDrawList->PathStroke(HudColor(lRgb, fAlpha), ImDrawFlags_None, fThickness);
    return 0;
}

enum {
    MOD_HUD_POLYGON_POINTS = 64
};

// obm.hud.polygon(points, rgb [, alpha [, filled [, thickness]]]): points is
// {x1, y1, x2, y2, ...}; filled (the default) takes any simple polygon, convex
// or not, in either winding, otherwise the closed outline is stroked inside
// the shape, as ImGui strokes its rectangles and quads.
static int LuaHudPolygon(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    const uint32 lRgb = static_cast<uint32>(luaL_checkinteger(L, 2));
    const float fAlpha = static_cast<float>(ModOptFinite(L, 3, 1.0));
    const bool bFilled = lua_isnoneornil(L, 4) ? true : lua_toboolean(L, 4) != 0;
    const float fThickness = static_cast<float>(ModOptFinite(L, 5, 1.5));
    const lua_Integer lValues = luaL_len(L, 1);
    luaL_argcheck(L, lValues >= 6 && lValues % 2 == 0 && lValues <= 2 * MOD_HUD_POLYGON_POINTS, 1,
        "expected 3 to 64 points as x, y pairs");
    if (!HudDrawing())
        return 0;
    ImVec2 aPoints[MOD_HUD_POLYGON_POINTS];
    const int lPoints = static_cast<int>(lValues / 2);
    for (int i = 0; i < lPoints; i++) {
        lua_rawgeti(L, 1, 2 * i + 1);
        lua_rawgeti(L, 1, 2 * i + 2);
        aPoints[i] = ImVec2(static_cast<float>(ModCheckFinite(L, -2)) + g_ModLua.HudPicture.fX,
            static_cast<float>(ModCheckFinite(L, -1)) + g_ModLua.HudPicture.fY);
        lua_pop(L, 2);
    }
    if (bFilled) {
        // ImGui's triangulation and anti-aliased edge expect the points
        // clockwise on screen.
        float fArea = 0.0f;
        for (int i = 0, j = lPoints - 1; i < lPoints; j = i++)
            fArea += aPoints[j].x * aPoints[i].y - aPoints[i].x * aPoints[j].y;
        if (fArea < 0.0f) {
            for (int i = 0, j = lPoints - 1; i < j; i++, j--) {
                const ImVec2 Swap = aPoints[i];
                aPoints[i] = aPoints[j];
                aPoints[j] = Swap;
            }
        }
        g_ModLua.pHudDrawList->AddConcavePolyFilled(aPoints, lPoints, HudColor(lRgb, fAlpha));
    } else
        g_ModLua.pHudDrawList->AddPolyline(aPoints, lPoints, HudColor(lRgb, fAlpha), fThickness, ImDrawFlags_Closed | ImDrawFlags_StrokeInside);
    return 0;
}

// obm.hud.gradient_rect(x, y, w, h, rgb, left_alpha, right_alpha [, vertical])
static int LuaHudGradientRect(lua_State *L)
{
    if (!HudDrawing())
        return 0;
    const ImVec2 Min = HudPoint(L, 1);
    const ImVec2 Max(Min.x + static_cast<float>(ModCheckFinite(L, 3)), Min.y + static_cast<float>(ModCheckFinite(L, 4)));
    const uint32 lRgb = static_cast<uint32>(luaL_checkinteger(L, 5));
    const ImU32 start = HudColor(lRgb, static_cast<float>(ModCheckFinite(L, 6)));
    const ImU32 end = HudColor(lRgb, static_cast<float>(ModCheckFinite(L, 7)));
    const bool vertical = lua_toboolean(L, 8);
    g_ModLua.pHudDrawList->AddRectFilledMultiColor(Min, Max, start, vertical ? start : end, end, vertical ? end : start);
    return 0;
}

// obm.hud.radial_gradient(x, y, inner, outer, rgb, inner_alpha, outer_alpha
// [, segments]): a ring between two radii whose opacity runs from the inner
// edge to the outer one; inner 0 fills the disc.
static int LuaHudRadialGradient(lua_State *L)
{
    if (!HudDrawing())
        return 0;
    const ImVec2 Centre = HudPoint(L, 1);
    const float fInner = SDL_max(0.0f, ModCheckFinite(L, 3));
    const float fOuter = ModCheckFinite(L, 4);
    const uint32 lRgb = static_cast<uint32>(luaL_checkinteger(L, 5));
    const ImU32 lIn = HudColor(lRgb, static_cast<float>(ModCheckFinite(L, 6)));
    const ImU32 lOut = HudColor(lRgb, static_cast<float>(ModCheckFinite(L, 7)));
    const int lSegments = static_cast<int>(SDL_clamp(luaL_optinteger(L, 8, 64), 8, 512));
    if (fOuter <= fInner || fOuter > 8192.0f)
        return 0;
    ImDrawList *pList = g_ModLua.pHudDrawList;
    const ImVec2 Uv = ImGui::GetFontTexUvWhitePixel();
    pList->PrimReserve(lSegments * 6, (lSegments + 1) * 2);
    const ImDrawIdx lBase = static_cast<ImDrawIdx>(pList->_VtxCurrentIdx);
    for (int i = 0; i <= lSegments; i++) {
        const float fAngle = i * (6.2831853f / lSegments);
        const float c = SDL_cosf(fAngle), s = SDL_sinf(fAngle);
        pList->PrimWriteVtx(ImVec2(Centre.x + c * fInner, Centre.y + s * fInner), Uv, lIn);
        pList->PrimWriteVtx(ImVec2(Centre.x + c * fOuter, Centre.y + s * fOuter), Uv, lOut);
    }
    for (int i = 0; i < lSegments; i++) {
        const ImDrawIdx a = static_cast<ImDrawIdx>(lBase + i * 2);
        pList->PrimWriteIdx(a);
        pList->PrimWriteIdx(static_cast<ImDrawIdx>(a + 1));
        pList->PrimWriteIdx(static_cast<ImDrawIdx>(a + 3));
        pList->PrimWriteIdx(a);
        pList->PrimWriteIdx(static_cast<ImDrawIdx>(a + 3));
        pList->PrimWriteIdx(static_cast<ImDrawIdx>(a + 2));
    }
    return 0;
}

// obm.hud.push_clip(x, y, w, h): later HUD drawing shows only inside the
// rectangle (and any clip already pushed) until obm.hud.pop_clip().
// A clip edge on the nearest framebuffer pixel, where the renderer's scissor
// falls: clips that meet then share the edge, with no gap or overlap between.
static float HudClipEdge(float fValue, float fScale)
{
    if (fScale <= 0.0f)
        fScale = 1.0f;
    return SDL_roundf(fValue * fScale) / fScale;
}

static int LuaHudPushClip(lua_State *L)
{
    if (!HudDrawing())
        return 0;
    const ImVec2 Corner = HudPoint(L, 1);
    const float w = ModCheckFinite(L, 3), h = ModCheckFinite(L, 4);
    const ImVec2 &Scale = ImGui::GetIO().DisplayFramebufferScale;
    const ImVec2 Min(HudClipEdge(Corner.x, Scale.x), HudClipEdge(Corner.y, Scale.y));
    const ImVec2 Max(HudClipEdge(Corner.x + w, Scale.x), HudClipEdge(Corner.y + h, Scale.y));
    g_ModLua.pHudDrawList->PushClipRect(Min, Max, true);
    g_ModLua.lHudClipDepth++;
    return 0;
}

static int LuaHudPopClip(lua_State *L)
{
    (void)L;
    if (HudDrawing() && g_ModLua.lHudClipDepth > 0) {
        g_ModLua.pHudDrawList->PopClipRect();
        g_ModLua.lHudClipDepth--;
    }
    return 0;
}

// obm.hud.icon(name, x, y, size [, options]): one of the port's HUD icons
// (hudstylesdl.h), centred on x, y with half-size size. options: alpha,
// color (person), angle (person and hitman: degrees clockwise from up),
// hollow (person).
static int LuaHudIcon(lua_State *L)
{
    static const char *const s_apszIcons[] = { "point_of_interest", "exit", "target", "person", "hitman", "alert", "trespass", "health", 0 };
    const int lIcon = luaL_checkoption(L, 1, 0, s_apszIcons);
    const float fSize = static_cast<float>(ModCheckFinite(L, 4));
    float fAlpha = 1.0f;
    uint32 lRgb = HUD_WHITE;
    float fAngle = 0.0f;
    bool bHollow = false;
    if (lua_istable(L, 5)) {
        lua_getfield(L, 5, "alpha");
        fAlpha = static_cast<float>(ModOptFinite(L, -1, 1.0));
        lua_getfield(L, 5, "color");
        lRgb = static_cast<uint32>(luaL_optinteger(L, -1, HUD_WHITE));
        lua_getfield(L, 5, "angle");
        fAngle = static_cast<float>(ModOptFinite(L, -1, 0.0)) * (3.14159265f / 180.0f);
        lua_getfield(L, 5, "hollow");
        bHollow = lua_toboolean(L, -1) != 0;
        lua_pop(L, 4);
    }
    if (!HudDrawing())
        return 0;
    const ImVec2 Centre = HudPoint(L, 2);
    ImDrawList *pList = g_ModLua.pHudDrawList;
    switch (lIcon) {
    case 0:
        HudIconPointOfInterest(pList, Centre, fSize, fAlpha);
        break;
    case 1:
        HudIconExit(pList, Centre, fSize, fAlpha);
        break;
    case 2:
        HudIconTarget(pList, Centre, fSize, fAlpha);
        break;
    case 3:
        HudIconPerson(pList, Centre, fSize, lRgb, fAngle, bHollow, fAlpha);
        break;
    case 4:
        HudIconHitman(pList, Centre, fSize, fAngle, fAlpha);
        break;
    case 5:
        HudGlyphAlert(pList, Centre, fSize, HudColor(lRgb, fAlpha));
        break;
    case 6:
        HudGlyphTrespass(pList, Centre, fSize, HudColor(lRgb, fAlpha));
        break;
    default:
        HudGlyphHealth(pList, Centre, fSize, HudColor(lRgb, fAlpha));
        break;
    }
    return 0;
}

static int LuaHudProgressBar(lua_State *L)
{
    if (!HudDrawing())
        return 0;
    float x = static_cast<float>(ModCheckFinite(L, 1)) + g_ModLua.HudPicture.fX;
    float y = static_cast<float>(ModCheckFinite(L, 2)) + g_ModLua.HudPicture.fY;
    float w = static_cast<float>(ModCheckFinite(L, 3));
    float h = static_cast<float>(ModCheckFinite(L, 4));
    float fFrac = SDL_clamp(static_cast<float>(ModCheckFinite(L, 5)), 0.0f, 1.0f);
    uint32 lFg = static_cast<uint32>(luaL_optinteger(L, 6, HUD_RED));
    uint32 lBg = static_cast<uint32>(luaL_optinteger(L, 7, 0x18181b));
    float fAlpha = static_cast<float>(ModOptFinite(L, 8, 0.9));
    g_ModLua.pHudDrawList->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), HudColor(lBg, fAlpha));
    if (fFrac > 0.0f)
        g_ModLua.pHudDrawList->AddRectFilled(ImVec2(x, y), ImVec2(x + w * fFrac, y + h), HudColor(lFg, fAlpha));
    return 0;
}

// Slots are public IDs. Reuse holes without moving live handles on reload.
static int FreeImage()
{
    for (int i = 0; i < MOD_LUA_MAX_HUD_IMAGES; ++i)
        if (!g_ModLua.aHudImages[i].szOwner[0])
            return i;
    return -1;
}

static int LuaHudLoadImage(lua_State *L)
{
    const char *pszRel = luaL_checkstring(L, 1);
    for (int32 i = 0; i < g_ModLua.lHudImageCount; i++) {
        if (!SDL_strcmp(g_ModLua.aHudImages[i].szOwner, g_ModLua.szCurrentModId) &&
            SDL_strcasecmp(g_ModLua.aHudImages[i].szKey, pszRel) == 0 && g_ModLua.aHudImages[i].pTexture) {
            lua_createtable(L, 0, 3);
            lua_pushinteger(L, i + 1);
            lua_setfield(L, -2, "id");
            lua_pushinteger(L, g_ModLua.aHudImages[i].lWidth);
            lua_setfield(L, -2, "w");
            lua_pushinteger(L, g_ModLua.aHudImages[i].lHeight);
            lua_setfield(L, -2, "h");
            return 1;
        }
    }
    int32 lIdx = FreeImage();
    if (!g_pModLuaGpuDevice || lIdx < 0) {
        lua_pushnil(L);
        return 1;
    }
    size_t lSize = 0;
    void *pBytes = ModVfsReadFile(pszRel, &lSize);
    if (!pBytes) {
        lua_pushnil(L);
        return 1;
    }
    int32 lW = 0, lH = 0;
    SDL_GPUTexture *pTex = ModUploadPngTexture(g_pModLuaGpuDevice, pBytes, lSize, &lW, &lH);
    SDL_free(pBytes);
    if (!pTex) {
        lua_pushnil(L);
        return 1;
    }
    g_ModLua.lHudImageCount = SDL_max(g_ModLua.lHudImageCount, lIdx + 1);
    SDL_strlcpy(g_ModLua.aHudImages[lIdx].szOwner, g_ModLua.szCurrentModId, sizeof(g_ModLua.aHudImages[lIdx].szOwner));
    SDL_strlcpy(g_ModLua.aHudImages[lIdx].szKey, pszRel, sizeof(g_ModLua.aHudImages[lIdx].szKey));
    g_ModLua.aHudImages[lIdx].pTexture = pTex;
    g_ModLua.aHudImages[lIdx].lWidth = lW;
    g_ModLua.aHudImages[lIdx].lHeight = lH;
    lua_createtable(L, 0, 3);
    lua_pushinteger(L, lIdx + 1);
    lua_setfield(L, -2, "id");
    lua_pushinteger(L, lW);
    lua_setfield(L, -2, "w");
    lua_pushinteger(L, lH);
    lua_setfield(L, -2, "h");
    return 1;
}

static void PushHudImage(lua_State *L, int32 lIdx)
{
    lua_createtable(L, 0, 3);
    lua_pushinteger(L, lIdx + 1);
    lua_setfield(L, -2, "id");
    lua_pushinteger(L, g_ModLua.aHudImages[lIdx].lWidth);
    lua_setfield(L, -2, "w");
    lua_pushinteger(L, g_ModLua.aHudImages[lIdx].lHeight);
    lua_setfield(L, -2, "h");
}

// obm.hud.snapshot(name, x, y, w, h [, opts]): copies a part of the game
// picture (HUD pixels, without the HUD and mod drawings) into an image.
// opts: max_w, max_h (scaled down to fit), levels (brightened when dark).
// The copy is taken from the picture the coming frame draws, so a camera
// set this frame is in it. Taking the same name again reuses its image.
static int LuaHudSnapshot(lua_State *L)
{
    const char *pszName = luaL_checkstring(L, 1);
    const float x = ModCheckFinite(L, 2);
    const float y = ModCheckFinite(L, 3);
    const float w = ModCheckFinite(L, 4);
    const float h = ModCheckFinite(L, 5);
    int32 lMaxW = 0;
    int32 lMaxH = 0;
    bool bLevels = false;
    if (lua_istable(L, 6)) {
        float fValue = 0.0f;
        if (ModReadFloatField(L, 6, "max_w", &fValue))
            lMaxW = static_cast<int32>(fValue);
        if (ModReadFloatField(L, 6, "max_h", &fValue))
            lMaxH = static_cast<int32>(fValue);
        lua_getfield(L, 6, "levels");
        bLevels = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
    }
    const SHudPicture Picture = CurrentPicture();
    if (!g_pModLuaGpuDevice || Picture.fWidth <= 0.0f || Picture.fHeight <= 0.0f || w <= 0.0f || h <= 0.0f) {
        lua_pushnil(L);
        return 1;
    }
    char szKey[sizeof(g_ModLua.aHudImages[0].szKey)];
    SDL_snprintf(szKey, sizeof(szKey), "snapshot:%s:%s", g_ModLua.szCurrentModId, pszName);
    int32 lIdx = -1;
    for (int32 i = 0; i < g_ModLua.lHudImageCount; i++) {
        if (g_ModLua.aHudImages[i].bSnapshot && SDL_strcmp(g_ModLua.aHudImages[i].szKey, szKey) == 0) {
            lIdx = i;
            break;
        }
    }
    if (lIdx < 0) {
        lIdx = FreeImage();
        if (lIdx < 0) {
            lua_pushnil(L);
            return 1;
        }
        g_ModLua.lHudImageCount = SDL_max(g_ModLua.lHudImageCount, lIdx + 1);
        SLuaHudImage &New = g_ModLua.aHudImages[lIdx];
        SDL_zero(New);
        SDL_strlcpy(New.szKey, szKey, sizeof(New.szKey));
        SDL_strlcpy(New.szOwner, g_ModLua.szCurrentModId, sizeof(New.szOwner));
        New.bSnapshot = true;
    }
    SLuaHudImage &Image = g_ModLua.aHudImages[lIdx];
    Image.afSnapRect[0] = SDL_clamp((x + Picture.fInsetX) / Picture.FullWidth(), 0.0f, 1.0f);
    Image.afSnapRect[1] = SDL_clamp((y + Picture.fInsetY) / Picture.FullHeight(), 0.0f, 1.0f);
    Image.afSnapRect[2] = SDL_clamp((x + w + Picture.fInsetX) / Picture.FullWidth(), 0.0f, 1.0f);
    Image.afSnapRect[3] = SDL_clamp((y + h + Picture.fInsetY) / Picture.FullHeight(), 0.0f, 1.0f);
    Image.lSnapMaxWidth = SDL_max(0, lMaxW);
    Image.lSnapMaxHeight = SDL_max(0, lMaxH);
    Image.bSnapLevels = bLevels;
    Image.bSnapPending = Image.afSnapRect[2] > Image.afSnapRect[0] && Image.afSnapRect[3] > Image.afSnapRect[1];
    if (!Image.bSnapPending) {
        lua_pushnil(L);
        return 1;
    }
    // Until the copy is taken: the size it will have, at most the limits.
    const float fPixW = w / Picture.FullWidth() * static_cast<float>(SDL_max(1u, GpuView().lWidth));
    const float fPixH = h / Picture.FullHeight() * static_cast<float>(SDL_max(1u, GpuView().lHeight));
    float fScale = 1.0f;
    if (lMaxW > 0 && fPixW > lMaxW)
        fScale = SDL_min(fScale, lMaxW / fPixW);
    if (lMaxH > 0 && fPixH > lMaxH)
        fScale = SDL_min(fScale, lMaxH / fPixH);
    if (!Image.pTexture) {
        Image.lWidth = SDL_max(1, static_cast<int32>(fPixW * fScale + 0.5f));
        Image.lHeight = SDL_max(1, static_cast<int32>(fPixH * fScale + 0.5f));
    }
    PushHudImage(L, lIdx);
    return 1;
}

static int LuaHudImageReady(lua_State *L)
{
    const int32 lId = static_cast<int32>(luaL_checkinteger(L, 1)) - 1;
    lua_pushboolean(L, lId >= 0 && lId < g_ModLua.lHudImageCount && g_ModLua.aHudImages[lId].pTexture && !g_ModLua.aHudImages[lId].bSnapPending);
    return 1;
}

// A snapshot's levels option: a dark copy is brightened (at most 2.5 times)
// until its brightest few percent reach near white, and its darkest
// percent is taken down to black, as a photographer's levels would.
static void SnapshotLevels(uint8 *pPixels, int32 lCount)
{
    uint32 alHistogram[256];
    SDL_zero(alHistogram);
    for (int32 i = 0; i < lCount; i++) {
        const uint8 *p = pPixels + i * 4;
        alHistogram[(p[0] * 54 + p[1] * 183 + p[2] * 19) >> 8]++;
    }
    int32 lLow = 0;
    int32 lHigh = 255;
    uint32 lSum = 0;
    for (int32 v = 0; v < 256; v++) {
        lSum += alHistogram[v];
        if (lSum * 100 <= static_cast<uint32>(lCount))
            lLow = v;
        if (lSum * 100 >= static_cast<uint32>(lCount) * 98) {
            lHigh = v;
            break;
        }
    }
    lLow = SDL_min(lLow, 24);
    const float fRange = static_cast<float>(SDL_max(lHigh - lLow, 1));
    const float fGain = SDL_clamp(235.0f / fRange, 1.0f, 2.5f);
    uint8 aLut[256];
    for (int32 v = 0; v < 256; v++)
        aLut[v] = static_cast<uint8>(SDL_clamp((v - lLow) * fGain, 0.0f, 255.0f));
    for (int32 i = 0; i < lCount; i++) {
        uint8 *p = pPixels + i * 4;
        p[0] = aLut[p[0]];
        p[1] = aLut[p[1]];
        p[2] = aLut[p[2]];
    }
}

void ModLuaHudSnapshotsFrame()
{
    bool bAny = false;
    for (int32 i = 0; i < g_ModLua.lHudImageCount; i++)
        bAny = bAny || g_ModLua.aHudImages[i].bSnapPending;
    if (!bAny || !g_pModLuaGpuDevice)
        return;
    uint32 lPicW = 0;
    uint32 lPicH = 0;
    uint8 *pPicture = RenderReadPictureSDL(&lPicW, &lPicH);
    if (!pPicture)
        return; // Kept pending for the next frame.
    for (int32 i = 0; i < g_ModLua.lHudImageCount; i++) {
        SLuaHudImage &Image = g_ModLua.aHudImages[i];
        if (!Image.bSnapPending)
            continue;
        Image.bSnapPending = false;
        const int32 lX0 = static_cast<int32>(Image.afSnapRect[0] * lPicW);
        const int32 lY0 = static_cast<int32>(Image.afSnapRect[1] * lPicH);
        const int32 lX1 = SDL_min(static_cast<int32>(lPicW), static_cast<int32>(Image.afSnapRect[2] * lPicW + 0.5f));
        const int32 lY1 = SDL_min(static_cast<int32>(lPicH), static_cast<int32>(Image.afSnapRect[3] * lPicH + 0.5f));
        const int32 lSrcW = lX1 - lX0;
        const int32 lSrcH = lY1 - lY0;
        if (lSrcW <= 0 || lSrcH <= 0)
            continue;
        float fScale = 1.0f;
        if (Image.lSnapMaxWidth > 0 && lSrcW > Image.lSnapMaxWidth)
            fScale = SDL_min(fScale, static_cast<float>(Image.lSnapMaxWidth) / lSrcW);
        if (Image.lSnapMaxHeight > 0 && lSrcH > Image.lSnapMaxHeight)
            fScale = SDL_min(fScale, static_cast<float>(Image.lSnapMaxHeight) / lSrcH);
        const int32 lDstW = SDL_max(1, static_cast<int32>(lSrcW * fScale + 0.5f));
        const int32 lDstH = SDL_max(1, static_cast<int32>(lSrcH * fScale + 0.5f));
        uint8 *pOut = static_cast<uint8 *>(SDL_malloc(static_cast<size_t>(lDstW) * lDstH * 4));
        if (!pOut)
            continue;
        // Box filter: each output pixel is the mean of the picture pixels it covers.
        for (int32 dy = 0; dy < lDstH; dy++) {
            const int32 sy0 = lY0 + dy * lSrcH / lDstH;
            const int32 sy1 = SDL_max(sy0 + 1, lY0 + (dy + 1) * lSrcH / lDstH);
            for (int32 dx = 0; dx < lDstW; dx++) {
                const int32 sx0 = lX0 + dx * lSrcW / lDstW;
                const int32 sx1 = SDL_max(sx0 + 1, lX0 + (dx + 1) * lSrcW / lDstW);
                uint32 alSum[3] = { 0, 0, 0 };
                for (int32 sy = sy0; sy < sy1; sy++) {
                    const uint8 *pRow = pPicture + (static_cast<size_t>(sy) * lPicW + sx0) * 4;
                    for (int32 sx = sx0; sx < sx1; sx++, pRow += 4) {
                        alSum[0] += pRow[0];
                        alSum[1] += pRow[1];
                        alSum[2] += pRow[2];
                    }
                }
                const uint32 lCount = static_cast<uint32>((sy1 - sy0) * (sx1 - sx0));
                uint8 *pDst = pOut + (static_cast<size_t>(dy) * lDstW + dx) * 4;
                pDst[0] = static_cast<uint8>(alSum[0] / lCount);
                pDst[1] = static_cast<uint8>(alSum[1] / lCount);
                pDst[2] = static_cast<uint8>(alSum[2] / lCount);
                pDst[3] = 255;
            }
        }
        if (Image.bSnapLevels)
            SnapshotLevels(pOut, lDstW * lDstH);
        SDL_GPUTexture *pTex = ModUploadRgbaTexture(g_pModLuaGpuDevice, pOut, lDstW * 4, lDstW, lDstH);
        SDL_free(pOut);
        if (!pTex)
            continue;
        // The texture may still be read by the frame in flight; SDL keeps it
        // alive until that is done.
        if (Image.pTexture)
            SDL_ReleaseGPUTexture(g_pModLuaGpuDevice, Image.pTexture);
        Image.pTexture = pTex;
        Image.lWidth = lDstW;
        Image.lHeight = lDstH;
    }
    SDL_free(pPicture);
}

static int LuaHudImage(lua_State *L)
{
    if (!HudDrawing())
        return 0;
    int32 lId = static_cast<int32>(luaL_checkinteger(L, 1)) - 1;
    if (lId < 0 || lId >= g_ModLua.lHudImageCount || !g_ModLua.aHudImages[lId].pTexture)
        return 0;
    float x = static_cast<float>(ModCheckFinite(L, 2)) + g_ModLua.HudPicture.fX;
    float y = static_cast<float>(ModCheckFinite(L, 3)) + g_ModLua.HudPicture.fY;
    float w = static_cast<float>(ModCheckFinite(L, 4));
    float h = static_cast<float>(ModCheckFinite(L, 5));
    float fAlpha = static_cast<float>(ModOptFinite(L, 6, 1.0));
    g_ModLua.pHudDrawList->AddImage((ImTextureID)(intptr_t)g_ModLua.aHudImages[lId].pTexture, ImVec2(x, y), ImVec2(x + w, y + h),
        ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), HudColor(0xffffff, fAlpha));
    return 0;
}

// A sprite from a PNG atlas. Rotate the quad about its centre while the
// texture coordinates stay in the source rectangle.
static int LuaHudImageRegion(lua_State *L)
{
    if (!HudDrawing())
        return 0;
    const lua_Integer id = luaL_checkinteger(L, 1);
    if (id < 1 || id > g_ModLua.lHudImageCount)
        return 0;
    const SLuaHudImage &image = g_ModLua.aHudImages[id - 1];
    if (!image.pTexture || image.lWidth <= 0 || image.lHeight <= 0)
        return 0;
    const float x = ModCheckFinite(L, 2) + g_ModLua.HudPicture.fX;
    const float y = ModCheckFinite(L, 3) + g_ModLua.HudPicture.fY;
    const float w = ModCheckFinite(L, 4), h = ModCheckFinite(L, 5);
    const float sx = ModCheckFinite(L, 6), sy = ModCheckFinite(L, 7);
    const float sw = ModCheckFinite(L, 8), sh = ModCheckFinite(L, 9);
    if (sx < 0 || sy < 0 || sw <= 0 || sh <= 0 || sx + sw > image.lWidth || sy + sh > image.lHeight)
        return 0;
    const float angle = lua_isnoneornil(L, 10) ? 0 : ModCheckFinite(L, 10) * (SDL_PI_F / 180);
    const float alpha = lua_isnoneornil(L, 11) ? 1 : ModCheckFinite(L, 11);
    const ImU32 color = HudColor(luaL_optinteger(L, 12, 0xffffff), alpha);
    const float u0 = sx / image.lWidth, u1 = (sx + sw) / image.lWidth;
    const float v0 = sy / image.lHeight, v1 = (sy + sh) / image.lHeight;
    const float c = SDL_cosf(angle), s = SDL_sinf(angle);
    auto corner = [&](float u, float v) {
        return ImVec2(x + w * 0.5f + c * u * w - s * v * h, y + h * 0.5f + s * u * w + c * v * h);
    };
    g_ModLua.pHudDrawList->AddImageQuad((ImTextureID)(intptr_t)image.pTexture,
        corner(-0.5f, -0.5f), corner(0.5f, -0.5f), corner(0.5f, 0.5f), corner(-0.5f, 0.5f),
        ImVec2(u0, v0), ImVec2(u1, v0), ImVec2(u1, v1), ImVec2(u0, v1), color);
    return 0;
}

void ModRuntimeHudDraw()
{
    if (!g_ModLua.L || !ModRuntimeHudWanted())
        return;
    SModLuaRuntimeTimer RuntimeTimer;
    SHudPicture Picture;
    HudGetPicture(&Picture);
    if (Picture.fHeight <= 0.0f)
        return;
    ImDrawList *pList = ImGui::GetBackgroundDrawList();
    g_ModLua.HudPicture = Picture;
    g_ModLua.pHudDrawList = pList;

    // 0. A mission hold's black, under everything the mods draw.
    const float fHold = ModLuaHoldCover();
    if (fHold > 0.0f)
        pList->AddRectFilled(ImVec2(0.0f, 0.0f), ImGui::GetIO().DisplaySize, IM_COL32(0, 0, 0, static_cast<int>(255.0f * fHold + 0.5f)));

    // 1. Weather particles
    if (g_ModLua.lWeatherType) {
        const int32 lCount = static_cast<int32>(SDL_clamp(g_ModLua.fWeatherIntensity, 0.1f, 1.0f) * MOD_LUA_WEATHER_PARTICLES);
        for (int32 i = 0; i < lCount; i++) {
            const SWeatherParticle &P = g_ModLua.aParticles[i];
            float sx = Picture.fX + Picture.ProjectX(P.x);
            float sy = Picture.fY + Picture.ProjectY(P.y);
            if (g_ModLua.lWeatherType == 1) {
                pList->AddLine(ImVec2(sx, sy), ImVec2(sx + P.drift * 45.0f, sy + P.len * Picture.fScale * 0.55f),
                    HudColor(0xc8dcff, 0.42f), 1.3f);
            } else if (g_ModLua.lWeatherType == 2) {
                pList->AddCircleFilled(ImVec2(sx, sy), 2.2f * Picture.fScale * 0.5f, HudColor(0xf4f8ff, 0.72f));
            } else {
                pList->AddCircleFilled(ImVec2(sx, sy), 1.9f * Picture.fScale * 0.5f, HudColor(0xff9248, 0.65f));
            }
        }
    }

    // 2. Flashlight cone during blackout — soft multi-ring radial falloff
    if (g_ModLua.bBlackout && g_ModLua.bFlashlight) {
        ImVec2 C(Picture.fX + Picture.fWidth * 0.5f, Picture.fY + Picture.fHeight * 0.48f);
        const float fMaxRad = Picture.fHeight * 0.48f;
        const float fMinRad = Picture.fHeight * 0.08f;
        const int32 lSteps = 10;
        for (int32 s = 0; s < lSteps; s++) {
            float t = static_cast<float>(s) / static_cast<float>(lSteps - 1);
            float fR = fMaxRad - (fMaxRad - fMinRad) * t;
            float fAlpha = (0.016f + 0.014f * t) * g_ModLua.fFlashlightIntensity;
            pList->AddCircleFilled(C, fR, HudColor(s > 5 ? 0xfff8e6 : 0xffecc8, fAlpha), 64);
        }
    }

    // 3. CRT scanline overlay
    if (g_ModLua.Shader.ePreset == MOD_SHADER_CRT) {
        for (float y = Picture.fY; y < Picture.fY + Picture.fHeight; y += 3.0f) {
            pList->AddLine(ImVec2(Picture.fX, y), ImVec2(Picture.fX + Picture.fWidth, y), IM_COL32(0, 0, 0, 68), 1.0f);
        }
    }

    // 4. Floating nameplate above articulated 3D Ghost / Co-Op Avatars
    for (int32 i = 0; i < MOD_LUA_MAX_GHOSTS; i++) {
        const SModGhost &G = g_ModLua.aGhosts[i];
        if (!G.bActive)
            continue;
        float vHead[3] = { G.vPos[0], G.vPos[1] + 190.0f, G.vPos[2] };
        float u1 = 0, v1 = 0, d1 = 0;
        if (HighlightProject(vHead, &u1, &v1, &d1) && u1 >= 0.0f && u1 <= 1.0f && v1 >= 0.0f && v1 <= 1.0f) {
            float sx = Picture.fX + Picture.ProjectX(u1);
            float sy = Picture.fY + Picture.ProjectY(v1);
            float fSz = Picture.fHeight * 0.017f;
            ImVec2 TSz = HudTextSize(HudCondensed(), fSz, G.szLabel);
            pList->AddRectFilled(ImVec2(sx - TSz.x * 0.5f - 6.0f, sy - TSz.y - 4.0f),
                ImVec2(sx + TSz.x * 0.5f + 6.0f, sy + 2.0f), HudColor(0x060607, 0.72f), 2.0f);
            HudText(pList, HudCondensed(), fSz, ImVec2(sx - TSz.x * 0.5f, sy - TSz.y - 1.0f), HudColor(G.lRgb, 1.0f), G.szLabel);
        }
    }

    // 4b. WoA-style Enforcer white dots & Ally badges
    for (int32 i = 0; i < MOD_LUA_MAX_AI_TAGS; i++) {
        const SModAiTag &T = g_ModLua.aAiTags[i];
        if (!T.bActive || (!T.bEnforcer && !T.bAlly))
            continue;
        ZGEOM *pG = ModRefToGeom(T.rActor);
        if (!pG)
            continue;
        float vHead[3] = { 0, 0, 0 };
        pG->GetRootPoint(vHead);
        vHead[1] += 195.0f;
        float u = 0, v = 0, d = 0;
        if (HighlightProject(vHead, &u, &v, &d) && u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f) {
            float sx = Picture.fX + Picture.ProjectX(u);
            float sy = Picture.fY + Picture.ProjectY(v);
            if (T.bEnforcer) {
                uint32 lCol = T.fSuspicion > 0.65f ? 0xe02828 : (T.fSuspicion > 0.15f ? 0xf0b020 : 0xffffff);
                pList->AddCircleFilled(ImVec2(sx, sy), 6.0f, HudColor(0x060607, 0.85f));
                pList->AddCircleFilled(ImVec2(sx, sy), 4.2f, HudColor(lCol, 1.0f));
                if (T.fSuspicion > 0.05f) {
                    pList->AddRectFilled(ImVec2(sx - 18.0f, sy - 14.0f), ImVec2(sx - 18.0f + 36.0f * T.fSuspicion, sy - 10.0f), HudColor(lCol, 0.95f));
                }
            } else if (T.bAlly) {
                float fSz = Picture.fHeight * 0.015f;
                ImVec2 TSz = HudTextSize(HudCondensed(), fSz, "ICA ALLY");
                HudText(pList, HudCondensed(), fSz, ImVec2(sx - TSz.x * 0.5f, sy - TSz.y), HudColor(0x38d0ff, 1.0f), "ICA ALLY");
            }
        }
    }

    // 4c. Built-in Active Community Contract HUD Tracker
    if (const SModContract *pC = ModContractsActive()) {
        if (IsGameplayScene(g_ModLua.szLastScene)) {
            float fSz = Picture.fHeight * 0.016f;
            float bx = Picture.fX + Picture.fWidth - Picture.fWidth * 0.24f;
            float by = Picture.fY + Picture.fHeight * 0.08f;
            float bw = Picture.fWidth * 0.215f;
            float bh = Picture.fHeight * (0.055f + 0.024f * pC->lTargetCount);
            pList->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + bh), HudColor(0x060607, 0.82f));
            pList->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + 2.5f), HudColor(0xc81822, 1.0f));
            char szHdr[128];
            SDL_snprintf(szHdr, sizeof(szHdr), "CONTRACT: %s", pC->szTitle);
            HudText(pList, HudCondensed(), fSz, ImVec2(bx + 10.0f, by + 7.0f), HudColor(0xf0b830, 1.0f), szHdr);
            float ty = by + fSz + 14.0f;
            for (int32 t = 0; t < pC->lTargetCount; t++) {
                bool bDead = false;
                if (g_pEngineData && g_pEngineData->m_pRoot) {
                    for (const ZBaseGeom *pBase = g_pEngineData->m_pRoot->m_pBaseGeom; pBase;
                        g_pEngineData->m_pRoot->RecurGetNext(&pBase)) {
                        ZGEOM *pG = pBase->m_pExtraGeom;
                        if (pG && IsGeomType<ZHM3Actor>(pG) && pBase->Name() && SDL_strcasestr(pBase->Name(), pC->aszTargets[t])) {
                            if (static_cast<ZHM3Actor *>(pG)->IsDead()) {
                                bDead = true;
                                break;
                            }
                        }
                    }
                }
                char szRow[128];
                SDL_snprintf(szRow, sizeof(szRow), "%s %s", bDead ? "[X]" : "[ ]", pC->aszTargets[t]);
                HudText(pList, HudCondensed(), fSz * 0.92f, ImVec2(bx + 12.0f, ty),
                    HudColor(bDead ? 0x58e078 : 0xf2eee6, 1.0f), szRow);
                ty += fSz + 5.0f;
            }
        }
    }

    // 5. Custom [E] Context Action prompt
    if (g_ModLua.lNearestAction >= 0 && !g_ModLua.abHudHidden[ModHudElementIndex("actions")] && g_ModLua.aActions[g_ModLua.lNearestAction].bActive) {
        const SModContextAction &A = g_ModLua.aActions[g_ModLua.lNearestAction];
        char szPrompt[128];
        bool bPad;
        SDL_snprintf(szPrompt, sizeof(szPrompt), "%s[%s]  %s", A.fHold > 0 ? "HOLD " : "", ModActionButton(A, &bPad), A.szLabel);
        float fSz = Picture.fHeight * 0.024f;
        ImVec2 TSz = HudTextSize(HudCondensed(), fSz, szPrompt);
        float padX = Picture.fHeight * 0.020f;
        float padY = Picture.fHeight * 0.010f;
        float cx = Picture.fX + Picture.fWidth * 0.5f;
        float cy = Picture.fY + Picture.fHeight * 0.78f;
        HudBand(pList, ImVec2(cx - TSz.x * 0.5f - padX, cy - padY),
            ImVec2(cx + TSz.x * 0.5f + padX, cy + TSz.y + padY), 2.5f, 0.92f);
        HudText(pList, HudCondensed(), fSz, ImVec2(cx - TSz.x * 0.5f, cy), HudColor(HUD_YELLOW, 1.0f), szPrompt);
    }

    // 6. Custom Dialogue subtitle bar
    if (g_ModLua.fDialogTimer > 0.0f && g_ModLua.szDialogText[0]) {
        char szLine[340];
        SDL_snprintf(szLine, sizeof(szLine), "%s:  %s", g_ModLua.szDialogSpeaker, g_ModLua.szDialogText);
        float fSz = Picture.fHeight * 0.022f;
        ImVec2 TSz = HudTextSize(HudBody(), fSz, szLine);
        float cx = Picture.fX + Picture.fWidth * 0.5f;
        float cy = Picture.fY + Picture.fHeight * 0.875f;
        float padX = Picture.fHeight * 0.022f;
        float padY = Picture.fHeight * 0.010f;
        pList->AddRectFilled(ImVec2(cx - TSz.x * 0.5f - padX, cy - padY),
            ImVec2(cx + TSz.x * 0.5f + padX, cy + TSz.y + padY), HudColor(HUD_BLACK, 0.82f));
        HudText(pList, HudBody(), fSz, ImVec2(cx - TSz.x * 0.5f, cy), HudColor(HUD_WHITE, 1.0f), szLine);
    }

    ModLuaViewLabels(pList, Picture);

    g_ModLua.bInHudDraw = true;
    g_ModLua.lHudClipDepth = 0;
    SDL_zeroa(s_afHudCornerUsed);
    FireEvent("hud_draw", 0);
    // A handler that failed between push_clip and pop_clip.
    for (; g_ModLua.lHudClipDepth > 0; g_ModLua.lHudClipDepth--)
        pList->PopClipRect();
    g_ModLua.bInHudDraw = false;
    g_ModLua.pHudDrawList = 0;
}

// Reuse the individual primitives' validation and coordinate conversion.
static int LuaHudBatch(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    if (!HudDrawing())
        return 0;
    static const luaL_Reg shapes[] = {
        { "rect", LuaHudRect }, { "line", LuaHudLine }, { "circle", LuaHudCircle },
        { "text", LuaHudText }, { "image", LuaHudImage }
    };
    luaL_checkstack(L, 20, "HUD batch");
    const auto count = lua_rawlen(L, 1);
    for (size_t i = 1; i <= count; ++i) {
        lua_rawgeti(L, 1, i);
        luaL_checktype(L, -1, LUA_TTABLE);
        int row = lua_gettop(L);
        lua_rawgeti(L, row, 1);
        const char *name = luaL_checkstring(L, -1);
        lua_CFunction draw = nullptr;
        for (auto &shape : shapes)
            if (!SDL_strcmp(shape.name, name))
                draw = shape.func;
        if (!draw)
            return luaL_error(L, "unknown HUD primitive %s", name);
        lua_getfield(L, row, "n");
        auto last = luaL_optinteger(L, -1, lua_rawlen(L, row));
        if (last < 1 || last > 16)
            return luaL_error(L, "invalid batch row length");
        lua_pushcfunction(L, draw);
        for (int arg = 2; arg <= last; ++arg)
            lua_rawgeti(L, row, arg);
        lua_call(L, int(last) - 1, 0);
        lua_settop(L, row - 1);
    }
    return 0;
}

static const luaL_Reg s_aObmHudFunctions[] = OBM_REG_s_aObmHudFunctions;

void ModLuaRegisterHud(lua_State *L)
{
    ModLuaAddNamespace(L, "hud", s_aObmHudFunctions);
}
