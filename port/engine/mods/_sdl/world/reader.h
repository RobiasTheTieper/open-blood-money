#pragma once
#include "worldreader.h"
#include "engine/mods/_sdl/modjson.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <new>
#include <set>
#include <string>
#include <vector>

namespace World {
// The engine replaces the global operator new with its own heap. Functions
// compiled into the C++ library, std::string's among them, call that one even
// where this file's own calls are redirected (astcheap.h), so a buffer grown
// there and freed here would cross heaps. An explicit allocator keeps every
// container on the host heap and its type apart from the engine's.
template <class T> struct HostAllocator {
    using value_type = T;
    HostAllocator() = default;
    template <class U> HostAllocator(const HostAllocator<U> &) {}
    T *allocate(size_t n)
    {
        void *memory = n <= size_t(-1) / sizeof(T) ? SDL_malloc(n * sizeof(T)) : nullptr;
        if (!memory)
            throw std::bad_alloc();
        return static_cast<T *>(memory);
    }
    void deallocate(T *memory, size_t) { SDL_free(memory); }
};
template <class T, class U> bool operator==(const HostAllocator<T> &, const HostAllocator<U> &)
{
    return true;
}
template <class T, class U> bool operator!=(const HostAllocator<T> &, const HostAllocator<U> &)
{
    return false;
}

using std::array;
template <class T> using vector = std::vector<T, HostAllocator<T> >;
template <class T> using deque = std::deque<T, HostAllocator<T> >;
template <class T> using set = std::set<T, std::less<T>, HostAllocator<T> >;
template <class K, class V> using map = std::map<K, V, std::less<K>, HostAllocator<std::pair<const K, V> > >;
using string = std::basic_string<char, std::char_traits<char>, HostAllocator<char> >;
using Bytes = string;
using IdMap = map<uint32, uint32>;

// What the loader is working on. A failed check names it.
struct Subject {
    const char *kind, *name;
    Subject *outer;
    Subject(const char *kind, const char *name) : kind(kind), name(name), outer(current()) { current() = this; }
    ~Subject() { current() = outer; }
    Subject(const Subject &) = delete;
    Subject &operator=(const Subject &) = delete;
    static Subject *&current();
};
[[noreturn]] void fail(const char *message);
inline void check(bool ok, const char *message)
{
    if (!ok)
        fail(message);
}
// Notes how much of a limit the level takes, for the log. The fullest of several counts.
void tally(const char *what, size_t amount, size_t most);
inline string decimal(long long n)
{
    char text[24];
    SDL_snprintf(text, sizeof(text), "%lld", n);
    return text;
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
inline Box grown(Box b, double margin)
{
    for (int i = 0; i < 3; i++) {
        b.lo[i] -= margin;
        b.hi[i] += margin;
    }
    return b;
}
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
// Every mesh takes a handful of the engine's 262,144 primitive handles, and the
// installed scene about 31,000. The last 4,096 are for effects made in play.
enum { MAX_PRIMS = 0x3f000,
    MAX_TEXTURE_BLOCKS = 0xa000 };
struct Blocks {
    Bytes data, spans, records;
    uint32 offset, total;
    bool tex;
    Blocks(Bytes src, bool textures);
    Bytes get(uint32 id) const;
    uint32 add(const Bytes &bytes);
    void update(uint32 id, const Bytes &bytes);
    void replace(uint32 id, const Bytes &bytes); // gives an installed handle other contents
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
    size_t recordAt = 0, propsAt = 0; // in Library::bank and Library::properties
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
    Bytes properties; // the PRP itself, of the scenes that are patched where they stand
    deque<Node> storage;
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
// Calls fn with the place of the string number of every string in a property record.
void eachString(const Bytes &props, const std::function<void(size_t)> &fn);
struct Material {
    Vec color = { 1, 1, 1 }, emission = {};
    double alpha = 1;
    bool emissive = false;
    uint32 id = 0, draw = 0, cutoff = 128, texture = 0;
    uint32 surface = 0; // what it is made of, a number of the game's material database
    string source, name;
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
// Keys of the loader's own materials, beside the document's indices.
enum { MATERIAL_SURFACE = -1,
    MATERIAL_SURFACE_BLENDED = -2,
    MATERIAL_UNLIT = -3,
    MATERIAL_COLLISION = -4 }; // and below, one for each surface type
enum { SURFACE_GLASS = 12 };
// Rooms::list indices in ascending order.
using RoomSet = vector<int>;
struct Exit {
    int room, back; // the room behind it and this opening's index there
    array<Vec, 4> corners;
    bool glass, door;
};
struct Room {
    string name;
    vector<Box> boxes, gaps;
    vector<Exit> exits;
    int parent = 0;
    Node *node = nullptr;
    vector<Node *> lights;
    Box bounds;
};
struct RoomFace;
struct RoomIndex;
enum RoomCover { COVER_WALL = 1,
    COVER_GLASS = 2,
    COVER_DOOR = 4 };
struct Rooms {
    vector<Room> list;
    vector<RoomSet> sets;
    vector<Box> portals;
    Rooms();
    ~Rooms();
    void add(const string &name, const Box &box);
    void arrange();
    int at(const Vec &point) const;
    int beside(const Vec &point) const;
    int before(const Vec &point, const Vec &normal) const;
    int of(const array<Vec, 3> &triangle);
    int near(const Box &box, double margin);
    int around(const Box &box);
    int set(RoomSet rooms);
    void cover(const array<Vec, 3> &triangle, int kind);
    void open();
    vector<Box> extents(int room) const;
    Bytes records(int room, const vector<uint32> &numbers) const;
    Bytes soundGraph(const vector<int> &order, const Bytes &names) const;

private:
    std::unique_ptr<RoomIndex> index;
    map<RoomSet, int> setIds;
    RoomSet found;
    void face(int room, const Box &box, int axis, int side);
    bool holds(int outer, int room) const;
    void connect(int a, int b, const array<Vec, 4> &corners, bool glass, bool door);
};
struct Textures {
    Blocks tex;
    set<uint32> used;
    Bytes handles;
    uint32 next = 1;
    size_t total = 0;
    explicit Textures(const Host &host, const string &mission = "M01");
    uint32 reserve();
    void add(Material &mat);
    uint32 image(uint32 w, uint32 h, const Bytes &pixels, uint32 surface = 1); // RGBA
    void define(uint32 id, uint32 w, uint32 h, const Bytes &pixels, uint32 surface);
    Bytes record(uint32 id);
    void finish(const Host &host);
};
struct Mesh {
    Material *mat = nullptr;
    bool solid = false, hidden = false, hinged = false, sky = false, fittings = false, railing = false;
    uint32 blocks = 0; // COLIMASK bits: what it stops
    int rooms = 0; // Rooms::sets index
    string moving, pane;
    Vec pivot = {};
    Box box;
    uint32 surface = 0, collision = 0, diffuse = 0xffffffff;
    Node *node = nullptr;
    const Mesh *like = nullptr; // an earlier mesh of the same shape
    vector<Triangle> triangles;
    void add(const Triangle &tri)
    {
        for (auto &v : tri)
            box.add(v.pos);
        triangles.push_back(tri);
    }
};
// Something that breaks: what it shows and the pieces it falls apart in.
struct Pane {
    Material *mat = nullptr;
    int rooms = -1;
    vector<Triangle> triangles;
    vector<Mesh> pieces;
};
// One page of the pause map.
struct Storey {
    string name;
    double base; // height of its floor
    vector<Mesh> meshes;
    Node *node;
};
struct Lamp {
    Vec pos, color;
    double intensity;
    int room, beside; // a lamp set into a ceiling lights the room beside it
};
struct Appearance {
    uint32 handle = 0, variant = 0;
    string outfit; // what 47 wears after taking this person's clothes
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
enum { MESH_SOLID = 1,
    MESH_HIDDEN = 2,
    MESH_CLEAR = 4, // people see through it
    MESH_OPEN = 8, // shots go through it
    MESH_RAIL = 16 }; // people fall over it
struct Scene {
    map<string, Marker> objects;
    vector<Mesh> meshes;
    Rooms rooms;
    map<string, Box> movers;
    set<string> lifts;
    map<string, Pane> panes;
    vector<array<Vec, 3> > walk;
    map<int, Material> materials;
    deque<Material> props;
    map<string, Material *> shared;
    Box limits;
    vector<Lamp> lamps;
    vector<Storey> storeys;
    uint32 horizon = 0;
    bool baked = false;
    Vec shadowAxis = { .48, -.8, .36 };
    Json refs;
    map<string, Node *> imported;
    // The batch that takes another triangle at a position. Triangles sharing
    // a material, a set of rooms and a part of the level are drawn together.
    Mesh &batch(Material *mat, int flags, int rooms, const Vec &at, const string &moving = {}, int owner = 0,
        const string &pane = {});
    using BatchKey = std::tuple<array<int64, 7>, string, string>;
    map<BatchKey, size_t> batches;
};
struct Builder {
    const Host &host;
    Library lib;
    Scene scene;
    Blocks prim;
    uint32 stripCounts[17] = {};
    map<size_t, std::pair<uint32, uint32> > plainStreams; // colors and coordinates by triangle count
    bool hasMap = true;
    explicit Builder(const Host &h) : host(h), lib(h), prim(resource(h, "PRM"), false) {}
    void textures();
    void instantiate();
    void rooms(Node &root);
    void maps(Node &root);
    void physics(Node *root, const IdMap &remap);
    uint32 meshPrim(const Mesh &mesh);
    vector<Lamp> lampsFor(const Mesh &mesh) const;
};
string moverId(Json id);
void sky(Scene &scene, Json source);
void plan(Scene &scene);
vector<Mesh> shatter(const Pane &pane);
void loadModel(const Host &host, Scene &scene, Json doc, const uint8 *binary, size_t size);
Bytes navigation(const Scene &scene, const Host &host);
void appearance(Node *node, Appearance model);
// Puts the level's photographs into the briefing that opens during the mission.
void photographs(const Host &host, Library &lib, Blocks &prims, Textures &textures);
} // namespace World
