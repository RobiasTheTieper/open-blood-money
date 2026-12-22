#include "reader.h"

// Room volumes become the engine's own rooms. Everything outside them belongs
// to the outer room, "World". The renderer draws a room only while one of its
// openings is in view, collision queries skip rooms they do not touch, and
// sound and hearing follow the openings.
//
// Authors only draw the volumes. The openings are found by testing where the
// scenery leaves the faces of a volume uncovered.
namespace World {
namespace {
// Distances in centimetres.
const double NEAR = 5; // how far in front of a triangle its room is looked up
const double GAP = 60; // the thickest wall between two adjacent rooms
const double PAD = 10; // how far a room reaches past its volume
const double SLACK = 15; // how far a wall may lie from the volume's face
const double CELL = 12.5; // spacing of the opening test
const double BAND = 20; // skipped at a face's border, where volumes often overlap the walls
const double TILE = 400; // lookup grid

bool inside(const Box &b, const Vec &p, double margin = 0)
{
    for (int i = 0; i < 3; i++)
        if (p[i] < b.lo[i] - margin || p[i] > b.hi[i] + margin)
            return false;
    return true;
}
bool touches(const Box &a, const Box &b, double margin = 0)
{
    for (int i = 0; i < 3; i++)
        if (a.hi[i] < b.lo[i] - margin || a.lo[i] > b.hi[i] + margin)
            return false;
    return true;
}
Vec closest(const Box &b, Vec p)
{
    for (int i = 0; i < 3; i++)
        p[i] = std::max(b.lo[i], std::min(b.hi[i], p[i]));
    return p;
}
double volume(const Room &r)
{
    double sum = 0;
    for (auto &b : r.boxes)
        sum += (b.hi[0] - b.lo[0]) * (b.hi[1] - b.lo[1]) * (b.hi[2] - b.lo[2]);
    return sum;
}
} // namespace

// One side of one box of a room, divided into cells. Each cell names the room
// on its other side and what lies in between.
struct RoomFace {
    int room, axis, side, n[2];
    double plane, lo[2], step[2], reach = 0;
    Box box;
    struct Cell {
        int16 next = -1; // -1 where the room itself continues
        uint8 cover = 0;
        float gap = 0;
    };
    vector<Cell> cells;
    int u() const { return (axis + 1) % 3; }
    int v() const { return (axis + 2) % 3; }
    Vec point(double a, double b, double out) const
    {
        Vec p;
        p[axis] = plane + side * out;
        p[u()] = a;
        p[v()] = b;
        return p;
    }
};

// Rooms and faces near each tile of the level.
struct RoomIndex {
    struct Tile {
        vector<int> rooms, faces;
    };
    vector<RoomFace> faces;
    Box box;
    int n[3];
    vector<Tile> tiles;
    vector<uint32> stamp;
    uint32 serial = 0;
    int slot(double value, int axis) const
    {
        return std::max(0, std::min(n[axis] - 1, int(floor((value - box.lo[axis]) / TILE))));
    }
    const Tile &tile(const Vec &p) const
    {
        return tiles[(size_t(slot(p[0], 0)) * n[1] + slot(p[1], 1)) * n[2] + slot(p[2], 2)];
    }
    template <class F> void visit(const Box &b, F call)
    {
        if (!touches(b, box))
            return;
        int lo[3], hi[3];
        for (int i = 0; i < 3; i++) {
            lo[i] = slot(b.lo[i], i);
            hi[i] = slot(b.hi[i], i);
        }
        for (int x = lo[0]; x <= hi[0]; x++)
            for (int y = lo[1]; y <= hi[1]; y++)
                for (int z = lo[2]; z <= hi[2]; z++)
                    call(tiles[(size_t(x) * n[1] + y) * n[2] + z]);
    }
};

Rooms::Rooms() : list(1), sets(1, RoomSet{ 0 })
{
    list[0].name = "World";
    setIds[sets[0]] = 0;
}
Rooms::~Rooms() = default;

void Rooms::add(const string &name, const Box &box)
{
    for (size_t i = 1; i < list.size(); i++)
        if (list[i].name == name) {
            list[i].boxes.push_back(box);
            return;
        }
    list.emplace_back();
    list.back().name = name;
    list.back().boxes.push_back(box);
}

// The smallest volume holding a point is its room.
int Rooms::at(const Vec &p) const
{
    if (!index || !inside(index->box, p))
        return 0;
    for (int id : index->tile(p).rooms) // smallest first
        for (auto &b : list[id].boxes)
            if (inside(b, p))
                return id;
    return 0;
}

// The room at a point, or the closest one within a wall's thickness.
int Rooms::beside(const Vec &p) const
{
    int room = at(p);
    if (room || !index || !inside(index->box, p))
        return room;
    double best = GAP;
    for (int id : index->tile(p).rooms)
        for (auto &b : list[id].boxes) {
            double d = length(closest(b, p) - p);
            if (d < best) {
                best = d;
                room = id;
            }
        }
    return room;
}

// The room in front of a surface, or 0. Walls face a room across the gap round
// its volume, and the threshold of a doorway belongs to the closer room.
int Rooms::before(const Vec &p, const Vec &normal) const
{
    int room = at(p + normal * NEAR);
    if (room || !index || !inside(index->box, p))
        return room;
    double best = GAP + SLACK;
    for (int id : index->tile(p).rooms)
        for (auto &b : list[id].boxes) {
            Vec d = closest(b, p) - p;
            double far = length(d), toward = dot(normal, d);
            if (far < best && (toward > .7 * far || (toward >= -.5 * far && far < GAP / 2))) {
                best = far;
                room = id;
            }
        }
    return room;
}

void Rooms::arrange()
{
    if (list.size() < 2)
        return;
    // Outer rooms first, so a parent always precedes its children.
    std::sort(list.begin() + 1, list.end(), [](const Room &a, const Room &b) {
        double x = volume(a), y = volume(b);
        return x != y ? x > y : a.name < b.name;
    });
    index.reset(new RoomIndex);
    auto &g = *index;
    for (size_t i = 1; i < list.size(); i++) {
        auto &r = list[i];
        for (size_t j = i; r.parent == 0 && --j > 0;) {
            bool within = true;
            for (auto &b : r.boxes) {
                bool any = false;
                for (auto &outer : list[j].boxes)
                    any |= inside(outer, b.lo, 5) && inside(outer, b.hi, 5);
                within &= any;
            }
            if (within)
                r.parent = j;
        }
        for (auto &b : r.boxes) {
            g.box.add(b.lo - Vec{ GAP + SLACK, GAP + SLACK, GAP + SLACK });
            g.box.add(b.hi + Vec{ GAP + SLACK, GAP + SLACK, GAP + SLACK });
        }
    }
    size_t tiles = 1;
    for (int i = 0; i < 3; i++) {
        g.n[i] = int((g.box.hi[i] - g.box.lo[i]) / TILE) + 1;
        tiles *= g.n[i];
        check(tiles < 4000000, "rooms are too far apart");
    }
    g.tiles.resize(tiles);
    for (size_t i = list.size(); --i > 0;)
        for (auto &b : list[i].boxes)
            g.visit(grown(b, GAP + SLACK), [&](RoomIndex::Tile &t) {
                if (t.rooms.empty() || t.rooms.back() != int(i))
                    t.rooms.push_back(i);
            });
    for (size_t i = 1; i < list.size(); i++)
        for (auto &b : list[i].boxes)
            for (int axis = 0; axis < 3; axis++)
                for (int side : { -1, 1 })
                    face(i, b, axis, side);
}

bool Rooms::holds(int outer, int room) const
{
    while (room && room != outer)
        room = list[room].parent;
    return room == outer;
}

void Rooms::face(int room, const Box &b, int axis, int side)
{
    auto &faces = index->faces;
    faces.emplace_back();
    auto &f = faces.back();
    f.room = room;
    f.axis = axis;
    f.side = side;
    f.plane = side > 0 ? b.hi[axis] : b.lo[axis];
    int axes[2] = { f.u(), f.v() };
    for (int i = 0; i < 2; i++) {
        double size = b.hi[axes[i]] - b.lo[axes[i]];
        f.lo[i] = b.lo[axes[i]];
        f.n[i] = std::max(1, std::min(256, int(ceil(size / CELL))));
        f.step[i] = size / f.n[i];
    }
    f.cells.resize(size_t(f.n[0]) * f.n[1]);
    bool any = false;
    for (int i = 0; i < f.n[0]; i++)
        for (int j = 0; j < f.n[1]; j++) {
            auto &cell = f.cells[size_t(i) * f.n[1] + j];
            double a = f.lo[0] + (i + .5) * f.step[0], c = f.lo[1] + (j + .5) * f.step[1];
            if (at(f.point(a, c, -2)) != room)
                continue;
            int next = at(f.point(a, c, 2));
            if (next == room)
                continue;
            // A wall between two rooms lies in neither. Look through it.
            for (double out = 2; out < GAP && holds(next, room); out += 4) {
                int beyond = at(f.point(a, c, out));
                if (beyond == room)
                    break;
                if (!holds(beyond, room)) {
                    next = beyond;
                    cell.gap = out;
                }
            }
            // The smaller of two rooms describes the openings between them.
            if (next > room)
                continue;
            cell.next = next;
            f.reach = std::max(f.reach, holds(next, room) ? 2 * SLACK : cell.gap + SLACK);
            any = true;
        }
    if (!any) {
        faces.pop_back();
        return;
    }
    f.box = b;
    f.box.lo[axis] = std::min(f.plane - side * SLACK, f.plane + side * f.reach);
    f.box.hi[axis] = std::max(f.plane - side * SLACK, f.plane + side * f.reach);
    index->visit(f.box, [&](RoomIndex::Tile &t) { t.faces.push_back(faces.size() - 1); });
}

// Mark the cells a triangle covers.
void Rooms::cover(const array<Vec, 3> &t, int kind)
{
    if (!index)
        return;
    Box box;
    for (auto &p : t)
        box.add(p);
    auto &g = *index;
    g.stamp.resize(g.faces.size());
    ++g.serial;
    g.visit(box, [&](RoomIndex::Tile &tile) {
        for (int id : tile.faces) {
            auto &f = g.faces[id];
            if (g.stamp[id] == g.serial || !touches(box, f.box))
                continue;
            g.stamp[id] = g.serial;
            int u = f.u(), v = f.v();
            double x[3], y[3], d[3];
            for (int i = 0; i < 3; i++) {
                x[i] = (t[i][u] - f.lo[0]) / f.step[0] - .5;
                y[i] = (t[i][v] - f.lo[1]) / f.step[1] - .5;
                d[i] = f.side * (t[i][f.axis] - f.plane);
            }
            double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
            if (std::abs(area) < 1e-6)
                continue; // seen edge on
            int i0 = std::max(0., ceil(std::min({ x[0], x[1], x[2] }) - 1e-6)),
                i1 = std::min(f.n[0] - 1., floor(std::max({ x[0], x[1], x[2] }) + 1e-6)),
                j0 = std::max(0., ceil(std::min({ y[0], y[1], y[2] }) - 1e-6)),
                j1 = std::min(f.n[1] - 1., floor(std::max({ y[0], y[1], y[2] }) + 1e-6));
            for (int i = i0; i <= i1; i++)
                for (int j = j0; j <= j1; j++) {
                    double w1 = ((i - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (j - y[0])) / area,
                           w2 = ((x[1] - x[0]) * (j - y[0]) - (i - x[0]) * (y[1] - y[0])) / area;
                    if (w1 < -1e-6 || w2 < -1e-6 || w1 + w2 > 1 + 1e-6)
                        continue;
                    auto &cell = f.cells[size_t(i) * f.n[1] + j];
                    double depth = d[0] + w1 * (d[1] - d[0]) + w2 * (d[2] - d[0]);
                    if (cell.next >= 0 && depth >= -SLACK &&
                        depth <= (cell.gap ? cell.gap + SLACK : 2 * SLACK))
                        cell.cover |= kind;
                }
        }
    });
}

// The rooms a triangle can be seen from. Large floors and walls can border
// several. The space inside a wall belongs to every room beside it.
int Rooms::of(const array<Vec, 3> &t)
{
    if (!index)
        return 0;
    Vec normal = cross(t[1] - t[0], t[2] - t[0]), middle = (t[0] + t[1] + t[2]) * (1 / 3.);
    double size = length(normal), edge = std::max({ length(t[1] - t[0]), length(t[2] - t[1]), length(t[0] - t[2]) });
    normal = normal * (size > 1e-9 ? 1 / size : 0);
    found.clear();
    auto add = [&](int room) {
        if (std::find(found.begin(), found.end(), room) == found.end())
            found.push_back(room);
    };
    auto sample = [&](const Vec &p) {
        // Thin partitions are visible from behind as well.
        int front = at(p + normal * NEAR), back = at(p - normal * NEAR);
        if (back)
            add(back);
        if (front) {
            add(front);
            return;
        }
        bool facing = false;
        if (inside(index->box, p))
            for (int id : index->tile(p).rooms)
                for (auto &b : list[id].boxes) {
                    Vec d = closest(b, p) - p;
                    double far = length(d), toward = dot(normal, d);
                    if (far > GAP / 2 + NEAR || toward < -.5 * far)
                        continue;
                    add(id);
                    facing |= toward > .7 * far;
                }
        if (!facing)
            add(0);
    };
    if (edge < 100) {
        sample(middle);
        for (auto &p : t)
            sample(p * .8 + middle * .2);
    } else {
        int n = std::min(40, int(ceil(edge / 80)));
        for (int i = 0; i <= n; i++)
            for (int j = 0; i + j <= n; j++) {
                Vec p = (t[0] * (n - i - j) + t[1] * i + t[2] * j) * (1. / n);
                sample(p * .98 + middle * .02);
            }
    }
    return set(found);
}

// Panels move, so they stay visible in every room they can reach.
int Rooms::near(const Box &box, double margin)
{
    found.clear();
    for (size_t i = 1; i < list.size(); i++)
        for (auto &b : list[i].boxes)
            if (touches(b, box, margin)) {
                found.push_back(i);
                break;
            }
    for (int i = 0; i < 8; i++)
        if (!beside({ (i & 1 ? box.hi : box.lo)[0], (i & 2 ? box.hi : box.lo)[1], (i & 4 ? box.hi : box.lo)[2] })) {
            found.push_back(0);
            break;
        }
    return set(found);
}

// The rooms that hold all of a box when there are at most two, or -1.
int Rooms::around(const Box &box)
{
    int room = at(box.center());
    if (!index)
        return 0;
    bool within = !room && !beside(box.center());
    for (auto &b : list[room].boxes)
        within |= inside(b, box.lo, PAD) && inside(b, box.hi, PAD);
    for (size_t i = room + 1; within && i < list.size(); i++)
        for (auto &b : list[i].boxes)
            within &= !touches(b, box, -PAD);
    if (within)
        return set({ room });
    int rooms = near(box, -PAD);
    // A door frame may hardly stick out of its wall.
    if (sets[rooms].empty())
        rooms = near(box, 0);
    if (sets[rooms].empty())
        return set({ beside(box.center()) });
    return sets[rooms].size() > 2 ? -1 : rooms;
}

int Rooms::set(RoomSet rooms)
{
    std::sort(rooms.begin(), rooms.end());
    auto entry = setIds.emplace(rooms, sets.size());
    if (entry.second)
        sets.push_back(rooms);
    return entry.first->second;
}

namespace {
struct Opening {
    double lo[2], hi[2];
    double gap = 0;
    bool glass = false, door = false;
};
// Doorways and panes of one window become one opening.
void merge(vector<Opening> &list)
{
    auto join = [&](size_t i, size_t j) {
        auto &a = list[i], &b = list[j];
        for (int k = 0; k < 2; k++) {
            a.lo[k] = std::min(a.lo[k], b.lo[k]);
            a.hi[k] = std::max(a.hi[k], b.hi[k]);
        }
        a.gap = std::max(a.gap, b.gap);
        a.glass &= b.glass;
        a.door = false;
        list.erase(list.begin() + j);
    };
    for (bool again = true; again;) {
        again = false;
        for (size_t i = 0; i < list.size() && !again; i++)
            for (size_t j = i + 1; j < list.size() && !again; j++) {
                auto &a = list[i], &b = list[j];
                bool close = true;
                for (int k = 0; k < 2; k++)
                    close &= a.lo[k] <= b.hi[k] + 50 && b.lo[k] <= a.hi[k] + 50;
                if (close && !a.door && !b.door && a.glass == b.glass) {
                    join(i, j);
                    again = true;
                }
            }
    }
    while (list.size() > 12)
        join(0, list.size() - 1);
}
} // namespace

void Rooms::connect(int a, int b, const array<Vec, 4> &corners, bool glass, bool door)
{
    Exit exit = { b, int(list[b].exits.size()), corners, glass, door };
    list[a].exits.push_back(exit);
    exit.room = a;
    exit.back = list[a].exits.size() - 1;
    std::swap(exit.corners[0], exit.corners[1]);
    std::swap(exit.corners[2], exit.corners[3]);
    list[b].exits.push_back(exit);
}

void Rooms::open()
{
    if (!index)
        return;
    for (auto &f : index->faces) {
        // Volumes tend to reach a little into the walls beside a face.
        int skip[2];
        for (int k = 0; k < 2; k++)
            skip[k] = f.n[k] * f.step[k] > 4 * BAND ? int(ceil(BAND / f.step[k] - .01)) : 0;
        map<int, vector<Opening> > openings;
        vector<bool> seen(f.cells.size());
        vector<int> queue;
        for (size_t first = 0; first < f.cells.size(); first++) {
            auto open = [&](int i, int j) {
                auto &c = f.cells[size_t(i) * f.n[1] + j];
                return c.next >= 0 && !(c.cover & COVER_WALL) && i >= skip[0] && i < f.n[0] - skip[0] &&
                    j >= skip[1] && j < f.n[1] - skip[1];
            };
            if (seen[first] || !open(first / f.n[1], first % f.n[1]))
                continue;
            int next = f.cells[first].next, lo[2] = { 1000, 1000 }, hi[2] = { -1, -1 };
            size_t glass = 0, door = 0;
            Opening o;
            seen[first] = true;
            queue.assign(1, first);
            for (size_t k = 0; k < queue.size(); k++) {
                int at[2] = { queue[k] / f.n[1], queue[k] % f.n[1] };
                auto &cell = f.cells[queue[k]];
                glass += (cell.cover & COVER_GLASS) != 0;
                door += (cell.cover & COVER_DOOR) != 0;
                o.gap = std::max<double>(o.gap, cell.gap);
                for (int axis = 0; axis < 2; axis++) {
                    lo[axis] = std::min(lo[axis], at[axis]);
                    hi[axis] = std::max(hi[axis], at[axis]);
                    for (int d : { -1, 1 }) {
                        int to[2] = { at[0], at[1] };
                        to[axis] += d;
                        if (to[axis] < 0 || to[axis] >= f.n[axis] || !open(to[0], to[1]))
                            continue;
                        int id = to[0] * f.n[1] + to[1];
                        if (!seen[id] && f.cells[id].next == next) {
                            seen[id] = true;
                            queue.push_back(id);
                        }
                    }
                }
            }
            o.glass = glass >= queue.size() * .9;
            o.door = door >= queue.size() * .97;
            for (int k = 0; k < 2; k++) {
                if (lo[k] == skip[k])
                    lo[k] = 0;
                if (hi[k] == f.n[k] - 1 - skip[k])
                    hi[k] = f.n[k] - 1;
                double grow = std::max(SLACK, f.step[k]);
                o.lo[k] = f.lo[k] + lo[k] * f.step[k] - grow;
                o.hi[k] = f.lo[k] + (hi[k] + 1) * f.step[k] + grow;
            }
            openings[next].push_back(o);
        }
        for (auto &entry : openings) {
            merge(entry.second);
            for (auto &o : entry.second) {
                int next = entry.first;
                bool outer = holds(next, f.room);
                double out = outer ? PAD : o.gap / 2;
                array<Vec, 4> c = { f.point(o.lo[0], o.hi[1], out), f.point(o.hi[0], o.hi[1], out),
                    f.point(o.hi[0], o.lo[1], out), f.point(o.lo[0], o.lo[1], out) };
                // The corners wind around a normal that points into the room.
                if (cross(c[1] - c[0], c[2] - c[0])[f.axis] * f.side > 0) {
                    std::swap(c[0], c[1]);
                    std::swap(c[2], c[3]);
                }
                connect(f.room, next, c, o.glass, o.door);
                if (outer || o.gap <= 2 * PAD)
                    continue;
                // Someone standing in the doorway is in both rooms.
                Box gap;
                gap.add(f.point(o.lo[0] + SLACK, o.lo[1] + SLACK, 0));
                gap.add(f.point(o.hi[0] - SLACK, o.hi[1] - SLACK, o.gap));
                list[f.room].gaps.push_back(gap);
                list[next].gaps.push_back(gap);
            }
        }
    }
    // An authored portal_ quad adds an opening the test missed.
    for (auto &box : portals) {
        Vec c = box.center(), r = box.radius();
        int axis = r[0] < r[1] ? (r[0] < r[2] ? 0 : 2) : (r[1] < r[2] ? 1 : 2), sides[2] = { 0, 0 };
        for (int k = 0; k < 2; k++)
            for (double out = 2; out < GAP && !sides[k]; out += 4) {
                Vec p = c;
                p[axis] += (k ? out : -out);
                sides[k] = at(p);
            }
        if (sides[0] == sides[1])
            continue;
        bool known = false;
        for (auto &e : list[sides[0]].exits) {
            Box b;
            for (auto &p : e.corners)
                b.add(p);
            known |= e.room == sides[1] && inside(grown(b, GAP), c);
        }
        if (known)
            continue;
        RoomFace f = {};
        f.axis = axis;
        f.side = 1;
        f.plane = c[axis];
        int u = f.u(), v = f.v();
        array<Vec, 4> q = { f.point(box.lo[u], box.hi[v], 0), f.point(box.hi[u], box.hi[v], 0),
            f.point(box.hi[u], box.lo[v], 0), f.point(box.lo[u], box.lo[v], 0) };
        if (cross(q[1] - q[0], q[2] - q[0])[axis] > 0) {
            std::swap(q[0], q[1]);
            std::swap(q[2], q[3]);
        }
        connect(sides[0], sides[1], q, false, false);
    }
    // The portal walk expects the exits to one room side by side, and at most
    // 63 different neighbours.
    vector<vector<int> > moved(list.size());
    for (size_t i = 0; i < list.size(); i++) {
        auto &exits = list[i].exits;
        vector<int> order;
        for (size_t k = 0; k < exits.size(); k++)
            order.push_back(k);
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            return exits[a].room != exits[b].room ? exits[a].room < exits[b].room : a < b;
        });
        vector<Exit> sorted;
        moved[i].resize(order.size());
        int neighbours = 0;
        for (size_t k = 0; k < order.size(); k++) {
            neighbours += !k || exits[order[k]].room != sorted.back().room;
            moved[i][order[k]] = k;
            sorted.push_back(exits[order[k]]);
        }
        tally("rooms that one room opens into", neighbours, 63);
        if (neighbours > 63)
            throw "room " + list[i].name + " opens into more than 63 rooms. Put some inside a larger room volume";
        exits.swap(sorted);
    }
    for (auto &r : list)
        for (auto &e : r.exits)
            e.back = moved[e.room][e.back];
    index->faces.clear();
}

// The boxes that decide which room a point is in.
vector<Box> Rooms::extents(int room) const
{
    vector<Box> result = list[room].gaps;
    for (auto &b : list[room].boxes)
        result.push_back(grown(b, PAD));
    return result;
}

// ZExit records and the scenery shared with neighbouring rooms, stored in the
// level's static buffer.
Bytes Rooms::records(int room, const vector<uint32> &numbers) const
{
    Bytes result;
    for (auto &e : list[room].exits) {
        for (auto &p : e.corners)
            result += floats(p);
        result += word(numbers[e.room]) + u16(e.back) + tag(2) + tag(e.door);
    }
    return result;
}

// The sound graph lists every opening, every two openings that share a room
// and, for each pair of rooms, the openings that connect them.
Bytes Rooms::soundGraph(const vector<int> &order, const Bytes &names) const
{
    size_t n = order.size();
    vector<int> graph(list.size(), -1);
    for (size_t i = 0; i < n; i++)
        if (order[i] >= 0)
            graph[order[i]] = i;
    struct Link {
        uint32 id;
        int room;
    };
    vector<vector<Link> > links(n);
    map<std::pair<int, int>, uint32> known;
    Bytes exits, pairs, rooms, connections, lookup;
    vector<Vec> centres;
    vector<uint32> starts(n);
    for (size_t i = 0; i < n; i++) {
        starts[i] = lookup.size() / 4;
        if (order[i] < 0)
            continue;
        auto &r = list[order[i]];
        for (size_t k = 0; k < r.exits.size(); k++) {
            auto &e = r.exits[k];
            int other = graph[e.room];
            auto entry = known.emplace(std::make_pair(int(i), int(k)), centres.size());
            if (entry.second) {
                uint32 id = centres.size();
                known[{ other, e.back }] = id;
                Vec c = (e.corners[0] + e.corners[2]) * .5,
                    normal = cross(e.corners[1] - e.corners[0], e.corners[2] - e.corners[0]);
                exits += f32(e.glass ? 0 : 1) + word(0) + word(0) + word(std::min<int>(i, other)) +
                    word(std::max<int>(i, other)) + floats(c) + floats(normal * (1 / std::max(1e-9, length(normal))));
                for (auto &p : e.corners)
                    exits += floats(p);
                centres.push_back(c);
            }
            uint32 id = entry.first->second;
            lookup += word(id);
            links[i].push_back({ id, other });
        }
    }
    map<std::pair<uint32, uint32>, uint32> pairIds;
    for (auto &room : links)
        for (size_t a = 0; a < room.size(); a++)
            for (size_t b = a + 1; b < room.size(); b++) {
                pairIds.emplace(std::make_pair(room[a].id, room[b].id), pairs.size() / 12);
                pairs += word(room[a].id) + word(room[b].id) +
                    f32(length(centres[room[a].id] - centres[room[b].id]));
            }
    check(centres.size() < 65536 && pairs.size() / 12 < 65536 && n < 16384, "too many openings between rooms");
    for (size_t start = 0; start < n; start++) {
        // A direct opening, two in a row, or a room halfway along a longer way.
        vector<array<uint32, 3> > found;
        for (auto &first : links[start])
            if (first.room > int(start))
                found.push_back({ uint32(first.room), 0, first.id });
        for (auto &first : links[start])
            for (auto &second : links[first.room]) {
                if (second.id == first.id || second.room <= int(start))
                    continue;
                auto id = pairIds.find({ std::min(first.id, second.id), std::max(first.id, second.id) });
                if (id == pairIds.end())
                    id = pairIds.find({ std::max(first.id, second.id), std::min(first.id, second.id) });
                if (id != pairIds.end())
                    found.push_back({ uint32(second.room), 1, id->second });
            }
        vector<int> depth(n, -1), via(n, -1), queue(1, int(start));
        depth[start] = 0;
        for (size_t k = 0; k < queue.size(); k++) {
            int at = queue[k];
            if (depth[at] == 4)
                break;
            for (auto &l : links[at])
                if (depth[l.room] < 0) {
                    depth[l.room] = depth[at] + 1;
                    via[l.room] = at;
                    queue.push_back(l.room);
                    // The room two openings before the end splits the way
                    // into parts of at most two.
                    if (depth[l.room] > 2 && l.room > int(start))
                        found.push_back({ uint32(l.room), 2, uint32(via[at]) });
                }
        }
        std::sort(found.begin(), found.end());
        rooms += word(starts[start]) + word(found.size()) + word(connections.size() / 4);
        for (auto &c : found)
            connections += word(c[1] << 30 | c[0] << 16 | c[2]);
    }
    return word(centres.size()) + word(pairs.size() / 12) + word(n) + word(connections.size() / 4) +
        word(lookup.size() / 4) + exits + pairs + rooms + connections + lookup + names;
}
} // namespace World
