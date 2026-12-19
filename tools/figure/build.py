"""Builds models/hiker.blend: the walking figure, modelled and rigged.

The original hiker's measurements and palette with a tailored trail
shirt, cargo shorts, boots and canvas pack. Keep the rig consistent with
the game so every vehicle can use the same poses.

Run headless (or `make figure-model`):

    Blender -b --factory-startup --python tools/figure/build.py

Each part is its own object: a coarse cage -- mostly lofts, rings of
control points swept along a path -- shaded smooth, weighted to the rig,
and deformed by an Armature modifier. Shape keys curl the fingers and
change the brow and smile. Every part stays editable in Blender.
tools/figure/export.py evaluates the modifiers when it exports.

Parts are authored in the game's frame (x right, y up, z forward, metres,
feet on y = 0) and converted to Blender's (z up, facing -y) on the way in.
The armature's joints sit where shared/avatar.cc puts them at rest, with the
lengths of avatar_size, so the game's pose solver drives the rig directly.
Each bone's local Z (its roll) points along the reference the game uses to
orient that bone: forward for the trunk, head, and feet, the body's right
for the limbs.

Skin weights default to inverse powers of the distance from each cage
vertex to the bones a part may follow. Hand-shaped transitions at joints
keep the knee and neck contours as they bend. Rebuilding from this
script discards hand edits to the .blend.
"""

import math
import os
import sys

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, os.path.dirname(__file__))
import hiker_uv  # noqa: E402
from shapes import Cage, blender, loft, blob, slab, material  # noqa: E402
from shapes import segment_distance  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "hiker.blend")

V = Vector


# Joints of the rest pose, in the game's frame. Left is side -1 (game -x).
THIGH, SHIN = 0.45, 0.43
UPPER_ARM, FOREARM = 0.29, 0.27

PELVIS = V((0, 0.96, 0))
WAIST = PELVIS + V((0, 0.10, 0))
CHEST = WAIST + V((0, 0.27, 0))
NECK = WAIST + V((0, 0.47, 0))
HEAD_UP = 0.15

FORWARD = V((0, 0, 1))
RIGHT = V((1, 0, 0))
UP = V((0, 1, 0))


def side_joints(s):
    hip = PELVIS + V((0.10 * s, 0, 0))
    knee = hip + V((0.005 * s, -1.0, 0)).normalized() * THIGH
    ankle = knee + (V((0.11 * s, 0.08, 0)) - knee).normalized() * SHIN
    shoulder = NECK + V((0.22 * s, -0.07, 0))
    spread = 0.12
    arm = V((math.sin(spread) * s, -math.cos(spread), 0))
    elbow = shoulder + arm * UPPER_ARM
    fold = 0.22
    forearm = arm * math.cos(fold) + FORWARD * math.sin(fold)
    wrist = elbow + forearm * FOREARM
    return dict(hip=hip, knee=knee, ankle=ankle, shoulder=shoulder,
                elbow=elbow, wrist=wrist)


SIDES = {-1: side_joints(-1), 1: side_joints(1)}
TAGS = ((-1, "L"), (1, "R"))

# Bone name, parent, head, tail, roll reference -- all in the game frame.
# Blender's .L is the character's own left, which is game side -1 here.
BONES = [
    ("pelvis", None, PELVIS, WAIST, FORWARD),
    ("spine", "pelvis", WAIST, CHEST, FORWARD),
    ("chest", "spine", CHEST, NECK, FORWARD),
    ("head", "chest", NECK, NECK + UP * HEAD_UP, FORWARD),
]
for s, tag in TAGS:
    j = SIDES[s]
    BONES += [
        (f"thigh.{tag}", "pelvis", j["hip"], j["knee"], RIGHT),
        (f"shin.{tag}", f"thigh.{tag}", j["knee"], j["ankle"], RIGHT),
        (f"foot.{tag}", f"shin.{tag}", j["ankle"],
         j["ankle"] + FORWARD * 0.15, UP),
        (f"upper_arm.{tag}", "chest", j["shoulder"], j["elbow"], RIGHT),
        (f"forearm.{tag}", f"upper_arm.{tag}", j["elbow"], j["wrist"], RIGHT),
        (f"hand.{tag}", f"forearm.{tag}", j["wrist"],
         j["wrist"] + (j["wrist"] - j["elbow"]).normalized() * 0.09, RIGHT),
    ]
SEGMENTS = {name: (head, tail) for name, _, head, tail, _ in BONES}

# Palette, display-referred like the game's DisplayColor. Materials store
# the linear equivalent. Keep the colour slots used by the wardrobe in
# shared/figure.cc and shared/customization.cc.
PALETTE = {
    "jacket": (0.50, 0.62, 0.78),
    "jacket_dark": (0.40, 0.51, 0.67),
    "button": (0.90, 0.90, 0.86),
    "denim": (.19, .25, .36),
    "denim_dark": (.14, .18, .27),
    "ivory": (.95, .88, .77),
    "lip": (.255, .115, .085),
    "skin_shadow": (.68, .39, .28),
    "freckle": (.73, .48, .32),
    "hair_dark": (.34, .21, .14),
    "hair_light": (.73, .55, .34),
    "stubble": (.55, .40, .26),
    "beard_highlight": (.67, .51, .33),
    "leather": (.39, .265, .17),
    "wool": (.88, .8, .66),
    "lace": (.99, .46, .10),
    "kerchief": (.87, .28, .12),
    "kerchief_dark": (.63, .18, .09),
    "welt": (.69, .48, .29),
    "sole": (.18, .14, .13),
    "carbon": (.075, .104, .16),
    "graphite": (.195, .235, .31),
    "steel": (.65, .73, .81),
    "ice_blue": (.24, .81, .94),
    "nylon": (.96, .96, .93),
    "merino": (.155, .21, .29),
    "cap": (0.17, 0.21, 0.32),
    "cap_dark": (0.12, 0.15, 0.24),
    "skin": (0.88, 0.68, 0.55),
    "nose": (0.88, 0.62, 0.52),
    "hair": (0.62, 0.47, 0.31),
    "ink": (.115, .142, .20),
    "eye": (.078, .050, .047),
    "iris": (.47, .35, .165),
    "lens": (.13, .22, .28),
    "glint": (1.0, 1.0, 1.0),
    "pack": (0.40, 0.42, 0.25),
    "pack_dark": (0.30, 0.32, 0.19),
    "strap": (0.22, 0.17, 0.12),
    "buckle": (.89, .66, .35),
    "bedroll_dark": (.48, .2, .08),
    "bedroll": (0.72, 0.34, 0.15),
}


def surface(name):
    """Tile only the broad surfaces. The existing enamel pins, hardware,
    lenses and eyes retain their smooth, untextured finish."""
    if name in ("skin", "nose", "skin_shadow"):
        return "skin"
    if name.startswith(("hair", "stubble", "beard")):
        return "hair"
    if name in ("jacket", "jacket_dark", "kerchief", "kerchief_dark",
                "wool", "merino"):
        return "linen"
    if name in ("cap", "cap_dark", "denim", "denim_dark"):
        return "twill"
    if name in ("leather", "welt", "strap"):
        return "leather"
    if name in ("pack", "pack_dark", "bedroll", "bedroll_dark"):
        return "canvas"
    if name == "steel":
        return "metal"
    return "plain"


def finish(name, colour):
    if name == "steel":
        return material(name, colour, metallic=.86, roughness=.23)
    if name in ("carbon", "graphite", "ice_blue", "nylon"):
        return material(name, colour, roughness=.43, coat=.31)
    if name == "buckle":
        return material(name, colour, metallic=.76, roughness=.32)
    if name == "lens":
        return material(name, colour, metallic=.52, roughness=.16, coat=.9)
    if name in ("eye", "iris", "glint"):
        return material(name, colour, roughness=.23, coat=.3)
    if name.startswith(("hair", "stubble", "beard")):
        return material(name, colour, roughness=.67, sheen=.09)
    if name in ("leather", "welt", "strap"):
        return material(name, colour, roughness=.52)
    if name.startswith(("skin", "nose", "lip", "freckle")):
        return material(name, colour, roughness=.68)
    return material(name, colour, roughness=.88, sheen=.16)


class Builder:
    def __init__(self, rig, collection):
        self.rig = rig
        self.collection = collection
        self.group = "clothes"
        self.materials = {name: finish(name, colour)
                          for name, colour in PALETTE.items()}
        for name, mat in self.materials.items():
            mat["moppe_surface"] = surface(name)

    def part(self, name, cage, colour, bones, levels=1, bevel=0.0,
             sharpness=6.0, blend=None):
        """Makes `cage` an object of one colour, weighted to `bones`."""
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata([tuple(blender(v)) for v in cage.verts], [],
                         cage.faces)
        mesh.update()
        mesh.materials.append(self.materials[colour])
        for p in mesh.polygons:
            p.use_smooth = True
        obj = bpy.data.objects.new(name, mesh)
        self.collection.objects.link(obj)
        if surface(colour) in ("skin", "linen", "leather", "canvas", "twill"):
            if hasattr(cage, "chart"):
                cage.chart(obj)
            elif len(cage.verts) == 8 and len(cage.faces) == 6:
                hiker_uv.facets(obj)
        obj.parent = self.rig
        obj["hiker_group"] = self.group
        if bevel > 0:
            mod = obj.modifiers.new("bevel", "BEVEL")
            mod.width = bevel
            mod.segments = 1
            mod.limit_method = "NONE"
        if levels > 0:
            mod = obj.modifiers.new("smooth", "SUBSURF")
            mod.levels = levels
            mod.render_levels = levels
        mod = obj.modifiers.new("rig", "ARMATURE")
        mod.object = self.rig

        groups = {b: obj.vertex_groups.new(name=b) for b in bones}
        for i, v in enumerate(cage.verts):
            if len(bones) == 1:
                groups[bones[0]].add([i], 1.0, "REPLACE")
                continue
            if blend is not None:
                t = blend(v)
                w = {bones[0]: 1-t, bones[1]: t}
            else:
                d = {b: max(segment_distance(v, *SEGMENTS[b]), 1e-4)
                     for b in bones}
                near = min(d.values())
                w = {b: (near / d[b]) ** sharpness for b in bones}
            # Keep the whole gradient, even on a narrow seam. Dropping
            # two percent of the pelvis weight on one side of a stitch
            # can triple its length when the wearer leans over the bars.
            total = sum(w.values())
            for b, x in w.items():
                if x > 0:
                    groups[b].add([i], x / total, "REPLACE")
        return obj


def shape(obj, name, verts, preview=0):
    """One editable shape key for the runtime pose, matching the base cage."""
    obj.shape_key_add(name="Basis")
    key = obj.shape_key_add(name=name)
    for target, v in zip(key.data, verts, strict=True):
        target.co = blender(v)
    key.value = preview


def profile(rows, sides=12, power=1.0, turn=0):
    """Horizontal sections (y, x, z, half width, half depth).

    Keep each ring level even at a sudden offset, e.g. under a chin or
    above the shelf of a calf. Power below one squares off the section.
    """
    cage = Cage()

    def curve(t):
        return math.copysign(abs(t) ** power, t)

    for y, x, z, w, d in rows:
        base = len(cage.verts)
        for i in range(sides):
            a = turn + math.tau * i / sides
            cage.verts.append(V((x + w * curve(math.cos(a)), y,
                                 z - d * curve(math.sin(a)))))
            if base:
                j, k = base + i, base + (i + 1) % sides
                cage.faces.append([j - sides, k - sides, k, j])
    cage.faces.append(list(reversed(range(sides))))
    cage.faces.append(list(range(base, base + sides)))
    return cage


def crease(cage, region):
    """Split normals across chosen folds, keeping smooth shading within."""
    source = cage.verts
    cage.verts = []
    cage.pattern = []
    remap = {}
    for i, face in enumerate(cage.faces):
        panel = region(i)
        for j, k in enumerate(face):
            key = (k, panel)
            if key not in remap:
                remap[key] = len(cage.verts)
                cage.verts.append(source[k].copy())
                cage.pattern.append(k)
            face[j] = remap[key]
    return cage


def patch(centre, right, up, outline, depth=0.002):
    """Relief on a plane. Outline is counterclockwise in its own frame."""
    normal = right.cross(up).normalized()
    cage = Cage()
    n = len(outline)
    for h in (-depth, depth):
        cage.verts.extend(centre + x * right + y * up + normal * h
                          for x, y in outline)
    cage.faces = [list(reversed(range(n))), list(range(n, 2 * n))]
    for j in range(n):
        k = (j + 1) % n
        cage.faces.append([j, k, k + n, j + n])
    return cage


def head_model(build):
    # All the landmarks of the face are in mm relative to the ears
    # in depth and the centre of the eyes in height.
    origin = V((0, 1.693, .008))
    eye_relief = .0033
    build.rig["eye"] = (0.026, origin.y, origin.z + .088 + eye_relief)

    def point(x, y, z):
        return origin + V((x, y, z)) * 0.001

    def section(rows, sides=16, power=0.85):
        return profile([(origin.y + y / 1000, 0, origin.z + z / 1000,
                         w / 1000, d / 1000) for y, z, w, d in rows],
                       sides, power)

    def drop_jaw(p):
        # The jaw rotates down and back. The hinge under the ear and
        # the corners of the mouth stay put. Carry the beard with the
        # chin so all facial hair options still fit around an open lip.
        x, y, z = (p - origin) * 1000
        reach = min(1, max(0, (z-10)/118))
        chin = min(1, max(0, (-y-67)/22))
        amount = max(chin, max(0, 1-(x/26)**4)**.72) * reach
        return p - V((0, .0115, .003)) * amount

    def lift_lip(p):
        return p + UP * .0012 * max(0, 1-(p.x/.028)**2)

    def put(name, cage, colour, group="face", sweep=0):
        if group in ("quiff", "crop", "bun", "long_hair"):
            for p in cage.verts:
                t = max(0, min(1, (p.z+.11)/.10))
                p.x *= 1-.15*t
                p.z -= .006*t
        if name.startswith(("ear.", "ear_fold.", "fold.", "crus.",
                            "tragus.", "canal.")):
            for p in cage.verts:
                p.y -= .0016
                p.z += .0021 - .072*abs(p.y-origin.y)
        if name.startswith(("sclera.", "iris.", "pupil.", "glint.", "limbus.")):
            for p in cage.verts:
                p.z += eye_relief
        obj = build.part(name, cage, colour, ["head"], levels=0)
        if sweep and surface(colour) in ("hair", "twill"):
            hiker_uv.sweep(obj, sweep)
        if name.startswith(("iris.", "pupil.", "glint.", "limbus.")):
            group = "pupils"
        if name.startswith("sclera."):
            group = "eyes"
        if name.startswith(("brow.", "brow_grain.")):
            # Gather the inner brows slightly when concentrating.
            group = "expression"
            focused = []
            for v in cage.verts:
                x, y, z = (v - origin) * 1000
                furrow = .078*abs(x) - 3.8
                before, after = [cheek.ray_cast(point(x, h, 165), -FORWARD)[0]
                                 for h in (y, y+furrow)]
                focused.append(v + (after-before))
            shape(obj, "Focus", focused)
        if group in ("beard", "goatee"):
            shape(obj, "Bite", [drop_jaw(v) for v in cage.verts])
        if group == "moustache":
            shape(obj, "Bite", [lift_lip(v) for v in cage.verts])
        obj["hiker_group"] = group
        obj.hide_render = group in ("quiff", "crop", "bun", "frames", "lenses",
                                    "goatee", "long_hair", "tresses")
        obj.hide_set(obj.hide_render)
        return obj

    def oval(name, at, size, colour, sides=8):
        put(name, blob(point(*at), V(size) * .001, sides, 5), colour)

    def tuft(name, rows, colour, ref=UP, group="face", sides=6):
        sections = [(point(*p), w / 1000, d / 1000) for p, w, d in rows]
        return put(name, loft(sections, ref, sides=sides),
                   colour, group, sweep=sides)

    # Separate the throat, hyoid and jaw. Two oblique muscles run
    # from behind the ears to the notch at the sternum. Spread the
    # head turn over their length and end the lower rings under cloth.
    neck_rows = [
        (1.391, .068, .040, .058), (1.424, .029, .077, .096),
        (1.448, .020, .080, .090), (1.466, .014, .080, .087),
        (1.484, .011, .080, .083), (1.499, .006, .078, .079),
        (1.511, .003, .075, .076), (1.523, .001, .068, .069),
        (1.536, .001, .062, .064), (1.544, .002, .059, .062),
        (1.552, .003, .056, .061), (1.559, .004, .055, .061),
        (1.568, .005, .054, .061), (1.576, .007, .054, .061),
        (1.585, .009, .055, .062), (1.594, .010, .055, .065),
        (1.606, .012, .057, .069), (1.621, .014, .059, .076),
        (1.636, .016, .060, .078), (1.647, .016, .061, .080),
        (1.656, .017, .063, .075), (1.671, .018, .056, .067),
    ]
    n = 36
    neck = profile([(y, 0, z, w, d) for y, z, w, d in neck_rows], n)
    for i, v in enumerate(neck.verts):
        y, z, _, _ = neck_rows[i//n]
        t = min(1, max(0, (y-1.439)/.195))
        angle = math.atan2(v.x, v.z-z)
        distance = abs(angle) - (.16 + 1.54*t)
        rise = .0085 * math.sin(math.pi*t) * math.exp(-(distance/.31)**2)
        rise -= .0026 * math.exp(-((distance-.42)/.31)**2)
        v.x += math.sin(angle) * rise
        v.z += math.cos(angle) * rise
        if v.z > z:
            v.z += .009 * math.exp(-((y-1.555)/.018)**2 - (v.x/.022)**2)
            v.z -= .006 * math.exp(-((y-1.472)/.028)**2 - (v.x/.023)**2)
            clavicle = y-1.453 - .7*abs(v.x)
            v.z += .004 * math.exp(-(clavicle/.014)**2)
        else:
            v.z -= .006 * math.exp(-((y-1.592)/.021)**2)
    hiker_uv.fabric(neck, n, seam=n//4)
    build.part("neck", neck, "skin", ["chest", "head"], levels=0,
               blend=lambda p: min(1, max(0, (p.y-1.49)/.126)))

    # Separate the front plane of the face from the back of the skull.
    # Each ring records height, depth at the centre, half width, and
    # the depth of the temple and occiput. Add relief at the bridge,
    # its breadth, and the volume of the nasal wing on the front half.
    rows = [
        (-112, 121, 12, 107, 96), (-110, 125, 22, 98, 79),
        (-106, 129, 34, 79, 45), (-101, 130, 42, 59, 22),
        (-96, 130, 47, 42, 3), (-89, 128, 52, 33, -10),
        (-83, 127, 55, 27, -20), (-78, 126, 57, 22, -29),
        (-73, 128, 59, 17, -34), (-70, 130, 60, 16, -39),
        (-67, 130, 61, 14, -43), (-65, 130, 62, 13, -47),
        (-63, 130, 63, 12, -48), (-61, 130, 63, 11, -50),
        (-57, 130, 64, 10, -53), (-53, 130, 65, 9, -55),
        (-49, 129, 66, 8, -58), (-47, 128, 66, 7, -59, 5, 6, 2),
        (-46, 127, 66, 6, -60, 12, 8, 4),
        (-45, 126, 67, 6, -60, 16, 9, 6),
        (-43, 125, 67, 6, -61, 22, 10, 10),
        (-41, 124, 67, 5, -63, 25, 12, 13),
        (-39, 123, 68, 5, -65, 27, 13, 15),
        (-36, 122, 68, 5, -67, 27, 13, 16),
        (-33, 121, 69, 4, -69, 26, 13, 14),
        (-30, 120, 69, 4, -71, 24, 13, 11),
        (-26, 119, 70, 4, -73, 21, 12, 6),
        (-23, 118, 71, 4, -74, 19, 12, 3),
        (-20, 118, 71, 4, -75, 17, 12, 1),
        (-18, 117, 71, 4, -76, 16, 12, 0),
        (-16, 117, 71, 4, -77, 15, 12, 0),
        (-14, 116, 71, 3, -78, 14, 12, 0),
        (-12, 115, 71, 3, -78, 14, 12, 0),
        (-10, 114, 71, 3, -79, 14, 12, 0),
        (-8, 113, 71, 3, -79, 13, 12, 0),
        (-6, 112, 71, 3, -80, 14, 11, 0),
        (-3, 111, 71, 3, -80, 13, 11, 0),
        (0, 111, 71, 3, -81, 12, 11, 0),
        (4, 112, 70, 2, -82, 11, 11, 0),
        (8, 114, 70, 2, -82, 10, 11, 0),
        (12, 117, 70, 1, -83, 8, 11, 0),
        (16, 119, 71, 1, -83, 6, 12, 0),
        (21, 120, 72, 0, -83, 4, 12, 0),
        (26, 120, 73, 0, -83, 2, 13, 0),
        (33, 120, 74, -1, -83), (44, 118, 75, -1, -82),
        (58, 114, 75, -2, -80), (75, 106, 72, -3, -76),
        (92, 92, 67, -4, -69), (106, 72, 55, -5, -58),
        (116, 46, 37, -5, -44), (121, 19, 19, -6, -24),
    ]
    sides = 72
    lip = next(i for i, row in enumerate(rows) if row[0] == -65)
    lip_width = 10
    face = section([(y, z, w, z-back) for y, _, w, z, back, *_ in rows],
                   sides, .95)
    for i, v in enumerate(face.verts):
        row, col = divmod(i, sides)
        y, front, w, z, back, *nose = rows[row]
        a = col - 3*sides//4
        if abs(a) <= sides//4:
            # Close-set meridians define the lips and wings of the nose.
            x = w * (0, .041, .083, .125, .166, .208, .248, .29, .343,
                     .398, .466, .54, .615, .69, .76, .84, .917, .974, 1)[abs(a)]
            z += (front-z)*max(0, 1-(x/w)**2.12)**.48

            def bump(at, height, width, length):
                return math.exp(-((x-at)/width)**2 - ((y-height)/length)**2)

            if nose:
                lift, radius, wing = nose
                fullness = bump(0, -36, 22, 12)
                radius += 4.25*fullness
                bridge = (lift-4.9*fullness) * math.exp(-(x/radius)**2)
                ala = wing * math.exp(-((x-15)/7.6)**2)
                # The alar cartilage meets the ball of the nose behind
                # its tip. Overlap the two volumes rather than adding
                # both at full height on the sides.
                z += math.hypot(bridge, ala)
                z += 3.4*bump(17, -38, 4.9, 6)
                z += 1.65*bump(2, -36, 12, 9.5)
                z -= .63*bump(1, -41, 12, 4.9)
                z -= 3.5*bump(11, -44, 4.5, 3.2)
                z -= 3.5*bump(23, -38, 4.6, 8)
                # Carry the dorsum into a low, round tip. The
                # columella hangs a little lower than the nostrils.
                # Bone at the bridge, a small hollow at the cartilage,
                # then a rounded tip above the columella.
                z += 1.54*bump(0, -13, 9.5, 9)
                z += 1.1*bump(1, -22, 8, 14)
                z -= .85*bump(0, -23, 8, 6.5)
                z += 1.8*bump(3, -35, 13, 6.7)
                z += 2.25*bump(5, -41, 12, 4.4)
                y -= 1.45*bump(0, -40, 13, 11)
            # Hollow the orbital rim and lift the brow. Shape the high
            # plane of each cheekbone and turn in below the zygoma.
            z -= 4.35*bump(30, 2, 23, 9) + 2.1*bump(45, 31, 17, 15)
            z += 3.35*bump(31, 15, 24, 11) + 2.3*bump(14, 13, 9, 10)
            z += 2.2*bump(8, 25, 16, 22)
            z -= 2.85*bump(16, 19, 40, 15)
            z += 1.85*bump(34, -6, 17, 7)
            z += 13*bump(44, -21, 21, 20) + 5.9*bump(49, -10, 15, 9)
            z += 8.6*bump(36, -34, 15, 17) + 2.7*bump(22, -23, 12, 9)
            # Turn the cheekplane into the lower eyelid. A curved
            # trough continues the line of the inner canthus.
            z += 7.3*bump(28, -10, 20, 6.8)
            z -= 2.95*bump(33, -.38*x-3, 21, 4.7)
            z += 1.23*bump(45, -19+.19*(x-39), 11, 5.2)
            z -= 2.7*bump(49, -35, 13, 7)
            z -= 2.6*bump(51, -47, 14, 21)
            z -= 2.15*bump(46, -15+.19*(x-39), 13, 2.4)
            # Philtrum, alar groove, nasolabial fold and chin.
            z -= 2.1*bump(0, -54, 4, 6)
            crease = 20-.56*(y+39)
            z -= 4*bump(crease, -48, 4, 15)
            z += 3.1*bump(crease+7, -48, 7, 17)
            z += 4.4*bump(20, -84, 16, 21)
            z += 3*bump(16, -60, 14, 11)
            z -= 2.1*bump(9, -76, 11, 5.7)
            if -89 < y < -44:
                # The corner is a little higher and rolls inward,
                # while the central lip line keeps a shallow dip.
                z -= 4.1*bump(29, -63, 7, 7)
                y += 2.65*bump(29, -64, 14, 12)
                z -= 4.1*bump(0, -63, 21, 14)
            if row in (lip, lip+1) and abs(a) <= lip_width:
                t = min(1, (x/33)**2)
                y += (.31 if a > 0 else -.20)*t
                y += .35*math.exp(-((x-8)/4)**2) - .24
                y += (1 if row == lip else -1) * (.69+.18*t)
                z += .58 * (1-t)
            v = point(math.copysign(x, a), y, z)
            face.verts[i] = v

        if y < -50:
            # At the angle of the jaw the mandibular edge climbs
            # towards the ear. Leave room for the hyoid below it.
            t = min(1, max(0, (origin.z + .106 - v.z) / .102))
            v.y += (.56+.075*t) * t * (origin.y-.050-v.y)
            v.x *= 1 - .13*t*min(1, (-y-50)/22)
            v.x *= 1 + .058*math.exp(-((y+99)/24)**2)

    # The angle of the jaw meets the neck behind the earlobe.
    # Feather the two contours into one another on that narrow band
    # to avoid a ledge when the head turns.
    throat = BVHTree.FromPolygons(neck.verts, neck.faces)
    for v in face.verts:
        if 1.58 < v.y < 1.674 and abs(v.z) < .078:
            sign = math.copysign(1, v.x)
            start = V((.12*sign, v.y, v.z))
            hit, _, _, _ = throat.ray_cast(start, -RIGHT*sign)
            if hit is not None:
                d = v.x-hit.x
                blend = math.exp(-((v.y-1.631)/.021)**4 - (v.z/.050)**6)
                v.x -= .81*d*math.exp(-(d/.013)**2)*blend

    # Fair the closely-spaced cheek rings next to the much coarser
    # jaw stations. Angle-weighted normals alone leave a ruled band
    # here, across from the nostrils to the ears.
    def midpoint(a, p, b):
        left = (p-a).length
        right = (p-b).length
        return a.lerp(b, left/(left+right))

    for _ in range(5):
        old = face.verts
        clean = old.copy()
        for i in range(sides, len(old)-sides):
            p = old[i]
            x, y, z = (p-origin)*1000
            cheeks = min(1., max(0., (abs(x)-23)/17))
            cheeks *= math.exp(-((y+48)/31)**4)
            nose = math.exp(-((y+38)/13)**2 - (x/21)**4)
            nose += .62*math.exp(-((y+8)/16)**2 - (x/12)**4)
            bottom = math.exp(-((y+93)/21)**4 - ((z-88)/67)**4)
            strength = max(.82*cheeks, .49*nose, .60*bottom)
            if strength < .002:
                continue
            row = i-i % sides
            a, b = old[row+(i-1) % sides], old[row+(i+1) % sides]
            across = midpoint(a, p, b)
            along = midpoint(old[i-sides], p, old[i+sides])
            clean[i] = p.lerp(across.lerp(along, .66), strength)
        face.verts = clean

    # A true opening between the lips. The lining shares its boundary
    # with both rings in each pose, including at the spoon contact.
    first = sides*lip + 3*sides//4 - lip_width
    end = first + lip_width*2+1
    # Drape the beard on a closed skin proxy so no root can drop
    # inside the mouth at the corners, even on a coarse meridian.
    jaw = BVHTree.FromPolygons(face.verts, face.faces)
    del face.faces[first:end-1]
    opened = [drop_jaw(v) if i//sides <= lip else v
              for i, v in enumerate(face.verts)]
    for i in range(first+sides, end+sides):
        opened[i] = lift_lip(opened[i])
    skin = put("face", face, "skin", "jaw")
    shape(skin, "Bite", opened)

    # Flecks on the high, sun-exposed part of each cheek and across
    # the nose. Cast onto the actual surface to follow its curvature.
    cheek = BVHTree.FromPolygons(face.verts, face.faces)
    for i, (x, y, radius) in enumerate((
            (-58, -14, 1.05), (-51, -19, 1.1), (-42, -14, .9),
            (-34, -22, 1.45), (34, -18, 1.0), (43, -13, 1.1),
            (48, -19, .9), (57, -17, 1.2), (54, -10, .95),
            (-30, -17, .85), (-38, -20, .65), (-47, -16, .6),
            (30, -19, .76), (36, -21, .5), (46, -15, .55),
            (-6, -17, .65), (2, -18, .77), (4, -22, .53))):
        at, normal, _, _ = cheek.ray_cast(point(x, y, 170), -FORWARD)
        right = UP.cross(normal).normalized()
        up = normal.cross(right)
        dot = blob(V((0, 0, 0)), (.001*radius, .001*radius, .00028),
                   5, 3)
        dot.verts = [at + right*v.x + up*v.y + normal*v.z
                     for v in dot.verts]
        put(f"sun.{i}", dot, "freckle")

    def lining(verts):
        cage = Cage()
        for i in range(first, end):
            low, high = verts[i], verts[i+sides]
            cage.verts.extend([low, low - FORWARD*.003,
                               high - FORWARD*.003, high])
        for col in range(lip_width * 2):
            for i in range(4*col, 4*col + 3):
                cage.faces.append([i, i+4, i+5, i+1])
        last = len(cage.verts)
        cage.faces += [[0, 1, 2, 3], list(reversed(range(last-4, last)))]
        return cage

    mouth = put("mouth", lining(face.verts), "lip", "jaw")
    shape(mouth, "Bite", lining(opened).verts)

    def lip_line(verts, upper):
        line = []
        start = first+sides if upper else first
        for v in verts[start:start+2*lip_width+1]:
            full = max(.06, 1 - (v.x/.032)**2)
            if upper:
                bow = .6*math.exp(-((abs(v.x)-.008)/.004)**2)
                h = .001*(1.39+bow)*full
                line.append((v + UP*h*.91, h, h*.94))
            else:
                h = .00267*full
                line.append((v - UP*h*.85, h, h*.53))
        return loft(line, UP, sides=8)

    for upper, colour in ((False, "skin_shadow"), (True, "nose")):
        name = "upper_lip" if upper else "lower_lip"
        obj = put(name, lip_line(face.verts, upper), colour, "jaw")
        shape(obj, "Bite", lip_line(opened, upper).verts)

    # Grow a thin beard from the cheek, give it volume below the jaw
    # and turn the ends under the chin. Each rail runs down the grain
    # from cheek to stubble, over the chin and back into the neck.
    rails = [
        ((0,-72,129), (0,-84,134), (0,-108,139), (0,-121,129),
         (0,-122,96)),
        ((6,-73,128), (6,-85,134), (6,-108,139), (6,-121,129),
         (5,-122,94)),
        ((12,-75,125), (12,-90,134), (12,-108,138), (12,-121,127),
         (10,-121,93)),
        ((22,-72,122), (23,-86,132), (23,-104,136), (24,-119,125),
         (21,-117,86)),
        ((28,-66,120), (30,-81,127), (31,-102,132), (31,-114,117),
         (29,-110,80)),
        ((32,-59,113), (36,-75,121), (38,-96,124), (40,-109,110),
         (35,-106,73)),
        ((39,-53,108), (43,-70,114), (45,-90,115), (46,-103,102),
         (40,-97,66)),
        ((46,-46,98), (49,-67,105), (52,-85,105), (53,-98,91),
         (46,-92,58)),
        ((53,-45,84), (56,-62,93), (58,-81,92), (58,-92,81),
         (50,-88,51)),
        ((58,-40,67), (62,-56,78), (64,-76,78), (61,-89,67),
         (52,-83,41)),
        ((62,-32,52), (67,-49,60), (68,-71,62), (65,-83,54),
         (55,-78,32)),
        ((65,-23,41), (70,-42,45), (70,-64,47), (67,-79,42),
         (57,-76,27)),
        ((66,-22,32), (71,-40,32), (70,-60,35), (65,-74,34),
         (57,-72,21)),
        ((66,-23,23), (69,-39,23), (68,-58,22), (64,-68,22),
         (56,-69,14)),
        ((65,-20,17), (66,-35,18), (64,-53,16), (61,-61,16),
         (54,-65,11))
    ]
    # Round each rail at the turn under the jaw. Ripples follow the
    # growing hair, sloping slightly out from the chin. Break up both
    # the edge and the highlights without sharp changes of normal.
    beard = Cage()
    columns = 4*(len(rails)-1) + 1
    for i in range(columns):
        index = (i - columns//2)/2
        k = min(len(rails)-2, int(abs(index)))
        rail = []
        side = math.copysign(1, index)
        for a, b in zip(rails[k], rails[k+1]):
            x, y, z = V(a).lerp(V(b), abs(index)-k)
            rail.append(point(side*x, y, z))
        # Fold all ends toward one hidden point inside the neck.
        rail.append(rail[-1].lerp(point(0, -55, 0), .44))
        profile_line = [rail[0]]
        for k in range(1, len(rail)-1):
            profile_line += [rail[k].lerp(rail[k-1], .23),
                             rail[k].lerp(rail[k+1], .23)]
        profile_line.append(rail[-1])
        for j, p in enumerate(profile_line):
            x, y, z = (p-origin)*1000
            away = V((x, min(0, y+92), z-20)).normalized()
            relief = math.sin(4.3*index - j*.72*side)
            relief += .4*math.cos(5.2*index + j*.65*side)
            p.y -= .0021 * math.exp(-((abs(y)-119)/22)**2 - (x/28)**2)
            p.z -= .005 * math.exp(-((abs(y)-102)/16)**2 - (x/37)**2)
            # Round the angle at the ear and let the beard taper
            # gradually into the side of the neck.
            corner = math.exp(-((z-34)/24)**2 - ((y+67)/22)**2)
            p.x -= side*.0038*corner
            p.y += .0046*corner
            p.y -= .0063*math.exp(-((z-76)/32)**2 - ((y+94)/17)**2)
            p.z -= .0016*math.exp(-((z-139)/15)**2 - ((y+99)/24)**2)
            p.x *= 1 + .079*math.exp(-((y+109)/22)**2 - ((z-105)/43)**2)
            if j < 7:
                p += away * (.00046*relief)
                p.y += .00081 * math.cos(8*index+j*.75) * (1-j/8)
            if j <= 2:
                # The first edge is just inside the skin. Control the
                # thickness through the two following rails so there
                # is no hard lower lip on the edge of the beard.
                if not j:
                    p.y -= .0006*math.exp(-((abs(x)-42)/14)**2)
                direction = V((x, 0, z-7)).normalized()
                start = p + direction*.033
                hit, _, _, _ = jaw.ray_cast(start, -direction, .049)
                if hit is None:
                    # At the angle of the jaw a radial ray can pass
                    # under the chin. Continue along the skin there.
                    hit, direction, _, _ = jaw.find_nearest(p)
                depth = (-.00043, .00086, .0029)[j]
                target = hit + direction*(depth + .00021*relief)
                p = p.lerp(target, (1., .96, .76)[j])
            elif j <= 5:
                hit, n, _, gap = jaw.find_nearest(p)
                stand = (.0078, .011, .013)[j-3]
                p += n * (.53*(stand-gap))
            beard.verts.append(p)
            if j and i:
                u, v = len(beard.verts)-1, len(profile_line)
                beard.faces.append([u-v-1, u-v, u, u-1])
    # Smooth the turn between the cheek and the throat along each
    # row. Keep both the root and the broken edge of the grain.
    for _ in range(2):
        old = beard.verts.copy()
        for i in range(1, columns-1):
            stride = len(profile_line)
            for j in range(2, 8):
                k = i*stride+j
                middle = midpoint(old[k-stride], old[k], old[k+stride])
                beard.verts[k] = old[k].lerp(middle, .61)
    whiskers = put("beard", beard, "hair", "beard")
    hiker_uv.beard(whiskers, len(profile_line))

    # Short, tapered locks follow the jaw's actual weave. Use the same
    # surface for their roots and tips so the Bite key carries them too.
    def strand(cage, centres, outward, width):
        lateral = (centres[-1]-centres[0]).cross(outward).normalized()
        j = len(cage.verts)
        for centre, size in zip(centres, (.12, 1, .72, .08)):
            span = lateral * size * width
            cage.verts.extend([centre-span, centre+span])
        for i in (j, j+2, j+4):
            cage.faces.append([i, i+1, i+3, i+2])

    def beard_point(u, v):
        i = min(columns-2, max(0, int(u)))
        j = min(8, max(0, int(v)))
        a = i * 10 + j
        p = beard.verts[a].lerp(beard.verts[a+1], v-j)
        q = beard.verts[a+10].lerp(beard.verts[a+11], v-j)
        return p.lerp(q, u-i)

    # Alternate the direction of the curl from the roots to the ends.
    # Drape each lock close to the skin instead of sticking it out
    # along the surface normal, which casts a sharp dash in low sun.
    for colour, count in (("beard_highlight", 115), ("stubble", 85)):
        tips = Cage()
        for i in range(count):
            u = 2 + (i*18.471 + count) % (columns-5)
            v = .20 + (i*1.231 + count) % 4.9
            side = math.copysign(1, u-columns//2)
            drop = 1.8 + .6*math.sin(3.9*i)
            centre = beard_point(u, v)
            x, y, z = (centre-origin)*1000
            away = V((x, min(0, y+92), z-20)).normalized()
            stroke = []
            for t in (0, .35, .63, 1):
                curl = .32*math.sin(4.5*t+i*.53)
                p = beard_point(u+side*(1.15*t+curl), v+t*drop)
                stroke.append(p+(.00027*math.sin(3*t)+.00003)*away)
            strand(tips, stroke, away, .00041)
        hiker_uv.strands(put("beard_grain."+colour, tips, colour, "beard"))

    # Stagger the short follicles at the boundary between the skin
    # and the full beard. Start the roots on the cheek, then comb
    # through the junction and into the thicker mass below the jaw.
    roots = BVHTree.FromPolygons(beard.verts, beard.faces)
    for count, colour in ((88, "stubble"), (127, "beard_highlight")):
        tips = Cage()
        for i in range(count):
            jitter = .44*math.sin(23.1*i+count)
            u = 1.75 + (i+.5+jitter)/count*(columns-4.9)
            side = math.copysign(1, u-columns//2)
            centre = beard_point(u, 0)
            outward = centre-point(0, -48, 12)
            outward.y *= .17
            outward.normalize()
            height = .00491 + .0031*math.cos(2.6*i+count)
            if abs(centre.x) < .027:
                height *= .31
            root = centre + UP*height
            flow = beard_point(u+side*.84, .85+.46*math.sin(1.7*i))
            stroke = []
            for t in (0., .38, .68, 1.):
                q = root.lerp(flow, t)
                q += UP.cross(outward)*(.00105*side*math.sin(4*t+i*.55))
                start = q+outward*.024
                hits = [tree.ray_cast(start, -outward)[3]
                        for tree in (roots, jaw)]
                distance = min((d for d in hits if d is not None), default=1)
                if distance > .038:
                    break
                lift = .00002 + .00013*math.sin(math.pi*t)
                stroke.append(start-outward*(distance-lift))
            if len(stroke) == 4:
                strand(tips, stroke, outward, .00018)
        hiker_uv.strands(put("jawline."+colour, tips, colour, "beard"))

    def comb(name, field, rail, side, colour, group, count, width):
        # Project a comb of fine tapered streaks onto a broader tuft.
        # The underlying tuft supplies the volume and the lighting.
        tree = BVHTree.FromPolygons(field.verts, field.faces)
        strokes = Cage()
        lift = .00016 if group == "moustache" else .0004
        for i in range(count):
            t = (i+.5)/count
            k = min(len(rail)-2, int(t*(len(rail)-1)))
            local = t*(len(rail)-1)-k
            a = V(rail[k]).lerp(V(rail[k+1]), local)
            points = []
            normal = V((0, 0, 0))
            for f in (0, .30, .67, 1):
                x = a.x + side*(3+1.5*math.sin(7*i))*math.sin(2.4*f)
                y = a.y + (f-.5)*(8+2*math.cos(2.9*i))
                p, n, _, _ = tree.ray_cast(point(x, y, 170), -FORWARD)
                if p is not None:
                    normal += n
                    points.append(p + n*(.000055+lift*math.sin(f*3)))
            if len(points) == 4:
                # Align to the underlying roll. Front-facing strokes
                # would flash at the corner as the head turns.
                strand(strokes, points, normal.normalized(), width)
        if strokes.verts:
            hiker_uv.strands(put(name, strokes, colour, group))

    def eyelids(s, tag):
        # The lids slide over a round eye. The upper travels further,
        # turning the open arch into a shallow dip as the lashes meet.
        # Each column gives x, upper/lower margin, closed seam and the
        # front of the orbit in mm. Bury the ends at the two canthi.
        columns = [
            (16, -2.1, -2.4, -2.1, 102), (19, -1.6, -2.4, -2, 108),
            (22, .45, -3, -2.6, 110.6), (25, 2.1, -3.4, -3, 111.8),
            (28, 3.2, -3.9, -3.3, 112.3), (32, 3.5, -4.1, -3.4, 112.1),
            (36, 2.8, -3.8, -3.4, 111.3), (39, 1.4, -3.3, -3, 109.2),
            (42, -.1, -2.7, -2.4, 106.3), (44, -1.9, -2.2, -2.2, 103),
            (47, -2.6, -2.6, -2.6, 93), (50, -3.3, -3.3, -3.3, 80)
        ]

        def fold(upper, shut):
            # Leave each root under the cheek. The folded edge flows
            # into the crease, then out to meet the brow or cheekbone.
            sign = 1 if upper else -1
            cloth = Cage()
            n = len(columns)
            for x, top, bottom, seam, z in columns:
                y = top if upper else bottom
                root = y + sign * (8 if x < 20 or x > 48 else 13)
                if shut:
                    y = seam - sign*.35
                h = root-y
                z += eye_relief*1000
                z += (2.65 if shut else 0) - (0 if upper else 1.0)
                cloth.verts += [point(s*x, y, z-2.8), point(s*x, y, z)]
                for t, rise in ((.13, .89), (.24, 1.07), (.34, .5), (.41, -.36),
                                (.48, -.92), (.61, .36), (.84, -.06),
                                (1, -.65)):
                    at = point(s*x, y+t*h, 150)
                    hit, _, _, _ = cheek.ray_cast(at, -FORWARD)
                    projected = point(s*x, y+t*h, z+rise)
                    projected.z = projected.z*(1-t*t) + hit.z*t*t
                    if t == 1:
                        projected.z -= .0006
                    cloth.verts.append(projected)
            for col in range(n-1):
                for i in range(10*col, 10*col + 9):
                    quad = [i, i+10, i+11, i+1]
                    cloth.faces.append(quad if s*sign > 0 else quad[::-1])
            return cloth

        for upper, name in [(True, "eye_top"), (False, "eye_bottom")]:
            obj = put(name+"."+tag, fold(upper, False), "skin", "lids")
            shape(obj, "Blink", fold(upper, True).verts)

        def lash(shut, upper):
            path = []
            for i, (x, y, low, seam, z) in enumerate(columns):
                w = (.1, .22, .39, .48, .55, .61,
                     .65, .56, .41, .19, .09, .02)[i]
                if not upper:
                    y, z = low, z-1.15
                    w *= .57
                edge = point(s*x, seam if shut else y, z+(2.85 if shut else .2))
                edge.z += eye_relief
                path.append((edge, w/1000, w/850))
            return loft(path, UP, sides=6)

        for upper, name, colour in ((True, "upper_lid", "eye"),
                                    (False, "lower_lid", "nose")):
            rim = put(name+"."+tag, lash(False, upper), colour, "lids")
            shape(rim, "Blink", lash(True, upper).verts)

    for s, tag in TAGS:
        def side(name, rows, colour, ref=UP, group="face", sides=6):
            tuft(f"{name}.{tag}",
                 [((s*x, y, z), w, d) for x, y, z, w, d in rows],
                 colour, ref, group, sides)

        # A continuous shell from the back of the ear, over the helix
        # and down into the concha. The free lobule hangs by the jaw.
        ear = Cage()
        rim = [
            (10, -1), (10, 5), (8, 11), (4, 16), (-2, 19),
            (-10, 20), (-17, 20), (-24, 21), (-31, 22), (-38, 21),
            (-44, 20), (-48, 16), (-49, 11), (-48, 6), (-45, 1),
            (-40, -5), (-34, -12), (-27, -17), (-19, -20),
            (-10, -21), (-3, -20), (3, -17), (7, -13), (9, -7)
        ]
        for fraction, width in ((.45, 58), (.83, 68), (.96, 73), (1, 77),
                                (.99, 81), (.95, 84), (.9, 86), (.82, 86),
                                (.75, 84), (.71, 81), (.64, 79), (.48, 77),
                                (.3, 76), (.15, 76)):
            base = len(ear.verts)
            for i, (y, z) in enumerate(rim):
                y = -19 + (y+19)*fraction
                z = 2 + (z-2)*fraction
                x = width - .22*z + min(0, y+28)*.13
                lobe = math.exp(-((y+39)/9)**2-((z-12)/9)**2)
                x += 4.4*lobe
                x += 1.4*math.exp(-((y+12)/12)**2 - ((z+7)/8)**2)
                ear.verts.append(point(s*x, y, z))
                if base:
                    j, k = base + i, base + (i+1) % len(rim)
                    ear.faces.append([j-len(rim), k-len(rim), k, j])
        ear.faces.append(list(range(base, base+len(rim))))
        ear.faces.append(list(reversed(range(len(rim)))))
        if s < 0:
            ear.faces = [f[::-1] for f in ear.faces]
        put("ear."+tag, ear, "nose")
        oval("ear_fold."+tag, (76*s, -19, 7), (2.6, 8, 6), "skin_shadow")
        oval("canal."+tag, (77.2*s, -23, 12), (1.7, 4.7, 3.5), "lip")
        side("fold", [(79, -4, 12, .5, 2), (81, -7, 6, 2.6, 3),
                      (82, -9, 0, 3.6, 4), (83, -12, -4, 3.7, 4),
                      (83, -15, -6, 3.8, 4), (82, -18, -6, 3.7, 4),
                      (81, -21, -5, 3.5, 3.8), (80, -24, -2, 3.1, 3),
                      (79, -26, 3, 2.4, 3), (77, -29, 9, 1.4, 2)],
             "nose", RIGHT, sides=8)
        side("crus", [(81, 5, -6, 1, 2), (82, -2, -3, 2, 2),
                      (82, -8, 1, 2.9, 3.2)], "nose", RIGHT)
        side("tragus", [(78, -13, 14, 3, 4), (80, -18, 13, 4, 5),
                        (81, -20, 11, 4, 4), (77, -25, 13, 2, 3)],
             "nose", RIGHT)
        # Recessed nostrils hug the underside of the alar wings.
        nostril = []
        for x, y, h in ((6, -46.6, .18), (8, -45.8, .84), (10, -45, 1.12),
                        (12, -44.4, 1.29), (14, -44.3, 1.05),
                        (16, -44.6, .61), (17, -45.7, .12)):
            at, _, _, _ = cheek.ray_cast(point(s*x, y, 170), -FORWARD)
            nostril.append((at, .001*h, .0015*h))
        put("nares."+tag, loft(nostril, UP), "lip")

        # The upper lid cuts across the iris. Let the brow sit a little
        # lower at the outer corner and keep the two catchlights aligned.
        side("sclera", [(18, -2, 104, 1, 1), (22, -1, 104, 3.8, 4),
                        (27, 0, 104, 5.8, 5.6), (33, 0, 103, 6, 6),
                        (37, -.5, 101.8, 5.2, 4.45), (41, -1.6, 96.2, 2.8, 3.12),
                        (45, -2, 84, .4, .6)],
             "ivory", sides=12)
        oval("limbus."+tag, (32.7*s, -.89, 106.4), (6.23, 6.26, 3.55), "eye", 16)
        oval("iris."+tag, (32.7*s, -.89, 107), (5.75, 5.72, 3.58), "iris", 16)
        oval("pupil."+tag, (32.7*s, -.89, 109), (2.68, 2.7, 2.24), "eye", 14)
        oval("glint."+tag, (32.7*s-1.65, 1.12, 110.73), (.89, .85, .86), "glint")
        eyelids(s, tag)
        # Narrow ridges above and below the outer corner catch light at
        # a grazing angle. Each falls back into the cheek at both ends.
        def wrinkle(label, path, width, height):
            ridge = Cage()
            for i, (x, y) in enumerate(path):
                q = len(ridge.verts)
                t = math.sin(math.pi*i/(len(path)-1))**.67
                for offset, strength in ((-1, -.4), (-.34, .12),
                                         (.22, 1), (.65, .21), (1, -.4)):
                    at = point(s*x, y+offset*(.08+.92*t)*width, 160)
                    p, _, _, _ = cheek.ray_cast(at, -FORWARD)
                    p.z += .001 * (height*strength*t - .28*(1-t))
                    ridge.verts.append(p)
                if q:
                    for k in range(q, q+4):
                        face = [k-5, k, k+1, k-4]
                        ridge.faces.append(face if s == 1 else face[::-1])
            put(f"{label}.{tag}", ridge, "skin")

        wrinkle("malar", [(21, -9), (24, -10.2), (28, -11.2),
                           (31, -11.6), (35, -11.3), (40, -10),
                           (43, -8.7), (47, -7.3), (51, -6.2)], 3.2, 1.07)
        wrinkle("orbital", [(24, -12), (29, -14), (33, -14.6),
                             (36, -14.3), (41, -13.1), (46, -11.5)],
                1.35, .57)
        wrinkle("crease", [(43, -3.2), (47, -3.4), (50, -3.5),
                            (53, -3), (56, -2.2), (59, -1.4)], 1.75, .77)
        wrinkle("canthus", [(44, -4.7), (48, -5.4), (51, -6),
                             (54, -7.2), (58, -9)], 1.45, .55)

        # Drape each brow across the actual orbital rim. Let the
        # edge sink into the skin and feather the outer ends.
        brow, comb_line = [], []
        for x, y, radius in [
                (8, 12.4, .42), (11, 12.9, 2.53), (14, 13.7, 3.4),
                (18, 14.3+.5*s, 4.32), (22, 14.4+.6*s, 4.48),
                (26, 14.7+.6*s, 4.26), (30, 14.9+.7*s, 4.04),
                (34, 15.2+.63*s, 3.69), (38, 14.85+.67*s, 3.2),
                (41, 14.2+.62*s, 2.87), (44, 13.3+.6*s, 2.4),
                (47, 11.6, 1.75), (51, 9.6, 1.13), (54, 7.4, .21)]:
            p, _, _, _ = cheek.ray_cast(point(s*x, y, 154), -FORWARD)
            depth = max(.00065, radius*.00031)
            brow.append((p, radius*.001, depth))
            comb_line.append((s*x, y, 0))

        eyebrow = loft(brow, UP)
        for i, p in enumerate(eyebrow.verts):
            ring, j = divmod(i, 8)
            x, y, _ = comb_line[ring]
            _, width, thickness = brow[ring]
            angle = j*math.tau/8
            offset = width*1000*math.cos(angle)
            origin_ray = point(x+s*.18*offset, y+offset, 154)
            base, n, _, _ = cheek.ray_cast(origin_ray, -FORWARD)
            p.xyz = base + n * (s*thickness*math.sin(angle) - .00014)
        put("brow."+tag, eyebrow, "stubble", sweep=8)
        comb("brow_grain."+tag, eyebrow, comb_line, s,
             "hair_dark", "expression", 29, .00050)
        # Keep a soft dip at the centre, with a continuous taper out
        # over the corners of the mouth into the short side whiskers.
        # Set the roots against the skin. Roll down over the top lip
        # and sweep out at the corners, keeping the philtrum visible.
        guides = [
            (-2, -57.2, 2.1, 2.3), (2, -55.9, 4.8, 3.9),
            (7, -55.5, 5.54, 4.5), (12, -55.8, 6.45, 4.75),
            (18, -55.65, 6.2, 5), (23, -55.8, 5, 4.7),
            (28, -56.8, 4, 4.2), (31, -58.6, 3.8, 3.4),
            (33, -61.1, 3, 2.5), (34, -64.4, 1.3, .7)]
        moustache = loft([(point(s*x, y, 120), .001*w, .001*d)
                           for x, y, w, d in guides], UP, sides=10)
        for i, p in enumerate(moustache.verts):
            ring, j = divmod(i, 10)
            x, y, w, d = guides[ring]
            angle = j*math.tau/10
            arch = s*math.sin(angle)
            rise = math.cos(angle)
            x -= 1.6*rise
            # The lower edge stands away from the face. The upper
            # edge returns softly under the nose.
            at = point(s*x, y+w*rise, 160)
            base, n, _, _ = cheek.ray_cast(at, -FORWARD)
            lift = d*arch - 1.05*rise
            lift += .27*math.sin(ring*2.7+arch*.8)
            p.xyz = base + n*(.001*lift)
        put("moustache."+tag, moustache, "hair", "moustache", sweep=10)
        comb("whorl."+tag, moustache,
             [(s*2, -56.1, 0), (s*12, -56, 0), (s*21, -56, 0),
              (s*29, -57.2, 0), (s*32, -60, 0)],
             -s, "beard_highlight", "moustache", 23, .00039)
        # The same sweep that lifts above the ear turns down and
        # separates at the temple. Thin locks run into the cheek.
        side("whiskers", [(66, 10, 40, 6, 4), (68, 0, 37, 10, 5),
                          (69, -11, 33, 11, 4), (69, -22, 31, 11, 4),
                          (68, -34, 30, 11, 4), (66, -47, 33, 6, 3),
                          (65, -56, 38, 1, 1)],
             "stubble", FORWARD, "beard", 8)
        for k in range(6):
            sweep = (k-2.5)*3.2
            start = 10 + 3*math.sin(1.7*k)
            end = -42 + 7*math.sin(1.47*k)
            side(f"whisker.{k}", [
                (67, start, 46+sweep, 1.1, 1.3),
                (71, start-7, 40+sweep, 2.4, 2.3),
                (72, -7, 35+sweep, 3.1, 1.7),
                (73, -17, 29+sweep, 2.8, 1.7),
                (72, -25, 30+sweep, 2.1, 1.7),
                (71, end+4, 34+sweep, 1.6, 1.3),
                (67, end, 38+sweep, .3, .4)
            ], "hair" if k % 2 else "beard_highlight", FORWARD, "beard", 5)

    put("goatee", section([
        (-123, 106, 13, 14), (-118, 107, 24, 25),
        (-108, 111, 29, 26), (-92, 116, 28, 20),
        (-82, 124, 15, 9), (-75, 124, 9, 5)
    ], 16, .86), "hair", "goatee", sweep=-16)

    # The hair envelope follows the skull, receding at the temples.
    hair = section([(-23, 8, 63, 84), (-22, 8, 74, 94),
                    (-9, 12, 79, 100), (32, 14, 81, 103),
                    (64, 15, 80, 96), (92, 13, 71, 87),
                    (109, 11, 55, 69), (119, 6, 37, 46),
                    (121, 5, 14, 17)], 24, .93)
    for i, v in enumerate(hair.verts[:96]):
        angle = math.tau*i/24
        front = -math.sin(angle)
        ring = i//24
        lift = (.082, .084, .067, .024)[ring]
        if front > 0:
            v.y += front * lift + .004 * math.sin(v.x * 36 + .2)
        else:
            v.y += front * (.052, .044, .030, .018)[ring]
            v.y += .005 * math.cos(angle * 7) * (1-ring/3)
    put("hair", hair, "hair", sweep=-24)

    for s, tag in TAGS:
        side("temple", [(55, 42, 75, 12, 8), (67, 25, 55, 14, 10),
                        (74, 10, 28, 17, 8), (74, -3, 17, 7, 6),
                        (70, -20, 25, 1, 2)], "hair", sides=8)
        side("sweep", [(49, 51, 91, 6, 6), (64, 34, 73, 9, 7),
                       (73, 22, 53, 12, 7), (80, 13, 30, 8, 5),
                       (83, 13, 8, 1, 1)], "hair_light")
        # Lift the tips above the ears and leave the helix visible.
        side("flick", [(52, 48, 87, 5, 6), (71, 26, 69, 13, 10),
                       (84, 16, 50, 14, 10), (89, 11, 33, 11, 9),
                       (95, 10, 13, 7, 6), (98, 14, -2, 3, 4),
                       (99, 22, -9, .8, .8)], "hair", UP, "cap", 8)
        side("curl", [(63, 32, 73, 6, 5), (79, 16, 60, 10, 7),
                      (86, 8, 44, 9, 7), (91, 6, 27, 7, 6),
                      (95, 7, 10, 4, 4), (97, 13, 4, 1, 1)],
             "hair_light", UP, "cap")
        side("curl_tip", [(75, 17, 56, 1, 2), (89, 5, 42, 5, 4),
                          (94, 1, 27, 4, 3), (98, 1, 13, 2, 2),
                          (100, 8, 3, .7, .8)], "hair", UP, "cap", 5)
        side("behind_ear", [(68, 11, -7, 10, 7), (78, 3, -18, 12, 9),
                            (84, -5, -32, 14, 12), (83, -18, -47, 13, 10),
                            (83, -35, -53, 11, 8), (90, -44, -67, 7, 6),
                            (96, -43, -80, 4, 3), (98, -36, -91, .8, .8)],
             "hair", UP, "cap", 8)
        side("nape", [(68, -11, -30, 10, 8), (76, -30, -42, 12, 9),
                      (76, -42, -55, 13, 10), (72, -53, -69, 9, 7),
                      (78, -55, -84, 4, 4), (83, -48, -93, 1, 1)],
             "hair", UP, "cap")
        side("wave", [(68, -24, -23, 6, 5), (71, -40, -36, 10, 9),
                      (71, -55, -48, 11, 8), (74, -64, -63, 9, 7),
                      (81, -63, -77, 5, 4), (86, -57, -86, .8, 1)],
             "hair_light", UP, "cap")
        side("taper", [(50, -30, -39, 8, 8), (60, -57, -52, 12, 9),
                       (64, -72, -62, 11, 7), (61, -77, -78, 7, 5),
                       (57, -72, -87, 2, 1)], "hair", RIGHT, "cap")
        # Fine locks emerge in waves from under the brim, then curl
        # away above the ear. Offset the two sides at the free tips.
        for i in range(7):
            h = i*2.35
            wave = math.sin(i*1.93+s)
            tone = "hair_light" if (i+s) % 3 else "hair"
            side(f"wisp.{i}", [
                (55, 37+h*.56, 81, .7, .8),
                (68, 21+h*.74, 73, 1.6, 1.5),
                (78, 11+h*.8, 64, 2.1, 1.8),
                (86, 5+h*.84, 55, 2.2, 1.9),
                (92, 1+h*.83, 44, 2.1, 1.7),
                (98, h*.81, 33+wave*3, 1.7, 1.4),
                (102, 3+h*.89, 22+wave*4, 1.2, 1),
                (103+wave, 8+h, 14+6*wave, .8, .7),
                (101+3*wave, 13+h+4*wave, 8+6*wave, .1, .1)
            ], tone, UP, "cap", 5)
        for i in range(5):
            d = 2.1*i
            turn = math.sin(i*2.1+s)
            side(f"ear_lock.{i}", [
                (75, -3+d, -21, 1.2, 1.1),
                (83+d*.3, -11+d, -28, 2.6, 2.3),
                (87+d*.4, -25+d, -34, 2.8, 2.6),
                (86+d*.6, -34+d, -41, 2.7, 2.2),
                (84+d*.8, -39+d, -50, 2.1, 1.6),
                (86+d, -40+d, -60+turn*5, 1.4, 1.5),
                (91+d, -34+d+turn*5, -71+turn*6, .16, .15)
            ], "hair" if i % 2 else "hair_light", UP, "cap", 5)

        # Overlapping arcs at the temple split into smaller, free tips.
        # Taper one lock down just forward of the earlobe.
        side("wave_front", [(51, 45, 80, 2, 3), (70, 28, 70, 6, 6),
                            (84, 13, 54, 9, 8), (92, 9, 35, 7, 6),
                            (96, 11, 18, 4, 4), (97, 17, 6, 1, 1)],
             "hair_light", UP, "cap", 7)
        side("wave_over", [(64, 31, 74, 1, 1), (76, 19, 62, 4, 5),
                           (87, 10, 49, 5, 5), (95, 4, 32, 4, 4),
                           (99, 5, 16, 2, 2), (101, 9, 7, .3, .3)],
             "hair", UP, "cap")
        side("flyaway", [(79, 23, 58, 2, 2), (92, 15, 49, 4, 4),
                         (98, 12, 31, 3, 3), (101, 15, 18, 2, 2),
                         (103, 23, 9, .4, .4)],
             "hair_light", UP, "cap", 5)
        side("temple_lock", [(67, 24, 57, 6, 7), (73, 7, 49, 9, 7),
                             (75, -1, 36, 6, 5), (76, -6, 24, 4, 4),
                             (76, -3, 15, .6, .6)],
             "hair", UP, "cap")
        side("wave_ear", [(75, -9, -15, 5, 3), (84, -14, -25, 8, 6),
                          (89, -24, -31, 7, 6), (86, -34, -42, 4, 5),
                          (89, -40, -54, 4, 4), (94, -39, -66, 1, 1)],
             "hair_light", UP, "cap")
        side("back_lock", [(74, -1, -25, 5, 5), (82, -4, -43, 9, 8),
                           (89, -12, -55, 9, 7), (91, -24, -66, 7, 6),
                           (94, -32, -78, 4, 4), (99, -34, -93, 1, 1)],
             "hair", UP, "cap")
        side("nape_tip", [(57, -43, -30, 6, 8), (65, -58, -37, 10, 9),
                          (68, -72, -36, 8, 6), (65, -80, -30, 4, 4),
                          (57, -82, -20, .8, .8)], "hair", UP, "cap")
        side("nape_turn", [(64, -48, -39, 5, 4), (72, -61, -41, 8, 7),
                           (74, -74, -44, 5, 5), (71, -82, -38, 3, 3),
                           (64, -84, -30, .8, .8)],
             "hair_light", UP, "cap")

        # Layered locks flare from under the back of the cap.
        for i, (x, y, z) in enumerate([(18, -34, -87), (32, -43, -86),
                                        (19, -64, -84), (45, -54, -73)]):
            side(f"tip{i}", [(x-17, y+34, z+32, 6, 7),
                              (x-2, y+14, z+14, 15, 14),
                              (x+5, y, z, 15, 11),
                              (x+10, y-5, z-11, 11, 8),
                              (x+14, y-7, z-21, 6, 4),
                              (x+16, y-5, z-27, 3, 3),
                              (x+18, y+2, z-31+i, .8, 1)],
                 "hair_light" if i == 1 else "hair", RIGHT, "cap")
        for i in range(5):
            path = []
            for t, y, w, depth, radius in [
                    (0, 27, 8, 6, .83), (.10, -4, 16, 8, .90),
                    (.18, -32, 16, 7, .99), (.25, -58, 15, 9, .95),
                    (.28, -78, 11, 7, .88), (.27, -88, 6, 5, .82),
                    (.255, -95, .7, .7, .77)]:
                a = .16 + i*.27 + .05*s - t
                x = 81*radius*math.sin(a)
                z = 2 - 100*radius*math.cos(a)
                path.append((x, y*math.cos(a), z, w, depth))
            ref = V((s*math.cos(a), 0, math.sin(a)))
            side(f"lock{i}", path, "hair_light" if i == 2 else "hair", ref)

    # Keep the knot and the tresses on their original axis.
    origin = V((0, 1.683, .036))

    # Short, overlapping locks break the hairline of the close crop.
    # Leave the cap snug against the underlying head of hair.
    for i, (x, y, z) in enumerate([(-61, 43, 69), (-40, 45, 93),
                                   (-15, 42, 100), (10, 48, 101),
                                   (34, 45, 93), (57, 41, 77)]):
        h = 124 - .009*x*x
        tuft(f"crop.{i}", [
            ((x+9, h-9, -42), 8, 8),
            ((x+9, h, 5), 22, 12),
            ((x+5, h-12, z*.61), 23, 12),
            ((x-3, y+28, z*.92), 20, 12),
            ((x-5, y+10, z), 14, 8),
            ((x+3, y-2, z), 2, 1)
        ], "hair_light" if i == 1 else "hair", RIGHT, "crop")
    tuft("parting", [((-54, 72, 81), 13, 10), ((-24, 72, 99), 17, 10),
                     ((17, 82, 95), 22, 13), ((52, 94, 60), 21, 12),
                     ((61, 94, 17), 15, 10), ((45, 105, -55), 2, 2)],
         "hair", UP, "bun", 8)

    # A side part with a high wave that folds back into the crown.
    tuft("part", [((-77, 51, 35), 12, 17), ((-58, 68, 61), 31, 32),
                   ((-24, 85, 73), 40, 32), ((18, 83, 75), 33, 33),
                   ((55, 69, 60), 29, 23), ((87, 42, 15), 9, 9)],
         "hair", UP, "quiff", 10)
    for i, (x, y, reach) in enumerate([(-62, 129, 22), (-42, 143, 28),
                                       (-16, 149, 30), (11, 141, 27),
                                       (39, 121, 24), (66, 94, 19)]):
        tuft(f"quiff.{i}", [
            ((x+21, y*.44, 71), 10, 9),
            ((x+9, y*.66, 83-i*2), reach, 24),
            ((x-7, y*.88, 62-i*3), reach, 24),
            ((x+2, y, 14-i*4), reach*.87, 18),
            ((x+26, y-11, -39-i*4), reach*.58, 13),
            ((x+27, y-36, -75), 2, 2)
        ], "hair_light" if i in (0, 3) else "hair", RIGHT, "quiff", 8)

    # Tie the hair high to clear the top of the rucksack when looking up.
    tuft("knot", [((0, 80, -76), 29, 29), ((0, 108, -97), 52, 46),
                  ((0, 137, -114), 60, 49), ((0, 159, -126), 52, 39),
                  ((0, 172, -132), 27, 26), ((0, 176, -134), 9, 10)],
         "hair", RIGHT, "bun", 12)
    tuft("tie", [((0, 88, -79), 39, 37), ((0, 101, -93), 43, 42)],
         "lace", RIGHT, "bun", 12)
    for s, tag in TAGS:
        side("fringe", [(39, 85, 60, 19, 8), (69, 59, 67, 25, 16),
                        (87, 26, 44, 19, 15), (90, 2, 41, 12, 11),
                        (96, -26, 50, 7, 7), (93, -45, 37, 1, 1)],
             "hair_light", FORWARD, "bun", 8)
        side("twist", [(5, 151, -89, 18, 14), (26, 162, -102, 20, 15),
                       (51, 149, -118, 18, 14), (54, 126, -143, 15, 12),
                       (27, 110, -149, 6, 4)], "hair_light", UP, "bun", 8)

    # A gathered crown, side locks and a band at the nape. Only the
    # free lengths below the band are visible under a rider's helmet.
    for s, tag in TAGS:
        side("lock_back", [(15, 59, 90, 8, 8), (49, 74, 73, 24, 21),
                           (79, 64, 42, 27, 21), (90, 44, -8, 23, 16),
                           (74, 39, -65, 24, 15), (39, 45, -101, 19, 13),
                           (9, 52, -118, 10, 7)], "hair", UP, "long_hair", 8)
        side("lock_edge", [(31, 68, 87, 4, 3), (64, 66, 65, 12, 9),
                           (94, 52, 16, 9, 9), (91, 48, -39, 7, 7),
                           (65, 52, -87, 3, 3)],
             "hair_light", UP, "long_hair")
        side("wisp", [(43, 74, 72, 9, 8), (77, 43, 56, 14, 11),
                      (87, 11, 45, 10, 8), (84, -19, 43, 7, 6),
                      (89, -43, 35, 4, 4), (87, -64, 25, 1, 1)],
             "hair", FORWARD, "long_hair")
    # At the front, lap both side locks under a sweep from the part.
    # Otherwise the forehead pokes through just below the crown.
    tuft("part_lock", [((-45, 59, 83), 8, 8), ((-21, 64, 101), 14, 12),
                       ((7, 68, 105), 15, 13), ((28, 79, 91), 17, 15),
                       ((44, 92, 63), 17, 12), ((46, 99, 32), 12, 9),
                       ((39, 101, 6), 8, 8)], "hair", UP, "long_hair", 8)
    tuft("forelock", [((-59, 60, 82), 10, 11), ((-24, 89, 73), 27, 23),
                  ((16, 108, 48), 33, 22), ((27, 113, -10), 30, 21),
                  ((17, 91, -76), 24, 20), ((3, 56, -110), 9, 12)],
         "hair", RIGHT, "long_hair", 8)
    tuft("gather", [((0, 60, -79), 39, 36), ((0, 57, -104), 37, 32),
                    ((0, 56, -125), 25, 24)], "hair", RIGHT, "long_hair", 10)
    tuft("ribbon", [((0, 56, -109), 35, 31), ((0, 56, -117), 32, 29),
                    ((0, 56, -128), 28, 27)], "lace", RIGHT, "long_hair", 10)

    # Seven unequal sections fan out from the tie. A vertical bind
    # axis makes distance along a lock independent of its cross section.
    # The game transports each section along the simulated curve.
    for i in range(-3, 4):
        rows = []
        fan = i/3
        reach = 350 - 16*abs(i) + 10*math.sin(4*i)
        for t, width in [(0, .6), (.07, .82), (.16, 1), (.27, 1.05),
                         (.4, 1), (.54, 1), (.68, .92), (.79, .84),
                         (.89, .64), (.97, .35), (1, .05)]:
            curl = math.sin(9*t+i*1.6)
            x = fan*(18 + 38*math.sin(t*2.35))
            x += (10*curl + 6*math.sin(13*t-i)) * t
            z = -130 + (7 + 7*t)*math.cos(i*2.6+7*t) + fan**2*5
            w = (18 - 2*abs(i))*width
            rows.append((origin.y + .001*(56-reach*t), x*.001,
                         origin.z + .001*z, .001*w, .001*w*1.15))
        colour = "hair_light" if i in (-2, 1) else "hair"
        put(f"tail.{i}", profile(reversed(rows), 6),
            colour, "tresses", sweep=-6)

    origin = V((0, 1.693, .008))
    # The clear and tinted pairs share the same rims and temple arms.
    tuft("bridge", [((-12, 5, 130), 3, 3), ((0, 8, 135), 3, 3),
                    ((12, 5, 130), 3, 3)], "ink", UP, "frames")
    for s, tag in TAGS:
        centre = point(36*s, 0, 124)
        across = V((1, 0, -.26*s))
        def curve(t):
            return math.copysign(abs(t)**.74, t)
        rim = [(.029*curve(math.cos(i*math.tau/16)),
                .020*curve(math.sin(i*math.tau/16))) for i in range(16)]
        rings = [(centre + across*x + UP*y, .0031, .0032)
                 for x, y in rim + rim[:1]]
        put(f"rims.{tag}", loft(rings, FORWARD, sides=6), "ink", "frames")
        put(f"lens.{tag}", patch(centre, across, UP, rim), "lens", "lenses")
        side("hinge", [(62, 10, 118, 4, 3), (68, 10, 116, 4, 4),
                       (77, 10, 89, 4, 3), (85, 10, 22, 4, 3),
                       (87, 10, -6, 4, 3), (86, -6, -20, 3, 2)],
             "ink", UP, "frames")
        put("rivet."+tag, blob(point(s*68, 10, 120), (.004, .003, .002),
                              6, 4), "buckle", "frames")

    # Six sewn gores. The crown rises smoothly while the band dips
    # towards the nape. Take in a little cloth along each seam.
    def cloth(rows):
        cage = section([(y-a, z, w, d) for y, z, w, d, a in rows],
                       36, .96)
        for i, v in enumerate(cage.verts):
            height, _, _, _, slope = rows[i//36]
            z = (v.z-origin.z)*1000
            front = min(1, max(0, (z+84)/210))
            v.y += slope*.001*front**1.42
            if height > 60 and i % 6 == 3:
                v -= .0010*(v-point(0, 38, 15)).normalized()
        return cage

    crown = cloth([
        (57, 17, 88, 110, 63), (64, 17, 89, 110, 55),
        (74, 17, 89, 109, 44), (84, 16, 87, 106, 34),
        (94, 15, 85, 102, 24), (102, 14, 81, 97, 16),
        (110, 12, 74, 89, 10), (116, 10, 65, 78, 5),
        (121, 9, 54, 64, 2), (125, 8, 41, 47, 1),
        (127, 8, 24, 28, 0), (128, 8, 7, 9, 0)
    ])
    hiker_uv.crown(put("cap", crown, "cap", "cap"))
    for i in range(3, 36, 6):
        angle = math.tau*i/36
        across = V((math.sin(angle), 0, math.cos(angle)))
        path = [(v, .00115, .0011) for v in crown.verts[i::36]]
        put(f"seam.{i}", loft(path, across, sides=5),
            "cap_dark", "cap", sweep=5)

        # A stitched eyelet in each panel. Use a dark backing material
        # so the pinhole stays in shade with any choice of cap colour.
        eye = crown.verts[8*36+i-3]
        normal = (eye-point(0, 18, 12)).normalized()
        vent = loft([(eye-.001*normal, .004, .004),
                     (eye+.001*normal, .0037, .0037),
                     (eye+.0014*normal, .002, .002)],
                    across, sides=8)
        put(f"vent.{i}", vent, "cap_dark", "cap", sweep=8)

    band = cloth([(53, 17, 87, 109, 62), (55, 17, 89, 111, 63),
                  (59, 17, 89, 111, 62), (62, 17, 88, 110, 60)])
    put("band", band, "cap_dark", "cap", sweep=36)
    stud = blob(point(0, 128, 8), (.010, .005, .010), 12, 5)
    hiker_uv.facets(put("cap_stud", stud, "cap_dark", "cap"))
    put("adjuster", slab(point(0, 3, -95), (.046, .010, .004)),
        "strap", "cap")
    put("adjuster_buckle", slab(point(12, 3, -99), (.012, .012, .003)),
        "buckle", "cap")

    # The peak bends both ways, rising in the middle and curling up a
    # little at the edge. Sewn parallel rows follow the rounded front.
    def visor(u, t):
        x = u * (78+2*t)
        z = 72 - 12*u*u + t*(117-24*u*u-29*u**8)
        y = 55 - 8*t + 1.6*math.sin(5.5*t) - 31*u*u + 7*t**8
        return point(x, y, z)

    brim = Cage()
    n = 23
    for t, lift in ((0, 3), (.25, 3), (.5, 3), (.73, 3), (.84, 3),
                    (.93, 3), (.985, 3), (1, 1.5), (1, -1.5), (.985, -3),
                    (.93, -3), (.84, -3), (.73, -3), (.5, -3),
                    (.25, -3), (0, -3)):
        for i in range(n):
            u = 2*i/(n-1)-1
            brim.verts.append(visor(u, t)+UP*(lift*.001))
            j = len(brim.verts)-1
            if j >= n and i:
                brim.faces.append([j-n-1, j-1, j, j-n])
    for i in range(7):
        a, b = i*n, (14-i)*n
        end = [a, a+n, b, b+n]
        brim.faces.append(end[::-1])
        brim.faces.append([k+n-1 for k in end])
    hiker_uv.visor(put("brim", brim, "cap", "cap"), n)
    for i, t in enumerate((.84, .93)):
        path = [(visor(2*j/(n-1)-1, t)+UP*.00305, .00055, .0006)
                for j in range(1, n-1)]
        put(f"topstitch.{i}", loft(path, UP, sides=4),
            "cap_dark", "cap", sweep=4)
    # Fit the emblem over the curved crown.
    fabric = BVHTree.FromPolygons(crown.verts, crown.faces)
    badge = Cage()
    for i in range(-4, 5):
        h = abs(i)
        for x, y in ((4.2*i, 96-4.4*h), (6.6*i, 107-7*h)):
            p, n, _, _ = fabric.ray_cast(point(x, y, 170), -FORWARD)
            badge.verts.append(p+n*.0024)
        if i > -4:
            j = len(badge.verts)-4
            badge.faces.append([j, j+2, j+3, j+1])
    put("badge", badge, "ivory", "cap")


def skate(build, side, tag):
    """High-cuff hockey skate, bound to the same ankle as a trail boot.

    Keep 77 mm between the sole and the belly of the rocker, as in
    skate_runner in avatar.hh. Only the steel touches the ice.
    """
    x = .11 * side

    def put(name, cage, colour, bevel=0, bone="foot"):
        if colour == "merino":
            hiker_uv.fabric(cage, 10 if name == "rib" else 12)
        obj = build.part(f"skate_{name}.{tag}", cage, colour, [f"{bone}.{tag}"],
                         levels=0, bevel=bevel)
        obj["hiker_group"] = "skates"
        obj.hide_render = True
        obj.hide_set(True)

    def shell(name, rows, colour, sides=12, power=.68):
        put(name, profile([(y, x, z, w, d) for y, z, w, d in rows],
                          sides, power), colour)

    # Fitted wool under the player's own shirt and shorts. The cuffs
    # stand proud at the wrists and shins, the rest uses the existing
    # arm, glove and leg weights (figure.cc) so no second skin can clip.
    j = SIDES[side]
    w = j["wrist"]
    along = (w-j["elbow"]).normalized()
    across = along.cross(RIGHT).normalized()
    for name, colour, rings in [
        ("rib", "merino", [(-.030, .034), (-.025, .042), (.004, .043),
                           (.012, .038)]),
        ("binding", "lace", [(-.014, .043), (-.006, .044)]),
    ]:
        put(name, loft([(w+along*h, r, .9*r) for h, r in rings],
                       across, sides=10), colour, bone="forearm")
    for name, y, width, colour in [
        ("gaiter", .235, .053, "merino"),
        ("stripe", .255, .010, "nylon"),
        ("piping", .274, .006, "ice_blue"),
    ]:
        rings = [(h, x, -.013, r, r*1.08) for h, r in
                 ((y, .057), (y+width, .058))]
        if name == "gaiter":
            rings = [(.204, x, -.012, .061, .070),
                     (.223, x, -.014, .061, .067),
                     (.243, x, -.013, .055, .061),
                     (.283, x, -.013, .056, .061),
                     (.29, x, -.013, .049, .056)]
        put(name, profile(rings), colour, bone="shin")

    # Roll the sole under at the toe. Separate heel and toe towers
    # taper down from the rivet plates, leaving daylight in the arch.
    shell("outsole", [(.000, .048, .057, .137), (.005, .051, .065, .145),
                      (.017, .051, .066, .146), (.021, .051, .062, .144)],
          "carbon", 16)
    shell("heel", [(-.054, -.034, .012, .032), (-.044, -.037, .016, .035),
                   (-.016, -.041, .023, .034), (-.008, -.036, .043, .048),
                   (.006, -.035, .051, .050)], "nylon", 10)
    shell("toe", [(-.054, .123, .012, .038), (-.044, .128, .015, .040),
                  (-.019, .137, .021, .038), (-.008, .124, .041, .056),
                  (.006, .112, .054, .071)], "nylon", 10)
    shell("holder", [(-.057, .051, .008, .122),
                     (-.051, .051, .013, .124),
                     (-.043, .051, .014, .120),
                     (-.039, .05, .011, .108)], "nylon", 12, .39)

    def runner(name, rows, colour):
        # Paired rings give a thin flat side and a rounded leading edge.
        cage = Cage()
        for z, low, high, width in rows:
            n = len(cage.verts)
            for dx, y in ((-width, low), (width, low),
                          (width, high), (-width, high)):
                cage.verts.append(V((x + dx, y, z)))
            if n:
                for i in range(4):
                    a, b = n + i, n + (i + 1) % 4
                    cage.faces.append([a-4, b-4, b, a])
        cage.faces += [[3, 2, 1, 0], list(range(n, n+4))]
        put(name, cage, colour)

    rocker = [(-.095, -.047, -.038), (-.084, -.060, -.033),
              (-.066, -.071, -.038), (-.032, -.076, -.046),
              (.019, -.077, -.047), (.087, -.077, -.047),
              (.13, -.075, -.045), (.162, -.066, -.034),
              (.181, -.047, -.030), (.1815, -.029, -.027)]
    runner("blade", [(z, y, top, .0032) for z, y, top in rocker], "steel")
    runner("edge", [(z, y, y + .004, .0036) for z, y, _ in rocker[:-1]],
           "ice_blue")

    # Firm quarter panels, a capped toe and a flared, padded ankle.
    shell("upper", [(.016, .052, .063, .142), (.056, .054, .067, .144),
                    (.078, .050, .067, .135), (.091, .036, .062, .115),
                    (.121, .006, .061, .095), (.167, -.005, .064, .084),
                    (.201, -.010, .066, .082)], "carbon", 16)
    shell("guard", [(.015, .148, .053, .049), (.033, .144, .065, .058),
                    (.061, .144, .062, .057), (.075, .14, .060, .051),
                    (.082, .133, .052, .043)], "graphite", 12, .78)
    shell("cuff", [(.171, -.01, .066, .084), (.193, -.012, .072, .085),
                   (.207, -.012, .072, .084), (.218, -.013, .063, .074)],
          "graphite")
    shell("piping", [(.171, -.009, .067, .084), (.18, -.01, .069, .086)],
          "lace")
    put("tendon", slab(V((x, .205, -.091)), (.038, .054, .011),
                       (RIGHT, V((0, .978, -.21)), V((0, .21, .978)))),
        "carbon", .009)
    put("heel_flash", slab(V((x, .239, -.110)), (.032, .007, .003)),
        "ice_blue", .002)
    put("tongue", slab(V((x, .162, .086)), (.038, .079, .014),
                       (RIGHT, V((0, .96, -.28)), V((0, .28, .96)))),
        "graphite", .009)

    # Two swept flashes on each quarter read against dark ice. The
    # forward eyelets step up over the tongue, with laces on top.
    for sign in (-1, 1):
        for j, colour in enumerate(("ice_blue", "nylon")):
            path = [(V((x + sign * dx, y - .021 * j, z)), w, .0035)
                    for dx, y, z, w in [(.063, .165, -.059, .005),
                                       (.066, .12, -.002, .010),
                                       (.065, .089, .054, .008),
                                       (.064, .078, .095, .002)]]
            put(f"flash.{sign}.{j}", loft(path, UP, sides=5), colour)
        points = [(.093, .135), (.116, .11), (.14, .097), (.165, .089),
                  (.19, .083), (.212, .074)]
        for j, ((y, z), (yy, zz)) in enumerate(zip(points, points[1:])):
            put(f"lace.{sign}.{j}", loft([
                (V((x - sign*.045, y, z-.010)), .004, .004),
                (V((x, (y+yy)*.5, (z+zz)*.5+.015)), .004, .004),
                (V((x + sign*.045, yy, zz-.010)), .004, .004),
            ], UP, sides=5), "nylon")
        for j in (0, 3, 4):
            y, z = points[j]
            put(f"eyelet.{sign}.{j}",
                slab(V((x + sign*.044, y, z-.011)), (.007, .008, .005)),
                "steel")


def touring_ski(build, side, tag):
    """Cambered touring ski, cable binding and moulded two-buckle boot.

    The foot frame owns the whole assembly. The base under the boot is
    42 mm below its sole, matching ski_base in avatar.hh. The curved tips
    turn up and narrow, the tail has a small rise for backing out.
    """
    x = .11 * side

    def put(name, cage, colour, bevel=0, bone="foot"):
        if colour == "merino":
            hiker_uv.fabric(cage, 12)
        obj = build.part(f"tour_{name}.{tag}", cage, colour, [f"{bone}.{tag}"],
                         levels=0, bevel=bevel)
        obj["hiker_group"] = "skis"
        obj.hide_render = True
        obj.hide_set(True)

    def shell(name, rows, colour, sides=12, power=.66):
        put(name, profile([(y, x, z, w, d) for y, z, w, d in rows],
                          sides, power), colour)

    def box(name, dx, y, z, width, height, depth, colour, bevel=.002):
        put(name, slab(V((x+dx, y, z)), (width, height, depth)),
            colour, bevel)

    # Longitudinal stations: distance, half-width, lift, core thickness.
    # A shallow camber disappears under the weight of the skier.
    shape = [
        (-.792, .039, .035, .006), (-.784, .053, .029, .007),
        (-.736, .059, .012, .008), (-.664, .059, .002, .009),
        (-.59, .058, .0, .011), (-.45, .055, .0, .012),
        (-.26, .051, .0, .014), (-.10, .049, .0, .017),
        (.22, .050, .0, .017), (.36, .053, .0, .015),
        (.54, .058, .0, .013), (.66, .062, .0, .011),
        (.78, .066, .002, .010), (.845, .068, .010, .009),
        (.91, .067, .031, .008), (.96, .059, .062, .007),
        (.996, .042, .099, .006), (1.013, .020, .123, .006),
        (1.016, .006, .128, .006),
    ]

    def strip(name, colour, rows):
        cage = Cage()
        for z, low, high, width in rows:
            n = len(cage.verts)
            for dx, y in ((-width, low), (width, low),
                          (width, high), (-width, high)):
                cage.verts.append(V((x + dx, y-.042, z)))
            if n:
                for i in range(4):
                    a, b = n + i, n + (i + 1) % 4
                    cage.faces.append([a-4, b-4, b, a])
        cage.faces += [[3, 2, 1, 0], list(range(n, n+4))]
        put(name, crease(cage, lambda i: i % 4 if i < n else i), colour)

    strip("edge", "steel", [(z, h, h+.003, w)
                             for z, w, h, _ in shape])
    strip("base", "carbon", [(z, h+.0002, h+.0031, w-.004)
                             for z, w, h, _ in shape])
    strip("sidewall", "lace", [(z, h+.0029, h+t, w-.001)
                                 for z, w, h, t in shape])
    strip("deck", "carbon", [(z, h+t-.001, h+t+.002, w-.002)
                              for z, w, h, t in shape])
    # Enamel graphics following the rocker. The single broken stripe
    # reads even at chase distance, from the front and from behind.
    for i, (start, end, colour, fraction) in enumerate([
        (0, 3, "lace", .88), (3, 4, "ivory", .88), (4, 5, "ice_blue", .88),
        (5, 6, "ice_blue", .29), (9, 10, "ice_blue", .29),
        (10, 12, "ice_blue", .88), (12, 13, "ivory", .88),
        (13, 17, "lace", .88),
    ]):
        strip(f"flash.{i}", colour,
              [(z, h+t+.0015, h+t+.003, w*fraction)
               for z, w, h, t in shape[start:end+1]])

    # Raise the sole on a rail, with a bright toe lock, heel lever,
    # two open jaws and a steel pivot on the outside of each cuff.
    box("rail", 0, -.014, .04, .037, .011, .196, "graphite", .005)
    for n, z, colour in [("heel", -.127, "carbon"),
                         ("toe", .207, "nylon")]:
        box(n, 0, .006, z, .043, .026, .035, colour, .008)
        box(n+"_lock", 0, .033, z, .030, .006, .029, "lace")
    box("lever", 0, .050, -.146, .025, .017, .011, "steel")
    for d in (-1, 1):
        box(f"claw.{d}", .042*d, .021, .190, .009, .019, .026, "steel")
        box(f"pin.{d}", .061*d, .105, -.003, .005, .012, .012, "steel")
    shell("tread", [(-.004, .052, .061, .139), (.003, .052, .067, .143),
                    (.020, .052, .067, .144)], "carbon")
    shell("shell", [(.017, .052, .068, .142), (.043, .050, .068, .144),
                    (.076, .040, .064, .129), (.095, .013, .064, .097),
                    (.120, .004, .062, .075)], "nylon", 14)
    shell("cuff", [(.085, .002, .066, .082), (.14, .011, .068, .083),
                   (.211, .025, .071, .078), (.225, .029, .070, .075)],
          "graphite")
    shell("liner", [(.205, .019, .066, .077), (.237, .017, .067, .073),
                    (.248, .012, .052, .060)], "merino")
    for i, (y, z, w, d) in enumerate([(.078, .041, .066, .132),
                                      (.15, .014, .071, .085),
                                      (.194, .024, .072, .082)]):
        shell(f"strap.{i}", [(y-.009, z, w, d), (y+.009, z, w, d)],
              "lace" if i == 2 else "carbon", 12)
        box(f"lever.{i}", side*.051, y, z+.052, .016, .007, .029, "steel")
    put("gaiter", profile([(.180, x, -.01, .056, .064),
                           (.225, x, -.01, .061, .063),
                           (.292, x, -.01, .052, .057)]), "merino", bone="shin")
    put("band", profile([(.254, x, -.01, .058, .064),
                         (.272, x, -.01, .057, .063)]), "lace", bone="shin")


def lower_body(build):
    # A close-fitting yoke joins both legs. Leave the leg cuffs free of
    # the knee so a high step never stretches the pocket across the joint.
    seat = profile([
        (.822, 0, -.009, .093, .074), (.848, 0, -.008, .153, .103),
        (.878, 0, -.005, .180, .124), (.907, 0, -.003, .191, .132),
        (.935, 0, -.002, .190, .135), (.965, 0, 0, .185, .129),
        (1.004, 0, 0, .175, .119), (1.033, 0, 0, .168, .113)
    ], 24, .86)
    build.part("seat", hiker_uv.fabric(seat, 24, pieces=2), "denim",
               ["pelvis"], levels=0)

    for s, tag in TAGS:
        def piece(name, cage, colour, bones=None, bevel=0):
            return build.part(f"{name}.{tag}", cage, colour, bones or [thigh],
                              levels=0, bevel=bevel)

        thigh, shin, foot = f"thigh.{tag}", f"shin.{tag}", f"foot.{tag}"
        x = .102 * s

        def leg(rows, sides=12, power=.93):
            return profile([(y, x + s * dx, z, w, d)
                            for y, dx, z, w, d in rows], sides, power)

        shorts = leg([
            (.667, .004, .008, .076, .086), (.704, .004, .008, .080, .092),
            (.741, .003, .007, .084, .097), (.776, .001, .007, .090, .104),
            (.811, 0, .006, .094, .111), (.841, 0, .003, .100, .117),
            (.871, -.002, 0, .103, .124), (.91, -.004, -.002, .102, .129),
            (.97, -.01, -.003, .092, .120), (1.004, -.017, -.004, .085, .106)
        ], 16, .83)
        for i, v in enumerate(shorts.verts):
            if 3 <= i//16 <= 6:
                v.y += s * (v.x-x) * .19 + v.z * .09
            if i//16 >= 6 and abs(v.x) < .02:
                v.x = .001 * s
        # The pocket moves with the curved panel it is sewn to.
        # Let both follow the thigh as far up as the seat.
        def panel(name, fabric, paint):
            build.part(f"{name}.{tag}", fabric, paint, [thigh, "pelvis"],
                       levels=0, blend=lambda v: min(1, max(0, (v.y-.77)/.19)))

        panel("shorts", hiker_uv.fabric(shorts, 16, pieces=2), "denim")
        hem = leg([
            (.663, .004, .008, .079, .091),
            (.668, .004, .008, .082, .094),
            (.694, .004, .007, .083, .095),
            (.700, .004, .007, .082, .093)
        ], 16, .83)
        for v in hem.verts:
            v.y += .035*(.08-s*(v.x-x)) - .037*v.z
        piece("short_hem", hiker_uv.fabric(hem, 16, pieces=2), "denim_dark")
        surface = BVHTree.FromPolygons(shorts.verts, shorts.faces)

        def raised(name, panel_rows, paint):
            # Sweep a round-cornered patch up the leg. The inner
            # surface sits just below the denim at the seam.
            fabric = profile([(y, 0, .013, d, w)
                              for y, w, d in panel_rows], 20, .45)
            for p in fabric.verts:
                point, _, _, _ = surface.ray_cast(V((s*.31, p.y, p.z)),
                                                  -RIGHT*s)
                p.x += point.x + .003*s
            hiker_uv.fabric(fabric, 20, seam=10 if s > 0 else 0)
            panel(name, fabric, paint)

        raised("cargo", [
            (.709, .047, .004), (.712, .057, .006), (.719, .063, .007),
            (.739, .065, .008), (.803, .065, .010), (.836, .060, .009)
        ], "denim")
        raised("flap", [
            (.798, .054, .012), (.803, .064, .013),
            (.829, .065, .012), (.836, .056, .010)
        ], "denim_dark")
        edge, _, _, _ = surface.ray_cast(V((s*.31, .816, .013)), -RIGHT*s)
        panel("stud", blob(edge + RIGHT*s*.016, (.004, .006, .006), 6, 4),
              "buckle")
        # Stagger the two heads of the calf. The medial belly hangs
        # lower, the front has a narrow tibial ridge and a flat patella.
        calf = leg([
            (.111, .008, -.008, .041, .048),
            (.210, .009, -.012, .041, .045),
            (.248, .009, -.014, .043, .048),
            (.281, .008, -.018, .046, .052),
            (.323, .005, -.021, .051, .059),
            (.365, .004, -.023, .059, .069),
            (.392, .003, -.021, .063, .074),
            (.418, .002, -.016, .063, .071),
            (.443, .001, -.006, .060, .063),
            (.469, .001, .002, .056, .060),
            (.486, .001, .008, .054, .059),
            (.503, .001, .012, .056, .061),
            (.518, .001, .013, .059, .064),
            (.537, -.001, .013, .061, .065),
            (.553, -.002, .013, .061, .065),
            (.574, -.003, .010, .063, .069),
            (.607, -.004, .008, .068, .075),
            (.663, -.003, .005, .073, .082),
            (.705, -.002, .001, .071, .079),
        ], 16, .94)
        for v in calf.verts:
            side = s * (v.x-x)
            if .26 < v.y < .46:
                v.y += side * .30
                if v.z > .012:
                    # Anterior crest of the tibia and the tibialis.
                    v.z += .009 * math.exp(-((side-.006)/.022)**2)
                if v.z < -.042:
                    v.z += .010 * math.exp(-((side-.007)/.020)**2)
                    v.z -= .006 * math.exp(-((side+.018)/.04)**2)
            elif .465 < v.y < .58 and v.z > .034:
                # The patella forms a small raised plane and its
                # tendon dips below the head of the shin.
                kneecap = ((v.y-.522)/.030)**4 + (side/.029)**2
                v.z += .004 * math.exp(-kneecap)
                v.z -= .001 * math.exp(-((v.y-.487)/.012)**2)
            if .55 < v.y < .64:
                v.y += side * .22
                v.x -= s*.006*math.exp(-((v.y-.582)/.03)**2
                                       - ((side+.051)/.029)**2)

        # A distance weight snaps from one bone to the other at the
        # ridge of the knee. Spread the bend over the quadriceps tendon
        # and the top of the shin, keeping the calf and cuff rigid.
        def knee_weight(p):
            t = min(1, max(0, (p.y-.382)/.256))
            return t*t*(3-2*t)

        build.part(f"calf.{tag}", calf, "skin", [shin, thigh],
                   levels=0, blend=knee_weight)
        # Hiking socks travel with the boots. A deep skating stride
        # would push the cream sock through the carbon quarter.
        build.group = "boots"
        # Bunch the wool against the rim of the boot. Leave a slightly
        # different crease on each leg but keep the band even.
        sock = leg([
            (.095, .008, -.006, .048, .052),
            (.185, .008, -.006, .051, .056),
            (.198, .008, -.008, .053, .057),
            (.206, .008, -.010, .055, .061),
            (.217, .008, -.011, .051, .056),
            (.230, .008, -.012, .055, .061),
            (.237, .008, -.013, .054, .060),
            (.246, .008, -.014, .049, .055),
            (.251, .008, -.014, .054, .060),
            (.258, .008, -.015, .055, .061),
            (.271, .008, -.015, .055, .061),
            (.278, .008, -.015, .054, .060),
            (.281, .008, -.015, .049, .055)
        ], 14)
        for i, v in enumerate(sock.verts):
            if 2 <= i//14 <= 7:
                v.y += (.006+s*.002)*math.sin(.88*i+1.6*s)
            if i//14 >= 8:
                v.y += .041*v.z
        piece("sock", hiker_uv.fabric(sock, 14), "wool", [shin])
        stripe = leg([
            (.258, .008, -.015, .0558, .0618),
            (.263, .008, -.015, .0558, .0618)
        ], 14)
        for v in stripe.verts:
            v.y += .041*v.z
        piece("sock_stripe", hiker_uv.fabric(stripe, 14), "jacket_dark",
              [shin])

        skate(build, s, tag)
        touring_ski(build, s, tag)
        # Ankle boots with a raised toe box, contrasting welt, tread,
        # bellows tongue and crossed laces. Sole matches the IK pivots.
        x = .11*s
        def boot(name, rows, colour):
            # The sole turns up past the last tread. Leave both
            # contact patches on the ground through the roll.
            cage = profile([(y, x, z, w, d) for y, z, w, d in rows], 16, .69)
            for p in cage.verts:
                p.y += .009 * max(0, (p.z-.134)/.068)**2
            if colour in ("welt", "leather"):
                hiker_uv.fabric(cage, 16, seam=4)
            piece(name, cage, colour, [foot])

        boot("sole", [(.003, .054, .061, .141), (.012, .054, .066, .147),
                      (.024, .054, .067, .147)], "sole")
        boot("welt", [(.021, .054, .068, .148), (.041, .054, .068, .148),
                      (.047, .054, .064, .144)], "welt")
        boot("boot", [(.04, .055, .064, .144), (.064, .055, .064, .141),
                      (.083, .051, .063, .134), (.094, .034, .061, .116),
                      (.114, .012, .058, .092), (.143, -.003, .059, .076),
                      (.185, -.008, .059, .07)], "leather")
        boot("ankle", [(.149, -.007, .061, .076), (.157, -.007, .066, .076),
                       (.184, -.007, .066, .074), (.193, -.007, .057, .066)],
             "sole")
        piece("tongue", slab(V((x, .150, .066)), (.035, .060, .012),
                             (RIGHT, V((0, .92, -.39)), V((0, .39, .92)))),
              "strap", [foot], bevel=.008)
        piece("pull", slab(V((x, .153, -.081)), (.014, .055, .007)),
              "welt", [foot], bevel=.005)
        for i in range(5):
            piece(f"tread.{i}", slab(V((x, .009, -.054 + i*.054)),
                                     (.064, .009, .017)), "sole", [foot])
        for i in range(3):
            y, z = .111 + .021*i, .106 - .014*i
            for sign in (-1, 1):
                piece(f"eyelet.{i}.{sign}",
                      blob(V((x+sign*.046, y+.005, z-.012)), (.006,)*3, 6, 4),
                      "buckle", [foot])
                piece(f"lace.{i}.{sign}", loft([
                    (V((x - sign*.047, y-.011, z-.007)), .005, .005),
                    (V((x, y, z+.012)), .005, .005),
                    (V((x + sign*.047, y+.011, z-.019)), .005, .005),
                ], UP, sides=5), "lace", [foot])
        build.group = "legs"


def seam(rail, width=.00135, rise=.00065, loop=False):
    """Turned stitching following a panel's own rails and normals."""
    line = Cage()
    n = len(rail)
    for i, (p, outside) in enumerate(rail):
        prev = i-1 if loop or i else i
        nxt = (i+1) % n if loop or i+1 < n else i
        tangent = (rail[nxt][0] - rail[prev][0]).normalized()
        lateral = tangent.cross(outside).normalized()
        axis = lateral.cross(tangent)
        inset = p - axis*.00024
        line.verts.extend([inset - lateral*width, p + axis*rise,
                           inset + lateral*width])
    for i in range(n if loop else n-1):
        a, b = 3*i, 3*((i+1) % n)
        line.faces.extend([[a, a+1, b+1, b], [a+1, a+2, b+2, b+1]])
    line.chart = lambda obj: hiker_uv.ribbon(obj, loop)
    return line


def shirt_button(centre, normal, radius):
    """Shallow ivory dish with a raised rim and a four-hole inset."""
    normal = normal.normalized()
    side = UP.cross(normal).normalized()
    up = normal.cross(side)
    shell = Cage()
    for r, z in ((.8, -1.6), (1, -.7), (1, .9), (.89, 1.7),
                 (.7, 1.6), (.59, .66)):
        base = len(shell.verts)
        for i in range(12):
            a = math.tau*i/12
            along = side*math.cos(a) + up*math.sin(a)
            shell.verts.append(centre + along*(radius*r) + normal*(z*.001))
            if base:
                j, k = base+i, base+(i+1) % 12
                shell.faces.append([j-12, k-12, k, j])
    shell.faces += [list(reversed(range(12))), list(range(base, base+12))]
    holes = Cage()
    for dx in (-1, 1):
        for dy in (-1, 1):
            c = centre + (side*dx+up*dy)*(.226*radius) + normal*.00082
            first = len(holes.verts)
            for i in range(6):
                a = math.tau*i/6
                along = side*math.cos(a) + up*math.sin(a)
                holes.verts.append(c + along*(.138*radius))
            holes.faces.append(list(range(first, first+6)))
    return shell, holes


def binding(path, widths, overlap=0):
    """The two sides of a pressed placket, with the turned edge visible.
    Follow a sloping button line up the shirt and into the open collar.
    """
    strip = Cage()
    seams = [[], []]
    shape = ((-1, -.002), (-.98, 0), (-.87, .0011), (-.75, .001),
             (.75, .001), (.87, .0011), (.98, 0), (1, -.002),
             (.95, -.004), (-.95, -.004))
    n = len(shape)
    for i, p in enumerate(path):
        before, after = path[max(0, i-1)], path[min(len(path)-1, i+1)]
        up = (after-before).normalized()
        across = up.cross(FORWARD).normalized()
        normal = across.cross(up)
        for t, rise in shape:
            strip.verts.append(p + normal*rise + across*(t*widths[i]))
        for side in (-1, 1):
            j = 0 if side < 0 else 1
            q = p + normal*.001 + across*(side*widths[i]*.72)
            seams[j].append((q, normal))
        if i:
            for j in range(n):
                a, b = i*n+j, i*n+(j+1) % n
                strip.faces.append([a-n, b-n, b, a])
    start = n*(len(path)-1)
    strip.faces += [list(reversed(range(n))), list(range(start, start+n))]
    if overlap:
        hidden = 0 if overlap > 0 else 1
        start, normal = seams[hidden][1]
        q, _ = seams[hidden][2]
        seams[hidden] = [(start.lerp(q, .60), normal)] + seams[hidden][2:]
    stitches = [seam(rail, .00086, .00050) for rail in seams]
    return hiker_uv.fabric(strip, n, seam=9), stitches


def draped_rows(rows, density):
    """Keep the original tailored stations for the embroidered trim,
    adding weft lines to resolve the valleys of the folds."""
    expanded, indices = [], []
    for i, a in enumerate(rows):
        indices.append(len(expanded))
        b = rows[min(i+1, len(rows)-1)]
        n = density(i)
        for k in range(n):
            expanded.append(tuple(x+(y-x)*(k/n) for x, y in zip(a, b)))
    return expanded, indices


def fold(distance, width):
    """A narrow valley and a broader lip turned over it."""
    u = distance/width
    return math.exp(-(u-.42)**2) - .74*math.exp(-2.2*(u+.77)**2)


def gather(p):
    # A few long folds from the side seam towards the fly. Unlike a
    # corrugated surface these are driven by their ends. They start
    # under the strap, fan out over the ribs and turn at the placket.
    x = abs(p.x)
    t = min(1., x/.18)
    bias = .009*math.sin(21*p.x) + .006*math.sin(31*p.x+42*p.y)*t
    y = p.y-bias
    reach = min(1., max(0., (x-.012)/.066))
    if p.z < 0:
        reach *= max(.26, 1 + 6*p.z)
        y -= .28*p.z
    offset = (
        .005*fold(y-1.279+.054*t, .021) +
        .007*fold(y-1.196-.042*t, .020) +
        .009*fold(y-1.132-.065*t+.026*t*t, .016) +
        .004*fold(y-1.091-.043*t, .013) +
        .012*fold(y-1.074+.028*t, .018) +
        .005*fold(y-1.005-.019*t, .017)
    )
    if x > .145:
        reach *= 1-.34*min(1., (x-.145)/.037)
    direction = V((p.x*.76, 0, p.z)).normalized()
    p += direction*(reach*offset)
    # The upper row stretches from the keeper towards the open collar.
    if p.z > .05 and p.y > 1.24:
        tug = fold(y-1.378+.051*t, .023)
        p.z += reach*.003*tug
        p.z -= .003*math.exp(-((x-.091)/.012)**2 -
                            ((p.y-1.38)/.08)**2)


def shirt_model(build):
    # The loose front hangs from the lower ribs. Keep the back straight
    # under the pack, with just enough ease to clear the waistband.
    part = build.part
    trunk = ["pelvis", "spine", "chest"]
    # Height, half width, and separate front and back depths. Cut the
    # placket from the front measurements so it follows every fold.
    rows = [
        (.957, .194, .147, .144), (.964, .194, .147, .144),
        (.989, .192, .144, .143), (1.016, .189, .142, .141),
        (1.042, .187, .138, .140), (1.073, .186, .135, .139),
        (1.096, .184, .134, .138), (1.117, .182, .134, .138),
        (1.141, .181, .134, .139), (1.167, .181, .133, .139),
        (1.196, .183, .133, .140), (1.224, .186, .133, .141),
        (1.253, .191, .134, .141), (1.286, .196, .136, .142),
        (1.320, .202, .138, .143), (1.355, .206, .139, .144),
        (1.380, .211, .137, .144), (1.430, .216, .126, .141),
        (1.474, .214, .102, .120), (1.502, .175, .090, .108),
        (1.525, .123, .074, .082), (1.533, .080, .064, .064),
    ]
    n = 64
    fabric, marks = draped_rows(
        rows, lambda i: 3 if 2 <= i <= 12 else 2 if 13 <= i <= 16 else 1)
    shirt = profile([(y, 0, (f-b)/2, w, (f+b)/2)
                     for y, w, f, b in fabric], n, .84)
    for i, p in enumerate(shirt.verts):
        row = i//n
        x = abs(p.x)
        if row <= 2:
            # The shirt splits over the fly and curves up at the pockets.
            flare = x / .194
            weight = 1 if row < 2 else .25
            p.y += .017 * flare**2 * weight
            if p.z > .05:
                p.y += (.049 * max(0, 1-x/.029) -
                        .019 * max(0, 1-abs(x-.064)/.101)) * weight
            else:
                p.y -= .009 * (1-flare) * weight
        elif row <= marks[17]:
            gather(p)
        elif p.z > 0:
            opening = max(0, 1-x/.088)
            p.y -= opening * (row-marks[17]) * .021
        # Depress the shoulder and outer rib cage under the straps.
        if p.y > 1.24 and p.z > .04:
            line = .13 + .012 * math.sin(22*(p.y-1.18))
            p.z -= .006 * math.exp(-((x-line)/.030)**2)
        if row >= marks[18]:
            # The yoke fills out the hollows between the sleeve
            # cap and the inner edge of the shoulder straps.
            fill = math.exp(-((x-.144)/.049)**2)
            if p.z > .02:
                p.z += .011 * fill
            elif p.z < -.02:
                p.z -= .003 * fill
            if p.y > 1.503:
                p.y -= .003 * math.exp(-((x-.126)/.032)**2)

    # The hem and outer seams share the shirt's vertices as guides.
    # Cloth simulation and the torso rig move both pieces together.
    def cloth(name, cage, colour="jacket"):
        part(name, cage, colour, trunk, levels=0, sharpness=4)

    def edge(i):
        p = shirt.verts[i]
        return p, V((p.x*.76, 0, p.z)).normalized()

    cloth("hem", seam([edge(i+n) for i in range(n)], loop=True), "jacket_dark")
    for j in (0, n//2):
        rail = [edge(j+n*i) for i in range(2, marks[16])]
        cloth(f"underarm.{j}", seam(rail, .0019, .0011), "jacket_dark")
    yoke = [edge(i+n*marks[17]) for i in range(1, n//2)]
    cloth("yoke", seam(yoke, .0018, .0011), "jacket_dark")
    shirt.faces.pop(-2)
    crease(shirt, lambda i: i//n == 0)
    cloth("shirt", hiker_uv.fabric(shirt, n, pieces=2))
    front = [V((0, .994, .151)), V((0, 1.000, .148))]
    for y, _, depth, _ in rows[3:18]:
        front.append(V((0, min(y, 1.427), depth+.003)))
    strip, edges = binding(front, [.014]*len(front))
    cloth("placket", strip)
    for i, cage in enumerate(edges):
        cloth(f"placket_stitch.{i}", cage, "jacket_dark")
    for k in (2, 5, 9, 12, 15):
        p, q = front[k], front[k+1]
        normal = RIGHT.cross(q-p).normalized()
        button, holes = shirt_button(p + normal*.0021, normal, .0071)
        cloth(f"button.{k}", button, "button")
        cloth(f"holes.{k}", holes, "ink")

    # A single turned collar. The upper fold hugs the neck. Each
    # lower edge fans out over the shoulder and runs to a pointed
    # corner. Give the stand, the fold and the ends real thickness.
    cut = [
        # Neck edge, turned edge, rolled fullness in between.
        ((.045, 1.519, .079), (.052, 1.489, .118), .004),
        ((.047, 1.521, .077), (.062, 1.469, .124), .005),
        ((.050, 1.523, .074), (.073, 1.456, .126), .006),
        ((.053, 1.525, .071), (.083, 1.447, .127), .007),
        ((.056, 1.527, .067), (.089, 1.445, .126), .008),
        ((.059, 1.530, .061), (.093, 1.451, .124), .009),
        ((.063, 1.533, .054), (.097, 1.463, .121), .010),
        ((.067, 1.537, .044), (.101, 1.478, .113), .010),
        ((.070, 1.541, .034), (.104, 1.490, .103), .009),
        ((.072, 1.545, .023), (.106, 1.500, .086), .007),
        ((.073, 1.551, .004), (.108, 1.511, .054), .006),
        ((.070, 1.557, -.017), (.113, 1.519, .002), .005),
        ((.061, 1.560, -.039), (.108, 1.519, -.046), .005),
        ((.047, 1.562, -.055), (.085, 1.518, -.076), .005),
        ((.024, 1.563, -.064), (.046, 1.516, -.089), .005),
        ((0, 1.564, -.068), (0, 1.516, -.094), .005)
    ]
    collar = Cage()
    rows = (0, .08, .27, .47, .67, .86, .96, 1)
    n = 2*len(cut)-1
    for side in (-1, 1):
        for t in rows:
            for i in range(1-len(cut), len(cut)):
                a, b, depth = cut[-1-abs(i)]
                p = V(a).lerp(V(b), t)
                p.x = -math.copysign(p.x, i)
                across = V((p.x, 0, p.z)).normalized()
                roll = depth*math.sin(math.pi*t)
                p += across*(roll + side*.0024)
                p.y += .004 * (1-t) * math.cos(2.4*t)
                collar.verts.append(p)
    layer = n*len(rows)
    for i in range(layer-n):
        if i % n < n-1:
            upper = [i, i+n, i+n+1, i+1]
            collar.faces += [upper[::-1], [k+layer for k in upper]]
    border = (list(range(0, layer, n)) + list(range(layer-n+1, layer)) +
              list(range(layer-n-1, 0, -n)) + list(range(n-2, -1, -1)))
    for a, b in zip(border, border[1:]):
        collar.faces.append([a, b, b+layer, a+layer])
    def collar_point(i):
        p = collar.verts[layer+i]
        return p, (p-collar.verts[i]).normalized()

    turned = [collar_point(i) for i in range(layer-3*n, layer-2*n)]
    part("collar_stitch", seam(turned, .0012, .00053), "jacket_dark",
         ["chest"], levels=0)
    binding_roll = [collar_point(i) for i in range(layer-2*n, layer-n)]
    part("collar_roll", seam(binding_roll, .0011, .00067), "jacket",
         ["chest"], levels=0)
    crease(collar, lambda i: i >= 2*(len(rows)-1)*(n-1))
    obj = part("collar", collar, "jacket", ["chest"], levels=0)
    hiker_uv.collar(obj, n, border, collar.pattern)

    for s, tag in TAGS:
        # The inside fold runs straight into the placket, keeping
        # the neckline open between the ends of the collar.
        path = [V((s*x, y, z)) for x, y, z in [
            (.000, 1.420, .129), (.006, 1.437, .128),
            (.015, 1.450, .125), (.024, 1.462, .121),
            (.033, 1.474, .116), (.039, 1.486, .108),
            (.043, 1.498, .099), (.045, 1.510, .085),
            (.047, 1.516, .076)
        ]]
        # Overlap the last open button under the left fold.
        if s < 0:
            path[0].z -= .004
            path[1].z -= .003
            path[2].z -= .001
        lapel, lines = binding(
            path, [.013]+[.014]*5+[.012, .010, .009], overlap=s)
        part("lapel."+tag, lapel, "jacket", ["chest"], levels=0)
        for i, cage in enumerate(lines):
            part(f"lapel_stitch.{i}.{tag}", cage, "jacket_dark", ["chest"],
                 levels=0)
        if s < 0:
            at = path[4] + FORWARD*.003
            button, holes = shirt_button(at, V((s*.19, .36, 1)), .0078)
            part("collar_button", button, "button", ["chest"], levels=0)
            part("collar_holes", holes, "ink", ["chest"], levels=0)
        else:
            slit = [path[4].lerp(p, .63) for p in (path[3], path[4], path[5])]
            part("buttonhole", seam([(p+FORWARD*.001, FORWARD) for p in slit],
                                    .0018, .00053), "jacket_dark",
                 ["chest"], levels=0)


def neckerchief(build):
    # A bias-cut square rolled up under the collar, tied a little to
    # one side. The two free tips bend out from under the knot.
    def cloth(name, path, ref, colour="kerchief", group="kerchief", n=8):
        cage = loft([(V(p), w, d) for p, w, d in path], ref, sides=n)
        obj = build.part(name, hiker_uv.fabric(cage, n), colour, ["chest"],
                         levels=0)
        obj["hiker_group"] = group
        obj.hide_render = True
        obj.hide_set(True)

    cloth("neckerchief", [
        ((-.024, 1.458, .126), .022, .016),
        ((-.043, 1.479, .104), .031, .021),
        ((-.064, 1.512, .064), .030, .021),
        ((-.079, 1.522, .002), .029, .015),
        ((-.055, 1.528, -.055), .026, .019),
        ((0, 1.531, -.068), .025, .019),
        ((.056, 1.526, -.054), .027, .020),
        ((.078, 1.522, .005), .028, .016),
        ((.064, 1.507, .078), .032, .019),
        ((.032, 1.488, .109), .029, .020),
        ((-.019, 1.456, .137), .020, .013)
    ], UP)
    cloth("kerchief_fold", [
        ((-.015, 1.469, .144), .009, .008),
        ((.031, 1.496, .121), .012, .012),
        ((.055, 1.509, .099), .010, .010),
        ((.074, 1.523, .067), .003, .005),
    ], UP, "kerchief_dark", n=6)
    cloth("knot", [
        ((-.036, 1.425, .140), .018, .013),
        ((-.033, 1.434, .141), .026, .021),
        ((-.026, 1.458, .141), .028, .022),
        ((-.022, 1.470, .141), .026, .023),
        ((-.020, 1.477, .141), .021, .016)
    ], RIGHT)
    cloth("tail.long", [
        ((-.033, 1.443, .141), .011, .005),
        ((-.046, 1.417, .143), .020, .007),
        ((-.052, 1.397, .145), .026, .006),
        ((-.050, 1.371, .153), .022, .006),
        ((-.059, 1.353, .165), .015, .005),
        ((-.066, 1.339, .169), .002, .003)
    ], RIGHT, group="tails")
    cloth("tail.short", [
        ((-.027, 1.443, .147), .010, .004),
        ((-.015, 1.425, .152), .015, .007),
        ((.006, 1.407, .155), .021, .006),
        ((.023, 1.389, .157), .016, .006),
        ((.035, 1.383, .161), .002, .003)
    ], RIGHT, group="tails")
    cloth("tail.stripe", [
        ((-.072, 1.369, .154), .002, .003),
        ((-.057, 1.364, .165), .003, .002),
        ((-.042, 1.362, .166), .003, .002),
        ((-.034, 1.359, .160), .002, .002),
    ], UP, "ivory", "tails", 6)


def arms(build):
    for s, tag in TAGS:
        j = SIDES[s]
        sh, el, wr = j["shoulder"], j["elbow"], j["wrist"]
        upper, fore, hand = (f"{b}.{tag}" for b in
                             ("upper_arm", "forearm", "hand"))

        def piece(name, cage, colour, bones=None, bevel=0):
            return build.part(f"{name}.{tag}", cage, colour, bones or [hand],
                              levels=0, bevel=bevel)

        down = (el-sh).normalized()
        # Run the cap of the sleeve up under the strap, turning the
        # cloth over the deltoid. The bias folds meet the rolled cuff.
        rows, marks = draped_rows([
            (y, s*x, 0, w, d) for y, x, w, d in [
                (1.257, .245, .058, .063),
                (1.265, .243, .064, .070),
                (1.282, .241, .065, .071),
                (1.307, .238, .067, .074),
                (1.335, .235, .066, .076),
                (1.370, .231, .071, .083),
                (1.399, .228, .072, .092),
                (1.430, .223, .074, .096),
                (1.453, .219, .074, .096),
                (1.474, .211, .071, .090),
                (1.490, .202, .065, .082),
                (1.502, .192, .064, .071),
                (1.510, .183, .058, .053),
                (1.513, .173, .047, .026),
            ]
        ], lambda i: 3 if 2 <= i <= 6 else 2 if 7 <= i <= 10 else 1)
        sides = 24
        sleeve = profile(rows, sides)
        for i, p in enumerate(sleeve.verts):
            ring = i//sides
            x = s*p.x
            if ring >= marks[7]:
                p.y -= .13*(x-.21)
                p.y -= .010*math.exp(-((x-.14)/.029)**2)
            if marks[2] <= ring <= marks[7]:
                # A rolled cuff gathers the loose cloth above it.
                # The upper fold runs from the armpit to the badge.
                width = (x-.218)*.85
                side = min(1., abs(p.z)/.057)
                y = p.y + .10*p.z + .002*s
                lift = (.008*fold(y-1.339+.30*width, .013)
                        + .006*fold(y-1.357-.52*width, .014)
                        + .005*fold(y-1.394-.60*width, .018))
                sleeve_normal = p - V((rows[ring][1], p.y, 0))
                p += sleeve_normal.normalized()*lift*(.72*side)
                p.y += .10*p.z*(1-(p.y-1.282)/.148)
        # Blend gradually out from the shirt. In particular pin the
        # fabric of the shoulder underneath the leather harness.
        def drape(p):
            x = max(0, (s*p.x-.133)/.133)
            y = max(0, (1.496-p.y)/.167)
            t = min(1, math.hypot(x, y))
            return t*t*(3-2*t)

        hiker_uv.fabric(sleeve, sides, seam=sides//2 if s > 0 else 0)
        build.part(f"sleeve.{tag}", sleeve, "jacket",
                   ["chest", upper], levels=0, blend=drape)

        def sleeve_line(label, lines):
            build.part(label+"."+tag, seam(lines, .00135, .0010),
                       "jacket_dark", ["chest", upper], levels=0, blend=drape)

        # The sleeve is set into a curved armhole. Trace the cap over
        # the deltoid and continue down the back of the arm.
        outside = 0 if s > 0 else sides//2
        rail = [(sleeve.verts[marks[13]*sides+sides//2-outside], UP)]
        for ring in range(marks[13], marks[2]-1, -1):
            p = sleeve.verts[ring*sides+outside]
            surface = V((s, max(0, (p.y-1.43)*31), 0)).normalized()
            rail.append((p, surface))
        sleeve_line("shoulder_seam", rail)

        for index, (h, col) in enumerate(((.167, "jacket_dark"),
                                           (.188, "jacket"))):
            cuff = loft([
                (sh + down * (h-.019), .072, .064),
                (sh + down * (h-.014), .082+index*.002, .073+index*.002),
                (sh + down * (h+.013), .081+index*.002, .072+index*.002),
                (sh + down * (h+.019), .072, .065),
            ], FORWARD, sides=12)
            for p in cuff.verts:
                p.y += (.10 - index*.07) * p.z + .06 * (s*p.x-.24)
            if index:
                line = []
                for i in range(12):
                    p = cuff.verts[12+i].lerp(cuff.verts[24+i], .76)
                    edge = p - (sh+down*h)
                    line.append((p, edge.normalized()))
                piece("cuff_edge", seam(line, .00115, .00065, True),
                      "jacket_dark", [upper])
            crease(cuff, lambda i: i//12 == 1)
            hiker_uv.fabric(cuff, 12, seam=6)
            piece(f"rolled.{index}", cuff, col, [upper])

        # Bind the hand frame separately from the folds of the sleeve.
        along = (wr-el).normalized()
        across = along.cross(RIGHT).normalized()
        outward = across.cross(along) * s

        def palm(length, width=0, curl=0):
            return wr + along*length + across*width - outward*curl

        # Taper from the biceps into the elbow, then from the high
        # outside of the forearm to the two bones at the wrist.
        arm_sides = 20
        arm = loft([
            (el - down*.158, .058, .053),
            (el - down*.094+FORWARD*.006, .065, .056),
            (el - down*.061+FORWARD*.006, .060, .052),
            (el - down*.033+FORWARD*.001, .055, .048),
            (el - down*.012-FORWARD*.006, .052, .045),
            (el + along*.010-FORWARD*.009, .052, .044),
            (el + along*.033-FORWARD*.003, .054, .047),
            (el + along*.057+outward*.003, .057, .050),
            (el + along*.084+outward*.005, .058, .050),
            (el + along*.113+outward*.004, .054, .047),
            (el + along*.148+outward*.002, .049, .042),
            (el + along*.177, .045, .038),
            (el + along*.209, .041, .034),
            (wr - along*.032, .038, .031),
            (wr - along*.016, .036, .029),
            (wr - along*.005, .035, .028),
            (wr + along*.005, .035, .027),
            (palm(.018), .037, .025),
            (palm(.033, 0, .001), .042, .023),
            (palm(.050, 0, .001), .046, .022),
            (palm(.061, 0, .001), .047, .020),
            (palm(.070, 0, 0), .048, .0185),
            (palm(.077, 0, -.0005), .048, .0155),
            (palm(.083, .001, -.0015), .047, .014),
            (palm(.090, .002, -.002), .045, .013),
            (palm(.096, .003, -.001), .041, .011)
        ], FORWARD, sides=arm_sides)
        for i, p in enumerate(arm.verts):
            ring = i//arm_sides
            u, v = (p-wr).dot(outward), (p-wr).dot(across)
            if 5 <= ring <= 11:
                p += along * (u*.22 + v*.15)
                tendon = math.exp(-((v-.018)/.022)**2 - ((ring-7)/3)**2)
                if u > 0:
                    p += outward * (.006*tendon)
                if v < -.03:
                    p -= across * (.006*math.exp(-((ring-5)/1.2)**2))
            elif 12 <= ring <= 16:
                p -= across * (.004*math.exp(-((v+.033)/.016)**2
                                             - ((ring-14)/1.2)**2))
            elif ring >= 18:
                # The thenar pad and the smaller pad below the little
                # finger flank a shallow central hollow. Blend the base
                # of the thumb into the wrist on an oblique line.
                t = (p-wr).dot(along)
                f = min(1., max(0., (t-.019)/.061))
                inward = max(0., min(1., .48-u/.031))
                thumb = math.exp(-((v-.023)/.021)**2 - ((t-.041)/.020)**2)
                heel = math.exp(-((v+.028)/.015)**2 - ((t-.043)/.019)**2)
                p += across*(.006*thumb*inward)
                p -= outward*inward*(.016*thumb + .0034*heel)
                if v < 0:
                    p += along*(v*.20*f)
                if u > 0:
                    # Raised tendons fan towards the knuckles.
                    span = .016 + .005*f
                    ridge = -math.cos(math.tau*v/span)
                    p += outward*(.0018*f*ridge)
                # Round the heel around the two outer knuckles while
                # keeping space for the handle in the palm.
                side = math.exp(-((abs(v)-.034)/.013)**2)
                under = math.exp(-((t-.078)/.023)**2)
                amount = .0046*(1-inward) - .0052*inward
                p += outward*(amount*side*under)
                # Round the distal edge into four metacarpal heads.
                pad = math.exp(-((t-.091)/.012)**2)
                span = 1.6*math.cos(math.tau*v/.021)
                p += along*(.001*pad*(1-span))
        # Check the swept skin itself against the grip in both hands.
        # This catches flattening of the curl axis and lost opposition
        # of the thumb even where both poses have identical topology.
        def check_grip(name, cage):
            centre = palm(.091, 0, .028)
            radius = min(math.hypot((p-centre).dot(outward),
                                    (p-centre).dot(along)) for p in cage.verts)
            if not .014 <= radius <= .019:
                raise ValueError(f"{name}.{tag} grip radius {radius:.4f} m")

        check_grip("palm", arm)
        # A continuous surface across the wrist, even with a bent grip.
        skin = build.part(f"arm.{tag}", arm, "skin", [upper, fore, hand],
                          levels=0, sharpness=4)
        # Wrist flexion ends at the forearm. The watch and ski cuff
        # stay with the radius while the palm turns beneath them.
        wrist = skin.vertex_groups[hand]
        forearm = skin.vertex_groups[fore]
        for i, p in enumerate(arm.verts):
            end = (p-wr).dot(along)
            # Ramp from the band centre to the heel of the palm.
            t = min(1., max(0., (end+.056)/.077))
            if t < 1:
                share = wrist.weight(i) * (1 - t*t*(3-2*t))
                wrist.add([i], wrist.weight(i)-share, "REPLACE")
                forearm.add([i], share, "ADD")

        # An enamel trail shield on the outside of each sleeve.
        right, up = -FORWARD*s, -down
        normal = right.cross(up)
        badge = sh + down*.091 + normal*.070
        cloth = BVHTree.FromPolygons(sleeve.verts, sleeve.faces)
        shield = [(-.038, -.021), (0, -.044), (.038, -.021),
                  (.038, .022), (0, .042), (-.038, .022)]
        pine = [(-.004, -.023), (.004, -.023), (.004, -.011),
                (.018, -.011), (.009, .001), (.014, .001), (0, .020),
                (-.014, .001), (-.009, .001), (-.018, -.011),
                (-.004, -.011)]
        for k, (scale, material) in enumerate(((1, "wool"), (.9, "lace"),
                                               (.75, "ink"), (1, "ivory"))):
            scale *= .90
            relief = patch(badge, right*scale, up*scale,
                           pine if k == 3 else shield, .0012)
            for v in relief.verts:
                # Press the badge into the real tapered sleeve and
                # bind its rim to the same moving surface.
                depth = (v-badge).dot(normal)
                p = cloth.ray_cast(v+normal*.052, -normal)[0]
                v.xyz = p + normal*(depth+.0022+.0017*k)
            obj = build.part(f"shield.{k}.{tag}", relief, material,
                             ["chest", upper], levels=0, blend=drape)
            if material == "wool":
                hiker_uv.facets(obj)
        if s == -1:
            # Follow the taper of the forearm. The 44 mm case sits
            # just outside the fitted strap on the back of the wrist.
            centre = wr - along*.058
            band = loft([(centre + along*h, w, d) for h, w, d in (
                (-.012, .041, .034), (-.011, .044, .037),
                (.011, .042, .035), (.012, .039, .032)
            )], across, sides=16)
            piece("watch_band", band, "ink", [fore])
            bezel = loft([(centre + outward*h, r, r) for h, r in (
                (.033, .019), (.035, .022), (.042, .022), (.0435, .020)
            )], across, sides=16)
            piece("watch.0", bezel, "buckle", [fore])
            dial = loft([(centre + outward*h, r, r) for h, r in (
                (.043, .019), (.0445, .018)
            )], across, sides=16)
            piece("watch.1", dial, "ink", [fore])

        # The first knuckles curl around the grips. The two distal
        # joints wrap the far side, each finger ending on a different
        # part of the palm. Keep the two rings at the palm identical
        # in both poses so the web never pulls away from the hand.
        def digit(name, relaxed, closed):
            def keyed(label, left, right, colour):
                obj = piece(label, left, colour)
                obj["hiker_group"] = "fingers"
                shape(obj, "Grip", right.verts, .22)

            def nail(finger):
                # Lay a small nail plate on the last three rings.
                # Interpolate their points in each shape so the nail
                # stays on the distal phalanx during the whole curl.
                plate = Cage()
                side = 6 if s == 1 else 2
                for index, span in ((.22, .39), (.54, .72), (1, .77),
                                    (1.45, .70), (1.65, .35)):
                    k = int(index)
                    start = 8*(k-3)
                    end = start+8
                    v = finger.verts

                    def at(offset):
                        j = side+offset
                        return v[start+j].lerp(v[end+j], index-k)

                    normal = (at(0)-at(-1).lerp(at(1), .5)).normalized()
                    p = at(0) + normal*.00049
                    plate.verts += [p.lerp(at(-1), span), p,
                                    p.lerp(at(1), span)]
                    if len(plate.verts) > 3:
                        i = len(plate.verts)-6
                        for q in (i, i+1):
                            plate.faces.append([q, q+1, q+4, q+3])
                return plate

            palm_out = loft(relaxed, across, sides=8)
            closed_fist = loft(closed, across, sides=8)
            check_grip(name, closed_fist)
            keyed(name, palm_out, closed_fist, "skin")
            keyed("nail."+name, nail(palm_out), nail(closed_fist), "nose")

        # Distal joints close around a 34 mm bar, centred 91 mm along
        # and 28 mm inside the wrist. The little finger starts further
        # back and covers a shorter arc. Pairs are station and curl in mm.
        wrap = (
            ((112.5, 9.5), (120, 22.5), (118, 35),
             (110, 47.5), (96, 54), (89.5, 54.5)),
            ((114, 10.5), (121, 25), (117, 38.5),
             (106.5, 51.5), (89.5, 54.5), (82.5, 54)),
            ((112, 8.5), (120, 21.5), (118, 35.5),
             (109, 49), (93, 54), (86.5, 54.5)),
            ((104, 3), (113.5, 10.5), (117.5, 23.5),
             (115.5, 38), (104, 50.5), (99.5, 54)),
        )
        for i, width in enumerate((.032, .0105, -.011, -.032)):
            length = (.085, .094, .087, .069)[i]
            base = (.088, .089, .087, .081)[i]
            first = (palm(.065, width*.88, .004), .011, .013)
            second = (palm(base, width, .001), .0115, .012)
            turn = (.006, .009, .013, .019)[i]
            relaxed = [first, second,
                (palm(base+length*.31, width*1.03, .006), .011, .012),
                (palm(base+length*.48, width*1.03, .008), .011, .012),
                (palm(base+length*.62, width*1.04, .010+turn*.35), .010, .010),
                (palm(base+length*.79, width*1.05, .013+turn*.65), .010, .010),
                (palm(base+length*.94, width*1.04, .019+turn), .009, .008),
                (palm(base+length, width*1.02, .023+turn), .005, .005)
            ]
            closed = [first, second] + [
                (palm(x*.001, width, y*.001), w, d)
                for (x, y), (_, w, d) in zip(wrap[i], relaxed[2:], strict=True)
            ]
            digit(f"finger.{i}", relaxed, closed)

        thumb_base = [
            (palm(.014, .012, .005), .014, .013),
            (palm(.034, .021, .011), .020, .017),
            (palm(.051, .027, .020), .022, .019)
        ]
        relaxed = thumb_base + [
            (palm(.066, .042, .027), .017, .016),
            (palm(.086, .055, .029), .015, .014),
            (palm(.107, .059, .030), .012, .012),
            (palm(.114, .057, .031), .007, .007)
        ]
        # Oppose the thumb. Its pad rests across the index and
        # middle finger rather than passing between their tips.
        closed = thumb_base + [
            (palm(.0605, .0395, .035), .017, .016),
            (palm(.071, .043, .054), .015, .014),
            (palm(.0795, .0285, .067), .012, .012),
            (palm(.0825, .022, .0685), .007, .007)
        ]
        digit("thumb", relaxed, closed)


def cloth_surface(build):
    """The actual drape in its bind pose, including the shoulder caps.
    Skip the collar and button faces so they cannot buckle the leather.
    """
    points = []
    faces = []
    for name in ("shirt", "sleeve.R", "sleeve.L"):
        mesh = build.collection.objects[name].data
        base = len(points)
        for v in mesh.vertices:
            x, z, y = v.co
            points.append(V((x, y, -z)))
        for face in mesh.polygons:
            faces.append([base+k for k in face.vertices])
    return BVHTree.FromPolygons(points, faces)


def shoulder_strap(surface, side):
    """Fit the pad to the shirt, from the pack lid over the shoulder
    and down around the ribs. The underside beds into the cloth. The
    leather edges roll over at the two rows of stitching.
    """
    # Centre, half width, and approximate outward normal. The two
    # buried ends are attached to the pack, independent of the shirt.
    path = [
        (.105, 1.399, -.162, .033, .25, .20, -1),
        (.111, 1.460, -.126, .032, .36, .51, -.86),
        (.117, 1.497, -.098, .031, .34, .82, -.58),
        (.125, 1.517, -.055, .029, .28, .96, -.27),
        (.130, 1.525, -.012, .029, .23, 1, .01),
        (.135, 1.518, .038, .029, .26, .97, .25),
        (.136, 1.498, .079, .029, .32, .82, .57),
        (.137, 1.462, .108, .029, .31, .49, .85),
        (.136, 1.419, .119, .028, .35, .15, .99),
        (.134, 1.370, .122, .028, .39, .03, 1),
        (.128, 1.320, .121, .027, .43, -.07, 1),
        (.128, 1.278, .116, .026, .56, -.08, .83),
        (.146, 1.245, .101, .025, .70, -.07, .72),
        (.171, 1.216, .068, .023, .88, -.06, .46),
        (.186, 1.196, .021, .021, .99, -.01, .16),
        (.186, 1.184, -.026, .019, .98, 0, -.22),
        (.161, 1.170, -.091, .019, .82, .06, -.56),
        (.120, 1.157, -.159, .019, .55, 0, -.83),
    ]
    # Halve the span between stations. Keep all guide points on the
    # interpolated rail, particularly the keeper and sternum strap.
    rail = []
    for i, b in enumerate(path[:-1]):
        a, c, d = path[max(i-1, 0)], path[i+1], path[min(i+2, len(path)-1)]
        rail.append(b)
        rail.append(tuple((9*(r+s)-q-t)/16 for q, r, s, t in zip(a, b, c, d)))
    rail.append(path[-1])
    section = [
        (1, .0030), (.974, .0070), (.855, .0096), (.741, .0100),
        (0, .0115), (-.741, .0100), (-.855, .0096), (-.974, .0070),
        (-1, .0030), (-.974, .0005), (-.855, -.0020), (-.741, -.0035),
        (0, -.0045), (.741, -.0035), (.855, -.0020), (.974, .0005),
    ]

    def centre(i):
        x, y, z = rail[max(0, min(i, len(rail)-1))][:3]
        return V((side*x, y, z))

    web = Cage()
    normals = []
    for i, (_, _, _, width, x, y, z) in enumerate(rail):
        q = centre(i)
        along = (centre(i+1) - centre(i-1)).normalized()
        normal = V((side*x, y, z)).normalized()
        across = normal.cross(along).normalized()
        normals.append(normal)
        # Keep a flat face in the transverse direction, interpolating
        # through three points to pick up the larger shoulder slope.
        def seat(t):
            p = q + across*(t*width)
            hit = surface.ray_cast(p + normal*.057, -normal, .094)[-1]
            anchor = min(1., i/3, (len(rail)-1-i)/3)
            return (.057-hit)*anchor if hit else 0.

        left, middle, right = seat(-.93), seat(0), seat(.93)
        for t, rise in section:
            f = t/.93
            # The yoke gives way below a raised arm. Extend only the
            # underside there to keep the pad seated through a swing.
            if rise < .001:
                compression = math.exp(-((q.y-1.505)/.042)**2)
                rise -= compression*(.0040+.006*max(0, side*t))
            height = middle + f*(right-left)*.5
            height += f*f*((right+left)*.5-middle)
            web.verts.append(q + across*(t*width) + normal*(height+rise))

    n = len(section)
    for k in range(n, len(web.verts)):
        j = k+1 if (k+1) % n else k+1-n
        web.faces.append([k-n, j-n, j, k])
    web.faces.append(list(reversed(range(n))))
    web.faces.append(list(range(len(web.verts)-n, len(web.verts))))
    hiker_uv.fabric(web, n, seam=12)
    # A stitched leather face on a darker cushion. Shape the turnover
    # directly from the padded loft so the seam follows every bend.
    skin = Cage()
    stitches = [[], []]
    for i, normal in enumerate(normals):
        centre = web.verts[i*n+4]
        a, b = web.verts[i*n+3], web.verts[i*n+5]
        start = len(skin.verts)
        for t, rise in [(1, -.0009), (.994, .0011), (.925, .0017),
                        (0, .0020), (-.925, .0017), (-.994, .0011),
                        (-1, -.0009), (0, -.0022)]:
            p = centre.lerp(a if t > 0 else b, abs(t))
            skin.verts.append(p + normal*rise)
        if i:
            for j in range(8):
                r, s = start+j, start+(j+1) % 8
                skin.faces.append([r-8, s-8, s, r])
        for track, j in zip(stitches, (2, 4)):
            track.append((skin.verts[start+j], normal))
    skin.faces.append(list(reversed(range(8))))
    skin.faces.append(list(range(len(skin.verts)-8, len(skin.verts))))
    hiker_uv.fabric(skin, 8, seam=7)
    return web, skin, stitches


def roller(centre, across, up, half_width, half_height, gauge):
    """A bent brass loop and its straight crossbar. Thread the pad
    through the open frame so the cloth shows on either side.
    """
    normal = across.cross(up).normalized()
    radius = gauge*1.95
    path = []
    for i, (sx, sy) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
        q = centre + across*((half_width-radius)*sx)
        q += up*((half_height-radius)*sy)
        for j in range(4):
            t = math.pi*.5*(i+j/3)
            d = across*math.cos(t) + up*math.sin(t)
            path.append((q+d*radius, gauge, gauge))
    loop = loft(path+[path[0]], normal, sides=6, close=(False, False))
    bar = loft([(centre + across*(x*half_width) + normal*(.8*gauge),
                 .85*gauge, .85*gauge) for x in (-1, -.76, .76, 1)],
               normal, sides=6)
    return loop, bar


def rucksack(build):
    surface = cloth_surface(build)
    # A shallow day pack. The padded lid slopes down to a softer
    # front pocket. Straps pull the two sides of the canvas in.
    def bag(name, cage, colour, bevel=0):
        obj = build.part(name, cage, colour, ["chest"], levels=0,
                         bevel=bevel)
        obj["hiker_group"] = "pack"
        if colour == "wool":
            hiker_uv.facets(obj)

    def box(name, at, size, colour, bevel=0):
        bag(name, slab(V(at), size), colour, bevel)

    def harness(name, cage, colour, bevel=0):
        obj = build.part(name, cage, colour, ["chest"], levels=0,
                         bevel=bevel)
        obj["hiker_group"] = "harness"

    def bag_buckle(name, center, across, height, size, colour="strap"):
        width, depth = size
        normal = across.cross(UP)
        loop, bar = roller(center, across, UP, width, height, depth)
        bag(name, loop, "buckle")
        bag(name+".pin", bar, "buckle")
        leather = loft([(center + UP*(height*t) + normal*(depth*f),
                         width*.72, depth)
                        for t, f in [(-.82, 0), (-.68, 1.65), (-.32, 2.0),
                                     (.32, 2.0), (.68, 1.65), (.82, 0)]],
                       across, sides=8)
        bag(name+".turn", hiker_uv.fabric(leather, 8), colour)

    def tail(name, cage, colour):
        obj = build.part(name, cage, colour, ["chest"], levels=0)
        obj["hiker_group"] = "tabs"

    def pad(name, x, rows, colour, sides=16, power=.55):
        cage = profile([(y, x, z, w, d) for y, z, w, d in rows], sides, power)
        for i, p in enumerate(cage.verts):
            # Weight travels from the brass cinches into the two side
            # gussets. The edge of the flap turns up at each corner.
            pull = math.exp(-((abs(p.x)-.105)/.025)**2)
            if name == "bag":
                p.z += .004 * pull
                p.z += .004 * math.sin(42*p.y + 22*p.x) * (1-pull)
                p.x += .0035 * math.sin(68*p.y - 30*p.z)
            if name in ("lid", "lid_edge"):
                edge = max(0., min(1., (1.449-p.y)/.076))
                p.y += .021*edge**2*(abs(p.x)/.158)**3
                p.y -= pull*.004*max(0., (p.y-1.446)/.039)
                if p.z < -.214:
                    p.z += .005*pull*edge
                    p.z += .002*math.sin(48*p.x + 87*p.y)*edge
            if name in ("map_case", "map_flap"):
                p.y += .005*(p.x/.088)**2
                if p.z < -.289 and name == "map_case":
                    p.z += .002*math.sin(37*p.x + 71*p.y)
            if name.startswith("pouch"):
                end = abs((p.z+.21)/.06)
                p.y += (.006 if "flap" in name else .003)*end**3
                if "flap" not in name:
                    p.x += .002*math.sin(43*p.z + 34*p.y)
        hiker_uv.fabric(cage, sides, seam=3*sides//4)
        bag(name, cage, colour)

        def hem(row, label, colour, width):
            line = []
            _, z, w, d = rows[row]
            for p in cage.verts[row*sides:(row+1)*sides]:
                nx, nz = (p.x-x)/w, (p.z-z)/d
                out = V((nx**3/w, 0, nz**3/d)).normalized()
                line.append((p+out*.00031, out))
            bag(name+label, seam(line, width, .00069, True), colour)

        if name in ("lid", "map_flap") or "pouch_flap" in name:
            hem(1, ".welt", "pack_dark", .00165)
            hem(2, ".seam", "welt", .00081)
        if name in ("map_case", "base") or name.startswith("pouch."):
            hem(2, ".binding", "pack", .00135)

    pad("bag", 0, [
        (1.104, -.206, .099, .049), (1.114, -.211, .131, .068),
        (1.141, -.210, .148, .076), (1.204, -.209, .147, .078),
        (1.253, -.205, .144, .074), (1.286, -.211, .147, .075),
        (1.314, -.207, .146, .074), (1.377, -.208, .144, .076),
        (1.411, -.207, .135, .068)
    ], "pack")
    pad("base", 0, [
        (1.097, -.208, .099, .045), (1.102, -.210, .129, .064),
        (1.119, -.212, .148, .077), (1.138, -.211, .151, .080),
        (1.145, -.211, .146, .078)
    ], "pack_dark")
    pad("lid", 0, [
        (1.368, -.213, .141, .077), (1.374, -.213, .152, .084),
        (1.382, -.212, .156, .087), (1.396, -.211, .156, .088),
        (1.424, -.210, .155, .087), (1.441, -.209, .153, .085),
        (1.456, -.208, .148, .081), (1.473, -.207, .136, .068),
        (1.482, -.205, .113, .045), (1.484, -.205, .078, .019)
    ], "pack", 32, .61)
    pad("lid_edge", 0, [
        (1.366, -.214, .146, .081), (1.369, -.214, .154, .086),
        (1.375, -.213, .155, .086), (1.379, -.213, .151, .084)
    ], "pack_dark", 32, .60)
    # Padded carry handle folded down into the two webbing rails.
    # Leave 35 mm between its underside and the lid for the fingers.
    half = [(.0, 1.525), (.031, 1.525), (.051, 1.525), (.059, 1.524),
            (.066, 1.520), (.072, 1.513), (.076, 1.502), (.080, 1.490),
            (.086, 1.479), (.093, 1.472)]
    line = [(-x, y) for x, y in reversed(half[1:])] + half
    handle = loft([(V((x, y, -.214)), .012, .0055) for x, y in line],
                  FORWARD, sides=10)
    bag("carry", hiker_uv.fabric(handle, 10, seam=2), "leather")
    for j in (6, 9):
        rim = []
        for i in range(len(line)):
            ring = handle.verts[10*i:10*i+10]
            outside = (ring[8] - ring[2]).normalized()
            rim.append((ring[j], outside))
        bag(f"carry_welt.{j}", seam(rim, .00061, .00046), "welt")

    # A stitched route mark echoes the peak above the cap brim.
    box("label", (0, 1.418, -.296), (.053, .026, .006), "leather", .005)
    bag("summit", patch(V((0, 1.418, -.303)), -RIGHT, UP,
                          [(-.041, -.011), (-.023, -.011), (-.008, .004),
                           (.008, -.011), (.039, -.011), (.019, .008),
                           (.010, .001), (-.008, .018)], .002), "wool")
    # Stow the folded map in a flush pocket, below the path of the tabs.
    pad("map_case", 0, [
        (1.142, -.290, .065, .015), (1.145, -.291, .079, .020),
        (1.152, -.291, .084, .024), (1.178, -.291, .085, .025),
        (1.216, -.291, .085, .025), (1.245, -.291, .084, .024),
        (1.267, -.289, .078, .019)
    ], "pack_dark", 20, .41)
    pad("map_flap", 0, [
        (1.237, -.299, .081, .016), (1.239, -.299, .087, .021),
        (1.244, -.299, .088, .022), (1.264, -.298, .088, .021),
        (1.278, -.296, .086, .018), (1.285, -.293, .074, .015)
    ], "pack", 20, .45)
    box("map_tab", (0, 1.243, -.319), (.013, .031, .005), "welt", .004)
    bag("map_button", blob(V((0, 1.225, -.325)), (.008, .008, .003), 9, 5),
        "buckle")
    # The sleeping mat gathers between the two cinches. Roll the
    # thickness of the blanket into the end faces. Leave a shallow
    # valley between the turns for the contact shadow.
    roll = V((0, 1.045, -.232))
    radii = [(.0, .076), (.030, .077), (.061, .075), (.086, .071),
             (.104, .068), (.122, .069), (.14, .075), (.152, .076),
             (.170, .076), (.176, .074), (.179, .069), (.1795, .052)]
    rings = [(-x, r) for x, r in reversed(radii[1:])] + radii
    mat = loft([(roll + RIGHT*x, r, r) for x, r in rings], UP, sides=28)
    for i, p in enumerate(mat.verts):
        a = i % 28
        # The folded edge passes behind each cinch.
        if a in (14, 15, 16):
            p.y += .0019 * (a-15)
        p.z += .001*math.sin(48*p.x + a*.67)
    bag("bedroll", hiker_uv.fabric(mat, 28, seam=0), "bedroll")
    binding = [(mat.verts[28*k+15], -UP) for k in range(1, len(rings)-1)]
    bag("turnunder", seam(binding, .0020, .00165), "bedroll_dark")
    for s, tag in TAGS:
        coil = []
        for i in range(65):
            angle = i*.304
            r = .007 + .000974*i + .00068*math.cos(3*angle)
            x = .1777+.0014*math.sin(angle*.57)
            p = roll + V((s*x, r*math.cos(angle), r*math.sin(angle)))
            fullness = min(1., .50+i*.13, .42+(64-i)*.10)
            coil.append((p, .0093*fullness, .0113*fullness))
        # Adjacent turns overlap slightly. Always wind the sides
        # relative to the tangent of this turn, not the closest one.
        spiral = Cage()
        for i, (p, width, depth) in enumerate(coil):
            tangent = coil[min(i+1, len(coil)-1)][0] - coil[max(i-1, 0)][0]
            ring = spiral.ring(p, tangent, RIGHT*s, width, depth, 8, 0)
            if not i:
                spiral.faces.append(ring[::-1])
                continue
            for j, a in enumerate(ring):
                b = ring[(j+1) % 8]
                spiral.faces.append([a-8, b-8, b, a])
        spiral.faces.append(ring)
        bag("coil."+tag, hiker_uv.fabric(spiral, 8, seam=4), "bedroll")
        x = .105*s
        cinch = loft([
            (roll+RIGHT*(x+dx), r, r)
            for dx, r in [(-.016, .070), (-.014, .074),
                          (.014, .074), (.016, .070)]
        ], UP, sides=16)
        bag("cinch."+tag, hiker_uv.fabric(cinch, 16, seam=8), "leather")
        box("loop."+tag, (x, 1.101, -.288), (.014, .042, .010), "leather", .005)
        bag_buckle("cinch_buckle."+tag, V((x, 1.069, -.305)), -RIGHT,
               .013, (.019, .0028))
        bag("rivet."+tag, blob(V((x, 1.119, -.299)), (.0035, .0035, .0017),
                               7, 3), "buckle")
        pad("pouch."+tag, .160*s, [
            (1.141, -.208, .018, .039), (1.148, -.209, .028, .052),
            (1.160, -.210, .032, .055), (1.230, -.211, .034, .056),
            (1.255, -.212, .033, .054), (1.280, -.214, .031, .052)
        ], "pack_dark", 16, .45)
        pad("pouch_flap."+tag, .163*s, [
            (1.251, -.211, .029, .053), (1.256, -.211, .035, .058),
            (1.262, -.211, .036, .059), (1.286, -.210, .035, .059),
            (1.303, -.209, .031, .055),
            (1.308, -.209, .022, .047)
        ], "pack", 16, .46)
        box("pouch_tab."+tag, (.198*s, 1.247, -.211), (.005, .031, .012),
            "welt", .003)
        bag_buckle("pouch_buckle."+tag, V((.203*s, 1.243, -.211)), -FORWARD*s,
               .007, (.013, .00185), "leather")
        webbing = loft([
            (V((x, y, z)), .017, .0055) for y, z in [
                (1.100, -.278), (1.129, -.285), (1.221, -.280),
                (1.295, -.278), (1.345, -.286), (1.381, -.297),
                (1.413, -.296), (1.452, -.285), (1.476, -.263),
                (1.485, -.219), (1.480, -.170), (1.455, -.139),
                (1.422, -.12)
            ]
        ], RIGHT, sides=12)
        bag("webbing."+tag, hiker_uv.fabric(webbing, 12, seam=6), "leather")
        for j in (1, 5):
            rail = []
            for row in range(len(webbing.verts)//12):
                k = row*12
                n = webbing.verts[k+3]-webbing.verts[k+9]
                rail.append((webbing.verts[k+j], n.normalized()))
            bag(f"belt.{tag}.{j}", seam(rail, .00074, .00041), "strap")
        bag_buckle("buckle."+tag, V((x, 1.347, -.296)), -RIGHT, .015,
               (.020, .00275))
        # Leave the ends free below the brass buckles. The game swings
        # the tab and all its trim about one shared axis.
        web = loft([
            (V((x, 1.341, -.299)), .013, .005),
            (V((x, 1.335, -.302)), .015, .005),
            (V((x+s*.003, 1.312, -.304)), .015, .004),
            (V((x+s*.005, 1.291, -.306)), .015, .004),
            (V((x+s*.006, 1.269, -.311)), .015, .004),
            (V((x+s*.008, 1.247, -.315)), .015, .004),
            (V((x+s*.010, 1.226+s*.009, -.319)), .014, .004),
            (V((x+s*.010, 1.220+s*.009, -.320)), .009, .004),
            (V((x+s*.010, 1.218+s*.009, -.320)), .004, .003)
        ], RIGHT, sides=12)
        tail("tab."+tag, hiker_uv.fabric(web, 12, seam=3), "leather")
        for j in (2, 3, 4):
            q = web.verts[j*12+9]
            tail(f"eyelet.{j}.{tag}", blob(q, (.002, .002, .0007), 6, 3),
                 "ink")
        for j in (7, 11):
            edge = [(web.verts[k*12+j], -FORWARD) for k in range(1, 8)]
            tail(f"tab_stitch.{j}.{tag}", seam(edge, .00063, .0004), "strap")
        web, face, stitches = shoulder_strap(surface, s)
        harness("strap."+tag, web, "strap")
        harness("pad."+tag, face, "leather")
        for j, edge in enumerate(stitches):
            harness(f"webbing.{tag}.{j}", seam(edge, .00081, .00045), "welt")

        # Cross-stitch through the reinforcement just above the keeper.
        for j in range(2):
            a, b = stitches[j][14], stitches[1-j][16]
            centre = face.verts[8*15+3]
            cross = [a, (centre, stitches[j][15][1]), b]
            harness(f"reinforce.{tag}.{j}", seam(cross, .00074), "welt")
        for j in (14, 16):
            line = [stitches[0][j], (face.verts[j*8+3], stitches[0][j][1]),
                    stitches[1][j]]
            harness(f"lock.{tag}.{j}", seam(line, .00082), "welt")
        for j in (17, 19, 21, 22):
            p = face.verts[8*j+3]
            harness(f"hole.{tag}.{j}",
                    blob(p, (.0021, .0022, .0009), 6, 3), "ink")

        buckle = face.verts[18*8+3]
        across = V((1, 0, -.385*s)).normalized()
        normal = across.cross(UP)
        frame, bar = roller(buckle + normal*.0015, across, UP,
                            .026, .0165, .0030)
        harness("keeper."+tag, frame, "buckle")
        harness("bar."+tag, bar, "buckle")
        # A returned end rises through the brass frame and covers
        # its centre bar. A second stay fixes the chest strap below.
        for name, row, height in (("fold", 18, .012), ("stay", 20, .013)):
            centre = face.verts[row*8+3]
            stay = loft([(centre + UP*(height*t) + normal*z, .020, .003)
                         for t, z in [(-1, .001), (-.8, .006), (-.4, .008),
                                      (.4, .008), (.8, .006), (1, .001)]],
                        across, sides=8)
            harness(name+"."+tag, hiker_uv.fabric(stay, 8), "strap")

    # The chest strap bridges the placket, ducking under each
    # shoulder strap to meet the pad near the keeper.
    path = [(-.130, .124), (-.109, .129), (-.096, .132),
            (-.079, .137), (-.057, .141), (-.034, .144),
            (-.016, .146), (0, .146)]
    path += [(-x, z) for x, z in path[-2::-1]]
    sternum = loft([(V((x, 1.321, z)), .0112, .0045) for x, z in path],
                   UP, sides=12)
    harness("sternum", hiker_uv.fabric(sternum, 12, seam=9), "strap")
    for j in (1, 5):
        rail = [(sternum.verts[12*i+j], FORWARD) for i in range(len(path))]
        harness(f"tack.{j}", seam(rail, .00064, .00047), "leather")
    frame, _ = roller(V((.038, 1.321, .149)), UP,
                      V((-1, 0, .098)).normalized(), .013, .015, .0024)
    harness("chest_clasp", frame, "buckle")
    tongue = loft([(V((x, 1.321, .151)), .0015, .0013)
                   for x in (.021, .034, .036)], UP, sides=6)
    harness("chest_pin", tongue, "buckle")
    for j in (5, 6, 7, 11):
        p = sternum.verts[j*12+3]
        harness(f"punch.{j}", blob(p, (.0024, .0017, .001), 6, 3), "ink")


def model(build):
    head_model(build)
    shirt_model(build)
    neckerchief(build)
    build.group = "legs"
    lower_body(build)
    build.group = "arms"
    arms(build)
    build.group = "clothes"
    rucksack(build)


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene

    arm_data = bpy.data.armatures.new("hiker_rig")
    rig = bpy.data.objects.new("hiker_rig", arm_data)
    scene.collection.objects.link(rig)
    bpy.context.view_layer.objects.active = rig
    rig.select_set(True)
    bpy.ops.object.mode_set(mode="EDIT")
    for name, parent, head, tail, ref in BONES:
        b = arm_data.edit_bones.new(name)
        b.head = blender(head)
        b.tail = blender(tail)
        b.align_roll(blender(ref))
        if parent:
            b.parent = arm_data.edit_bones[parent]
    bpy.ops.object.mode_set(mode="OBJECT")
    arm_data.display_type = "STICK"
    rig.show_in_front = True

    parts = bpy.data.collections.new("hiker")
    scene.collection.children.link(parts)
    model(Builder(rig, parts))

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(parts.objects)} parts, {len(BONES)} bones")


build()
