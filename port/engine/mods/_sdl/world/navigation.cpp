#include "reader.h"

namespace World {
namespace {
struct Face;
struct Waypoint;
struct Edge {
    Face *face = nullptr;
    Edge *other = nullptr;
    Waypoint *node = nullptr;
    double x, z, offset;
    int divider = -1;
};
struct Face {
    array<Vec, 3> points;
    Edge edges[3];
    Box box;
    Bytes plane;
    int group = -1, seen = -1, id = -1;
    bool separates(const Face &b) const
    {
        for (auto &e : edges) {
            bool outside = true;
            for (auto &p : b.points)
                if (e.x * p[0] + e.z * p[2] > e.offset + .001) {
                    outside = false;
                    break;
                }
            if (outside)
                return true;
        }
        return false;
    }
};
struct Path {
    Waypoint *to;
    double cost;
    int divider;
};
struct Waypoint {
    Vec pos;
    Face *face;
    Edge *exit = nullptr;
    int local = -1, id = -1, index = -1;
    vector<Path> paths;
};
struct Floor {
    vector<Face *> faces;
    Box box;
    vector<Waypoint *> exits, nodes;
};
// A surface may fold back over itself. Partition connected triangles into
// single-valued XZ graphs, linking the two sides at each cut.
struct Grid {
    map<int, vector<Face *> > cells;
    vector<Face *> large;
    bool insert(Floor &g, Face &t)
    {
        auto &b = t.box;
        if (!g.faces.empty() && b.lo[1] > g.box.lo[1] + 180)
            return false;
        auto fits = [&](Face *q) {
            auto &a = q->box;
            if (a.hi[0] > b.lo[0] && a.lo[0] < b.hi[0] && a.hi[2] > b.lo[2] && a.lo[2] < b.hi[2] && !t.separates(*q) &&
                !q->separates(t)) {
                check(
                    std::max(a.hi[1] - b.lo[1], b.hi[1] - a.lo[1]) >= 120, "overlapping navigation at similar heights");
                return false;
            }
            return true;
        };
        int x0 = floor(b.lo[0] / 500), x1 = floor(b.hi[0] / 500), z0 = floor(b.lo[2] / 500), z1 = floor(b.hi[2] / 500);
        if ((x1 - x0 + 1) * (z1 - z0 + 1) > 256) {
            for (auto q : g.faces)
                if (!fits(q))
                    return false;
            large.push_back(&t);
        } else {
            for (int x = x0; x <= x1; x++)
                for (int z = z0; z <= z1; z++)
                    for (auto q : cells[x * 8192 + z])
                        if (!fits(q))
                            return false;
            for (auto q : large)
                if (!fits(q))
                    return false;
            for (int x = x0; x <= x1; x++)
                for (int z = z0; z <= z1; z++)
                    cells[x * 8192 + z].push_back(&t);
        }
        g.faces.push_back(&t);
        for (auto p : t.points)
            g.box.add(p);
        return true;
    }
};
vector<Floor> floors(vector<Face> &faces, const Host &host)
{
    using Key = array<int, 3>;
    auto key = [](Vec p) {
        Key k;
        for (int i = 0; i < 3; i++)
            k[i] = int(round((p[i] + 1e-5) * 100));
        return k;
    };
    map<std::pair<Key, Key>, Edge *> edges;
    vector<Face *> order;
    for (auto &t : faces) {
        auto &v = t.points;
        Vec a = v[0], u = v[1] - a, w = v[2] - a;
        double d = u[0] * w[2] - u[2] * w[0];
        check(std::abs(d) > .001, "vertical or degenerate nav triangle");
        double x = (u[1] * w[2] - w[1] * u[2]) / d, z = (u[0] * w[1] - w[0] * u[1]) / d;
        t.plane = floats({ x, z, a[1] - x * a[0] - z * a[2] });
        if (d > 0)
            std::swap(v[1], v[2]);
        for (int i = 0; i < 3; i++) {
            Vec p = v[i], q = v[(i + 1) % 3];
            t.box.add(p);
            auto &e = t.edges[i];
            e.face = &t;
            Key from = key(p), to = key(q);
            check(from != to && edges.emplace(std::make_pair(from, to), &e).second, "duplicate navigation edge");
            double dx = q[2] - p[2], dz = p[0] - q[0], len = sqrt(dx * dx + dz * dz);
            e.x = dx / len;
            e.z = dz / len;
            e.offset = (dx * p[0] + dz * p[2]) / len;
            auto other = edges.find({ to, from });
            if (other != edges.end()) {
                e.other = other->second;
                e.other->other = &e;
            }
        }
        order.push_back(&t);
    }
    // Faces at one height keep their order. std::stable_sort would do that
    // with a scratch buffer from the engine heap.
    std::sort(order.begin(), order.end(),
        [](Face *a, Face *b) { return a->box.lo[1] != b->box.lo[1] ? a->box.lo[1] < b->box.lo[1] : a < b; });
    vector<Floor> groups;
    for (auto start : order)
        if (start->group < 0) {
            int id = groups.size();
            groups.emplace_back();
            auto &g = groups.back();
            Grid grid;
            vector<Face *> queue = { start };
            start->seen = id;
            for (size_t i = 0; i < queue.size(); i++) {
                if (!(i % 256))
                    report(host, 95);
                Face *t = queue[i];
                if (!grid.insert(g, *t))
                    continue;
                t->group = id;
                for (auto &e : t->edges)
                    if (e.other) {
                        auto n = e.other->face;
                        if (n->group < 0 && n->seen != id) {
                            n->seen = id;
                            queue.push_back(n);
                        }
                    }
            }
        }
    return groups;
}
// Each route stores the global divider used for the next step.
void routes(Floor &g, Bytes &out)
{
    size_t count = g.exits.size(), n = g.nodes.size(), base = out.size();
    tally("floor connections", count, 100);
    tally("navigation routes", base / 2 + 2 * n * count, 65535);
    check(count <= 100 && base / 2 + 2 * n * count <= 65535, "too many floor connections, simplify navigation");
    out.resize(base + 4 * n * count);
    for (size_t exit = 0; exit < count; exit++) {
        vector<double> dist(n, 1e100);
        vector<int> parent(n, -1);
        vector<bool> active(n);
        vector<Waypoint *> queue = { g.nodes[exit] };
        dist[exit] = 0;
        active[exit] = true;
        for (size_t k = 0; k < queue.size(); k++) {
            auto u = queue[k];
            active[u->index] = false;
            for (auto &edge : u->paths) {
                int j = edge.to->index;
                double d = dist[u->index] + edge.cost;
                if (d < dist[j]) {
                    dist[j] = d;
                    parent[j] = edge.divider;
                    if (!active[j]) {
                        active[j] = true;
                        queue.push_back(edge.to);
                    }
                }
            }
        }
        for (size_t i = 0; i < n; i++) {
            size_t j = base + 4 * (i * count + exit);
            put(out, j, uint16(std::min(32767., floor(dist[i] + .5))));
            put(out, j + 2, int16(parent[i]));
        }
    }
}
} // namespace
Bytes navigation(const Scene &scene, const Host &host)
{
    check(scene.walk.size() <= 10000, "navigation mesh too large");
    vector<Face> faces(scene.walk.empty() ? 2 : scene.walk.size());
    if (scene.walk.empty()) {
        auto &box = scene.limits;
        double y = scene.objects.at("start").pos[1];
        Vec a = { box.lo[0], y, box.lo[2] }, b = { box.lo[0], y, box.hi[2] }, c = { box.hi[0], y, box.hi[2] },
            d = { box.hi[0], y, box.lo[2] };
        faces[0].points = { a, b, c };
        faces[1].points = { a, c, d };
    } else
        for (size_t i = 0; i < faces.size(); i++)
            faces[i].points = scene.walk[i];
    auto groups = floors(faces, host);
    deque<Waypoint> waypoints;
    int id = 0;
    for (auto &g : groups)
        for (auto t : g.faces) {
            t->id = id++;
            for (int k = 0; k < 3; k++) {
                auto &e = t->edges[k];
                if (!e.other || e.node)
                    continue;
                waypoints.emplace_back();
                auto n = &waypoints.back();
                n->pos = (t->points[k] + t->points[(k + 1) % 3]) * .5;
                n->face = t;
                e.node = n;
                if (e.other->face->group == t->group)
                    e.other->node = n;
                else {
                    n->exit = e.other;
                    n->local = g.exits.size();
                    g.exits.push_back(n);
                }
            }
        }
    Bytes split, heights, planes, comps, graphs, nodes, verts, links, dist, corner, sub;
    auto position = [](Vec p) { return floats({ p[0], p[2], p[1] }); };
    for (auto &g : groups) {
        size_t firstNode = nodes.size() / 20, firstComp = comps.size() / 20, firstSplit = split.size() / 16,
               firstVert = verts.size() / 20;
        auto add = [&](Waypoint *n) {
            n->id = nodes.size() / 20;
            n->index = g.nodes.size();
            g.nodes.push_back(n);
            int l = 0, r = 0;
            if (n->exit) {
                auto peer = n->exit->node;
                l = links.size() / 16;
                r = l + 1;
                links += u16(0) + u16(peer->local) + u16(peer->face->group) + u16(1) + u16(65535) + u16(0) + word(0);
            }
            nodes += position(n->pos) + u16(l) + u16(r) + u16(n->face->id) + u16(n->face->group);
        };
        for (auto n : g.exits)
            add(n);
        for (auto t : g.faces) {
            size_t first = sub.size() / 8;
            int fail = t == g.faces.back() ? -1 : int(split.size() / 16) + 3;
            for (int k = 0; k < 3; k++) {
                auto &e = t->edges[k];
                auto n = e.node;
                int next = k < 2 ? int(split.size() / 16) + 1 : -2 - t->id;
                split += u16(fail) + u16(next) + floats({ e.x, e.z, e.offset - .01 });
                corner += u16(e.other ? e.other->face->id : -1) + u16(verts.size() / 20);
                auto &prev = t->edges[(k + 2) % 3];
                double x = prev.x + e.x, z = prev.z + e.z, len = sqrt(x * x + z * z);
                verts += position(t->points[k]) + f32(x / len) + f32(z / len);
                if (n) {
                    if (n->id < 0)
                        add(n);
                    e.divider = sub.size() / 8;
                    sub += u16(n->id) + u16(n->exit ? -1 : k) + u16(t->id) + u16(n->exit ? -1 : e.other->face->id);
                }
            }
            if (!g.exits.empty())
                for (auto &a : t->edges)
                    for (auto &b : t->edges)
                        if (a.node && b.node && a.node != b.node)
                            a.node->paths.push_back({ b.node, length(a.node->pos - b.node->pos), a.divider });
            heights += u16(-1 - t->id) + u16(-1 - t->id) + zeros(12);
            planes += t->plane;
            comps += tag(3) + tag(sub.size() / 8 - first) + zeros(6) + u16(t->group) + u16(corner.size() / 4 - 3) +
                u16(first) + u16(-1) + u16(t->id) + u16(0xcdcd);
        }
        size_t firstDist = dist.size() / 2;
        routes(g, dist);
        graphs += u16(g.nodes.size()) + u16(verts.size() / 20 - firstVert) + u16(g.faces.size()) + u16(g.exits.size()) +
            u16(0) + u16(firstNode) + u16(firstVert) + u16(firstComp) + u16(firstDist) + u16(firstSplit) +
            u16(firstComp) + u16(faces.size()) + floats(g.box.lo - Vec{ 0, 100, 0 }) + floats(g.box.hi + Vec{ 0, 100, 0 });
    }
    for (auto &entry : scene.objects) {
        auto &o = entry.second;
        if (!o.controller)
            continue;
        size_t i = nodes.size() / 20;
        check(i + 2 <= 16384 && links.size() / 16 < 16384, "too many navigation references for doors");
        Vec jamb = o.pos + o.axis() * (o.extra["door"]["width"].number() / 2);
        nodes += position(o.pos) + zeros(8) + position(jamb) + zeros(8);
        links +=
            u16(0) + u16(i) + u16(0) + tag(0x82) + tag(7) + u16(65535) + u16(0) + word(at(o.controller->record, 48));
    }
    Bytes header;
    for (auto n : { split.size() / 16, heights.size() / 16, planes.size() / 12, comps.size() / 20, graphs.size() / 48,
             nodes.size() / 20, verts.size() / 20, links.size() / 16, dist.size() / 2, corner.size() / 4,
             sub.size() / 8 }) {
        tally("navigation table", n, 65535);
        check(n <= 65535, "navigation table too large");
        header += u16(n);
    }
    return header + zeros(6) + split + heights + planes + comps + graphs + nodes + verts + links + dist + corner + sub;
}
} // namespace World
