#pragma once
#include "worldreader.h"
#include "engine/mods/_sdl/modjson.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace World {
using std::array;
using std::map;
using std::set;
using std::string;
using std::vector;
using Bytes = std::string;
using IdMap = map<uint32, uint32>;

inline void check(bool ok, const char *message)
{
    if (!ok)
        throw message;
}
inline double rad(double a)
{
    return a * (3.14159265358979323846 / 180);
}
inline bool starts(const string &s, const char *p)
{
    return s.compare(0, strlen(p), p) == 0;
}
inline string lower(string s)
{
    for (char &c : s)
        c = SDL_tolower((unsigned char)c);
    return s;
}

// Little-endian packed archive fields can be unaligned, including the tags
// in the object dictionary. Never dereference a typed pointer into the data.
template <class T> T read(const Bytes &s, size_t k)
{
    check(k <= s.size() && sizeof(T) <= s.size() - k, "truncated scene record");
    T v;
    memcpy(&v, s.data() + k, sizeof v);
    return v;
}
inline uint32 at(const Bytes &s, size_t k)
{
    return read<uint32>(s, k);
}
inline uint16 half(const Bytes &s, size_t k)
{
    return read<uint16>(s, k);
}
inline uint8 byte(const Bytes &s, size_t k)
{
    return read<uint8>(s, k);
}
inline Bytes slice(const Bytes &s, size_t k, size_t n)
{
    check(k <= s.size() && n <= s.size() - k, "invalid scene span");
    return s.substr(k, n);
}
template <class T> void put(Bytes &s, size_t k, T v)
{
    check(k <= s.size() && sizeof v <= s.size() - k, "invalid scene field");
    memcpy(&s[k], &v, sizeof v);
}
template <class T> Bytes packed(T v)
{
    return Bytes(reinterpret_cast<const char *>(&v), sizeof v);
}
inline Bytes word(uint32 n)
{
    return packed(n);
}
inline Bytes u16(uint16 n)
{
    return packed(n);
}
inline Bytes f32(double n)
{
    return packed(float(n));
}
inline Bytes zeros(size_t n)
{
    return Bytes(n, 0);
}
inline Bytes align(Bytes b)
{
    b.resize((b.size() + 15) & ~size_t(15));
    return b;
}
inline Bytes tag(int n)
{
    return Bytes(1, char(n));
}
inline Bytes i32(uint32 n)
{
    return tag(9) + word(n);
}
inline Bytes real(double n)
{
    return tag(10) + f32(n);
}
inline Bytes count(uint32 n)
{
    return tag(4) + word(n);
}
inline Bytes flag(bool value)
{
    return tag(6) + tag(value);
}
inline Bytes endObject()
{
    return tag(126);
}
using Vec = array<double, 3>;
inline Vec operator+(Vec a, const Vec &b)
{
    for (int i = 0; i < 3; i++)
        a[i] += b[i];
    return a;
}
inline Vec operator-(Vec a, const Vec &b)
{
    for (int i = 0; i < 3; i++)
        a[i] -= b[i];
    return a;
}
inline Vec operator*(Vec a, double v)
{
    for (double &c : a)
        c *= v;
    return a;
}
inline double dot(const Vec &a, const Vec &b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
inline double length(Vec a)
{
    return sqrt(dot(a, a));
}
inline Vec cross(Vec a, Vec b)
{
    return { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
}
inline Bytes floats(Vec p)
{
    return f32(p[0]) + f32(p[1]) + f32(p[2]);
}
inline Bytes identity()
{
    return floats({ 0, 0, 1 }) + floats({ 0, 1, 0 }) + floats({ 1, 0, 0 });
}
struct Box {
    Vec lo = { 1e6, 1e6, 1e6 }, hi = { -1e6, -1e6, -1e6 };
    void add(const Vec &v)
    {
        for (int i = 0; i < 3; i++) {
            check(std::abs(v[i]) < 1e6, "invalid world coordinate");
            lo[i] = std::min(lo[i], v[i]);
            hi[i] = std::max(hi[i], v[i]);
        }
    }
    Vec center() const { return (lo + hi) * .5; }
    Vec radius() const { return hi - center(); }
    double extent() const
    {
        Vec r = radius();
        return std::max({ 1., r[0], r[1], r[2] });
    }
};
struct Json {
    const SModJson *p = nullptr;
    explicit operator bool() const { return p && p->eType != MOD_JSON_NULL; }
    Json operator[](const char *key) const { return { p ? ModJsonGet(p, key) : nullptr }; }
    size_t size() const { return p && p->eType == MOD_JSON_ARRAY ? p->lCount : 0; }
    Json item(size_t i) const
    {
        check(i < size(), "invalid glTF array index");
        return { p->ppItems[i] };
    }
    double number(double fallback = 0) const
    {
        if (!*this)
            return fallback;
        check(p->eType == MOD_JSON_NUMBER && std::isfinite(p->fValue), "invalid numeric field");
        return p->fValue;
    }
    uint32 index() const
    {
        double n = number(-1);
        check(n >= 0 && n <= 4294967295. && floor(n) == n, "invalid integer field");
        return uint32(n);
    }
    string str(const string &fallback = {}) const
    {
        if (!*this)
            return fallback;
        check(p->eType == MOD_JSON_STRING, "expected string");
        return p->pszValue;
    }
    bool boolean(bool fallback = false) const
    {
        if (!*this)
            return fallback;
        check(p->eType == MOD_JSON_BOOL, "expected boolean");
        return p->bValue;
    }
    Vec vec(Vec fallback = {}) const
    {
        if (!*this)
            return fallback;
        return { item(0).number(), item(1).number(), item(2).number() };
    }
};
inline void report(const Host &host, int progress)
{
    check(host.progress(progress), "world preparation cancelled");
}
Bytes resource(const Host &host, const char *name, const string &mission = "M01");
void supply(const Host &host, const char *name, const Bytes &bytes);
struct Blocks {
    Bytes data, spans, records;
    uint32 offset, total;
    bool tex;
    Blocks(Bytes src, bool textures);
    Bytes get(uint32 id) const;
    uint32 add(const Bytes &bytes);
    void update(uint32 id, const Bytes &bytes);
    void finish(const Host &host, uint32 handle, const IdMap &relocate = {});
};

struct Control {
    string name;
    Bytes props;
};
struct Node {
    string name, path;
    Bytes record, props;
    uint32 type = 0, flags = 0, light = 0, source = 0, ref = 0;
    vector<Node *> children;
    vector<Control> controls;
    Node *insert(Node *child)
    {
        children.push_back(child);
        return child;
    }
    Node *first() const
    {
        check(!children.empty(), "missing template child");
        return children.front();
    }
};
struct Library {
    Bytes bank, names, defines;
    std::deque<Node> storage;
    vector<string> strings;
    map<string, uint32> ids;
    map<string, Node *> paths;
    map<uint32, Node *> numbers;
    Node *root = nullptr;
    vector<Node *> oldStatic;
    Library(const Host &host, const string &mission = "M01");
    Node *find(const string &name) const;
    Bytes token(const string &name, int kind = 12);
    Bytes common(Vec pos = {}, double angle = 0, uint32 prim = 0, const Vec *basis = nullptr);
    Node *node(const string &name, uint32 type, uint32 flags, Bytes props, uint32 prim = 0, Node *src = nullptr);
    Node *clone(Node *src, const string &name, uint32 flags = 0);
    Node *group(const string &name);
    void serialize(const Host &host, Node *root, const Bytes &nav, const IdMap &remap, const Bytes &counters);
};
void moveNode(Node *n, Vec pos, double angle = 0);
Bytes assign(Node *root, bool old);
void containers(Node *n, vector<Node *> &out);
Bytes vectorProperty(const Vec &p);
struct Material {
    Vec color = { 1, 1, 1 }, emission = {};
    bool emissive = false;
    uint32 id = 0, draw = 0, cutoff = 128, texture = 0;
    string source;
    // The host keeps the original GLB alive through texture preparation.
    const uint8 *png = nullptr;
    size_t pngSize = 0;
    Bytes effects;
};
struct Vertex {
    Vec pos = {};
    double u = 0, v = 0;
    Vec color = { 1, 1, 1 };
    bool baked = false;
};
using Triangle = array<Vertex, 3>;
struct Mesh {
    Material *mat = nullptr;
    bool solid = false, hidden = false, hinged = false;
    string moving;
    Vec pivot = {};
    Box box;
    uint32 surface = 0, collision = 0;
    Node *node = nullptr;
    vector<Triangle> triangles;
    void add(const Triangle &tri)
    {
        for (auto &v : tri)
            box.add(v.pos);
        triangles.push_back(tri);
    }
};
struct Lamp {
    Vec pos, color;
    double intensity;
};
struct Appearance {
    uint32 handle = 0, variant = 0;
};
struct Marker {
    Vec pos = {};
    double yaw = 0;
    Json extra;
    Appearance appearance;
    Node *controller = nullptr;
    Vec axis() const
    {
        double a = rad(extra["door"]["angle"].number());
        return { -sin(a), 0, cos(a) };
    }
};
struct Scene {
    map<string, Marker> objects;
    vector<Mesh> meshes;
    vector<array<Vec, 3> > walk;
    map<int, Material> materials;
    std::deque<Material> props;
    Box limits;
    vector<Lamp> lamps;
    Vec shadowAxis = { .48, -.8, .36 };
    Json refs;
    map<string, Node *> imported;
};
struct Builder {
    const Host &host;
    Library lib;
    Scene scene;
    Blocks prim;
    uint32 stripCounts[17] = {};
    explicit Builder(const Host &h) : host(h), lib(h), prim(resource(h, "PRM"), false) {}
    void textures();
    void instantiate();
    void physics(Node *root, Node *room, const vector<Node *> &lights, const IdMap &remap);
    uint32 meshPrim(const Mesh &mesh);
};
string moverId(Json id);
void loadModel(const Host &host, Scene &scene, Json doc, const uint8 *binary, size_t size);
Bytes navigation(const Scene &scene, const Host &host);
void appearance(Node *node, Appearance model);
} // namespace World
