#include "reader.h"

// The pause map and the minimap show a floor plan of each storey. It is drawn
// from the scenery: a cut through the walls above table height, the floors
// below it and the tops of whatever stands on them.
namespace World {
namespace {
// Distances in centimetres.
const double STEP = 100; // someone this far below a floor is on the stairs to it
const double CUT = 160; // walls are cut at this height, so windows and doorways stay open
const double STOREY = 200; // floors closer than this share a page
const double THICK = 70; // the thickest wall that is filled in
const double THIN = 8; // drawn thickness of a lone surface
const double TILE = 100; // lookup grid
const size_t PAGES = 8;
enum Tone { GROUND,
    FLOOR,
    FITTING,
    WALL,
    TONES };
// Red in the low byte, after the campaign's maps.
const uint32 COLOURS[TONES] = { 0xff595a4f, 0xff8b8d83, 0xff6f7167, 0xff282a24 };

struct Flat {
    double x, z;
};
double turn(const Flat &a, const Flat &b, const Flat &c)
{
    return (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
}
// Things near a place, seen from above.
struct Tiles {
    map<std::pair<int, int>, vector<int> > cells;
    static int slot(double v) { return int(floor(v / TILE)); }
    void add(double x0, double z0, double x1, double z1, int id)
    {
        for (int x = slot(std::min(x0, x1)); x <= slot(std::max(x0, x1)); x++)
            for (int z = slot(std::min(z0, z1)); z <= slot(std::max(z0, z1)); z++)
                cells[{ x, z }].push_back(id);
    }
    const vector<int> &at(double x, double z) const
    {
        static const vector<int> none;
        auto found = cells.find({ slot(x), slot(z) });
        return found == cells.end() ? none : found->second;
    }
};
// Where people can stand.
struct Walk {
    const vector<array<Vec, 3> > &triangles;
    Tiles tiles;
    explicit Walk(const vector<array<Vec, 3> > &list) : triangles(list)
    {
        for (size_t i = 0; i < list.size(); i++) {
            Box b;
            for (auto &p : list[i])
                b.add(p);
            tiles.add(b.lo[0], b.lo[2], b.hi[0], b.hi[2], i);
        }
    }
    int find(const Vec &p) const
    {
        for (int i : tiles.at(p[0], p[2])) {
            auto &t = triangles[i];
            Flat a = { t[0][0], t[0][2] }, b = { t[1][0], t[1][2] }, c = { t[2][0], t[2][2] }, q = { p[0], p[2] };
            double area = turn(a, b, c);
            if (std::abs(area) < 1e-6)
                continue;
            double u = turn(a, q, c) / area, v = turn(a, b, q) / area;
            if (u >= 0 && v >= 0 && u + v <= 1 &&
                std::abs(t[0][1] + u * (t[1][1] - t[0][1]) + v * (t[2][1] - t[0][1]) - p[1]) < 35)
                return i;
        }
        return -1;
    }
    bool holds(const Vec &p) const { return find(p) >= 0; }
    // The surfaces that can be walked to from here. The tops of buildings are
    // often covered as well.
    vector<bool> reached(const Vec &from) const
    {
        int first = find(from);
        vector<bool> result(triangles.size(), first < 0);
        if (first < 0)
            return result;
        auto key = [](const Vec &p) {
            return array<int, 3>{ int(floor(p[0] + .5)), int(floor(p[1] + .5)), int(floor(p[2] + .5)) };
        };
        map<array<int, 3>, vector<int> > corners;
        for (size_t i = 0; i < triangles.size(); i++)
            for (auto &p : triangles[i])
                corners[key(p)].push_back(i);
        vector<int> queue = { first };
        result[first] = true;
        while (!queue.empty()) {
            auto &t = triangles[queue.back()];
            queue.pop_back();
            for (auto &p : t)
                for (int i : corners[key(p)])
                    if (!result[i]) {
                        result[i] = true;
                        queue.push_back(i);
                    }
        }
        return result;
    }
};

using Heights = vector<std::pair<double, double> >; // a floor's height and its area
double area(const array<Vec, 3> &t)
{
    return std::abs(turn({ t[0][0], t[0][2] }, { t[1][0], t[1][2] }, { t[2][0], t[2][2] })) / 2;
}
// Floors in groups that are at least a storey apart. Small ones, such as
// landings and ducts, join the storey below.
vector<double> storeys(Heights floors, double smallest)
{
    std::sort(floors.begin(), floors.end());
    Heights groups;
    for (auto &f : floors) {
        if (groups.empty() || f.first - groups.back().first > STOREY)
            groups.push_back({ f.first, 0 });
        groups.back().second += f.second;
    }
    vector<double> result;
    for (auto &g : groups)
        if (g.second >= smallest)
            result.push_back(g.first);
    return result;
}
// The storey somebody at this height is on.
size_t storeyAt(const vector<Storey> &list, double y)
{
    size_t i = list.size() - 1;
    while (i && y < list[i].base - STEP)
        i--;
    return i;
}
void name(vector<Storey> &list, const Rooms &rooms)
{
    size_t ground = 0;
    for (size_t i = 1; i < list.size(); i++)
        if (std::abs(list[i].base) < std::abs(list[ground].base))
            ground = i;
    const char *up[] = { "Ground Floor", "First Floor", "Second Floor", "Third Floor", "Fourth Floor", "Fifth Floor",
        "Sixth Floor", "Seventh Floor" };
    for (size_t i = 0; i < list.size(); i++) {
        bool inside = false;
        for (size_t r = 1; r < rooms.list.size(); r++)
            for (auto &b : rooms.list[r].boxes)
                inside |= storeyAt(list, b.lo[1]) == i;
        if (list.size() == 1)
            list[i].name = "Map";
        else if (i < ground)
            list[i].name = ground == 1 ? string("Basement") : "Basement " + decimal(ground - i);
        else
            list[i].name = !inside && i > ground && i + 1 == list.size() ? "Roof" : up[i - ground];
    }
}
void find(vector<Storey> &list, const Scene &scene, const Walk &walk)
{
    auto &rooms = scene.rooms;
    Heights floors, open;
    for (size_t i = 1; i < rooms.list.size(); i++)
        for (auto &b : rooms.list[i].boxes)
            floors.push_back({ b.lo[1], (b.hi[0] - b.lo[0]) * (b.hi[2] - b.lo[2]) });
    for (double base : storeys(floors, 10e4))
        list.push_back({ {}, base, {}, nullptr });
    double total = 0;
    auto reached = walk.reached(scene.objects.at("start").pos);
    for (size_t i = 0; i < scene.walk.size(); i++) {
        auto &t = scene.walk[i];
        Vec c = (t[0] + t[1] + t[2]) * (1 / 3.);
        if (reached[i] && !rooms.at(c + Vec{ 0, 20, 0 }) && (list.empty() || c[1] > list[storeyAt(list, c[1])].base + STOREY)) {
            open.push_back({ c[1], area(t) });
            total += area(t);
        }
    }
    if (list.empty()) {
        // Without rooms nothing tells a storey from a hill.
        std::sort(open.begin(), open.end());
        double base = scene.objects.at("start").pos[1], sum = 0;
        for (auto &f : open)
            if ((sum += f.second) >= total / 2) {
                base = f.first;
                break;
            }
        list.push_back({ {}, base, {}, nullptr });
    } else
        for (double base : storeys(open, 20e4))
            list.push_back({ {}, base, {}, nullptr });
    std::sort(list.begin(), list.end(), [](const Storey &a, const Storey &b) { return a.base < b.base; });
    for (size_t i = 1; i < list.size();)
        if (list[i].base - list[i - 1].base <= STOREY)
            list.erase(list.begin() + i);
        else
            i++;
    if (list.size() > PAGES)
        list.resize(PAGES);
    name(list, rooms);
}
// Rooms under the open sky: their top is one large opening to the outside.
vector<bool> outdoors(const Rooms &rooms)
{
    vector<bool> result(rooms.list.size());
    result[0] = true;
    for (bool again = true; again;) {
        again = false;
        for (size_t i = 1; i < result.size(); i++) {
            double floor = 0, open = 0;
            for (auto &b : rooms.list[i].boxes)
                floor += (b.hi[0] - b.lo[0]) * (b.hi[2] - b.lo[2]);
            for (auto &e : rooms.list[i].exits) {
                Box b;
                for (auto &p : e.corners)
                    b.add(p);
                if (result[e.room] && !e.glass && b.hi[1] - b.lo[1] < 1 && b.lo[1] > rooms.list[i].boxes[0].center()[1])
                    open += (b.hi[0] - b.lo[0]) * (b.hi[2] - b.lo[2]);
            }
            if (!result[i] && open > floor / 2)
                again = result[i] = true;
        }
    }
    return result;
}

// Part of a wall's face in the cut, with the wall on its left.
struct Edge {
    Flat a, b, back; // back points into the wall
    double length() const { return hypot(b.x - a.x, b.z - a.z); }
    Flat point(double t) const { return { a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t }; }
};
// A face is cut in pieces, at least one for each triangle.
vector<Edge> joined(const vector<Edge> &edges)
{
    struct Line {
        Flat back;
        double off;
        vector<std::pair<double, double> > spans;
    };
    map<array<int, 3>, Line> lines;
    for (auto &e : edges) {
        double along = -e.back.z * e.a.x + e.back.x * e.a.z, to = -e.back.z * e.b.x + e.back.x * e.b.z,
               off = e.back.x * e.a.x + e.back.z * e.a.z;
        array<int, 3> key = { int(floor(e.back.x * 1000 + .5)), int(floor(e.back.z * 1000 + .5)), int(floor(off + .5)) };
        auto &line = lines.emplace(key, Line{ e.back, off, {} }).first->second;
        line.spans.push_back({ std::min(along, to), std::max(along, to) });
    }
    vector<Edge> result;
    for (auto &line : lines) {
        const Flat back = line.second.back;
        const double off = line.second.off;
        auto &spans = line.second.spans;
        std::sort(spans.begin(), spans.end());
        auto flush = [&](double from, double to) {
            if (to - from < 3)
                return;
            auto at = [&](double t) { return Flat{ back.x * off - back.z * t, back.z * off + back.x * t }; };
            result.push_back({ at(from), at(to), back });
        };
        double from = spans[0].first, to = spans[0].second;
        for (auto &s : spans) {
            if (s.first > to + 1) {
                flush(from, to);
                from = s.first;
                to = s.second;
            }
            to = std::max(to, s.second);
        }
        flush(from, to);
    }
    return result;
}

struct Page {
    Storey &storey;
    Material *material;
    int current[TONES] = { -1, -1, -1, -1 };
    size_t count[TONES] = {};
    void add(int tone, Flat a, Flat b, Flat c)
    {
        double size = turn(a, b, c);
        if (std::abs(size) < 1)
            return;
        // Seen from above. The page's z axis points up.
        if (size > 0)
            std::swap(b, c);
        auto &meshes = storey.meshes;
        int &id = current[tone];
        if (id < 0 || meshes[id].triangles.size() >= 255 * 16) {
            id = meshes.size();
            meshes.emplace_back();
            meshes[id].mat = material;
            meshes[id].diffuse = COLOURS[tone];
            meshes[id].fittings = tone == FITTING;
        }
        Triangle t;
        const Flat *corners[] = { &a, &b, &c };
        for (int i = 0; i < 3; i++) {
            t[i].pos = { corners[i]->x, storey.base + 40 * tone, corners[i]->z };
            t[i].baked = true;
        }
        meshes[id].add(t);
        count[tone]++;
    }
};
// The part of a polygon inside a room.
vector<Flat> clipped(vector<Flat> points, const Box &b)
{
    for (int side = 0; side < 4 && !points.empty(); side++) {
        auto depth = [&](const Flat &p) {
            return side == 0 ? p.x - b.lo[0] : side == 1 ? b.hi[0] - p.x
                : side == 2                              ? p.z - b.lo[2]
                                                         : b.hi[2] - p.z;
        };
        vector<Flat> next;
        for (size_t i = 0; i < points.size(); i++) {
            const Flat &p = points[i], &q = points[(i + 1) % points.size()];
            double dp = depth(p), dq = depth(q);
            if (dp >= 0)
                next.push_back(p);
            if ((dp < 0) != (dq < 0))
                next.push_back({ p.x + (q.x - p.x) * dp / (dp - dq), p.z + (q.z - p.z) * dp / (dp - dq) });
        }
        points.swap(next);
    }
    return points;
}
void walls(Page &page, const vector<Edge> &pieces)
{
    auto edges = joined(pieces);
    Tiles tiles;
    for (size_t i = 0; i < edges.size(); i++) {
        auto &e = edges[i];
        for (int k = 0, n = int(e.length() / (TILE / 2)) + 1; k <= n; k++) {
            Flat p = e.point(double(k) / n);
            auto &cell = tiles.cells[{ Tiles::slot(p.x), Tiles::slot(p.z) }];
            if (cell.empty() || cell.back() != int(i))
                cell.push_back(i);
        }
    }
    for (auto &e : edges) {
        // Fill the wall up to the middle. Its other face does the rest.
        double depth = 2 * THIN;
        bool hit = false;
        for (double t : { .1, .3, .5, .7, .9 }) {
            Flat p = e.point(t);
            for (int x = -1; x <= 1; x++)
                for (int z = -1; z <= 1; z++)
                    for (int i : tiles.at(p.x + x * TILE, p.z + z * TILE)) {
                        auto &o = edges[i];
                        if (e.back.x * o.back.x + e.back.z * o.back.z > -.95)
                            continue;
                        double far = (o.a.x - p.x) * e.back.x + (o.a.z - p.z) * e.back.z, size = o.length(),
                               along = ((p.x - o.a.x) * (o.b.x - o.a.x) + (p.z - o.a.z) * (o.b.z - o.a.z)) / size;
                        if (far < 1 || far > THICK || along < -1 || along > size + 1)
                            continue;
                        depth = hit ? std::min(depth, far) : far;
                        hit = true;
                    }
        }
        depth = std::max(THIN, depth / 2 + 1);
        Flat in = { e.back.x * depth, e.back.z * depth };
        Flat a = { e.a.x - e.back.x, e.a.z - e.back.z }, b = { e.b.x - e.back.x, e.b.z - e.back.z };
        Flat c = { e.b.x + in.x, e.b.z + in.z }, d = { e.a.x + in.x, e.a.z + in.z };
        page.add(WALL, a, b, c);
        page.add(WALL, a, c, d);
    }
}
} // namespace

// map_ markers name the floors and give their heights. Without any, the floors
// are found from the rooms and the walkable surfaces.
void plan(Scene &scene)
{
    auto &list = scene.storeys;
    tally("floors of the map", list.size(), PAGES);
    check(list.size() <= PAGES, "the map has more than 8 floors");
    std::sort(list.begin(), list.end(), [](const Storey &a, const Storey &b) { return a.base < b.base; });
    Walk walk(scene.walk);
    if (list.empty())
        find(list, scene, walk);

    auto open = outdoors(scene.rooms);
    vector<Page> pages;
    vector<vector<Edge> > cuts(list.size());
    for (auto &s : list)
        pages.push_back({ s, &scene.materials.at(MATERIAL_UNLIT) });
    for (auto &mesh : scene.meshes) {
        if (!mesh.solid || !mesh.moving.empty() || mesh.mat->alpha < 1 || mesh.mat->surface == SURFACE_GLASS)
            continue;
        for (auto &tri : mesh.triangles) {
            array<Vec, 3> t;
            for (int i = 0; i < 3; i++)
                t[i] = tri[i].pos + mesh.pivot;
            Vec normal = cross(t[1] - t[0], t[2] - t[0]), centre = (t[0] + t[1] + t[2]) * (1 / 3.);
            double size = length(normal), low = std::min({ t[0][1], t[1][1], t[2][1] }),
                   high = std::max({ t[0][1], t[1][1], t[2][1] });
            if (size < 1e-6)
                continue;
            normal = normal * (1 / size);
            for (size_t i = 0; i < list.size() && std::abs(normal[1]) < .8; i++) {
                double y = list[i].base + CUT + .013; // clear of round heights
                if (low >= y || high <= y)
                    continue;
                Flat ends[2];
                int n = 0;
                for (int k = 0; k < 3 && n < 2; k++) {
                    const Vec &p = t[k], &q = t[(k + 1) % 3];
                    if ((p[1] < y) == (q[1] < y))
                        continue;
                    double f = (y - p[1]) / (q[1] - p[1]);
                    ends[n++] = { p[0] + (q[0] - p[0]) * f, p[2] + (q[2] - p[2]) * f };
                }
                double flat = hypot(normal[0], normal[2]);
                if (n == 2)
                    cuts[i].push_back({ ends[0], ends[1], { -normal[0] / flat, -normal[2] / flat } });
            }
            if (normal[1] < .6)
                continue;
            size_t i = storeyAt(list, centre[1]);
            double above = centre[1] - list[i].base;
            if (above > CUT || (i && above < -STEP))
                continue;
            bool floor = above < 30 || walk.holds(centre);
            for (int k = 0; k < 3 && !floor; k++)
                floor = walk.holds(t[k] * .8 + centre * .2);
            // The feet and knobs of furniture are too small to see.
            if (size / 2 < (floor ? 100 : 15))
                continue;
            vector<Flat> shape = { { t[0][0], t[0][2] }, { t[1][0], t[1][2] }, { t[2][0], t[2][2] } };
            pages[i].add(floor ? GROUND : FITTING, shape[0], shape[1], shape[2]);
            for (size_t r = 1; floor && r < open.size(); r++)
                for (auto &b : scene.rooms.list[r].boxes) {
                    if (open[r] || centre[1] < b.lo[1] - 30 || centre[1] > b.hi[1])
                        continue;
                    auto part = clipped(shape, b);
                    for (size_t k = 2; k < part.size(); k++)
                        pages[i].add(FLOOR, part[0], part[k - 1], part[k]);
                }
        }
    }
    for (size_t i = 0; i < list.size(); i++) {
        walls(pages[i], cuts[i]);
        auto &n = pages[i].count;
        SDL_Log("world: map floor \"%s\" at %.1f m, %zu floor, %zu wall and %zu furniture triangles", list[i].name.c_str(),
            list[i].base / 100, n[GROUND] + n[FLOOR], n[WALL], n[FITTING]);
    }
    // A page without anything on it cannot be shown.
    list.erase(std::remove_if(list.begin(), list.end(), [](const Storey &s) { return s.meshes.empty(); }), list.end());
}
} // namespace World
