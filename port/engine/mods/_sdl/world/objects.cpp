#include "reader.h"

namespace World {
Bytes resource(const Host &host, const char *name, const string &mission)
{
    size_t size = 0;
    std::unique_ptr<uint8, decltype(&SDL_free)> bytes(host.read(name, mission.c_str(), &size), SDL_free);
    if (!bytes)
        throw string("missing installed resource ") + mission + "." + name;
    return Bytes(reinterpret_cast<const char *>(bytes.get()), size);
}
void supply(const Host &host, const char *name, const Bytes &bytes)
{
    auto dest = host.allocate(name, bytes.size());
    check(dest, "invalid scene buffer");
    memcpy(dest, bytes.data(), bytes.size());
}

// The bytes that a property value takes after its tag.
static size_t width(const Bytes &data, size_t pos, uint8 t)
{
    switch (t) {
    case 2:
    case 124:
    case 125:
    case 126:
        return 0;
    case 5:
    case 6:
    case 7:
        return 1;
    case 8:
        return 2;
    case 11:
        return 8;
    case 1:
    case 3:
    case 4:
    case 9:
    case 10:
    case 12:
    case 14:
        return 4;
    case 13:
    case 15: {
        uint32 len = at(data, pos), size = t == 15 ? 4 : 1;
        check(len <= (data.size() - pos - 4) / size, "invalid property array");
        return 4 + size_t(len) * size;
    }
    }
    throw "invalid property type";
}
void eachString(const Bytes &props, const std::function<void(size_t)> &fn)
{
    for (size_t pos = 0; pos < props.size();) {
        uint8 t = byte(props, pos++);
        if (t == 12 || t == 14)
            fn(pos);
        // The names of the flags that are set.
        for (uint32 i = 0; t == 15 && i < at(props, pos); i++)
            fn(pos + 4 + size_t(i) * 4);
        pos += width(props, pos, t);
    }
}

// Walk tagged property records without interpreting the installed controllers.
struct Parser {
    Library &lib;
    Bytes data;
    size_t pos, tree;
    uint32 nodes = 0;
    uint32 take(uint8 t)
    {
        check(byte(data, pos) == t, "unexpected property tag");
        pos += 5;
        return at(data, pos - 4);
    }
    string name() { return lib.strings.at(take(12)); }
    Bytes object()
    {
        size_t first = pos;
        int depth = 0;
        do {
            uint8 t = byte(data, pos++);
            depth += t == 1 || t == 2 ? 1 : t == 124 || t == 126 ? -1
                                                                 : 0;
            pos += width(data, pos, t);
        } while (depth > 0);
        check(depth == 0, "invalid property nesting");
        return slice(data, first, pos - first);
    }
    Node *node(Node *parent, int depth)
    {
        check(depth < 128, "invalid installed hierarchy");
        lib.storage.emplace_back();
        Node *n = &lib.storage.back();
        if (parent) {
            size_t entry = tree + 4 + 8 * size_t(nodes++);
            n->recordAt = (at(lib.bank, entry) & 0xffffff) * size_t(4);
            n->record = slice(lib.bank, n->recordAt, 56);
            lib.numbers[at(n->record, 48)] = n;
            n->type = at(n->record, 20);
            n->flags = at(n->record, 28);
            n->light = at(lib.bank, entry + 4);
            size_t k = at(n->record, 0), end = lib.names.find('\0', k);
            check(end != Bytes::npos, "missing object name");
            n->name = lib.names.substr(k, end - k);
            n->path = parent->path + "\\" + n->name;
        } else
            n->path = n->name = "ROOT";
        lib.paths[lower(n->path)] = n;
        n->propsAt = pos;
        n->props = object();
        for (uint32 i = take(4); i; i--)
            n->controls.push_back({ name(), object() });
        for (uint32 i = take(4); i; i--)
            n->insert(node(n, depth + 1));
        return n;
    }
    void parse()
    {
        tree = at(lib.bank, 0);
        size_t end = 31 + size_t(at(data, 27));
        for (size_t k = 31; k < end;) {
            size_t next = data.find('\0', k);
            check(next < end, "invalid property dictionary");
            string s = data.substr(k, next - k);
            lib.ids[s] = lib.strings.size();
            lib.strings.push_back(s);
            k = next + 1;
        }
        pos = end + 4;
        for (uint32 i = take(4); i; i--) {
            name();
            uint32 kind = take(9);
            if (kind == 2 || kind == 3) {
                take(9);
                object();
            } else if (kind == 17) {
                for (uint32 j = take(4); j; j--)
                    take(12);
            } else
                take(12);
        }
        lib.defines = data.substr(end + 4, pos - end - 4);
        lib.root = node(nullptr, 0);
        check(nodes == at(lib.bank, tree), "inconsistent installed resources");
    }
};
Library::Library(const Host &host, const string &mission)
    : bank(resource(host, "GMS", mission)), names(resource(host, "BUF", mission))
{
    Parser parser{ *this, resource(host, "PRP", mission), 0, 0 };
    parser.parse();
    if (mission.size() > 7) // a scene around a mission: "M01_premission"
        properties = std::move(parser.data);
    if (mission == "M01") {
        assign(root, true);
        containers(root, oldStatic);
    }
}
Node *Library::find(const string &path) const
{
    auto it = paths.find(lower(path));
    if (it == paths.end())
        throw "unknown object template: " + path;
    return it->second;
}
Bytes Library::token(const string &name, int kind)
{
    auto entry = ids.emplace(name, strings.size());
    if (entry.second)
        strings.push_back(name);
    return tag(kind) + word(entry.first->second);
}
Bytes vectorProperty(const Vec &p)
{
    return tag(1) + word(3) + real(p[0]) + real(p[1]) + real(p[2]) + tag(124);
}
static Bytes transform(Vec pos, double angle, const Vec *basis = nullptr)
{
    double a = rad(angle), c = cos(a), s = sin(a);
    Vec rows[] = { { -s, 0, c }, { 0, 1, 0 }, { c, 0, s } };
    if (!basis)
        basis = rows;
    Bytes pose = tag(1) + word(9);
    for (int i = 0; i < 3; i++)
        for (double value : basis[i])
            pose += real(value);
    return pose + tag(124) + vectorProperty(pos);
}
Bytes Library::common(Vec pos, double angle, uint32 prim, const Vec *basis)
{
    return tag(2) + token("BOUNDING_Static", 14) + transform(pos, angle, basis) + flag(false) + i32(prim);
}
Node *Library::node(const string &name, uint32 type, uint32 flags, Bytes props, uint32 prim, Node *src)
{
    storage.emplace_back();
    Node *n = &storage.back();
    n->name = name;
    n->type = type;
    n->flags = flags;
    n->props = std::move(props);
    n->record = src ? src->record : zeros(56);
    uint32 nr = at(bank, 60);
    put(bank, 60, nr + 1);
    put(n->record, 0, uint32(names.size()));
    names += align(name + '\0');
    if (!src)
        put(n->record, 12, prim);
    put(n->record, 20, type);
    put(n->record, 28, flags);
    put(n->record, 48, nr);
    return n;
}
Node *Library::clone(Node *src, const string &name, uint32 flags)
{
    return node(name, src->type, src->flags | flags, src->props, 0, src);
}
Node *Library::group(const string &name)
{
    return node(name, 0x100001, 0x3000000, common() + real(1) + flag(true) + flag(true) + endObject());
}
void moveNode(Node *n, Vec pos, double angle)
{
    check(byte(n->props, 6) == 1 && byte(n->props, 57) == 1, "missing object transform");
    n->props.replace(6, 72, transform(pos, angle));
}

// Runtime references follow sibling draw-list and category order.
static unsigned slot(Node *n)
{
    uint32 t = n->type, k = 3;
    if (t == 0x100462)
        k = 1;
    else if (t & 0x100000)
        k = 0;
    else if ((t & 0x200000) && t != 0x200012 && t != 0x20001c)
        k = 1;
    else if ((t & 0x800000) && t != 0x800001a)
        k = 2;
    unsigned index = 8 * byte(n->record, 53) + k;
    check(index < 24, "invalid draw list");
    return index;
}
Bytes assign(Node *root, bool old)
{
    uint32 next = 2;
    Bytes rows;
    auto group = [&](auto &self, Node *n) -> void {
        uint32 row[24] = {}, first[24];
        for (auto child : n->children)
            ++row[slot(child)];
        for (int j = 0; j < 24; j++) {
            first[j] = next;
            next += row[j];
            rows += word(row[j]);
        }
        for (auto child : n->children) {
            (old ? child->source : child->ref) = first[slot(child)]++;
            if (child->type & 0x100000)
                self(self, child);
        }
    };
    group(group, root);
    return word(rows.size() / 96) + rows;
}
void containers(Node *n, vector<Node *> &out)
{
    if (!n->type || n->type == 0x100021 || n->type == 0x10003f)
        out.push_back(n);
    for (auto i = n->children.rbegin(); i != n->children.rend(); ++i)
        containers(*i, out);
}
void Library::serialize(const Host &host, Node *root, const Bytes &nav, const IdMap &remap, const Bytes &counters)
{
    auto append = [&](const Bytes &bytes) {
        uint32 pos = bank.size();
        bank += bytes;
        bank.resize((bank.size() + 15) & ~size_t(15));
        return pos;
    };
    uint32 mat = append(identity()), pos = append(zeros(12));
    map<uint32, uint32> types;
    set<string> used;
    Bytes prp = defines, words, lists;
    size_t lightBase = at(bank, 24) + 4;
    uint32 objectCount = 0, depth = 1;
    // Even an empty light list needs a private, nonzero offset.
    auto light = [&](Node *n) -> uint32 {
        if (!n->light && !(n->flags & 0x8080))
            return 0;
        uint32 id = 4 + lists.size() / 4;
        lists += word(0);
        size_t start = lists.size();
        if (n->light) {
            size_t k = lightBase + 4 * size_t(n->light);
            uint32 v;
            do {
                v = at(bank, k += 4);
                uint32 a = (v + 96) / 112 + 1, b = a;
                if (v & 2) {
                    v = at(bank, k += 4);
                    b = (v + 96) / 112 + 1;
                }
                for (auto it = remap.lower_bound(a); it != remap.end() && it->first <= b; ++it)
                    if (it->second > 1)
                        lists += word((it->second - 1) * 112 - 96);
            } while (!(v & 1));
        }
        if (lists.size() == start)
            lists += word(0);
        lists[lists.size() - 4] |= 1;
        return id;
    };
    auto visit = [&](auto &self, Node *n, const string &path, uint32 level) -> void {
        used.insert(lower(path));
        objectCount += 1 + n->controls.size();
        if (level) {
            ++types[n->type];
            Bytes rec = n->record;
            if (!n->source) {
                put(rec, 4, mat);
                put(rec, 8, pos);
            }
            uint32 off = append(rec), opens = !n->children.empty();
            check(off / 4 <= 0xffffff && depth >= level && depth - level <= 127, "object bank too large");
            words += word((off / 4) | (opens << 24) | ((depth - level) << 25)) + word(light(n));
            depth = level + opens;
        }
        prp += n->props + count(n->controls.size());
        for (auto &c : n->controls)
            prp += token(c.name) + c.props;
        prp += count(n->children.size());
        for (Node *child : n->children)
            self(self, child, path + "\\" + child->name, level + 1);
    };
    visit(visit, root, "ROOT", 0);
    Bytes dict;
    for (auto &s : strings) {
        string path = lower(s);
        if (!starts(path, "root\\") || used.count(path))
            dict += s;
        dict += '\0';
    }
    supply(host, "PRP",
        Bytes("IOPacked v0.1\0\0", 15) + word(13) + word(0) + word(strings.size() - 1) + word(dict.size()) + dict +
            word(objectCount) + prp + flag(false) + tag(127));
    uint32 dynamic = at(bank, lightBase + 4), runtime = at(bank, lightBase + 8), lightWords = 4 + lists.size() / 4;
    check(dynamic <= 0x1000000 && runtime <= 0x1000000, "invalid light table");
    auto header = [&](int field, const Bytes &data) {
        uint32 off = append(data);
        put(bank, field * 4, off);
    };
    header(6,
        word((lightWords + dynamic + runtime) * 4) + word(lightWords) + word(dynamic) + word(runtime) +
            word(0xffffffff) + lists + zeros((dynamic + runtime) * 4));
    header(0, word(words.size() / 8) + words);
    header(5, counters);
    header(10, word(0));
    header(13, word(nav.size()) + nav);
    put(bank, 64, 0u);
    size_t old = at(bank, 16);
    for (uint32 i = 0; i < at(bank, old); i++) {
        size_t k = old + 4 + size_t(i) * 12;
        auto &value = types[at(bank, k)];
        value = std::max(value, at(bank, k + 4));
    }
    Bytes rows = word(types.size());
    for (auto &t : types)
        rows += word(t.first) + word(t.second) + word(0);
    header(4, rows);
    supply(host, "GMS", word(bank.size()) + word(bank.size() + 9) + tag(1) + bank);
    supply(host, "BUF", names);
}
} // namespace World
