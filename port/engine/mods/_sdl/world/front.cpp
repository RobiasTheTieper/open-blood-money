// The scenes around a standalone level: the briefing, the debriefing and the
// newspaper. They are the game's own, read from the installation and patched
// in memory where they stand. Every picture of the mission they come from gives
// way to the level's or leaves the scene.
#include "reader.h"
#include "engine/mods/_sdl/modglbparse.h"
#include "engine/system/_sdl/pcdata/pctexture.h"

namespace World {
namespace {
struct Canvas {
    uint32 w = 0, h = 0;
    Bytes rgba;
    Canvas() = default;
    Canvas(uint32 w, uint32 h) : w(w), h(h), rgba(zeros(size_t(w) * h * 4)) {}
    uint8 *at(uint32 x, uint32 y) { return reinterpret_cast<uint8 *>(&rgba[(size_t(y) * w + x) * 4]); }
    const uint8 *at(uint32 x, uint32 y) const { return reinterpret_cast<const uint8 *>(&rgba[(size_t(y) * w + x) * 4]); }
};

// A picture of the level's. Empty without one.
Canvas picture(const Host &host, const char *slot)
{
    Canvas canvas;
    size_t size = 0;
    std::unique_ptr<uint8, decltype(&SDL_free)> png(host.picture(slot, &size), SDL_free);
    if (!png)
        return canvas;
    Subject subject("picture", slot);
    uint32 w = 0, h = 0;
    check(ModGlbPngSizeAllowed(png.get(), size, &w, &h), "expected a PNG");
    SDL_Surface *src = SDL_LoadPNG_IO(SDL_IOFromConstMem(png.get(), size), true);
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> rgba(
        src ? SDL_ConvertSurface(src, SDL_PIXELFORMAT_RGBA32) : nullptr, SDL_DestroySurface);
    SDL_DestroySurface(src);
    check(rgba && rgba->w == int(w) && rgba->h == int(h), "cannot decode PNG");
    canvas = Canvas(w, h);
    for (uint32 y = 0; y < h; y++)
        memcpy(canvas.at(0, y), static_cast<uint8 *>(rgba->pixels) + size_t(y) * rgba->pitch, size_t(w) * 4);
    return canvas;
}

// The middle of a picture in the shape w by h, at most `detail` times as large.
// More is cut off below than above, where faces are. What is drawn in units
// that are `unit` times as wide as high shows as much more of its width.
Canvas fitted(const Canvas &src, uint32 w, uint32 h, double detail, double unit = 1)
{
    double cw = std::min(double(src.w), src.h * unit * w / h), ch = cw * h / (w * unit);
    double x0 = (src.w - cw) / 2, y0 = (src.h - ch) * .35;
    detail = std::max(1., std::min(detail, cw / w));
    Canvas out(uint32(w * detail + .5), uint32(h * detail + .5));
    double sx = cw / out.w, sy = ch / out.h;
    for (uint32 y = 0; y < out.h; y++)
        for (uint32 x = 0; x < out.w; x++) {
            double sum[4] = {}, total = 0;
            uint32 left = uint32(x0 + x * sx), right = std::min(src.w, std::max(left + 1, uint32(x0 + (x + 1) * sx)));
            uint32 top = uint32(y0 + y * sy), bottom = std::min(src.h, std::max(top + 1, uint32(y0 + (y + 1) * sy)));
            for (uint32 v = std::min(top, src.h - 1); v < bottom; v++)
                for (uint32 u = std::min(left, src.w - 1); u < right; u++, total++)
                    for (int k = 0; k < 4; k++)
                        sum[k] += src.at(u, v)[k];
            for (int k = 0; k < 4; k++)
                out.at(x, y)[k] = uint8(sum[k] / std::max(1., total) + .5);
        }
    return out;
}

// The files' photographs are black and white.
void grey(Canvas &canvas)
{
    for (size_t i = 0; i < canvas.rgba.size(); i += 4) {
        uint8 *p = reinterpret_cast<uint8 *>(&canvas.rgba[i]);
        p[0] = p[1] = p[2] = uint8(p[0] * .299 + p[1] * .587 + p[2] * .114 + .5);
        p[3] = 255;
    }
}

// What a graphic (ZWINPIC) draws: rows of pictures, each with a material.
struct Sprites {
    enum { SIZE = 40 };
    Bytes data;
    uint32 count, arrays;
    size_t handles;
    Sprites(const Blocks &prims, uint32 prim) : data(prims.get(prim)), count(half(data, 0))
    {
        size_t k = 4 + size_t(SIZE) * count;
        arrays = half(data, k);
        handles = k + 4;
        check(count && arrays, "invalid installed graphic");
    }
    uint32 material(uint32 array) const { return World::at(data, handles + 4 * size_t(array)); }
    uint32 colour() const { return World::at(data, 40); }
};

// A picture in a graphic: its place from the upper left, and its material.
struct Placed {
    uint32 texture;
    double x, y, w, h;
};
// A graphic of those pictures, the first below, each drawn as `model` is.
uint32 graphic(Blocks &prims, uint32 model, const vector<Placed> &pictures, uint32 colour)
{
    const Bytes like = prims.get(Sprites(prims, model).material(0));
    Bytes sprites, handles, spans;
    for (const Placed &p : pictures) {
        Bytes material = like;
        if (material.size() > 80 && !material.compare(72, 4, "PMFX"))
            material.resize(80);
        put(material, 4, uint16(p.texture));
        spans += word(1) + word(0xcdcdcdcd) + word(handles.size() / 4);
        handles += word(prims.add(material));
        sprites += f32(p.x + p.w / 2) + f32(-p.y - p.h / 2) + f32(0) + f32(0) + f32(1) + f32(1) + f32(0) + f32(p.w) + f32(p.h) + word(colour);
    }
    const uint16 count = uint16(pictures.size());
    return prims.add(u16(count) + u16(0) + sprites + u16(count) + u16(0) + handles + spans);
}
uint32 graphic(Blocks &prims, uint32 model, uint32 texture, double w, double h, uint32 colour)
{
    return graphic(prims, model, { { texture, 0, 0, w, h } }, colour);
}

// The end of a ZWINPIC's properties: its size and what it draws.
uint32 drawn(const Node *pic)
{
    size_t k = pic->props.size();
    check(k > 16 && byte(pic->props, k - 16) == 9 && byte(pic->props, k - 11) == 9 && byte(pic->props, k - 6) == 9,
        "unexpected graphic");
    return at(pic->props, k - 5);
}
void draw(Library &lib, Node *pic, uint32 prim, uint32 w, uint32 h)
{
    size_t k = pic->props.size();
    drawn(pic);
    put(pic->props, k - 15, w);
    put(pic->props, k - 10, h);
    put(pic->props, k - 5, prim);
    if (pic->propsAt)
        lib.properties.replace(pic->propsAt, k, pic->props);
}
void rename(Library &lib, Node *n, const string &name)
{
    lib.names = align(std::move(lib.names));
    n->name = name;
    put(n->record, 0, uint32(lib.names.size()));
    put(lib.bank, n->recordAt, uint32(lib.names.size()));
    lib.names += align(name + '\0');
}
void finish(const Host &host, Library &lib, Blocks &prims, Textures &textures)
{
    supply(host, "GMS", word(lib.bank.size()) + word(lib.bank.size() + 9) + tag(1) + lib.bank);
    supply(host, "BUF", lib.names);
    supply(host, "PRP", lib.properties);
    prims.finish(host, 0);
    textures.finish(host);
}

bool guarded(const std::function<void()> &build)
{
    try {
        build();
        return true;
    } catch (const char *error) {
        return SDL_SetError("%s", error);
    } catch (const string &error) {
        return SDL_SetError("%s", error.c_str());
    } catch (const std::exception &error) {
        return SDL_SetError("%s", error.what());
    }
}

enum { PHOTO_WIDTH = 79,
    PHOTO_HEIGHT = 85,
    OBJECTIVES = 6 };
// What the photograph takes of it. The rest keeps it off the text.
enum { PRINT_WIDTH = 74,
    PRINT_HEIGHT = 79 };

// The narrow frame that the game's photographs have.
void framed(Canvas &photo)
{
    const uint32 edge = std::max(1u, photo.w / 36);
    for (uint32 y = 0; y < photo.h; y++)
        for (uint32 x = 0; x < photo.w; x++) {
            const uint32 d = std::min(std::min(x, photo.w - 1 - x), std::min(y, photo.h - 1 - y));
            if (d < edge)
                memset(photo.at(x, y), 84 - 50 * d / edge, 3);
        }
}
const char GRAPHICS[] = "ROOT\\M01/M01_Briefing.zip\\BriefingMenuResources\\Graphic";

// The photograph of an objective, or 0.
uint32 photograph(const Host &host, int objective, Blocks &prims, Textures &textures, uint32 model)
{
    Canvas photo = picture(host, (decimal(objective) + "Picture").c_str());
    if (!photo.w)
        return 0;
    photo = fitted(photo, PRINT_WIDTH, PRINT_HEIGHT, 6, host.unit());
    grey(photo);
    framed(photo);
    return graphic(prims, model, { { textures.image(photo.w, photo.h, photo.rgba), 0, 0, PRINT_WIDTH, PRINT_HEIGHT } }, 0xfeffffff);
}
} // namespace

// The level's scene is written anew, so the graphics can be copied.
void photographs(const Host &host, Library &lib, Blocks &prims, Textures &textures)
{
    Node *graphics = lib.find(GRAPHICS), *model = lib.find(string(GRAPHICS) + "\\1Picture");
    auto &list = graphics->children;
    list.erase(std::remove_if(list.begin(), list.end(),
                   [](const Node *n) { return n->name.size() == 8 && !n->name.compare(1, 7, "Picture"); }),
        list.end());
    for (int i = 1; i <= OBJECTIVES; i++) {
        uint32 prim = photograph(host, i, prims, textures, drawn(model->first()));
        if (!prim)
            continue;
        Node *slot = graphics->insert(lib.clone(model, decimal(i) + "Picture"));
        draw(lib, slot->insert(lib.clone(model->first(), "Picture")), prim, PHOTO_WIDTH, PHOTO_HEIGHT);
    }
}

bool BuildBriefing(const Host &host)
{
    return guarded([&] {
        const char *scene = "M01_premission";
        Library lib(host, scene);
        Blocks prims(resource(host, "PRM", scene), false);
        Textures textures(host, scene);
        // Two photographs are the mission's own. The arrows of objectives that
        // are done have no use before a mission.
        vector<Node *> slots = { lib.find(string(GRAPHICS) + "\\1Picture"), lib.find(string(GRAPHICS) + "\\2Picture") };
        uint32 model = drawn(slots[0]->first());
        const string arrow = "ROOT\\M01/M01_Briefing.zip\\AllLevels/briefingmenuresources.zip\\BriefingMenuResources\\Graphic\\BriefingCompletedArrow";
        slots.push_back(lib.find(arrow));
        for (int i = 1; i <= 5; i++)
            slots.push_back(lib.find(arrow + "#0" + decimal(i)));
        for (int i = 0; i < 2; i++)
            rename(lib, slots[i], "NoPicture");
        size_t used = 0;
        for (int i = 1; i <= OBJECTIVES; i++) {
            uint32 prim = photograph(host, i, prims, textures, model);
            if (!prim)
                continue;
            Node *slot = slots[used++];
            rename(lib, slot, decimal(i) + "Picture");
            draw(lib, slot->first(), prim, PHOTO_WIDTH, PHOTO_HEIGHT);
        }
        // The first window gets the way back that the others have: a level is
        // started from the launcher, the campaign's briefing from the hideout.
        Bytes windows = resource(host, "menu/briefing.xml", scene);
        const size_t first = windows.find("<Window Name=\"BriefingStandalone\""), end = windows.find("</Window>", first);
        const string stays = "PopOnBack=\"False\"", legend = "Template=\"Legend3\"";
        const size_t back = windows.find(stays, first), buttons = windows.find(legend, first);
        check(first != string::npos && back < buttons && buttons < end, "unexpected window");
        windows.replace(buttons, legend.size(), "Template=\"Legend4\"");
        windows.replace(back, stays.size(), "PopOnBack=\"True\"");
        supply(host, "XML", windows);
        finish(host, lib, prims, textures);
    });
}

namespace {
// What stands behind the figures: dark, and in the colours of the game's own.
void dimmed(Canvas &canvas)
{
    for (size_t i = 0; i < canvas.rgba.size(); i += 4) {
        uint8 *p = reinterpret_cast<uint8 *>(&canvas.rgba[i]);
        const double light = p[0] * .299 + p[1] * .587 + p[2] * .114;
        const double tint[3] = { .2, .24, .24 };
        for (int k = 0; k < 3; k++)
            p[k] = uint8((light * .7 + p[k] * .3) * tint[k] + .5);
        p[3] = 255;
    }
}

// A graphic as it looks, from the installed textures it is cut from.
Canvas picture(const Blocks &prims, Textures &textures, uint32 prim, uint32 w, uint32 h)
{
    Canvas canvas(w, h);
    const Sprites sprites(prims, prim);
    for (uint32 array = 0; array < sprites.arrays; array++) {
        const Bytes record = textures.record(half(prims.get(sprites.material(array)), 4));
        const Bytes texels = textures.tex.get(at(record, 44));
        const SPcTextureBlock *block = PcTextureBlock(at(record, 52), texels.data(), texels.size());
        check(block, "unexpected texture");
        Canvas tile(block->usWidth, block->usHeight);
        check(PcTextureDecodeLevel(block, 0, tile.at(0, 0)), "cannot read an installed texture");
        const size_t span = sprites.handles + 4 * size_t(sprites.arrays) + 12 * size_t(array);
        const uint32 count = at(sprites.data, span), first = at(sprites.data, span + 8);
        check(first <= sprites.count && count <= sprites.count - first, "invalid installed graphic");
        for (uint32 i = first; i < first + count; i++) {
            float v[9];
            for (int k = 0; k < 9; k++)
                v[k] = read<float>(sprites.data, 4 + size_t(i) * Sprites::SIZE + k * 4);
            const int left = int(lround(v[0] - v[7] / 2)), top = int(lround(-v[1] - v[8] / 2));
            for (int y = std::max(0, -top); y < int(v[8]) && top + y < int(h); y++)
                for (int x = std::max(0, -left); x < int(v[7]) && left + x < int(w); x++) {
                    const double tu = v[3] + (x + .5) / v[7] * (v[4] - v[3]), tv = v[6] + (y + .5) / v[8] * (v[5] - v[6]);
                    memcpy(canvas.at(left + x, top + y),
                        tile.at(std::min(tile.w - 1, uint32(std::max(0., tu) * tile.w)),
                            std::min(tile.h - 1, uint32(std::max(0., tv) * tile.h))),
                        4);
                }
        }
    }
    return canvas;
}

// A part of one page on another where they are the same paper.
void pasted(Canvas &page, const Canvas &from, uint32 left, uint32 top, uint32 right, uint32 bottom, int down = 0)
{
    enum { SOFT = 6 };
    for (uint32 y = top; y < bottom; y++)
        for (uint32 x = left; x < right; x++) {
            const uint32 edge = std::min(std::min(x - left, right - 1 - x), std::min(y - top, bottom - 1 - y));
            const double a = std::min(1., (edge + 1.) / SOFT);
            uint8 *out = page.at(x, y);
            const uint8 *in = from.at(x, uint32(int(y) + down));
            for (int k = 0; k < 3; k++)
                out[k] = uint8(out[k] * (1 - a) + in[k] * a + .5);
        }
}
// Printed on the paper. `ink` is 0 to 1.
void printed(Canvas &page, int x, int y, double ink)
{
    if (x < 0 || y < 0 || x >= int(page.w) || y >= int(page.h))
        return;
    uint8 *p = page.at(x, y);
    for (int k = 0; k < 3; k++)
        p[k] = uint8(p[k] * (1 - ink * .87) + .5);
}
void rule(Canvas &page, int left, int right, int top, int thick)
{
    for (int y = top; y < top + thick; y++)
        for (int x = left; x < right; x++)
            printed(page, x, y, 1);
}

// One of the newspaper's fonts (ZTTFONT).
struct Font {
    enum { GLYPH = 20,
        HEADER = 24,
        TEXTURES = 2048,
        SPACE = ' ' };
    struct Glyph {
        uint32 texture;
        int left, top, right, bottom, x, y, advance;
    };
    Textures &textures;
    Bytes data;
    size_t start;
    uint32 count, pairs;
    map<uint32, Canvas> pages;
    Font(Library &lib, const Blocks &prims, Textures &textures, const char *name)
        : textures(textures), data(prims.get(handle(lib, name))), start(at(data, 4)), count(at(data, start + 8)), pairs(at(data, start + 16))
    {
        check(count < 4096 && pairs < 65536, "invalid installed font");
    }
    static uint32 handle(Library &lib, const char *name)
    {
        const Node *font = lib.find(string("ROOT\\AllLevels/NewsPaper.zip\\Fonts\\") + name);
        const size_t k = font->props.size();
        check(k > 6 && byte(font->props, k - 6) == 9, "unexpected font");
        return at(font->props, k - 5);
    }
    bool glyph(uint32 code, Glyph &g) const
    {
        for (uint32 i = 0; i < count; i++) {
            const size_t k = start + HEADER + size_t(i) * GLYPH;
            if (at(data, k) != code)
                continue;
            g = { at(data, k + 4), byte(data, k + 8), byte(data, k + 9), byte(data, k + 10), byte(data, k + 11), read<int8>(data, k + 14),
                read<int8>(data, k + 15), read<int8>(data, k + 16) };
            return true;
        }
        return false;
    }
    int kerning(uint32 left, uint32 right) const
    {
        for (uint32 i = 0; i < pairs; i++) {
            const size_t k = start + HEADER + size_t(count) * GLYPH + size_t(i) * 8;
            if (at(data, k) == (left << 16 ^ right))
                return read<int32>(data, k + 4);
        }
        return 0;
    }
    const Canvas &page(uint32 texture)
    {
        Canvas &page = pages[texture];
        if (!page.w) {
            const Bytes record = textures.record(texture - TEXTURES), texels = textures.tex.get(at(record, 44));
            const SPcTextureBlock *block = PcTextureBlock(at(record, 52), texels.data(), texels.size());
            check(block, "unexpected font texture");
            page = Canvas(block->usWidth, block->usHeight);
            check(PcTextureDecodeLevel(block, 0, page.at(0, 0)), "cannot read an installed font");
        }
        return page;
    }
};

// A line of text in the size of the font, with the baseline at BASE.
struct Line {
    enum { BASE = 64,
        HEIGHT = 96,
        MARGIN = 8 };
    int w = 0;
    vector<float> ink;
    Line(Font &font, const char *text)
    {
        for (int drawing = 0; drawing < 2; drawing++) {
            int x = MARGIN;
            uint32 last = 0;
            const char *p = text;
            while (const uint32 code = SDL_StepUTF8(&p, nullptr)) {
                Font::Glyph g;
                if (!font.glyph(code, g) && !font.glyph(Font::SPACE, g))
                    continue;
                if (last)
                    x -= font.kerning(last, code);
                if (drawing && code != Font::SPACE) {
                    const Canvas &page = font.page(g.texture);
                    for (int v = g.top; v < g.bottom && v < int(page.h); v++)
                        for (int u = g.left; u < g.right && u < int(page.w); u++) {
                            const int px = x + g.x + u - g.left, py = BASE + g.y + v - g.top;
                            if (px >= 0 && px < w && py >= 0 && py < HEIGHT) {
                                float &dot = ink[size_t(py) * w + px];
                                dot = std::max(dot, page.at(u, v)[3] / 255.f);
                            }
                        }
                }
                x += g.advance;
                last = code == Font::SPACE ? 0 : code;
            }
            if (!drawing) {
                w = x + MARGIN;
                ink.resize(size_t(w) * HEIGHT);
            }
        }
    }
    float at(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= HEIGHT ? 0 : ink[size_t(y) * w + x]; }
    static void cubic(double f, double *k)
    {
        k[0] = f * (f * (2 - f) - 1) / 2;
        k[1] = (f * f * (3 * f - 5) + 2) / 2;
        k[2] = f * (f * (4 - 3 * f) + 1) / 2;
        k[3] = f * f * (f - 1) / 2;
    }
    // Enlarged, the edges stay as sharp as print.
    double sample(double x, double y, double scale) const
    {
        const int x0 = int(floor(x)), y0 = int(floor(y));
        double kx[4], ky[4], sum = 0;
        cubic(x - x0, kx);
        cubic(y - y0, ky);
        for (int j = 0; j < 4; j++)
            for (int i = 0; i < 4; i++)
                sum += at(x0 + i - 1, y0 + j - 1) * kx[i] * ky[j];
        if (scale > 1)
            sum = (sum - .5) * scale * .9 + .5;
        return std::min(1., std::max(0., sum));
    }
    void print(Canvas &page, double left, double base, double scale) const
    {
        for (int y = int(base - BASE * scale); y < base + (HEIGHT - BASE) * scale; y++)
            for (int x = int(left); x < left + w * scale; x++)
                if (const double dot = sample((x + .5 - left) / scale - .5, (y + .5 - base) / scale + BASE - .5, scale))
                    printed(page, x, y, dot);
    }
};

const char NEWSPAPER[] = "ROOT\\AllLevels/NewsPaper.zip\\NewsPaper\\ZoomGroup\\";
enum { PAGE_WIDTH = 1280,
    PAGE_HEIGHT = 1850,
    PHOTO_COLUMN = 390,
    PHOTO_ROWS = 470 };

Canvas frontPage(const Library &lib, const Blocks &prims, Textures &textures)
{
    return picture(prims, textures, drawn(lib.find(string(NEWSPAPER) + "BackgroundPictures\\NewspaperBackgroundPic")), PAGE_WIDTH, PAGE_HEIGHT);
}

// The game has an unfinished front page without a name. The parts that are
// sketched on it are finished on the pages of its missions.
Canvas emptyPage(const Host &host, const Library &lib, const Blocks &prims, Textures &textures)
{
    static const struct {
        const char *scene;
        uint32 left, top, right, bottom;
        int blank; // as far away the paper is empty
    } parts[] = {
        { "M10_news", 40, 358, 330, 815, 480 }, // the contents and the stock market
        { "M05_news", 60, 1486, 938, 1762, -282 }, // advertisements and the weather
        { "M02_news", 938, 1486, 1215, 1762, -282 }, // an advertisement
    };
    Canvas page = frontPage(lib, prims, textures);
    for (const auto &part : parts) {
        Canvas from;
        try {
            const Library other(host, part.scene);
            const Blocks graphics(resource(host, "PRM", part.scene), false);
            Textures tiles(host, part.scene);
            from = frontPage(other, graphics, tiles);
        } catch (const string &error) {
            SDL_Log("world: %s", error.c_str());
        } catch (const char *error) {
            SDL_Log("world: %s: %s", part.scene, error);
        }
        const bool whole = from.w != 0;
        pasted(page, whole ? from : Canvas(page), part.left, part.top, part.right, part.bottom, whole ? 0 : part.blank);
    }
    return page;
}

void masthead(const Host &host, Library &lib, const Blocks &prims, Textures &textures, Canvas &page)
{
    enum { LEFT = 72,
        RIGHT = 1208,
        NAME = 1120 };
    Font large(lib, prims, textures, "01_Header"), small(lib, prims, textures, "02_SubHeader");
    auto text = [&](const char *key) {
        const char *said = host.text(key);
        return said ? said : "";
    };
    rule(page, LEFT, RIGHT, 106, 7);
    rule(page, LEFT, RIGHT, 118, 2);
    const Line name(large, text("OBM/Paper/Name"));
    const double scale = std::min(2.9, double(NAME) / name.w);
    name.print(page, (LEFT + RIGHT - name.w * scale) / 2, 224 + 18 * scale, scale);
    rule(page, LEFT, RIGHT, 302, 7);
    rule(page, LEFT, RIGHT, 314, 2);
    const Line date(small, text("OBM/Paper/Date")), price(small, text("OBM/Paper/Price"));
    date.print(page, LEFT - Line::MARGIN, 341, 1);
    price.print(page, RIGHT + Line::MARGIN - price.w, 341, 1);
    rule(page, LEFT, RIGHT, 350, 2);
}
} // namespace

bool BuildDebriefing(const Host &host)
{
    return guarded([&] {
        const char *scene = "M01_postmission";
        Library lib(host, scene);
        Blocks prims(resource(host, "PRM", scene), false);
        Textures textures(host, scene);
        // Behind the figures is a wine cellar. The level's picture stands before
        // it, and black to both sides, in a graphic that the windows leave out.
        // 512 by 448 is all of a 4:3 screen, on which these windows of 640 are
        // centred, and PICTURE as wide as 16:9. The line more covers the last
        // row of pixels. On the Xbox 360's windows, of 360 lines, the graphic is
        // centred as it is, and a higher one would be made to fit
        // (windowinterfaceoverridesdl.cpp).
        enum { WINDOW = 640,
            WIDTH = 2560,
            HEIGHT = 449,
            PICTURE = 683,
            SIDE = 8 };
        Bytes black;
        for (int i = 0; i < SIDE * SIDE; i++)
            black += word(0xff000000);
        vector<Placed> pictures = { { textures.image(SIDE, SIDE, black), 0, 0, WIDTH, HEIGHT } };
        Canvas place = picture(host, "Backdrop");
        if (place.w) {
            place = fitted(place, 16, 9, 120);
            dimmed(place);
            pictures.push_back({ textures.image(place.w, place.h, place.rgba), (WIDTH - PICTURE) / 2., 0, PICTURE, HEIGHT });
        }
        Node *slot = lib.find("ROOT\\mission_debriefing.zip\\AdditionalResources\\Graphic\\Background01")->first();
        moveNode(slot, { (WINDOW - WIDTH) / 2., 0, 0 });
        draw(lib, slot, graphic(prims, drawn(slot), pictures, 0xffffffff), WIDTH, HEIGHT);
        Bytes windows = resource(host, "menu/postmiss.xml", scene);
        const string window = "Template=\"TemplateWindow\"", background = " Background=\"Background01\"";
        for (size_t k = 0; (k = windows.find(window, k)) != string::npos; k += background.size()) {
            k += window.size();
            windows.insert(k, background);
        }
        supply(host, "XML", windows);
        finish(host, lib, prims, textures);
    });
}

bool BuildNewspaper(const Host &host)
{
    return guarded([&] {
        const char *scene = "M13_news";
        Library lib(host, scene);
        Blocks prims(resource(host, "PRM", scene), false);
        Textures textures(host, scene);
        Canvas page = picture(host, "Paper");
        if (page.w) {
            page = fitted(page, PAGE_WIDTH, PAGE_HEIGHT, 1);
        } else {
            page = emptyPage(host, lib, prims, textures);
            masthead(host, lib, prims, textures, page);
        }
        Node *paper = lib.find(string(NEWSPAPER) + "BackgroundPictures\\NewspaperBackgroundPic");
        draw(lib, paper, graphic(prims, drawn(paper), textures.image(page.w, page.h, page.rgba), PAGE_WIDTH, PAGE_HEIGHT, 0xffffffff), PAGE_WIDTH,
            PAGE_HEIGHT);
        // Without a photograph, what witnesses remember.
        Node *photo = lib.find(string(NEWSPAPER) + "TargetPic\\Pic");
        const uint32 sketch = drawn(lib.find(string(NEWSPAPER) + "PoliceSketch_1\\Pic"));
        uint32 prim = sketch;
        Canvas face = picture(host, "TargetPic");
        if (face.w) {
            // A texel of the paper is 7 wide for 6 high on any screen.
            face = fitted(face, PHOTO_COLUMN, PHOTO_ROWS, 2, 7. / 6);
            prim = graphic(prims, drawn(photo), textures.image(face.w, face.h, face.rgba), PHOTO_COLUMN, PHOTO_ROWS, 0xb4ffffff);
        }
        draw(lib, photo, prim, PHOTO_COLUMN, PHOTO_ROWS);
        finish(host, lib, prims, textures);
    });
}
} // namespace World
