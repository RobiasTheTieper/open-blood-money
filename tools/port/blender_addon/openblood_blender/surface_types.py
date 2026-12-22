"""What materials are made of: footsteps, bullet holes, debris and impact sounds."""
import re

# The names of the game's material database, as the world loader takes them.
TYPES = ("default", "fabric", "stone", "snow", "wood", "water", "car", "concrete", "asphalt", "soil", "glass", "grass",
         "metal", "plastic", "plaster", "cardboard", "gravel", "ceramic")
ITEMS = [("AUTO", "By Name", "Work it out from the material's name")] + [
    (name, name.capitalize(), "") for name in TYPES]

_WORDS = {
    "fabric": "fabric carpet rug cloth curtain velvet felt canvas linen cotton wool upholstery cushion mattress leather",
    "stone": "stone marble granite brick slate cobble cobblestone limestone sandstone flagstone rock",
    "snow": "snow ice",
    "wood": "wood wooden timber plank board floorboard parquet oak pine walnut mahogany plywood chipboard",
    "water": "water pool",
    "car": "car",
    "concrete": "concrete cement paving pavement kerb",
    "asphalt": "asphalt tarmac road bitumen",
    "soil": "soil dirt mud earth sand",
    "glass": "glass window windowpane mirror",
    "grass": "grass lawn hedge leaves foliage",
    "metal": "metal steel iron brass copper bronze chrome aluminium aluminum gold silver tin grate",
    "plastic": "plastic rubber vinyl linoleum lino acrylic",
    "plaster": "plaster stucco wallpaper drywall plasterboard",
    "cardboard": "cardboard paper book",
    "gravel": "gravel shingle",
    "ceramic": "ceramic tile porcelain",
}
# These only count when no word above does: a metal door is metal.
_WEAK = {"wood": "door desk table shelf bookcase cabinet", "plaster": "wall ceiling"}
_STRONG = {word: name for name, words in _WORDS.items() for word in words.split()}
_FALLBACK = {word: name for name, words in _WEAK.items() for word in words.split()}


def see_through(mat):
    if not mat or not mat.use_nodes:
        return False
    if getattr(mat, "surface_render_method", "") == "BLENDED" or getattr(mat, "blend_method", "") == "BLEND":
        return True
    bsdf = next((n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED"), None)
    return bool(bsdf) and (bsdf.inputs["Alpha"].is_linked or bsdf.inputs["Alpha"].default_value < 1)


def guess(name):
    words = [w.lower() for w in re.findall(r"[A-Z]+(?![a-z])|[A-Z]?[a-z]+", name)]
    words += [w[:-1] for w in words if w.endswith("s")]
    for table in (_STRONG, _FALLBACK):
        for word in words:
            if word in table:
                return table[word]
    return ""


def resolve(mat):
    """The surface type to export, or "" to leave it to the loader or the installed texture."""
    if mat.obm.surface != "AUTO":
        return mat.obm.surface
    if mat.get("obm_texture_source"):
        return ""
    return guess(mat.name) or ("glass" if see_through(mat) else "")


def draw(layout, obj):
    mat = obj.active_material
    if not mat:
        return
    layout.prop(mat.obm, "surface", text="Surface")
    if mat.obm.surface == "AUTO":
        found = resolve(mat)
        layout.label(text=f"{mat.name}: " + (found or ("the game's own" if mat.get("obm_texture_source") else "default")))
