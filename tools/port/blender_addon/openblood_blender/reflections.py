"""Cycles reflection probes for high-detail surfaces, one for each room volume and one for the outside."""
from contextlib import ExitStack
import math
from pathlib import Path
import tempfile

import bpy
import numpy as np
from mathutils import Vector
try:
    import OpenImageIO as oiio
except ImportError:  # Not every supported Blender comes with it.
    oiio = None

from . import lightmaps, rebake

EYE = 1.6
# The renderer reads the same numbers in port/shaders/world.hlsl.
SMALLEST = 16  # pixels along the blurriest level
EDGE = 15 / 16  # share of a level inside the octahedron's edges, the rest repeats texels across them
SMOOTH, ROUGH = .12, .75  # roughness of the first and the last level
BRIGHTEST = 64
LAMP_PIXELS = 2048  # how many of the brightest are blurred one by one


def wanted(settings):
    return settings.detailed_surfaces and settings.reflections


def marks(obj):
    """An empty named probe_ says where to look from. Shown as a cube, it is a place outdoors to fit a picture to."""
    return obj.type == "EMPTY" and obj.name.lower().startswith("probe_") and obj.visible_get()


def rooms(context):
    return [obj for obj in context.view_layer.objects if obj.type == "MESH" and obj.obm.role == "ROOM"
            and not obj.obm.room_zone_only and obj.data.vertices and obj.visible_get()
            or marks(obj) and obj.empty_display_type == "CUBE"]


def box(obj):
    """The corners of an object in the world."""
    if obj.type == "EMPTY":
        size = obj.empty_display_size
        points = np.array([obj.matrix_world @ Vector((x, y, z)) for x in (-size, size) for y in (-size, size)
                           for z in (-size, size)])
    elif obj.type != "MESH" or obj.modifiers:
        points = np.array([obj.matrix_world @ Vector(c) for c in obj.bound_box])
    else:
        points = np.empty((len(obj.data.vertices), 3), dtype=np.float32)
        obj.data.vertices.foreach_get("co", points.ravel())
        matrix = np.array(obj.matrix_world)
        points = points @ matrix[:3, :3].T + matrix[:3, 3]
    return points.min(axis=0), points.max(axis=0)


def within(bounds, point, margin=0.0):
    lo, hi = bounds
    return bool(np.all(point >= lo - margin) and np.all(point <= hi + margin))


class Scenery:
    """How far a point is from everything that a probe shows."""

    def __init__(self, context, objects):
        self.graph = context.evaluated_depsgraph_get()
        self.objects = [(obj, obj.matrix_world.copy(), obj.matrix_world.inverted_safe()) for obj in objects]
        corners = [box(obj) for obj in objects]
        self.lo = np.array([lo for lo, _ in corners])
        self.hi = np.array([hi for _, hi in corners])

    def clearance(self, point, reach):
        """Metres to the nearest surface, up to reach, or zero inside something solid."""
        point = np.asarray(point)
        gap = np.linalg.norm(np.maximum(0, np.maximum(self.lo - point, point - self.hi)), axis=1)
        for i in np.flatnonzero(gap < reach):
            obj, matrix, inverse = self.objects[i]
            hit, at, _, _ = obj.closest_point_on_mesh(inverse @ Vector(point), depsgraph=self.graph)
            if hit:
                reach = min(reach, (matrix @ at - Vector(point)).length)
        return 0 if self._inside(point) else reach

    def _inside(self, point):
        """Whether most rays from a point meet a surface from behind."""
        behind = 0
        for axis in range(3):
            across = [k for k in range(3) if k != axis]
            level = np.all((self.lo[:, across] <= point[across]) & (self.hi[:, across] >= point[across]), axis=1)
            for side in (-1, 1):
                direction = Vector((0, 0, 0))
                direction[axis] = side
                ahead = self.hi[:, axis] >= point[axis] if side > 0 else self.lo[:, axis] <= point[axis]
                nearest, back = math.inf, False
                for i in np.flatnonzero(level & ahead):
                    obj, matrix, inverse = self.objects[i]
                    local = inverse.to_3x3() @ direction
                    hit, at, normal, _ = obj.ray_cast(inverse @ Vector(point), local, depsgraph=self.graph)
                    distance = (matrix @ at - Vector(point)).length if hit else math.inf
                    if distance < nearest:
                        nearest, back = distance, normal.dot(local) > 0
                behind += back
        return behind > 3

    def nearest_free(self, first, points, needs):
        """The free point closest to the first one. Prefers one with more space round it."""
        points = sorted(points, key=lambda p: np.linalg.norm(p - first))
        free = {}
        for need in needs:
            for i, point in enumerate(points):
                if i not in free:
                    free[i] = self.clearance(point, needs[0])
                if free[i] >= need:
                    return point
        return None


def _grid(lo, hi, count, heights):
    return [np.array((x, y, z)) for x in np.linspace(lo[0], hi[0], count) for y in np.linspace(lo[1], hi[1], count)
            for z in heights]


def plan(context, objects, geometry):
    """Where to look from: [(room, or None for the outside, point)] for what the objects can be seen in."""
    volumes = [(room, box(room)) for room in rooms(context)]
    volumes.sort(key=lambda v: np.prod(v[1][1] - v[1][0]))

    def room_at(point):
        return next((room for room, bounds in volumes if within(bounds, point)), None)

    scenery = Scenery(context, geometry)
    authored = {}
    for obj in context.view_layer.objects:
        if marks(obj) and obj.empty_display_type != "CUBE":
            point = np.array(obj.matrix_world.translation)
            room = room_at(point)
            if room in authored:
                raise ValueError(f"{obj.name} and {authored[room].name} are in the same "
                                 f"{'room volume' if room else 'place outside the rooms'}. Keep one of them")
            if not scenery.clearance(point, .05):
                raise ValueError(f"{obj.name} is inside solid geometry. Move it to a free place")
            authored[room] = obj

    result = []
    shown = [box(obj) for obj in objects]
    for room, (lo, hi) in reversed(volumes):
        if not any(np.all(a <= hi + .3) and np.all(b >= lo - .3) for a, b in shown):
            continue
        if room in authored:
            result.append((room, np.array(authored[room].matrix_world.translation)))
            continue
        height = hi[2] - lo[2]
        middle = (lo + hi) / 2
        middle[2] = lo[2] + min(EYE, .6 * height)
        points = [p for p in _grid(lo + .1 * (hi - lo), hi - .1 * (hi - lo), 9, (middle[2], lo[2] + .75 * height))
                  if room_at(p) == room]
        point = scenery.nearest_free(middle, points, (1, .5, .2))
        if point is None:
            raise ValueError(f"No free place for the reflections of {room.name}. "
                             "Add an empty named probe_ and anything in the room")
        result.append((room, point))
    if not all(any(within(bounds, a, .02) and within(bounds, b, .02) for _, bounds in volumes) for a, b in shown):
        if None in authored:
            result.append((None, np.array(authored[None].matrix_world.translation)))
        else:
            start = next((o for o in context.scene.objects if o.obm.role == "START" and o.visible_get()), None)
            lo, hi = scenery.lo.min(axis=0), scenery.hi.max(axis=0)
            first = np.array(start.matrix_world.translation) if start else np.array((*(lo + hi)[:2] / 2, 0))
            first[2] += EYE
            points = [p for p in [first, *_grid(lo - 4, hi + 4, 13, (first[2],))]
                      if not any(within(bounds, p, .5) for _, bounds in volumes)]
            result.append((None, scenery.nearest_free(first, points, (2, 1, .3))))
    return result


def sky(context, up):
    """The game's sky by the sine of the elevation, in linear light (world/sky.cpp)."""
    from .builder_custom import sky_colours
    zenith, horizon, ground = (np.asarray(c, dtype=np.float32) for c in sky_colours(context.scene.obm))
    up = up[..., None]
    share = np.where(up < 0, np.minimum(1, -4 * up), np.maximum(up, 0) ** .6)
    return np.square(horizon * (1 - share) + np.where(up < 0, ground, zenith) * share)


def read(path):
    """A render with alpha and the glow of its surfaces, both with the lowest row first."""
    if not oiio:
        image = bpy.data.images.load(path)
        try:
            return lightmaps.pixels(image).reshape(image.size[1], image.size[0], 4), 0
        finally:
            bpy.data.images.remove(image)
    found = {}
    for part in range(oiio.ImageBuf(path).nsubimages):
        buffer = oiio.ImageBuf(path, part, 0)
        pixels = buffer.get_pixels(oiio.FLOAT)
        for i, name in enumerate(buffer.spec().channelnames):
            layer, _, channel = name.rpartition(".")
            # Blender 5 calls the pass Emission, older versions Emit.
            found[layer.rpartition(".")[2][:4], channel] = pixels[::-1, :, i]
    combined, glow = (np.stack([found[layer, c] for c in channels], axis=-1)
                      for layer, channels in (("Comb", "RGBA"), ("Emis" if ("Emis", "R") in found else "Emit", "RGB")))
    if not np.isfinite(combined).all():
        raise ValueError("Cycles returned non-finite pixels")
    return combined, glow


class Renderer:
    """A private scene with the level's scenery and static lights, seen by a panoramic camera."""

    def __init__(self, context, geometry):
        source, settings = context.scene, context.scene.obm
        self.context = context
        self.size = int(settings.reflection_size)
        with ExitStack() as stack:
            self.folder = Path(stack.enter_context(tempfile.TemporaryDirectory()))
            data = bpy.data.cameras.new("OBM Reflection Camera")
            stack.callback(lightmaps._remove, bpy.data.cameras, data)
            data.type = "PANO"
            (data if hasattr(data, "panorama_type") else data.cycles).panorama_type = "EQUIRECTANGULAR"
            data.clip_start = .01
            data.clip_end = 100000
            self.camera = bpy.data.objects.new("OBM Reflection View", data)
            stack.callback(lightmaps._remove, bpy.data.objects, self.camera)
            self.camera.rotation_euler = (math.pi / 2, 0, 0)  # north in the middle
            self.scene = scene = bpy.data.scenes.new("OBM Reflections")
            stack.callback(lightmaps._remove, bpy.data.scenes, scene)
            scene.world = source.world
            scene.camera = self.camera
            scene.collection.objects.link(self.camera)
            lamps = [obj for obj in source.objects
                     if obj.type == "LIGHT" and obj.obm.role in {"NONE", "LIGHT"} and not obj.obm.light_dynamic
                     and not obj.hide_render and obj.visible_get()]
            for obj in geometry + lamps:
                scene.collection.objects.link(obj)
                # Blender hides lamps from cameras. Whatever glossy surfaces
                # should not see stays out of the reflections.
                stack.callback(setattr, obj, "visible_camera", obj.visible_camera)
                obj.visible_camera = obj.visible_glossy
            for obj in lamps:
                if obj.data.type in {"POINT", "SPOT"} and obj.data.shadow_soft_size < .03:
                    stack.callback(setattr, obj.data, "shadow_soft_size", obj.data.shadow_soft_size)
                    obj.data.shadow_soft_size = .03
            render, cycles = scene.render, scene.cycles
            render.engine = "CYCLES"
            render.threads_mode, render.threads = source.render.threads_mode, source.render.threads
            render.resolution_x, render.resolution_y = 2 * self.size, self.size
            render.resolution_percentage = 100
            render.use_persistent_data = True
            render.use_compositing = render.use_sequencer = False
            # The game's sky goes behind the scenery, whatever lights it.
            render.film_transparent = cycles.film_transparent_glass = True
            if oiio:
                if hasattr(render.image_settings, "media_type"):
                    render.image_settings.media_type = "MULTI_LAYER_IMAGE"
                scene.view_layers[0].use_pass_emit = True
            render.image_settings.file_format = "OPEN_EXR_MULTILAYER" if oiio else "OPEN_EXR"
            render.image_settings.color_mode = "RGBA"
            render.image_settings.color_depth = "32"
            cycles.device = source.cycles.device
            cycles.samples = settings.bake_samples
            cycles.use_adaptive_sampling = False
            cycles.use_denoising = True
            cycles.denoiser = "OPENIMAGEDENOISE"
            cycles.diffuse_bounces = settings.bake_bounces if settings.bake_indirect else 0
            cycles.max_bounces = max(cycles.max_bounces, settings.bake_bounces)
            self.gain = settings.light_scale / 25
            self.fill = np.square(np.asarray(settings.default_ambient, dtype=np.float32))
            self.stack = stack.pop_all()

    def panorama(self, point):
        """Linear light in the game's units, with the lowest row first."""
        self.camera.location = point
        self.scene.view_layers[0].update()
        self.scene.render.filepath = str(self.folder / "panorama.exr")
        if "FINISHED" not in bpy.ops.render.render(scene=self.scene.name, write_still=True):
            raise ValueError("Rendering of the reflections was cancelled")
        pixels, glow = read(self.scene.render.filepath)
        solid = np.clip(pixels[..., 3:], 0, 1)
        up = np.sin((np.arange(self.size, dtype=np.float32) + .5) / self.size * math.pi - math.pi / 2)
        background = sky(self.context, np.repeat(up[:, None], 2 * self.size, axis=1))
        # Light Scale leaves glowing surfaces alone. Shadow Fill lights
        # every surface, so take them as a medium grey.
        light = np.maximum(pixels[..., :3] - glow, 0) * self.gain + glow
        return light + (self.fill * .3) * solid + background * (1 - solid)

    def close(self):
        self.stack.close()


def _sign(v):
    return np.where(v < 0, np.float32(-1), np.float32(1))


def _fold(x, z, y):
    """Turns the lower half of the octahedron out, or back."""
    return np.where(y < 0, (1 - np.abs(z)) * _sign(x), x), np.where(y < 0, (1 - np.abs(x)) * _sign(z), z)


def directions(size):
    """What each pixel of a level looks at, in glTF axes with the first row at the top."""
    side = (2 * (np.arange(size, dtype=np.float32) + .5) / size - 1) / EDGE
    x, z = np.meshgrid(side, side)
    # Past an edge, the map goes on from the mirrored place on the same edge.
    over = np.abs(x) > 1
    x, z = np.where(over, 2 * _sign(x) - x, x), np.where(over, -z, z)
    over = np.abs(z) > 1
    x, z = np.where(over, -x, x), np.where(over, 2 * _sign(z) - z, z)
    y = 1 - np.abs(x) - np.abs(z)
    x, z = _fold(x, z, y)
    d = np.stack((x, y, z), axis=-1)
    return d / np.linalg.norm(d, axis=-1, keepdims=True)


def _bilinear(picture, x, y, right):
    left, top = np.floor(x).astype(np.int32), np.clip(np.floor(y).astype(np.int32), 0, picture.shape[0] - 2)
    s, t = (x - left)[..., None], (y - top)[..., None]
    a, b = right(left), right(left + 1)
    return ((picture[top, a] * (1 - s) + picture[top, b] * s) * (1 - t)
            + (picture[top + 1, a] * (1 - s) + picture[top + 1, b] * s) * t)


def look(panorama, d):
    """The light from glTF directions in a panorama."""
    height, width = panorama.shape[:2]
    x = (.5 + np.arctan2(d[..., 0], -d[..., 2]) / (2 * math.pi)) * width - .5
    y = np.clip((.5 + np.arcsin(np.clip(d[..., 1], -1, 1)) / math.pi) * height - .5, 0, height - 1)
    return _bilinear(panorama, x, y, lambda i: i % width)


def sample(level, d):
    """The light from glTF directions in a level."""
    size = level.shape[0]
    d = d / np.abs(d).sum(axis=-1, keepdims=True)
    x, z = _fold(d[..., 0], d[..., 2], d[..., 1])
    x, z = (np.clip((.5 + EDGE / 2 * side) * size - .5, 0, size - 1) for side in (x, z))
    return _bilinear(level, x, z, lambda i: np.minimum(i, size - 1))


def _density(share, a2):
    """GGX around a direction, for the cosine to it."""
    return a2 / (math.pi * ((1 + share) / 2 * (a2 - 1) + 1) ** 2) / 4


def blurred(sources, lamps, size, rough, count):
    """One level: what a surface of this roughness reflects when seen from the front."""
    normal = directions(size)
    helper = np.where(np.abs(normal[..., 1:2]) < .9, np.float32((0, 1, 0)), np.float32((1, 0, 0)))
    tangent = np.cross(helper, normal)
    tangent /= np.linalg.norm(tangent, axis=-1, keepdims=True)
    other = np.cross(normal, tangent)
    a2 = rough ** 4
    pixel = 4 * math.pi / sources[0].shape[0] ** 2
    total, weight = np.zeros_like(normal), 0
    for i in range(count):
        u = (i + .5) / count
        turn = 2 * math.pi * i * .61803398875
        share = 2 * (1 - u) / (1 + (a2 - 1) * u) - 1
        if share <= 0:
            continue
        # Rarer samples stand for a wider area. Read them from a smaller
        # picture, where they overlap.
        level = .5 * math.log2(max(1, 1 / (count * _density(share, a2) * pixel))) + 1
        source = sources[min(len(sources) - 1, round(level))]
        off = math.sqrt(1 - share * share)
        total += share * sample(source, normal * share + (tangent * math.cos(turn) + other * math.sin(turn)) * off)
        weight += share
    # Samples would show small lamps as dots, so add those up one by one.
    at, light = lamps
    for row in range(size):
        share = np.maximum(normal[row] @ at.T, 0)
        total[row] += (_density(share, a2) * share) @ light * count
    return total / weight


def levels(panorama, size):
    """Every level of a probe in one picture: the first on the left, the others below each other beside it."""
    def halved(p):
        return (p[::2, ::2] + p[1::2, ::2] + p[::2, 1::2] + p[1::2, 1::2]) / 4

    # Unlike the panorama, an octahedron has no poles where pixels get narrow.
    picture = halved(look(panorama, directions(2 * size)))
    peak = picture.max(axis=-1)
    limit = max(8, np.partition(peak, -LAMP_PIXELS, axis=None)[-LAMP_PIXELS])
    dim = picture * np.minimum(1, limit / np.maximum(peak, limit))[..., None]
    inner = np.abs(2 * (np.arange(size) + .5) / size - 1) < EDGE
    bright = (peak > limit) & inner & inner[:, None]
    at = directions(size)[bright]
    angle = (2 / (size * EDGE)) ** 2 * np.abs(at).sum(axis=-1, keepdims=True) ** 3
    lamps = at, ((picture - dim)[bright] * angle).astype(np.float32)
    sources = [dim]
    while sources[-1].shape[0] > SMALLEST:
        sources.append(halved(sources[-1]))

    count = int(math.log2(size // SMALLEST)) + 1
    sheet = np.zeros((size, size * 3 // 2, 3), dtype=np.float32)
    sheet[:, :size] = blurred(sources, lamps, size, SMOOTH, 64)
    row = 0
    for i in range(1, count):
        n = size >> i
        sheet[row:row + n, size:size + n] = blurred(sources, lamps, n, SMOOTH + (ROUGH - SMOOTH) * i / (count - 1),
                                                    min(512, 64 << i))
        row += n
    return sheet


def encode(light):
    """The lightmap's encoding, 4 * c * c. A lower alpha raises the 4 to as much as 64 for lamps."""
    peak = np.clip(light.max(axis=-1), 4, BRIGHTEST)
    alpha = np.floor(255 * (BRIGHTEST - peak) / (BRIGHTEST - 4)) / 255
    reach = BRIGHTEST - (BRIGHTEST - 4) * alpha
    return np.dstack((np.sqrt(np.clip(light / reach[..., None], 0, 1)), alpha)).astype(np.float32)


def pack(name, picture):
    height, width = picture.shape[:2]
    image = bpy.data.images.new(name, width, height, alpha=True)
    try:
        image.colorspace_settings.name = "Non-Color"
        image.alpha_mode = "CHANNEL_PACKED"
        image.pixels.foreach_set(encode(picture)[::-1].ravel())
        image.update()
        image.pack()
        if not image.packed_file:
            raise ValueError("Could not pack the reflections")
    except Exception:
        bpy.data.images.remove(image)
        raise
    return image


class Bake:
    """Renders a probe for each call of step, and keeps the old ones until all are done."""

    def __init__(self, context, objects, geometry, session):
        self.context = context
        self.geometry = [obj for obj in geometry if not obj.hide_render]
        self.settings = context.scene.obm
        self.session = session
        self.probes = plan(context, objects, self.geometry)
        self.images = []
        self.kept = 0
        self.renderer = None

    def picture(self, room, point):
        """The levels of a probe, from an earlier bake if it would look the same."""
        settings = self.settings
        size = int(settings.reflection_size)
        bounds = box(room) if room else None
        key = rebake.digest(np.round(point, 3) + 0., size, settings.light_scale, tuple(settings.default_ambient),
                            np.round(sky(self.context, np.float32((-1, 0, 1))), 5) + 0., bool(oiio))
        stored, change = self.session.load("probe", key)
        if stored and not change.around(point, bounds):
            self.kept += 1
            return stored["picture"].astype(np.float32)
        if not self.renderer:
            self.renderer = Renderer(self.context, self.geometry)
        picture = levels(self.renderer.panorama(point), size)
        self.session.save("probe", key, picture=np.minimum(picture, 65000).astype(np.float16))
        return picture

    def step(self):
        """Returns whether anything is left to do."""
        if len(self.images) < len(self.probes):
            room, point = self.probes[len(self.images)]
            self.images.append(pack(f"OBM Reflections · {room.name if room else 'outside'}", self.picture(room, point)))
            return True
        for (room, point), image in zip(self.probes, self.images):
            owner = room.obm if room else self.settings
            clear(owner)
            owner.reflection = image
            owner.reflection_centre = point
        self.images = []
        return False

    def close(self):
        for image in self.images:
            bpy.data.images.remove(image)
        self.images = []
        if self.renderer:
            self.renderer.close()
            self.renderer = None


def clear(owner):
    """Drops the probe of a room's settings, or of the scene's for the outside."""
    image = owner.reflection
    owner.reflection = None
    if image and image.users <= image.use_fake_user:
        bpy.data.images.remove(image)


def embed(context, writer):
    """Adds the probes to a GLB. extras.obm_probes says where each one is, in metres and glTF axes."""
    probes = []

    def axes(point):
        return [round(float(v), 4) for v in (point[0], point[2], -point[1])]

    for owner, room in [(room.obm, room) for room in rooms(context)] + [(context.scene.obm, None)]:
        image = owner.reflection
        if not image:
            continue
        name = room.name if room else "the outside"
        if not image.packed_file or not image.packed_file.data.startswith(b"\x89PNG\r\n\x1a\n"):
            raise ValueError(f"The reflections of {name} need a packed PNG. Bake them again before export")
        probe = dict(index=writer.add_texture(image.name, *image.size, None, png=image.packed_file.data),
                     centre=axes(owner.reflection_centre))
        if room:
            bounds = box(room)
            if not within(bounds, np.array(owner.reflection_centre)):
                raise ValueError(f"{name} has moved since its reflections were baked. Bake them again before export")
            corners = [axes(corner) for corner in bounds]
            probe["box"] = [[f(a, b) for a, b in zip(*corners)] for f in (min, max)]
        probes.append(probe)
    if probes:
        writer.doc.setdefault("extras", {})["obm_probes"] = probes
