#include "reader.h"

// A dome of vertex colours round the level. It belongs to the outer room, so
// it costs nothing while no opening shows the outside.
namespace World {
namespace {
struct Colours {
    Vec zenith, horizon, ground;
    Vec at(double elevation) const
    {
        double up = sin(rad(elevation));
        Vec to = up < 0 ? ground : zenith;
        // Most of the change is near the horizon.
        double t = up < 0 ? std::min(1., -4 * up) : pow(up, .6);
        return horizon * (1 - t) + to * t;
    }
};
Vec colour(Json value, Vec fallback)
{
    Vec c = value.vec(fallback);
    for (double &v : c)
        check(v >= 0 && v <= 1, "sky colours go from 0 to 1");
    return c;
}
} // namespace

// obm_sky names three colours as they appear on the screen, or is false.
void sky(Scene &scene, Json source)
{
    if (source && source.p->eType == MOD_JSON_BOOL && !source.boolean())
        return;
    Colours c;
    c.zenith = colour(source["zenith"], { .42, .52, .64 });
    c.horizon = colour(source["horizon"], { .72, .77, .81 });
    c.ground = colour(source["ground"], c.horizon * .6);
    for (double v : c.horizon)
        scene.horizon = scene.horizon << 8 | uint32(v * 255 + .5);

    scene.meshes.emplace_back();
    auto &mesh = scene.meshes.back();
    mesh.mat = &scene.materials.at(MATERIAL_UNLIT);
    mesh.sky = true;
    Vec centre = scene.limits.center(), half = scene.limits.radius();
    double radius = std::max(20000., 1.5 * length(half));
    const double rings[] = { -90, -30, -12, -4, 0, 4, 10, 18, 30, 45, 65, 90 };
    const int around = 24, count = sizeof(rings) / sizeof(*rings);
    auto vertex = [&](int ring, int k) {
        double e = rad(rings[ring]), a = 2 * rad(180) * (k % around) / around;
        Vertex v;
        v.pos = centre + Vec{ cos(e) * cos(a), sin(e), cos(e) * sin(a) } * radius;
        v.color = c.at(rings[ring]);
        for (double &channel : v.color)
            channel *= channel; // the mesh builder takes linear light
        v.baked = true;
        return v;
    };
    for (int r = 0; r + 1 < count; r++)
        for (int k = 0; k < around; k++) {
            Vertex a = vertex(r, k), b = vertex(r, k + 1), d = vertex(r + 1, k), e = vertex(r + 1, k + 1);
            if (r)
                mesh.add({ a, b, e });
            if (r + 2 < count)
                mesh.add({ a, e, d });
        }
}
} // namespace World
