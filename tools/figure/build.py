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
The armature's joints sit where game/avatar.cc puts them at rest, with the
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
# game/figure.cc and game/customization.cc.
PALETTE = {
    "jacket": (0.50, 0.62, 0.78),
    "jacket_dark": (0.40, 0.51, 0.67),
    "button": (0.90, 0.90, 0.86),
    "denim": (.19, .25, .36),
    "denim_dark": (.14, .18, .27),
    "ivory": (1.0, .94, .82),
    "lip": (.255, .115, .085),
    "skin_shadow": (.68, .39, .28),
    "freckle": (.73, .48, .32),
    "hair_dark": (.34, .21, .14),
    "hair_light": (.73, .55, .34),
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
    "iris": (.43, .235, .105),
    "lens": (.13, .22, .28),
    "glint": (1.0, 1.0, 1.0),
    "pack": (0.40, 0.42, 0.25),
    "pack_dark": (0.30, 0.32, 0.19),
    "strap": (0.22, 0.17, 0.12),
    "buckle": (.89, .66, .35),
    "bedroll_dark": (.48, .2, .08),
    "bedroll": (0.72, 0.34, 0.15),
}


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
            total = sum(w.values())
            for b, x in w.items():
                if x / total > 0.02:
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
    remap = {}
    for i, face in enumerate(cage.faces):
        panel = region(i)
        for j, k in enumerate(face):
            key = (k, panel)
            if key not in remap:
                remap[key] = len(cage.verts)
                cage.verts.append(source[k].copy())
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
    # A squared jaw and sloping forehead. Local dimensions here are mm
    # relative to the ears, with the eye line just above them.
    origin = V((0, 1.683, 0.036))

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
        reach = min(1, max(0, (z-10)/88))
        chin = min(1, max(0, (-y-53)/22))
        amount = max(chin, max(0, 1-(x/22)**4)**.72) * reach
        return p - V((0, .0115, .003)) * amount

    def lift_lip(p):
        return p + UP * .0012 * max(0, 1-(p.x/.025)**2)

    def put(name, cage, colour, group="face"):
        # Dip the back of the cap towards the nape, wrapping the
        # band and buckle with it. Leave the crown and peak alone.
        if name in ("cap", "band", "adjuster", "adjuster_buckle"):
            for p in cage.verts:
                _, y, z = (p - origin) * 1000
                t = min(1, max(0, (92-z)/220))
                p.y -= .028*t*t*(3-2*t)*min(1, max(0, (119-y)/62))
        obj = build.part(name, cage, colour, ["head"], levels=0)
        if name.startswith(("iris.", "pupil.", "glint.")):
            group = "pupils"
        if name.startswith("sclera."):
            group = "eyes"
        if name.startswith("brow."):
            # Gather the inner brows slightly when concentrating.
            group = "expression"
            focused = []
            for v in cage.verts:
                x, y, z = (v - origin) * 1000
                focused.append(point(x, y + .098*abs(x) - 4.8, z))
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
        return put(name, loft(sections, ref, sides=sides), colour, group)

    # The throat tapers from the clavicles to the jaw. Give it a
    # little forward rake and spread the twist over the full length.
    # Leave the lower rings under the shirt when the head lifts.
    neck_rows = [
        (1.391, 0, .068, .040, .058), (1.424, 0, .039, .077, .103),
        (1.460, 0, .022, .080, .098), (1.484, 0, .012, .080, .082),
        (1.505, 0, .006, .075, .074), (1.523, 0, .004, .068, .073),
        (1.540, 0, .004, .061, .067), (1.555, 0, .007, .057, .063),
        (1.575, 0, .011, .054, .060), (1.600, 0, .017, .054, .058),
        (1.625, 0, .021, .059, .064), (1.658, 0, .023, .063, .071),
    ]
    neck = profile(neck_rows, 24)
    for i, v in enumerate(neck.verts):
        # Paired muscles run from behind the ears to the notch at the
        # sternum. Let the hollow between them turn with the throat.
        _, _, z, _, _ = neck_rows[i//24]
        t = min(1, max(0, (v.y-1.465)/.164))
        angle = math.atan2(v.x, v.z-z)
        distance = abs(angle) - (.18 + 1.32*t)
        rise = .006 * math.sin(math.pi*t) * math.exp(-(distance/.30)**2)
        v.x += math.sin(angle) * rise
        v.z += math.cos(angle) * rise
        if v.z > z:
            v.z += .004 * math.exp(-((v.y-1.543)/.016)**2 - (v.x/.013)**2)
    build.part("neck", neck, "skin", ["chest", "head"], levels=0,
               blend=lambda p: min(1, max(0, (p.y-1.49)/.126)))

    # The nose grows out of the same rings as the cheeks. Gather strips
    # on each side of the bridge and leave the back of the skull coarse.
    # The last three columns are bridge height, half width and the
    # volume of the wing by each nostril, all in mm.
    rows = [
        (-99, 68, 20, 20, 0, 12, 0), (-95, 47, 37, 52, 0, 12, 0),
        (-86, 30, 53, 70, 0, 12, 0), (-72, 16, 65, 84, 0, 12, 0),
        (-61, 10.5, 70, 91.5, 0, 12, 0), (-58, 10, 71.5, 93, 0, 12, 0),
        (-55, 9.3, 72.6, 93.7, 0, 12, 0), (-53, 8.7, 73.3, 94.3, 0, 12, 0),
        (-49, 8, 74.6, 95, 0, 12, 0), (-45, 7, 76, 96, 0, 12, 0),
        (-37, 6, 79, 95, 1, 10, 0), (-34, 5, 80, 95, 8, 8, 5),
        (-31, 5, 80, 95, 19, 9, 14), (-27, 4, 82, 96, 26, 11, 13),
        (-23, 3, 83, 97, 26, 12, 8), (-17, 1, 85, 99, 22, 12, 1),
        (-10, 0, 85, 99, 19, 11, 0), (1, -2, 84, 99, 14, 11, 0),
        (10, -3, 84, 100, 8, 12, 0), (17, -3, 85, 103, 4, 14, 0),
        (26, -4, 86, 105, 0, 14, 0), (54, -6, 88, 104, 0, 14, 0),
        (86, -10, 78, 91, 0, 14, 0), (109, -13, 49, 64, 0, 14, 0),
        (118, -14, 18, 30, 0, 14, 0)
    ]
    face = section([r[:4] for r in rows], 32, .81)
    lip = next(i for i, row in enumerate(rows) if row[0] == -55)
    for i in range(len(face.verts)):
        row, col = divmod(i, 32)
        y, z, w, d, height, radius, wing = rows[row]
        a = col - 24  # Distance from tip in ring segments.
        if abs(a) <= 8:
            # Front half of the profile, centred on the nostrils.
            x = w * (0, .076, .145, .226, .334, .535, .755, .928, 1)[abs(a)]
            z += d * max(0, 1 - (x/w)**(2/.81))**(.81/2)
            z += height * math.exp(-(x/radius)**2)
            z += wing * math.exp(-((x-14)/6)**2)
            # Hollow the orbit and lift the cheekbone as it turns
            # towards the temple. Keep the upper lid under the brow.
            z -= 8 * math.exp(-((y-6)/11)**2) * min(x/27, 1)
            z += 5 * math.exp(-((y+17)/13)**2 - ((x-51)/18)**2)
            z -= 7 * math.exp(-((y+43)/18)**2 - ((x-52)/20)**2)
            z += 3 * math.exp(-((y-21)/12)**2 - ((x-29)/19)**2)
            # Define the two sides of the lip on adjacent rings.
            # The smile lifts slightly further on the right.
            if row in (lip, lip+1) and abs(a) <= 4:
                t = (x/25)**2
                y += (2.1 if a > 0 else 1.3) * t
                y += (.77 if row == lip else -.77) * t
                z += 2.7 * (1-t)
            face.verts[i] = point(math.copysign(x, a), y, z)
        # Sweep the jaw line up towards the ear, keeping the flat of
        # the chin. A level jaw projects through the trimmed beard.
        if y < -45:
            v = face.verts[i]
            turn = min(1, max(0, (origin.z + .08 - v.z) / .09))
            v.y += .30 * turn * (origin.y - .045 - v.y)

    # A true opening between the lips. The lining shares its boundary
    # with both rings in each pose, including at the spoon contact.
    first = 32*lip + 20
    del face.faces[first:first+8]
    opened = [drop_jaw(v) if i//32 <= lip else v
              for i, v in enumerate(face.verts)]
    for i in range(first+32, first+41):
        opened[i] = lift_lip(opened[i])
    skin = put("face", face, "skin", "jaw")
    shape(skin, "Bite", opened)

    # Project a few sun freckles directly onto the curved cheek bones.
    # A shallow dome follows the plane of the skin even at the temples.
    cheek = BVHTree.FromPolygons(face.verts, face.faces)
    for i, (x, y, radius) in enumerate((
            (-58, -14, 1.5), (-51, -19, 1.25), (-42, -14, 1.0),
            (-34, -22, 1.6), (34, -18, 1.0), (43, -13, 1.5),
            (48, -19, 1.15), (59, -17, 1.45), (54, -10, .95))):
        at, normal, _, _ = cheek.ray_cast(point(x, y, 150), -FORWARD)
        right = UP.cross(normal).normalized()
        up = normal.cross(right)
        dot = blob(V((0, 0, 0)), (.001*radius, .001*radius, .001),
                   6, 3)
        dot.verts = [at + right*v.x + up*v.y + normal*v.z
                     for v in dot.verts]
        put(f"sun.{i}", dot, "freckle")

    def lining(verts):
        cage = Cage()
        for i in range(first, first+9):
            low, high = verts[i], verts[i+32]
            cage.verts.extend([low, low - FORWARD*.003,
                               high - FORWARD*.003, high])
        for col in range(8):
            for i in range(4*col, 4*col + 3):
                cage.faces.append([i, i+4, i+5, i+1])
        end = len(cage.verts)
        cage.faces += [[0, 1, 2, 3], list(reversed(range(end-4, end)))]
        return cage

    mouth = put("mouth", lining(face.verts), "lip", "jaw")
    shape(mouth, "Bite", lining(opened).verts)
    def lower_lip(verts):
        line = []
        for v in verts[first:first+9]:
            height = .0019 * max(.08, 1 - (v.x/.024)**2)
            line.append((v - UP*height*.8, height, height*.74))
        return loft(line, UP, sides=6)

    lower = put("lower_lip", lower_lip(face.verts), "skin_shadow", "jaw")
    shape(lower, "Bite", lower_lip(opened).verts)

    # Stagger the planes of the beard over the clean-shaven jaw. The
    # edge rises to the ear, turns under the cheek and dips at the lip.
    beard = section([
        (-105, 74, 19, 23), (-102, 55, 38, 48), (-96, 38, 55, 70),
        (-84, 28, 67, 82), (-72, 22, 74, 85),
        (-58, 20, 79, 84), (-47, 21, 79, 79)
    ], 32, .82)
    for i, v in enumerate(beard.verts):
        x, y, z = (v - origin) * 1000
        row, col = divmod(i, 32)
        edge = min(1, abs(x) / 79)
        rim = (row / 6)**2
        v.y += (.023 * edge**2 + .020 * max(0, -z / 45)) * rim
        v.y -= .021 * max(0, 1 - (abs(x) / 38)**1.5) * max(0, z / 100) * rim
        # The underside turns up towards the angle of the jaw. Leave
        # space under the chin when the hiker tucks it to look down.
        v.y += .023 * max(0, .88-z/100) * (1-rim)
        if z > 40 and 0 < row < 6:
            v.y += .0021 * math.sin(col * 2.67 - row)
            v.z += .0014 * math.cos(col * 2.68 - .5 * row)
            v.x += .0013 * math.sin(col * 3.74 + row * .24)
        if z > 60 and row == 5:
            v.z += .003

    # Short planes following the direction of growth. Keep the
    # underside and its join with the neck smooth.
    def beard_plane(i):
        row, col = divmod(i, 32)
        if row >= 6 or col < 16:
            return 0
        return 1 + col + row//4

    put("beard", crease(beard, beard_plane), "hair", "beard")
    tuft("soul_patch", [
        ((0, -62, 102), 8, 1.8), ((0, -66, 104), 9, 3),
        ((0, -72, 106), 11, 3), ((0, -79, 103), 14, 4)
    ], "hair", RIGHT, "beard")

    def eyelids(s, tag):
        # The lids slide over a round eye. The upper travels further,
        # turning the open arch into a shallow dip as the lashes meet.
        # Each column gives x, upper/lower margin, closed seam and the
        # front of the orbit in mm. Bury the ends at the two canthi.
        columns = [
            (14, 3.3, 2.4, 3, 95), (18, 4.1, 2.4, 3, 95),
            (21, 6.4, 1.8, 2.5, 96), (25, 8.5, .9, 2.0, 98),
            (30, 10.1, .2, 1.4, 98), (35, 10.6, .1, 1.3, 97),
            (40, 10.3, .5, 1.7, 94), (45, 8.6, 1.5, 2.6, 90),
            (49, 6.2, 3.8, 4.6, 86), (52, 5.2, 4.6, 4.9, 77),
            (56, 5.4, 5.0, 5.2, 69)
        ]

        def fold(upper, shut):
            # Leave each root just under the face. The free margin
            # turns in towards the globe, giving it a visible edge
            # in profile too. Mirror both the position and winding.
            sign = 1 if upper else -1
            cloth = Cage()
            n = len(columns)
            for x, top, bottom, seam, z in columns:
                y = top if upper else bottom
                root = y + sign * 8
                at, _, _, _ = cheek.ray_cast(point(s*x, root, 150), -FORWARD)
                if shut:
                    y = seam - sign * .35
                h = (root - y) * .55
                z += (2.4 if shut else 0) - (0 if upper else 1.8)
                cloth.verts += [
                    point(s*x, y, z-3), point(s*x, y, z),
                    point(s*x, y+h, z+.6), at - FORWARD*.0015
                ]
            for col in range(n-1):
                for i in range(4*col, 4*col + 3):
                    quad = [i, i+4, i+5, i+1]
                    cloth.faces.append(quad if s*sign > 0 else quad[::-1])
            return cloth

        for upper, name in [(True, "eye_top"), (False, "eye_bottom")]:
            obj = put(name+"."+tag, fold(upper, False), "skin", "lids")
            shape(obj, "Blink", fold(upper, True).verts)

        def lash(shut):
            path = []
            for i, (x, y, _, seam, z) in enumerate(columns):
                w = (.1, .4, .75, .85, 1, 1.15, 1.2, 1, .72, .35, .1)[i]
                edge = point(s*x, seam if shut else y, z+(2.6 if shut else .2))
                path.append((edge, w/1000, .001))
            return loft(path, UP, sides=6)

        rim = put("upper_lid."+tag, lash(False), "eye", "lids")
        shape(rim, "Blink", lash(True).verts)

    for s, tag in TAGS:
        def side(name, rows, colour, ref=UP, group="face", sides=6):
            tuft(f"{name}.{tag}",
                 [((s*x, y, z), w, d) for x, y, z, w, d in rows],
                 colour, ref, group, sides)

        # Lean the rim back, with an inset concha and a soft lobe.
        oval("ear."+tag, (87*s, -8, .5), (15, 30, 20), "nose", 10)
        oval("ear_fold."+tag, (97*s, -7, 2), (6, 19, 12), "skin_shadow")
        side("helix", [(95, 2, 15, 3, 3), (99, 13, 12, 5, 5),
                       (101, 19, -3, 5, 6), (101, 11, -15, 5, 5),
                       (100, -8, -15, 4, 4), (96, -23, -5, 3, 3)],
             "nose", RIGHT)
        side("fold", [(101, 4, 5, 2, 2), (103, 1, -3, 3, 3),
                      (103, -8, -5, 3, 3), (100, -14, 0, 2, 2)],
             "nose", RIGHT)
        oval("tragus."+tag, (99*s, -11, 10), (6, 7, 6), "nose")
        oval("nares."+tag, (11*s, -32, 113), (3.8, 1.5, 4), "lip", 8)

        # The upper lid cuts across the iris. Let the brow sit a little
        # lower at the outer corner and keep the two catchlights aligned.
        side("sclera", [(17, 3, 92, .6, 1), (23, 4, 90, 3.6, 4),
                        (30, 5, 89, 5.2, 5.6), (37, 5, 87, 5.5, 6),
                        (44, 5, 84, 3.7, 4.8), (50, 5, 81, .5, 1)],
             "ivory", sides=8)
        oval("iris."+tag, (32*s, 5.3, 91.8), (6.4, 5.45, 4.3), "iris", 12)
        oval("pupil."+tag, (32*s, 5.3, 94.7), (3.9, 4.2, 2.5), "eye", 10)
        oval("glint."+tag, (32*s-1.8, 7.2, 96.6), (1.2, 1.2, 1.2), "glint")
        eyelids(s, tag)
        side("brow", [(12, 23, 102, 2.5, 3), (21, 24+s, 103, 4.4, 5),
                      (37, 27+s, 98, 4.9, 5), (49, 26+s, 91, 3.7, 5),
                      (58, 22, 83, 2.3, 4), (64, 17, 76, .6, 2)], "hair_dark")
        side("moustache", [(0, -43, 105, 4, 5), (10, -43, 106, 6.4, 6),
                           (24, -44, 103, 5.7, 6), (33, -47, 98, 5.6, 5),
                           (41, -54, 94, 4, 4), (43, -61, 93, 1, 1)],
             "hair", UP, "moustache")
        side("whiskers", [(77, 10, 26, 10, 6), (80, -7, 26, 13, 6),
                          (79, -28, 28, 15, 6), (72, -43, 32, 12, 5),
                          (66, -50, 37, 4, 3)], "hair", FORWARD, "beard")

    put("goatee", section([
        (-105, 78, 13, 13), (-100, 79, 24, 25),
        (-89, 84, 31, 26), (-77, 89, 28, 20),
        (-69, 98, 15, 9), (-63, 98, 9, 5)
    ], 12, .82), "hair", "goatee")

    # The hair envelope follows the skull, receding at the temples.
    # Lift the foremost rings to form a shallow widow's peak.
    hair = section([(-23, -4, 76, 86), (-22, -4, 89, 99),
                    (-9, -5, 95, 109), (38, -7, 99, 114),
                    (70, -9, 96, 110), (92, -11, 86, 98),
                    (113, -13, 63, 81), (126, -15, 29, 39),
                    (128, -15, 9, 12)], 20, .84)
    for i, v in enumerate(hair.verts[:80]):
        angle = math.tau*i/20
        front = -math.sin(angle)
        ring = i//20
        lift = (.067, .069, .059, .019)[ring]
        if front > 0:
            v.y += front * lift + .005 * math.sin(v.x * 36 + .2)
        else:
            v.y += front * (.052, .044, .030, .018)[ring]
            v.y += .005 * math.cos(angle * 7) * (1-ring/3)
    put("hair", hair, "hair")
    for s, tag in TAGS:
        side("temple", [(60, 46, 68, 13, 10), (78, 35, 57, 19, 13),
                        (89, 27, 24, 21, 12), (92, 12, 8, 8, 6),
                        (89, -4, 17, 1, 2)], "hair", sides=8)
        side("sweep", [(67, 45, 70, 8, 6), (84, 34, 57, 10, 9),
                       (91, 28, 21, 10, 7), (94, 29, -11, 8, 5),
                       (92, 33, -37, 1, 1)], "hair_light")
        # Feathered locks peek out below the band and curl back over
        # the ears. Keep the cropped and tied styles close to the neck.
        side("flick", [(64, 42, 74, 4, 3), (84, 29, 62, 10, 8),
                       (96, 23, 44, 13, 10), (103, 23, 25, 10, 6),
                       (106, 27, -4, 1, 1)], "hair_light", UP, "cap")
        side("curl", [(83, 24, 54, 6, 5), (94, 20, 42, 12, 9),
                      (97, 19, 24, 10, 9), (101, 24, 7, 6, 5),
                      (101, 28, -5, 1, 1)], "hair", UP, "cap")
        side("curl_tip", [(91, 22, 48, 2, 2), (103, 20, 31, 5, 4),
                          (105, 22, 14, 3, 3), (101, 28, -5, .6, 1)],
             "hair_light", UP, "cap", 5)
        side("behind_ear", [(83, 10, -33, 11, 7), (94, -4, -34, 17, 12),
                            (98, -19, -50, 15, 10), (91, -24, -71, 11, 7),
                            (86, -15, -90, 2, 1)], "hair", UP, "cap")
        side("nape", [(77, -9, -38, 8, 8), (85, -27, -42, 12, 9),
                      (88, -40, -59, 11, 9), (82, -41, -80, 8, 5),
                      (76, -34, -95, 1, 1)], "hair", UP, "cap")
        side("wave", [(77, -7, -53, 5, 5), (82, -18, -67, 11, 9),
                      (86, -26, -83, 10, 6), (77, -21, -103, 7, 5),
                      (70, -13, -114, 1, 1)], "hair_light", UP, "cap")
        side("taper", [(61, -22, -61, 8, 8), (72, -45, -64, 13, 10),
                       (75, -57, -78, 11, 7), (70, -59, -93, 7, 5),
                       (62, -53, -106, 1, 1)], "hair", RIGHT, "cap")
        for i in range(4):
            path = []
            for t, y, w, depth, radius in [
                    (0, 27, 8, 6, .95), (.10, 4, 16, 8, 1),
                    (.18, -30, 17, 7, .99), (.25, -56, 9, 5, .95),
                    (.31, -71, 1, 1, .9)]:
                a = .17 + i*.34 + .07*s - t
                x = 97*radius*math.sin(a)
                z = -7 - 111*radius*math.cos(a)
                path.append((x, y*math.cos(a), z, w, depth))
            ref = V((s*math.cos(a), 0, math.sin(a)))
            side(f"lock{i}", path, "hair_light" if i == 2 else "hair", ref)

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
    tuft("knot", [((0, 80, -76), 29, 29), ((0, 108, -106), 52, 48),
                  ((0, 137, -123), 61, 48), ((0, 159, -131), 53, 40),
                  ((0, 172, -127), 27, 27), ((0, 174, -120), 9, 12)],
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
        put(f"tail.{i}", profile(reversed(rows), 6), colour, "tresses")

    # The clear and tinted pairs share the same rims and temple arms.
    tuft("bridge", [((-12, 9, 114), 3, 3), ((0, 13, 118), 3, 3),
                    ((12, 9, 114), 3, 3)], "ink", UP, "frames")
    for s, tag in TAGS:
        centre = point(39*s, 4, 106)
        across = V((1, 0, -.26*s))
        def curve(t):
            return math.copysign(abs(t)**.74, t)
        rim = [(.029*curve(math.cos(i*math.tau/16)),
                .020*curve(math.sin(i*math.tau/16))) for i in range(16)]
        rings = [(centre + across*x + UP*y, .0031, .0032)
                 for x, y in rim + rim[:1]]
        put(f"rims.{tag}", loft(rings, FORWARD, sides=6), "ink", "frames")
        put(f"lens.{tag}", patch(centre, across, UP, rim), "lens", "lenses")
        side("hinge", [(63, 14, 100, 4, 3), (75, 14, 98, 4, 4),
                       (82, 14, 84, 4, 3), (94, 17, 30, 4, 3),
                       (99, 18, -6, 4, 3), (98, 5, -20, 3, 2)],
             "ink", UP, "frames")
        put("rivet."+tag, blob(point(s*72, 15, 102), (.004, .003, .002),
                              6, 4), "buckle", "frames")

    crown = section([(38, -8, 104, 123), (51, -8, 106, 125),
                     (90, -11, 103, 117), (115, -14, 78, 91),
                     (130, -17, 38, 48), (133, -17, 9, 10)], 16, .91)
    put("cap", crown, "cap", "cap")
    # Panel seams follow the curved cap up under the button.
    for i in (0, 3, 5, 8, 11, 13):
        path = [(v, .0013, .0013) for v in crown.verts[i::16]]
        angle = math.tau*i/16
        put(f"seam.{i}", loft(path, V((math.sin(angle), 0,
                                      math.cos(angle))), sides=4),
            "cap_dark", "cap")
    put("band", section([(34, -8, 105, 124), (38, -8, 107, 126),
                         (48, -8, 107, 126), (50, -8, 105, 124)],
                        16, .91), "cap_dark", "cap")
    brim = loft([(point(0, y, z), width / 1000, .005)
                 for y, z, width in [(47, 43, 75), (53, 91, 92),
                                     (61, 142, 87), (65, 176, 67),
                                     (70, 187, 42)]], RIGHT, sides=12,
                turn=math.pi/12)
    for v in brim.verts:
        v.y -= 3.1 * v.x**2
    put("brim", brim, "cap_dark", "cap")
    put("cap_stud", blob(point(0, 133, -17), (.013, .006, .013), 8, 4),
        "cap_dark", "cap")
    put("adjuster", slab(point(0, 43, -134), (.046, .010, .004)),
        "strap", "cap")
    put("adjuster_buckle", slab(point(12, 43, -139), (.012, .012, .003)),
        "buckle", "cap")

    mark = patch(point(0, 86, 105), RIGHT, V((0, .93, -.43)),
                 [(-.030, -.013), (-.018, -.013), (0, .004),
                  (.018, -.013), (.030, -.013), (0, .018)], .004)
    for v in mark.verts:
        v.z -= 5.3 * v.x**2
    put("badge", mark, "ivory", "cap")


def skate(build, side, tag):
    """High-cuff hockey skate, bound to the same ankle as a trail boot.

    Keep 77 mm between the sole and the belly of the rocker, as in
    skate_runner in avatar.hh. Only the steel touches the ice.
    """
    x = .11 * side

    def put(name, cage, colour, bevel=0, bone="foot"):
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
    build.part("seat", profile([
        (.832, 0, -.024, .128, .087), (.87, 0, -.023, .18, .133),
        (.935, 0, -.016, .199, .149), (1.002, 0, 0, .178, .124),
        (1.033, 0, 0, .169, .115)
    ], 16, .86), "denim", ["pelvis"], levels=0)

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
            (.637, .004, .008, .076, .086), (.67, .004, .007, .079, .091),
            (.72, .002, .008, .084, .097), (.785, 0, .007, .093, .109),
            (.811, 0, .006, .094, .109), (.842, 0, 0, .105, .122),
            (.91, -.004, -.012, .108, .141), (.97, -.01, -.014, .099, .128),
            (1.004, -.017, -.009, .085, .107),
        ], 12, .83)
        for i, v in enumerate(shorts.verts):
            if 3 <= i//12 <= 5:
                v.y += s * (v.x-x) * .28 + v.z * .11
            if i//12 >= 5 and abs(v.x) < .02:
                v.x = .001 * s
        # Blend up onto the belt independently of how close the hip
        # joint is. A high knee must not pull the waistband with it.
        build.part(f"shorts.{tag}", shorts, "denim", [thigh, "pelvis"],
                   levels=0, blend=lambda v: min(1, max(0, (v.y-.73)/.22)))
        piece("short_hem", leg([
            (.632, .004, .008, .078, .089),
            (.636, .004, .008, .081, .092),
            (.659, .004, .007, .082, .093),
            (.664, .004, .007, .081, .091)
        ], 12, .83), "denim_dark")
        front = V((s*.965, 0, .265)).normalized()
        axes = (UP.cross(front), UP, front)
        pocket = V((.180*s, .739, .030))
        piece("cargo", slab(pocket, (.062, .061, .016), axes),
              "denim", bevel=.009)
        piece("flap", slab(pocket + UP*.042 + front*.014,
                           (.064, .018, .008), axes), "denim_dark", bevel=.006)
        piece("stud", blob(pocket + UP*.038 + front*.022, (.007,)*3, 6, 4),
              "buckle")
        # Stagger the two heads of the calf. The medial belly hangs
        # lower, the front has a narrow tibial ridge and a flat patella.
        calf = leg([
            (.111, .008, -.008, .041, .048),
            (.220, .009, -.012, .041, .045),
            (.256, .009, -.014, .044, .049),
            (.310, .005, -.020, .055, .061),
            (.358, .003, -.023, .063, .072),
            (.396, .002, -.020, .062, .071),
            (.445, .001, -.006, .056, .060),
            (.476, .001, .008, .053, .056),
            (.504, .001, .012, .057, .065),
            (.528, .001, .014, .059, .064),
            (.548, -.002, .010, .059, .063),
            (.582, -.004, .008, .066, .073),
            (.638, -.003, .005, .070, .079),
            (.700, -.002, .001, .068, .076),
        ], 14, .94)
        for v in calf.verts:
            side = s * (v.x-x)
            if .26 < v.y < .45:
                v.y += side * .30
                if v.z > .012:
                    v.z += .009 * math.exp(-((side-.006)/.022)**2)
                if v.z < -.042:
                    v.z += .01 * math.exp(-((side-.007)/.020)**2)
            elif .47 < v.y < .55 and v.z > .04:
                v.z += .009 * math.exp(-(side/.032)**2)
            elif .55 < v.y < .62:
                v.y += side * .18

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
        piece("sock", leg([
            (.095, .008, -.006, .048, .052),
            (.185, .008, -.006, .052, .057),
            (.196, .008, -.008, .057, .062),
            (.207, .008, -.01, .051, .057),
            (.219, .008, -.012, .057, .062),
            (.243, .008, -.014, .056, .062),
            (.246, .008, -.014, .05, .055),
        ]), "wool", [shin])
        piece("sock_stripe", leg([
            (.22, .008, -.012, .058, .063),
            (.229, .008, -.013, .058, .063),
        ]), "jacket_dark", [shin])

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
            piece(name, cage, colour, [foot])

        boot("sole", [(.003, .054, .061, .141), (.012, .054, .066, .147),
                      (.024, .054, .067, .147)], "sole")
        boot("welt", [(.021, .054, .068, .148), (.041, .054, .068, .148),
                      (.047, .054, .064, .144)], "welt")
        boot("boot", [(.04, .055, .064, .144), (.064, .055, .064, .141),
                      (.083, .051, .063, .134), (.094, .034, .061, .116),
                      (.114, .012, .058, .092), (.143, -.003, .059, .076),
                      (.172, -.008, .059, .07)], "leather")
        boot("ankle", [(.143, -.007, .061, .076), (.152, -.007, .067, .076),
                       (.172, -.007, .066, .074), (.18, -.007, .057, .066)],
             "sole")
        piece("tongue", slab(V((x, .143, .068)), (.035, .053, .012),
                             (RIGHT, V((0, .92, -.39)), V((0, .39, .92)))),
              "strap", [foot], bevel=.008)
        piece("pull", slab(V((x, .144, -.081)), (.014, .049, .007)),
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


def shirt_model(build):
    # The shirt hangs from the shoulders, darts in under the harness,
    # then flares over the hips. Alternate the direction of the folds.
    part = build.part
    trunk = ["pelvis", "spine", "chest"]
    shirt = profile([
        (.953, 0, -.004, .201, .163), (.963, 0, -.004, .201, .165),
        (1.015, 0, -.002, .191, .146), (1.038, 0, .002, .181, .136),
        (1.070, 0, -.002, .183, .138), (1.093, 0, -.003, .174, .131),
        (1.144, 0, -.004, .172, .128), (1.204, 0, -.003, .178, .130),
        (1.247, 0, .001, .190, .133), (1.309, 0, .005, .207, .146),
        (1.380, 0, .003, .216, .152), (1.430, 0, 0, .222, .144),
        (1.474, 0, -.004, .220, .116), (1.502, 0, -.005, .178, .102),
        (1.525, 0, -.004, .123, .078), (1.533, 0, 0, .080, .064),
    ], 24, .81)
    for i, p in enumerate(shirt.verts):
        row = i//24
        if row < 2:
            # A small centre split with two points falling over the
            # shorts. Scoop up the sides to clear the cargo pockets.
            flare = abs(p.x) / .201
            p.y += .024 * flare**2
            if p.z > .05:
                p.y += .045 * max(0, 1 - abs(p.x)/.051)
                p.y -= .023 * max(0, 1 - abs(abs(p.x)-.070)/.096)
            else:
                p.y -= .014 * (1-flare)
        elif 2 <= row <= 7:
            # Folds pull towards the hip on one side and turn under
            # the straps on the other. Keep the button line straight.
            bias = (.05, .16, .19, .15, -.11, -.23)[row-2]
            p.y += bias * p.x + .007 * math.sin(27*p.x)
            tuck = math.sin(38*p.x + 17*p.y + 3*p.z)
            p.z += .010 * tuck * min(1, abs(p.x)/.07)
        elif row > 11 and p.z > 0:
            opening = max(0, 1-abs(p.x)/.088)
            p.y -= opening * (row-11) * .021
        elif row in (9, 10, 11) and p.z > .060:
            p.z += .006 * math.exp(-((abs(p.x)-.077)/.046)**2)
    # Turn the hem sharply. The diagonal folds soften over the ribs.
    shirt.faces.pop(-2)  # open underside of the untucked hem
    crease(shirt, lambda i: i//24 == 0)
    part("shirt", shirt, "jacket", trunk, levels=0, sharpness=4)
    # Seat the centre of the placket on the front seam.
    front = [(.998, .155), (1.015, .150), (1.038, .143),
             (1.070, .140), (1.093, .134), (1.144, .129), (1.204, .132),
             (1.247, .139), (1.309, .156), (1.380, .161), (1.427, .149)]
    part("placket", loft([(V((0, y, z)), .013, .004) for y, z in front],
                         RIGHT, sides=6), "jacket_dark", trunk,
         levels=0, sharpness=4)
    for k in (2, 5, 7, 10):
        y, z = front[k]
        part(f"button.{k}", blob(V((0, y, z+.005)), (.007, .007, .004),
                                 7, 4), "button", trunk,
             sharpness=4, levels=0)

    collar = profile([
        (1.476, 0, 0, .110, .094), (1.504, 0, 0, .096, .087),
        (1.541, 0, -.004, .091, .086), (1.550, 0, -.006, .090, .085),
    ], 16)
    for p in collar.verts:
        p.y -= max(p.y - 1.504, 0) * (p.z - .014)
    # Cut the V on the same pair of seams on every ring. A height
    # test alone can leave a flap sticking up out of the collar.
    collar.faces = [f for f in collar.faces if len(f) == 4 and
                    not 10 <= f[0] % 16 < 14]
    inner = len(collar.verts)
    collar.verts.extend(V((x*.92, y, z*.92)) for x, y, z in collar.verts[:])
    collar.faces += [[i+inner for i in reversed(f)] for f in collar.faces]
    for i in range(16):
        if not 10 <= i < 14:
            a, b = 48+i, 48+(i+1) % 16
            collar.faces.append([a, b, b+inner, a+inner])
    for i in (0, 16, 32):
        a, b = i+10, i+14
        collar.faces.append([a, a+inner, a+inner+16, a+16])
        collar.faces.append([b, b+16, b+inner+16, b+inner])
    part("collar", collar, "jacket_dark", ["chest"], levels=0)
    for s, tag in TAGS:
        # Two pressed wings, each folded over a darker inside face.
        # A narrow ridge runs through the point above the placket.
        # Three rails follow the crease from the neck to the point.
        # Wind both faces so the inside shows when the hiker looks down.
        wing = Cage()
        rails = [
            ((.052, 1.553, .076), (.078, 1.550, .064), (.098, 1.538, .032)),
            ((.043, 1.507, .118), (.075, 1.511, .115), (.102, 1.499, .099)),
            ((.034, 1.469, .143), (.064, 1.481, .148), (.099, 1.481, .132)),
            ((.059, 1.439, .156), (.063, 1.429, .160), (.066, 1.440, .156)),
        ]
        for depth in (0, -.006):
            for rail in rails:
                wing.verts += [V((s*x, y, z+depth)) for x, y, z in rail]
        for j in (0, 1, 3, 4, 6, 7):
            wing.faces += [[j, j+3, j+4, j+1], [j+12, j+13, j+16, j+15]]
        rim = [0, 3, 6, 9, 10, 11, 8, 5, 2, 1, 0]
        for a, b in zip(rim, rim[1:]):
            wing.faces.append([b, a, a+12, b+12])
        if s < 0:
            wing.faces = [f[::-1] for f in wing.faces]
        crease(wing, lambda i: (i//2) % 2 if i < 12 else 2)
        part(f"collar_tip.{tag}", wing, "jacket", ["chest"], levels=0)
        part(f"lapel.{tag}", loft([
            (V((s*.061, 1.539, .065)), .009, .006),
            (V((s*.044, 1.487, .126)), .011, .007),
            (V((0, 1.432, .148)), .010, .006)
        ], RIGHT, sides=6), "jacket_dark", ["chest"], levels=0)


def neckerchief(build):
    # A bias-cut square rolled up under the collar, tied a little to
    # one side. The two free tips bend out from under the knot.
    def cloth(name, path, ref, colour="kerchief", group="kerchief", n=8):
        cage = loft([(V(p), w, d) for p, w, d in path], ref, sides=n)
        obj = build.part(name, cage, colour, ["chest"], levels=0)
        obj["hiker_group"] = group
        obj.hide_render = True
        obj.hide_set(True)

    cloth("neckerchief", [
        ((-.024, 1.458, .140), .022, .016),
        ((-.043, 1.479, .114), .031, .021),
        ((-.064, 1.512, .067), .030, .021),
        ((-.079, 1.522, .003), .029, .015),
        ((-.055, 1.528, -.055), .026, .019),
        ((0, 1.531, -.068), .025, .019),
        ((.056, 1.526, -.054), .027, .020),
        ((.078, 1.522, .006), .028, .016),
        ((.064, 1.507, .082), .032, .019),
        ((.032, 1.488, .117), .029, .020),
        ((-.019, 1.456, .152), .020, .013)
    ], UP)
    cloth("kerchief_fold", [
        ((-.015, 1.469, .156), .009, .008),
        ((.031, 1.496, .127), .012, .012),
        ((.055, 1.509, .102), .010, .010),
        ((.074, 1.523, .067), .003, .005),
    ], UP, "kerchief_dark", n=6)
    cloth("knot", [
        ((-.035, 1.429, .158), .018, .013),
        ((-.032, 1.434, .159), .026, .021),
        ((-.028, 1.458, .155), .028, .022),
        ((-.021, 1.470, .151), .026, .023),
        ((-.017, 1.473, .149), .021, .016)
    ], RIGHT)
    cloth("tail.long", [
        ((-.033, 1.443, .158), .011, .005),
        ((-.046, 1.417, .161), .020, .007),
        ((-.052, 1.397, .163), .026, .006),
        ((-.050, 1.371, .171), .022, .006),
        ((-.059, 1.353, .183), .015, .005),
        ((-.066, 1.339, .187), .002, .003)
    ], RIGHT, group="tails")
    cloth("tail.short", [
        ((-.027, 1.443, .164), .010, .004),
        ((-.015, 1.425, .170), .015, .007),
        ((.006, 1.407, .173), .021, .006),
        ((.023, 1.389, .175), .016, .006),
        ((.035, 1.383, .179), .002, .003)
    ], RIGHT, group="tails")
    cloth("tail.stripe", [
        ((-.072, 1.369, .172), .002, .003),
        ((-.057, 1.364, .183), .003, .002),
        ((-.042, 1.362, .184), .003, .002),
        ((-.034, 1.359, .178), .002, .002),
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
        along = (wr-el).normalized()
        across = along.cross(RIGHT).normalized()
        outward = across.cross(along) * s
        # Run the cap of the sleeve up under the strap, turning the
        # cloth over the deltoid. The bias folds meet the rolled cuff.
        sleeve = profile([
            (y, s*x, 0, w, d) for y, x, w, d in [
                (1.282, .244, .059, .064),
                (1.292, .242, .064, .071),
                (1.302, .239, .066, .073),
                (1.321, .237, .067, .076),
                (1.344, .234, .066, .077),
                (1.370, .231, .071, .083),
                (1.399, .228, .072, .092),
                (1.443, .223, .072, .096),
                (1.476, .214, .066, .093),
                (1.497, .193, .056, .084),
                (1.505, .172, .039, .068),
            ]
        ], 12)
        for i, p in enumerate(sleeve.verts):
            ring = i//12
            if ring >= 7:
                p.y -= .18*(s*p.x-.21)
            if 2 <= ring <= 5:
                p.y += .14*p.z + (.09 if ring > 3 else -.11)*(s*p.x-.24)
        crease(sleeve, lambda i: i//12 in (2, 4))
        build.part(f"sleeve.{tag}", sleeve, "jacket",
                   ["chest", upper], levels=0, sharpness=5)
        for index, (h, col) in enumerate(((.151, "jacket_dark"),
                                           (.164, "jacket"))):
            cuff = loft([
                (sh + down * (h-.019), .072, .064),
                (sh + down * (h-.014), .078+index*.003, .070+index*.002),
                (sh + down * (h+.013), .077+index*.003, .070+index*.002),
                (sh + down * (h+.019), .072, .065),
            ], FORWARD, sides=12)
            for p in cuff.verts:
                p.y += (.10 - index*.07) * p.z + .06 * (s*p.x-.24)
            crease(cuff, lambda i: i//12 == 1)
            piece(f"rolled.{index}", cuff, col, [upper])
        def palm(length, width=0, curl=0):
            return wr + along*length + across*width - outward*curl

        # Taper from the biceps into the elbow, then from the high
        # outside of the forearm to the two bones at the wrist.
        arm = loft([
            (el - down*.158, .058, .053),
            (el - down*.094+FORWARD*.005, .063, .056),
            (el - down*.049+FORWARD*.004, .055, .049),
            (el - down*.012-FORWARD*.007, .051, .045),
            (el + along*.011-FORWARD*.008, .051, .045),
            (el + along*.045+outward*.003, .056, .050),
            (el + along*.079+outward*.005, .058, .049),
            (el + along*.117+outward*.004, .053, .046),
            (el + along*.175, .044, .038),
            (el + along*.206, .040, .034),
            (wr - along*.027, .037, .031),
            (wr - along*.012, .036, .031),
            (wr, .035, .030),
            (palm(.015), .038, .029),
            (palm(.034, 0, .001), .043, .027),
            (palm(.055, 0, .002), .048, .026),
            (palm(.076, 0, .004), .047, .024),
            (palm(.089, .002, .005), .044, .019),
            (palm(.096, .003, .006), .037, .013)
        ], FORWARD, sides=12)
        for i, p in enumerate(arm.verts):
            if 5 <= i//12 <= 8:
                p += along * ((p-el).dot(outward)*.24 + (p-el).dot(across)*.17)
        # A continuous surface across the wrist, even with a bent grip.
        build.part(f"arm.{tag}", arm, "skin", [upper, fore, hand],
                   levels=0, sharpness=4)

        # An enamel trail shield on the outside of each sleeve.
        right, up = -FORWARD*s, -down
        normal = right.cross(up)
        badge = sh + down*.077 + normal*.070
        shield = [(-.038, -.021), (0, -.044), (.038, -.021),
                  (.038, .022), (0, .042), (-.038, .022)]
        pine = [(-.004, -.023), (.004, -.023), (.004, -.011),
                (.018, -.011), (.009, .001), (.014, .001), (0, .020),
                (-.014, .001), (-.009, .001), (-.018, -.011),
                (-.004, -.011)]
        for k, (scale, material) in enumerate(((1, "wool"), (.9, "lace"),
                                               (.75, "ink"), (1, "ivory"))):
            scale *= .90
            relief = patch(badge + normal*.003*k, right*scale, up*scale,
                           pine if k == 3 else shield, .004)
            for v in relief.verts:
                # Tilt and curl the border onto the tapered sleeve.
                h = (v-badge).dot(up)
                v += normal * (.05*h - 5.2*v.z**2)
            piece(f"shield.{k}", relief, material, [upper])
        if s == -1:
            centre = wr - along*.046
            piece("watch_band", loft([
                (centre - along*.015, .046, .039),
                (centre + along*.015, .044, .038)
            ], across, sides=12), "ink", [fore])
            for i, (radius, col) in enumerate(((.026, "buckle"),
                                                (.022, "ink"))):
                p = centre + outward*(.039+.006*i)
                piece(f"watch.{i}", loft([(p-outward*.005, radius, radius),
                                         (p+outward*.005, radius, radius)],
                                        across, sides=12), col, [fore])

        # Curled fingers, stepped knuckles, thenar pad and thumb.
        for i, width in enumerate((.032, .010, -.012, -.033)):
            length = (.073, .08, .074, .059)[i]
            closed = loft([
                (palm(.071, width, .003), .013, .018),
                (palm(.086, width, .003), .012, .015),
                (palm(.081+length*.38, width, .009), .012, .013),
                (palm(.081+length*.51, width, .020), .011, .012),
                (palm(.079+length*.54, width, .034), .010, .012),
                (palm(.068+length*.46, width, .051), .009, .009),
                (palm(.060+length*.42, width, .054), .006, .006),
            ], across, sides=6)
            spread = width * 1.17
            relaxed = loft([
                (palm(.071, width, .003), .013, .018),
                (palm(.086, width, .003), .012, .015),
                (palm(.08+length*.36, width*1.06, .005), .012, .013),
                (palm(.08+length*.53, width*1.1, .008), .011, .012),
                (palm(.08+length*.71, spread, .011+i*.002), .010, .012),
                (palm(.08+length*.91, spread, .018+i*.004), .009, .009),
                (palm(.08+length, spread, .024+i*.005), .006, .006)
            ], across, sides=6)
            finger = piece(f"finger.{i}", relaxed, "skin")
            finger["hiker_group"] = "fingers"
            shape(finger, "Grip", closed.verts, .22)

        closed = loft([
            (palm(.016, .021, .007), .019, .016),
            (palm(.047, .035, .023), .019, .018),
            (palm(.064, .043, .042), .015, .014),
            (palm(.084, .035, .051), .013, .013),
            (palm(.091, .027, .054), .007, .008),
        ], across, sides=8)
        relaxed = loft([
            (palm(.016, .021, .007), .019, .016),
            (palm(.047, .035, .023), .019, .018),
            (palm(.064, .052, .034), .015, .014),
            (palm(.085, .064, .04), .013, .013),
            (palm(.098, .066, .04), .007, .008)
        ], across, sides=8)
        thumb = piece("thumb", relaxed, "skin")
        thumb["hiker_group"] = "fingers"
        shape(thumb, "Grip", closed.verts, .22)


def rucksack(build):
    # The bag and the roll move as a unit about the top of the harness.
    def bag(name, cage, colour, bevel=0):
        obj = build.part(name, cage, colour, ["chest"], levels=0,
                         bevel=bevel)
        obj["hiker_group"] = "pack"

    def box(name, at, size, colour, bevel=0):
        bag(name, slab(V(at), size), colour, bevel)

    bag("bag", profile([
        (1.102, 0, -.221, .138, .071), (1.119, 0, -.224, .159, .093),
        (1.207, 0, -.231, .172, .107), (1.271, 0, -.232, .167, .096),
        (1.38, 0, -.225, .155, .096), (1.441, 0, -.216, .152, .09),
        (1.48, 0, -.213, .135, .076),
    ], 16, .55), "pack")
    box("base", (0, 1.126, -.224), (.163, .033, .101), "pack_dark", .019)
    box("lid", (0, 1.455, -.225), (.17, .071, .116), "pack_dark", .041)
    box("lid_edge", (0, 1.407, -.324), (.151, .023, .021), "pack", .012)
    # A stitched route mark echoes the peak above the cap brim.
    box("label", (0, 1.458, -.343), (.059, .03, .006), "leather", .005)
    bag("summit", patch(V((0, 1.458, -.35)), -RIGHT, UP,
                          [(-.044, -.013), (-.025, -.013), (-.009, .004),
                           (.009, -.013), (.041, -.013), (.021, .009),
                           (.012, .002), (-.009, .021)], .003), "wool")
    box("map_case", (0, 1.223, -.348), (.097, .073, .042), "pack_dark", .019)
    box("map_flap", (0, 1.263, -.374), (.101, .034, .024), "pack", .016)
    box("map_tab", (0, 1.235, -.401), (.016, .043, .005), "welt", .004)
    bag("map_button", blob(V((0, 1.213, -.407)), (.01, .01, .005), 8, 4),
        "buckle")
    roll = V((0, 1.027, -.246))
    bag("bedroll", loft([(roll + RIGHT*x, r, r) for x, r in [
        (-.202, .065), (-.196, .078), (-.14, .08), (-.11, .073),
        (0, .079), (.11, .073), (.14, .08), (.196, .078), (.202, .065)
    ]], UP, sides=14), "bedroll")

    def harness(name, cage, colour, bevel=0):
        obj = build.part(name, cage, colour, ["chest"], levels=0, bevel=bevel)
        obj["hiker_group"] = "harness"

    for s, tag in TAGS:
        # A visible spiral on the rolled ends.
        coil = []
        for i in range(24):
            angle = .53*i
            r = .012 + .0021*i
            p = roll + V((s*.203, r*math.cos(angle), r*math.sin(angle)))
            coil.append((p, .003, .005))
        bag("coil."+tag, loft(coil, RIGHT, sides=4), "bedroll_dark")
        x = .119*s
        bag("cinch."+tag, loft([
            (roll+RIGHT*(x+dx), r, r)
            for dx, r in [(-.017, .077), (-.014, .081),
                          (.014, .081), (.017, .077)]
        ], UP, sides=14), "leather")
        box("loop."+tag, (x, 1.092, -.305), (.015, .048, .012), "leather")
        box("cinch_buckle."+tag, (x, 1.056, -.324), (.024, .019, .006),
            "buckle", .003)
        box("cinch_tip."+tag, (x, 1.056, -.330), (.014, .011, .003), "strap")
        box("pouch."+tag, (.177*s, 1.227, -.217), (.041, .095, .075),
            "pack_dark", .019)
        box("pouch_flap."+tag, (.188*s, 1.294, -.219), (.038, .034, .079),
            "pack", .017)
        box("pouch_tab."+tag, (.222*s, 1.264, -.219), (.008, .041, .016),
            "welt", .006)
        bag("pouch_stud."+tag, blob(V((.231*s, 1.264, -.219)),
                                     (.005, .01, .01), 6, 4), "buckle")
        bag("webbing."+tag, loft([
            (V((x, y, z)), .024, .009) for y, z in [
                (1.102, -.296), (1.118, -.32), (1.214, -.336),
                (1.327, -.321), (1.396, -.35), (1.487, -.345),
                (1.520, -.303), (1.522, -.195), (1.505, -.144),
                (1.45, -.115)
            ]
        ], RIGHT, sides=4, turn=math.pi/4), "leather")
        box("buckle."+tag, (x, 1.395, -.356), (.027, .026, .007),
            "buckle", .004)
        box("webbing_tip."+tag, (x, 1.395, -.364), (.016, .015, .003), "strap")
        # Leave the ends free below the brass buckles. The game swings
        # these pieces about their top edge as the rucksack rebounds.
        web = loft([
            (V((x, 1.383, -.364)), .018, .006),
            (V((x, 1.326, -.371)), .018, .005),
            (V((x+s*.004, 1.302, -.38)), .018, .005),
            (V((x+s*.009, 1.254+s*.012, -.391)), .017, .005),
            (V((x+s*.010, 1.246+s*.012, -.392)), .012, .005)
        ], RIGHT, sides=6)
        obj = build.part(f"tab.{tag}", web, "leather", ["chest"], levels=0)
        obj["hiker_group"] = "tabs"
        # Strap exits the back padding, loops over the clavicle and
        # narrows as it goes under the arm.
        harness("strap."+tag, loft([
            (V((s*sx, y, z)), w, .012) for sx, y, z, w in [
                (.105, 1.414, -.162, .037), (.114, 1.492, -.112, .034),
                (.126, 1.521, -.062, .032), (.133, 1.525, .018, .032),
                (.136, 1.498, .091, .032), (.137, 1.445, .140, .031),
                (.136, 1.381, .157, .031), (.127, 1.32, .152, .031),
                (.134, 1.257, .115, .029), (.145, 1.216, .078, .025),
                (.164, 1.193, .036, .020), (.167, 1.183, -.025, .019),
                (.138, 1.17, -.100, .019), (.123, 1.167, -.167, .019)
            ]
        ], RIGHT, sides=6), "leather")
        harness("keeper."+tag, slab(V((.134*s, 1.37, .169)),
                                     (.033, .022, .007)), "buckle", .004)
        harness("keeper_inset."+tag, slab(V((.134*s, 1.37, .177)),
                                           (.022, .012, .003)), "strap")
    harness("sternum", loft([
        (V((x, 1.321, z)), .022, .009) for x, z in [
            (-.145, .153), (-.083, .163), (0, .169),
            (.083, .163), (.145, .153)
        ]
    ], UP, sides=6), "strap")
    harness("chest_clasp", slab(V((.038, 1.321, .174)), (.026, .023, .009)),
            "buckle", .004)
    harness("chest_inset", slab(V((.038, 1.321, .183)), (.015, .014, .003)),
            "leather")


def model(build):
    head_model(build)
    shirt_model(build)
    neckerchief(build)
    rucksack(build)
    build.group = "legs"
    lower_body(build)
    build.group = "arms"
    arms(build)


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
