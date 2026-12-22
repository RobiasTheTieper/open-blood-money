#include "reader.h"

// Cuts a pane into the pieces it falls apart in. ZShatter hides the pane and
// hands them to the physics when a shot, a blast or a falling body hits it.
namespace World {
namespace {
struct Flat {
    double x, y;
};
using Outline = vector<Flat>;
// Keeps the part of a convex outline where a * x + b * y <= c.
Outline clip(const Outline &shape, double a, double b, double c)
{
    Outline result;
    for (size_t i = 0; i < shape.size(); i++) {
        const Flat &p = shape[i], &q = shape[(i + 1) % shape.size()];
        double dp = a * p.x + b * p.y - c, dq = a * q.x + b * q.y - c;
        if (dp <= 0)
            result.push_back(p);
        if ((dp < 0 && dq > 0) || (dp > 0 && dq < 0)) {
            double t = dp / (dp - dq);
            result.push_back({ p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t });
        }
    }
    return result;
}
double area(const Outline &shape)
{
    double sum = 0;
    for (size_t i = 0; i < shape.size(); i++) {
        const Flat &p = shape[i], &q = shape[(i + 1) % shape.size()];
        sum += p.x * q.y - q.x * p.y;
    }
    return sum / 2;
}
} // namespace

vector<Mesh> shatter(const Pane &pane)
{
    // The side of its largest triangle is the front.
    Vec n = {};
    for (auto &t : pane.triangles) {
        Vec normal = cross(t[1].pos - t[0].pos, t[2].pos - t[0].pos);
        if (length(normal) > length(n))
            n = normal;
    }
    check(length(n) > 1, "a breakable object needs a flat side");
    n = n * (1 / length(n));
    Vec u = cross(std::abs(n[1]) < .9 ? Vec{ 0, 1, 0 } : Vec{ 1, 0, 0 }, n);
    u = u * (1 / length(u));
    Vec v = cross(n, u);

    Flat lo = { 1e9, 1e9 }, hi = { -1e9, -1e9 };
    double back = 1e9, front = -1e9;
    vector<const Triangle *> faces;
    for (auto &t : pane.triangles) {
        Vec normal = cross(t[1].pos - t[0].pos, t[2].pos - t[0].pos);
        for (auto &p : t) {
            back = std::min(back, dot(p.pos, n));
            front = std::max(front, dot(p.pos, n));
        }
        if (dot(normal, n) < .9 * length(normal) || length(normal) < 1e-6)
            continue;
        faces.push_back(&t);
        for (auto &p : t) {
            lo = { std::min(lo.x, dot(p.pos, u)), std::min(lo.y, dot(p.pos, v)) };
            hi = { std::max(hi.x, dot(p.pos, u)), std::max(hi.y, dot(p.pos, v)) };
        }
    }
    double w = hi.x - lo.x, h = hi.y - lo.y, middle = (back + front) / 2,
           half = std::max(.3, std::min(1., (front - back) / 2));
    // One piece for each point of an uneven grid: what is nearer to it than to the others.
    int pieces = 6 + int(std::min(10., w * h / 3000));
    int columns = std::max(1, std::min(pieces, int(sqrt(pieces * w / h) + .5))), rows = (pieces + columns - 1) / columns;
    vector<Flat> seeds;
    uint32 noise = 20061;
    auto uneven = [&] {
        noise = noise * 1103515245 + 12345;
        return ((noise >> 16 & 1023) / 1023. - .5) * .7;
    };
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < columns; x++) {
            double du = uneven(), dv = uneven();
            seeds.push_back({ lo.x + w * (x + .5 + du) / columns, lo.y + h * (y + .5 + dv) / rows });
        }

    vector<Mesh> result;
    for (auto &s : seeds) {
        Outline cell = { lo, { hi.x, lo.y }, hi, { lo.x, hi.y } };
        for (auto &o : seeds)
            if (&o != &s)
                cell = clip(cell, o.x - s.x, o.y - s.y, (o.x * o.x + o.y * o.y - s.x * s.x - s.y * s.y) / 2);
        vector<Triangle> triangles;
        Box box;
        for (auto t : faces) {
            const Triangle &face = *t;
            Flat c[3];
            for (int i = 0; i < 3; i++)
                c[i] = { dot(face[i].pos, u), dot(face[i].pos, v) };
            Outline part = cell;
            for (int i = 0; i < 3; i++) {
                const Flat &p = c[i], &q = c[(i + 1) % 3];
                part = clip(part, q.y - p.y, p.x - q.x, (q.y - p.y) * p.x + (p.x - q.x) * p.y);
            }
            if (part.size() < 3 || area(part) < .5)
                continue;
            double whole = area({ c[0], c[1], c[2] });
            auto corner = [&](const Flat &p, double depth) {
                Vertex r = face[0];
                r.pos = u * p.x + v * p.y + n * depth;
                double b = area({ c[0], p, c[2] }) / whole, d = area({ c[0], c[1], p }) / whole;
                r.u += (face[1].u - face[0].u) * b + (face[2].u - face[0].u) * d;
                r.v += (face[1].v - face[0].v) * b + (face[2].v - face[0].v) * d;
                box.add(r.pos);
                return r;
            };
            for (size_t i = 2; i < part.size(); i++) {
                triangles.push_back({ corner(part[0], middle + half), corner(part[i - 1], middle + half), corner(part[i], middle + half) });
                triangles.push_back({ corner(part[0], middle - half), corner(part[i], middle - half), corner(part[i - 1], middle - half) });
            }
        }
        if (triangles.empty())
            continue;
        result.emplace_back();
        auto &piece = result.back();
        piece.mat = pane.mat;
        piece.rooms = pane.rooms;
        piece.pivot = box.center();
        for (auto &t : triangles) {
            for (auto &p : t)
                p.pos = p.pos - piece.pivot;
            piece.add(t);
        }
    }
    check(!result.empty(), "a breakable object needs a flat side");
    return result;
}
} // namespace World
