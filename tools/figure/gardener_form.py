"""Rest-pose modelling tools for the gardener. Game axes and metres."""

from math import cos, exp, pi, sin, tau

import bpy
from mathutils import Vector as V

import hiker_uv
from shapes import Cage, blender, blob, material, slab

X, Y, Z = V((1, 0, 0)), V((0, 1, 0)), V((0, 0, 1))
SIDES = ((-1, "L"), (1, "R"))
PARTS = ("legs", "feet", "arms", "grip", "dress", "belt", "collar", "face",
         "smile", "eyes", "hair", "hat", "shades")
SHAPES = {"grip": "Grip", "smile": "Smile"}

# sRGB swatches. The skin shader supplies the soft transmission on ears
# and fingertips. Metals and the curved lenses retain a smooth clear coat.
PALETTE = {
    "skin": ("ebb192", "skin"), "blush": ("edaa91", "skin"),
    "skin_shadow": ("cd8c75", "skin"), "fold": ("b47361", "skin"),
    "lips": ("be6d62", "skin"), "rose": ("da8879", "skin"),
    "nail": ("f5ceba", "plain"), "freckle": ("af6e53", "plain"),
    "mouth": ("552e32", "plain"), "teeth": ("f5e4ce", "plain"),
    "eyelash": ("4e312d", "plain"), "sclera": ("ffead4", "plain"),
    "iris": ("777753", "plain"), "pupil": ("251b1b", "plain"),
    "eye_light": ("ffeac7", "plain"),
    "hair": ("513122", "hair"), "hair_shade": ("35211d", "hair"),
    "hair_chestnut": ("71452e", "hair"), "hair_sun": ("966241", "hair"),
    "hair_amber": ("bd8958", "hair"), "hair_band": ("242229", "plain"),
    "jersey": ("29272c", "linen"), "jersey_edge": ("39363c", "linen"),
    "jersey_dark": ("252329", "linen"), "thread": ("514b50", "plain"),
    "shorts": ("25252a", "twill"), "binding": ("343236", "twill"),
    "felt": ("232225", "twill"), "felt_shade": ("1d1b20", "twill"),
    "felt_light": ("474346", "twill"), "ribbon": ("232122", "linen"),
    "leather": ("25282b", "leather"), "leather_edge": ("414549", "leather"),
    "leather_worn": ("52555a", "leather"), "zip": ("13171d", "plain"),
    "saddle": ("9a5429", "leather"), "saddle_edge": ("71371e", "leather"),
    "saddle_sun": ("bf8146", "leather"), "linen": ("d4aa73", "plain"),
    "birch": ("cfaa77", "wood"), "bone": ("e1bf8b", "plain"),
    "brass": ("c08846", "metal"), "silver": ("b9bdbe", "metal"),
    "wire": ("f0c283", "plain"), "gold": ("dda459", "plain"),
    "screw": ("d1d1d5", "plain"), "patina": ("625143", "metal"),
    "lens_ink": ("242344", "plain"), "lens_high": ("494577", "plain"),
    "lens_mid": ("454b96", "plain"), "lens_low": ("607bbd", "plain"),
    "lens_sky": ("92acda", "plain"), "glint": ("c8d2ef", "plain"),
}


def swatches(prefix, start, end, steps, kind):
    first, last = bytes.fromhex(start), bytes.fromhex(end)
    keys = []
    for i in range(steps):
        t = i/(steps-1)
        rgb = bytes(round(a+(b-a)*t) for a, b in zip(first, last))
        key = f"{prefix}_{i:02}"
        PALETTE[key] = (rgb.hex(), kind)
        keys.append(key)
    return keys


WARMTH = ["skin", *swatches("sun", "eaac90", "d88371", 7, "skin")]
SHADE = ["skin", *swatches("warm", "e6ad8e", "c58970", 5, "skin")]


def grain(mat, scale, depth, roughness=.61):
    """Match the game's metric fabric relief in Blender's material view."""
    tree = mat.node_tree
    tex = tree.nodes.new("ShaderNodeTexCoord")
    tex.location = (-870, -280)
    noise = tree.nodes.new("ShaderNodeTexNoise")
    noise.location = (-635, -280)
    noise.inputs["Scale"].default_value = scale
    noise.inputs["Detail"].default_value = 2.
    noise.inputs["Roughness"].default_value = roughness
    bump = tree.nodes.new("ShaderNodeBump")
    bump.location = (-405, -280)
    bump.inputs["Strength"].default_value = .58
    bump.inputs["Distance"].default_value = depth
    bsdf = tree.nodes.get("Principled BSDF")
    tree.links.new(tex.outputs["Object"], noise.inputs["Vector"])
    tree.links.new(noise.outputs["Fac"], bump.inputs["Height"])
    tree.links.new(bump.outputs["Normal"], bsdf.inputs["Normal"])


def paint(key):
    rgb, kind = PALETTE[key]
    colour = tuple(x/255 for x in bytes.fromhex(rgb))
    finish = {}
    if key.startswith("lens"):
        finish.update(metallic=.34, roughness=.24, coat=.64,
                      coat_roughness=.13)
    elif key in ("wire", "gold", "screw") or kind == "metal":
        finish.update(metallic=.84, roughness=.22, coat=.34)
    elif key in ("glint", "eye_light", "nail", "iris"):
        finish.update(roughness=.28, coat=.28)
    elif kind == "hair":
        finish.update(roughness=.57, sheen=.21)
    elif kind == "skin":
        finish.update(roughness=.67)
    elif kind == "leather":
        finish.update(roughness=.49, coat=.14)
    elif kind in ("twill", "linen"):
        finish.update(roughness=.86, sheen=.08)
    mat = material(key, colour, **finish)
    if kind in ("twill", "linen"):
        grain(mat, 633, .00052)
    if kind == "leather":
        grain(mat, 540, .00031)
    if kind == "skin":
        grain(mat, 772, .000055)
        inputs = mat.node_tree.nodes["Principled BSDF"].inputs
        inputs["Subsurface Weight"].default_value = .18
        inputs["Subsurface Scale"].default_value = .006
    mat["moppe_surface"] = kind
    return mat


def smooth(a, b, x):
    f = min(1., max(0., (x-a)/(b-a)))
    return f*f*(3-2*f)


def gauss(x, width):
    return exp(-(x/width)**2)


def power(x, exponent):
    return abs(x)**exponent * (1 if x >= 0 else -1)


def mix_bones(a, b, f):
    return {a: 1-f, b: f}


def curve(rows, samples=2):
    """Catmull-Rom samples with the endpoints clamped to the last knot."""
    out = []
    for i, (b, c) in enumerate(zip(rows, rows[1:])):
        a = rows[max(0, i-1)]
        d = rows[min(len(rows)-1, i+2)]
        for j in range(samples):
            t = j/samples
            out.append(tuple(q + .5*t*((r-p)+t*((2*p-5*q+4*r-s)
                             +t*(3*(q-r)+s-p))) for p, q, r, s in
                             zip(a, b, c, d)))
    return [*out, rows[-1]]


def rings(rows, sides, point, caps=(False, False), start=-pi):
    """Loft a measured cross section, with a continuous metric UV chart."""
    c = Cage()
    for j, row in enumerate(rows):
        for i in range(sides):
            a = start+tau*i/sides
            c.verts.append(V(point(row, a)))
            if j:
                x = j*sides+i
                y = j*sides+(i+1) % sides
                c.faces.append([x-sides, y-sides, y, x])
    if caps[0]:
        c.faces.append(list(reversed(range(sides))))
    if caps[1]:
        c.faces.append(list(range(len(c.verts)-sides, len(c.verts))))
    c.sides = sides
    return c


def section(rows, sides=18, shape=None, caps=(True, True), exponent=1):
    def point(row, a):
        y, x, z, width, depth = row
        p = V((x+width*power(sin(a), exponent), y,
               z+depth*power(cos(a), exponent)))
        return shape(p, a) if shape else p
    return rings(rows, sides, point, caps)


def sweep(path, radii, sides, ref=X, loop=False):
    """Transport a tapering section around a stitch, a limb or a lock."""
    points = [V(p) for p in path]
    if isinstance(radii, (float, int)):
        radii = [radii]*len(path)
    c = Cage()
    u = ref.copy()
    for index, (p, r) in enumerate(zip(points, radii, strict=True)):
        a = points[index-1] if index or loop else p
        b = points[(index+1) % len(path)] if index+1<len(path) or loop else p
        tangent = ((p-a).normalized()+(b-p).normalized()).normalized()
        if abs(u.dot(tangent)) > .998:
            u = tangent.orthogonal().normalized()
        v = tangent.cross(u).normalized()
        u = v.cross(tangent)
        w, d = (r, r) if isinstance(r, (int, float)) else r
        for i in range(sides):
            angle = tau*i/sides
            c.verts.append(p + u*(w*cos(angle)) + v*(d*sin(angle)))
            if index or loop:
                j = index*sides+i
                k = index*sides+(i+1) % sides
                n = len(path)*sides
                c.faces.append([(j-sides) % n, (k-sides) % n, k, j])
    if not loop:
        c.faces.append(list(reversed(range(sides))))
        c.faces.append(list(range(len(c.verts)-sides, len(c.verts))))
        c.sides = sides
    return c


class Studio:
    def __init__(self, path):
        # Append just the immutable rest rig. The new scene is self-contained.
        with bpy.data.libraries.load(str(path), link=False) as (source, dest):
            dest.armatures = [source.armatures[0]]
        bones = dest.armatures[0].copy()
        bones.name = "gardener_rig"
        self.rig = bpy.data.objects.new(bones.name, bones)
        scene = bpy.context.scene
        scene.collection.objects.link(self.rig)
        self.rig.show_in_front = False
        self.layers = {}
        for name in PARTS:
            layer = bpy.data.collections.new(name)
            scene.collection.children.link(layer)
            self.layers[name] = layer
        self.group = PARTS[0]
        self.paints = {}

    def joint(self, bone):
        p = self.rig.data.bones[bone].head_local
        return V((p.x, p.z, -p.y))

    def add(self, name, cage, key, skin, morph=None, smooth=True, bevel=0):
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata([blender(v) for v in cage.verts], [], cage.faces)
        mesh.update()
        if mesh.validate():
            raise ValueError(f"{name} needed mesh repair")
        obj = bpy.data.objects.new(name, mesh)
        self.layers[self.group].objects.link(obj)
        obj.parent = self.rig
        obj["gardener_part"] = self.group
        if key not in self.paints:
            self.paints[key] = paint(key)
        mesh.materials.append(self.paints[key])
        for f in mesh.polygons:
            f.use_smooth = smooth
        kind = PALETTE[key][1]
        if kind in ("hair", "linen", "twill", "leather", "wood"):
            if hasattr(cage, "sides"):
                hiker_uv.sweep(obj, cage.sides)
            elif len(cage.verts) == 8:
                hiker_uv.facets(obj)
        groups = {}
        for i, p in enumerate(cage.verts):
            weights = {skin: 1} if isinstance(skin, str) else skin(p)
            total = sum(weights.values())
            for bone, amount in weights.items():
                if amount <= 0:
                    continue
                if bone not in groups:
                    groups[bone] = obj.vertex_groups.new(name=bone)
                groups[bone].add([i], amount/total, "REPLACE")
        if morph is not None:
            obj.shape_key_add(name="Basis")
            key = obj.shape_key_add(name=SHAPES[self.group])
            key.value = 0
            for i, p in enumerate(cage.verts):
                v = morph(p) if callable(morph) else morph[i]
                key.data[i].co = blender(v)
        if bevel:
            mod = obj.modifiers.new("Rolled edge", "BEVEL")
            mod.width = bevel
            mod.segments = 2
            mod.limit_method = "ANGLE"
            mod.harden_normals = True
        mod = obj.modifiers.new("Joints", "ARMATURE")
        mod.object = self.rig
        mod.use_deform_preserve_volume = True
        return obj

    def complexion(self, obj, tone):
        """Paint contiguous blush bands without faceting the smooth normals."""
        indices = {"skin": 0}
        for face in obj.data.polygons:
            p = face.center
            t = tone(V((p.x, p.z, -p.y)))
            ramp = WARMTH if t >= 0 else SHADE
            key = ramp[min(len(ramp)-1, round(abs(t)*(len(ramp)-1)))]
            if key not in indices:
                indices[key] = len(obj.data.materials)
                if key not in self.paints:
                    self.paints[key] = paint(key)
                obj.data.materials.append(self.paints[key])
            face.material_index = indices[key]

    def wire(self, name, key, points, radius, skin, sides=6, ref=X,
             loop=False, morph=None):
        c = sweep(points, radius, sides, ref, loop)
        return self.add(name, c, key, skin, morph=morph)

    def oval(self, name, key, centre, radii, skin, n=10, m=6, morph=None):
        return self.add(name, blob(V(centre), radii, n, m), key, skin,
                        morph=morph)

    def box(self, name, key, centre, size, skin, bevel=0, axes=(X, Y, Z)):
        c = slab(V(centre), V(size)*.5, axes)
        return self.add(name, c, key, skin, bevel=bevel, smooth=bool(bevel))
