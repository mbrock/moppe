"""Prepare the reusable waterfront and orchard assemblies in models/riga.blend.

Check the editable model and rebake it with the stock rigid exporter.

    blender -b models/riga.blend -P tools/figure/riga.py -- --check
    nix run .#blender -- -b models/riga.blend -P tools/figure/export_model.py -- riga_model

Optional one-way import from the artist's two layout studies, numbered
collections in metres. This replaces the game model and discards hand edits.

    blender -b --factory-startup -P tools/figure/riga.py -- a.blend b.blend

Only positions, polygons and a small set of paint properties cross into the
new empty scene. No linked objects, original names, reference imagery, UVs,
terrain, map coordinates, cameras or scripts are needed to export the kit.
"""

from array import array
from collections import defaultdict
from math import atan2, cos, hypot, pi, sin
from pathlib import Path
import sys

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).parent))
from riga_layout import ORIGINS  # noqa
import riga_art as art  # noqa
import riga_maple as maple  # noqa
import riga_yard as yard  # noqa


OUT = Path(__file__).resolve().parents[2] / "models/riga.blend"
LEVELS = ("", "_mid", "_far")

# Each study has a stable collection number for every subassembly.
RIVER = {
    "01c": "sauna", "02c": "picnic", "02d": "yard",
    "03": "pier", "03b": "pier",
    "04": "sauna", "04b": "hot_room", "04c": "lounge",
    "04d": "brickwork", "04e": "brickwork", "05": "roof",
    "06": "furnace", "06b": "furnace",
    "07": "bus", "07b": "bus", "07c": "bus",
    "08": "wall", "08b": "murals", "08c": "return",
    "08d": "return_art", "08e": "tail",
    "09": "container", "09b": "awning", "09e": "awning", "09c": "garden",
    "10": "bar", "10c": "bar", "10b": "fire", "10d": "fire",
    "11": "treehouse", "11c": "treehouse_roof", "11b": "pallets",
    "12": "camp", "12b": "hammock", "12c": "swing",
}

ORCHARD = {
    "04": "house", "05": "streetfront", "06": "streetfront",
    "07": "sheds", "08": "fences",
    "10": "workbench", "11": "bench", "12": "picnic",
    "13": "picnic", "14": "picnic", "15": "playhouse",
    "21": "rear_beds",
    "22": "rear_beds", "23": "beds", "24": "second_bed", "25": "beds",
}

WOOD = set("oak cedar pallet plank old rail straw bark birch pine wood "
           "graywood sandwood brown ply plumwood seat".split())
METAL = set("aluminium copper tin zinc iron roof rust wire salt".split())
CLOTH = set("canvas strip linen velvet patch bluegrey wine rope teal".split())
LAMPS = set("warm lime cold lamp magenta".split())

# Model-space colours survive the file boundary, the material nodes do not.
COLOURS = {}


def linear(hex_colour):
    def channel(pair):
        c = int(pair, 16) / 255
        return c / 12.92 if c <= .04045 else ((c + .055) / 1.055)**2.4
    return tuple(channel(hex_colour[i:i+2]) for i in [0, 2, 4])


def remember_paints(prefix):
    for mat in bpy.data.materials:
        if mat.name.isascii() and mat.name.islower() and mat.name.isalpha():
            COLOURS[prefix + mat.name] = tuple(mat.diffuse_color[:3])


def paint(key):
    if key in bpy.data.materials:
        return bpy.data.materials[key]
    prefix, name = key.split("_", 1)
    mat = bpy.data.materials.new(key)
    rgb = linear(art.INKS[name]) if prefix == "paint" else COLOURS[key]
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    mat.diffuse_color = (*rgb, 1)
    bsdf.inputs["Base Color"].default_value = mat.diffuse_color

    def finish(surface, roughness, metallic=0, sheen=0, coat=0):
        mat["moppe_surface"] = surface
        mat.roughness = bsdf.inputs["Roughness"].default_value = roughness
        mat.metallic = bsdf.inputs["Metallic"].default_value = metallic
        bsdf.inputs["Sheen Weight"].default_value = sheen
        bsdf.inputs["Coat Weight"].default_value = coat
        bsdf.inputs["Coat Roughness"].default_value = .25

    if prefix == "paint":
        if name in ("iron", "chrome", "dust"):
            finish("metal", .47, .44)
        elif name == "cone":
            finish("canvas", .68)
        else:
            finish("plain", .71)
    elif name == "glass":
        finish("plain", .16, .08, coat=.22)
        bsdf.inputs["Transmission Weight"].default_value = .62
    elif name in ("greenhouse", "mesh"):
        finish("canvas", .53, sheen=.12)
        bsdf.inputs["Transmission Weight"].default_value = .61
    elif name in ("enamel", "cream", "painted", "rim", "tub"):
        finish("metal", .47, .24, coat=.21)
    elif name in METAL:
        if name == "rust":
            finish("metal", .74, .36)
        else:
            finish("metal", .42, .62, coat=.08)
    elif name in maple.BARK:
        finish("wood", .87)
    elif name in WOOD:
        finish("wood", .81 if name in ("old", "graywood", "bark") else .68)
    elif name in ("tobacco", "leather", "bus"):
        finish("leather", .47, sheen=.18, coat=.08)
    elif name in CLOTH:
        tag = "twill" if name in ("velvet", "strip") else "canvas"
        finish("linen" if name in ("rope", "linen") else tag, .79, sheen=.3)
    elif name in LAMPS:
        finish("plain", .28)
        bsdf.inputs["Emission Color"].default_value = mat.diffuse_color
        bsdf.inputs["Emission Strength"].default_value = 1.8
    else:
        finish("plain", .88)
    return mat


class Batch:
    """One indexed Blender mesh per assembly per level of detail."""

    def __init__(self):
        self.vertices = []
        self.faces = []
        self.colours = []
        self.smooth = []

    def append(self, vertices, faces, colours, smooth=None):
        base = len(self.vertices)
        self.vertices.extend(vertices)
        self.faces.extend(tuple(base+i for i in f) for f in faces)
        self.colours.extend(colours)
        self.smooth.extend(smooth if smooth is not None
                           else [False] * len(faces))

    def solid(self, vertices, faces, colour):
        self.append(vertices, faces, [colour] * len(faces))

    def box(self, colour, centre, size, rotation=0):
        x, y, z = centre
        w, d, h = (s / 2 for s in size)
        c, s = cos(rotation), sin(rotation)
        v = [(x+c*u-s*t, y+s*u+c*t, z+l)
             for l in [-h, h]
             for u, t in [(-w, -d), (w, -d), (w, d), (-w, d)]]
        faces = [(3, 2, 1, 0), (4, 5, 6, 7)]
        faces += [(i, (i+1) % 4, (i+1) % 4+4, i+4) for i in range(4)]
        self.solid(v, faces, colour)

    def post(self, colour, x, y, base, top, radius, sides=8):
        r = [(radius*cos(2*pi*i/sides), radius*sin(2*pi*i/sides))
             for i in range(sides)]
        v = [(x+a, y+b, h) for h in (base, top) for a, b in r]
        faces = [(i, (i+1) % sides, (i+1) % sides+sides, i+sides)
                 for i in range(sides)]
        faces += [tuple(reversed(range(sides))), tuple(range(sides, sides*2))]
        self.solid(v, faces, colour)

    def publish(self, collection, name, origin, offset):
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata([(x-origin[0], y-origin[1], z-origin[2])
                          for x, y, z in self.vertices], [], self.faces)
        slots = {key: i for i, key in enumerate(sorted(set(self.colours)))}
        for key in slots:
            mesh.materials.append(paint(key))
        mesh.polygons.foreach_set("material_index",
                                  array("i", (slots[c] for c in self.colours)))
        mesh.polygons.foreach_set("use_smooth", array("b", self.smooth))
        mesh.update()
        if mesh.validate(verbose=True):
            raise ValueError(f"{name} needed mesh repair")

        root = empty(collection, name, origin + offset)
        root["moppe_mesh"] = name
        obj = bpy.data.objects.new(name + "_parts", mesh)
        collection.objects.link(obj)
        obj.parent = root
        # A hard edge needs one vertex per incident face in the game.
        print(f"{name}: {len(mesh.vertices)} vertices, "
              f"{len(mesh.loops)} corners, "
              f"{sum(len(f)-2 for f in self.faces)} triangles")


def empty(collection, name, pos):
    obj = bpy.data.objects.new(name, None)
    collection.objects.link(obj)
    obj.location = pos
    obj.empty_display_size = .08
    return obj


def pivot(point, angle):
    return (Matrix.Translation(point) @ Matrix.Rotation(angle, 4, "Z")
            @ Matrix.Translation(-Vector(point)))


def parts(prefix, groups):
    for col in bpy.context.scene.collection.children:
        group = col.name.split()[0]
        if group not in groups:
            continue
        for obj in col.all_objects:
            if obj.type not in ("MESH", "CURVE") or not obj.data.materials:
                continue
            if obj.hide_render or obj.hide_viewport:
                continue
            yield prefix + groups[group], group, obj


def align_part(name, group, obj, centre):
    """Split articulated or separately graded parts, and leave routes open."""
    x, y, z = centre
    axes = obj.matrix_world.copy()
    primary = obj.data.materials[0].name
    if group == "01c":
        if x < -8:
            name = "f_container"
        elif x > 30:
            name = "f_pallets"
        elif x > 10:
            name = "f_bus"
    if group == "02d" and y < -6:
        name = "f_swing"
    if group == "03" and y > -15.75:
        # Keep the floating deck only. The game fits its gangway to the bank.
        return None, None
    if name == "f_pier" and z > 1.18:
        # The canvas, crossbars and hanging fittings lift out of the
        # overhead view together. Leave the corner posts and side curtains.
        name = "f_canopy"
    if name == "f_wall" and x >= 23.45:
        name = "f_return"
    if name == "f_hammock":
        if primary == "wine" or obj.name.startswith("Cable"):
            return None, None
    if name == "f_hot_room":
        if 6.24 < x < 7.24 and 4.60 < y < 4.79 and z < 2.26:
            # Door leaf and fittings rotate out through the foyer.
            axes = pivot((7.274, 4.716, 0), pi/2) @ axes
    if name == "f_treehouse" and group == "11":
        # The upper support stood in the middle of the opening. Tie it into
        # the side of the stair instead, keeping the support below the deck.
        if (obj.location - Vector((2.185, .054, 3.678))).length < .025:
            axes.translation += obj.parent.matrix_world.to_3x3() @ Vector(
                (0, .747, 0))
    if group == "04d" and abs(y-6.812) < .005 and z > 2.6:
        name = "f_roof"
    if name == "k_fences":
        if primary == "rust":
            sign = 1 if x < .184 else -1
            hinge = (-1.362, -32.825, 0) if sign > 0 else (1.73, -32.937, 0)
            axes = pivot(hinge, sign*1.45) @ axes
            name = "k_gate"
        else:
            # Fences are rebuilt from posts, the road supplies its own lights.
            return None, None
    if name == "k_workbench" and primary in ("spruce", "black"):
        # The washing crate and its dark, solid lid are placeholders in
        # the study. Waterworks builds an open basin centred on the tap.
        if abs(obj.location.y - .941) < .003:
            return None, None
    if name == "k_playhouse" and primary in ("honey", "yellow", "cherry"):
        # Loose toys in the study occupied the playable sandpit.
        return None, None
    if (name == "k_playhouse" and primary in ("wine", "brown")
            and z < 1.335):
        # Clear the edge of the concrete footing below the playhouse.
        axes.translation += obj.parent.matrix_world.to_3x3() @ Vector(
            (.46, 0, 0))
    if group in ("23", "24") and obj.name.startswith("Vegetables"):
        # Gameplay grows these two beds from bare soil.
        return None, None
    return name, axes


def rectangle(vertices):
    a, b, _, d = vertices
    return lambda u, v: tuple(a + (b-a)*u + (d-a)*v)


def decals(batches, obj, group, indices):
    """Only take panel corners. The paint is drawn from scratch."""
    points = [obj.matrix_world @ v.co for v in obj.data.vertices]
    if group in ("08b", "08d", "08e"):
        if group == "08b" and points[0].x < 23.5:
            name = "f_murals"
        else:
            name = "f_tail_art" if group == "08e" else "f_return_art"
        index = indices["bay"]
        indices["bay"] += 1
        for level, n in enumerate((64, 28, 10)):
            art.river_wall(n, index).apply(batches[name, level],
                                            rectangle(points))
    elif group == "09" and obj.data.vertices[0].co.y < -1.26:
        side = 1 if points[0].x < -16 else -1
        for level, n in enumerate((64, 28, 10)):
            art.eye_panel(n, side).apply(batches["f_container", level],
                                         rectangle(points))
    elif group == "07c":
        tweeter = (points[1] - points[0]).length < .6
        for level, n in enumerate((32, 16, 8)):
            art.speaker(batches["f_bus_art", level], rectangle(points),
                        n, tweeter)


def nose_decals(batches):
    origin = Vector((13.99, -1.34, -.03))
    rotation = Matrix.Rotation(.008, 3, "Z")

    def fascia(u, h, board=False):
        z = (2.48 + .336*h) if board else (.365 + 1.255*h)
        u = (.246 + .508*u) if board else (.003 + .994*u)
        a = abs(2*u-1)
        bow = .034 + .117*a*a + .115*a**8 + .068*max(0, z-1.6)
        offset = -.065 if board else -.082
        p = Vector((bow+offset, 1.25-2.5*u, z))
        return tuple(origin + rotation @ p)

    for level, n in enumerate((46, 22, 10)):
        target = batches["f_bus_art", level]
        art.fascia(n).apply(target, fascia, max(1, n//10))
        art.marquee(n).apply(target, lambda u, h: fascia(u, h, True), 3)


def orchard_posts(batches):
    for level, sides in enumerate((12, 8, 6)):
        target = batches["k_hammock", level]
        for x, y, h in [(2.84, -1.954, 1.494), (5.327, -7.343, 1.421)]:
            target.post("k_bark", x, y, -.67, h+.41, .123, sides)
            target.post("k_graywood", x, y, h+.409, h+.424, .123, sides)
            if level < 2:
                for i in (-1, 0, 1):
                    lo = h + .038*i
                    target.post("k_straw", x, y, lo, lo+.032, .141, sides)
                target.post("k_iron", x, y, -.52, .035, .134, sides)


def extent(obj):
    # Local AABB side lengths. A diagonal wire is still a thin wire.
    a = Vector(obj.bound_box[0])
    b = Vector(obj.bound_box[6])
    centre = obj.matrix_world @ ((a+b)*.5)
    scale = obj.matrix_world.to_scale()
    return centre, sorted(abs(d*s) for d, s in zip(b-a, scale))


def source_geometry(obj, graph, axes, prefix, evaluate, name):
    evaluated = obj.evaluated_get(graph) if evaluate else None
    data = evaluated.to_mesh() if evaluate else obj.data
    try:
        # Retain geometry and paint indices. Drop corner data, texture
        # nodes, labels, attributes and references.
        verts = [tuple(axes @ v.co) for v in data.vertices]
        colours = [prefix + m.name for m in data.materials]
        faces, keys, smooth = [], [], []
        flip = axes.to_3x3().determinant() < 0
        cylinder = (len(verts) in (12, 16, 20, 24, 32, 36)
                    and len(data.polygons) == len(verts)//2 + 2)
        for f in data.polygons:
            key = colours[f.material_index]
            if key not in COLOURS:
                raise ValueError(f"Unknown solid paint {key}")
            if len(f.vertices) < 3 or f.area < 1.e-10:
                continue
            face = tuple(reversed(f.vertices)) if flip else tuple(f.vertices)
            # A sloping ceiling clips the ends of the topmost boards to
            # triangles. Drop the coincident fourth corner.
            if name == "f_hot_room":
                face = tuple(v for i, v in enumerate(face)
                             if verts[v] != verts[face[i-1]])
                if len(face) < 3:
                    continue
            # Tiny knobs can lose triangles along the outer edges of their
            # caps on the fixed-point vertex grid. Fan out from the axis.
            if cylinder and len(face) >= 8:
                ring = [Vector(verts[i]) for i in face]
                centre = sum(ring, Vector()) / len(ring)
                if (centre-ring[0]).length < .025:
                    hub = len(verts)
                    verts.append(tuple(centre))
                    faces.extend((hub, face[i-1], v)
                                 for i, v in enumerate(face))
                    smooth.extend([False] * len(face))
                    keys.extend([key] * len(face))
                    continue
            faces.append(face)
            smooth.append(f.use_smooth or (cylinder and len(f.vertices) == 4))
            keys.append(key)
        return verts, faces, keys, smooth
    finally:
        if evaluated:
            evaluated.to_mesh_clear()


def visible(name, group, obj, centre, size, level):
    if not level:
        return True
    short, middle, long = size
    far = level == 2
    if obj.type == "CURVE":
        if obj.name.startswith("Ring"):
            return False
        if name in ("f_pier", "f_canopy") and far:
            return False
        # Keep main trunks, handrails and two suspension ropes.
        width = obj.data.bevel_depth
        return width >= (.065 if far else .021) and long > .48
    if name == "k_gate":
        return long > .5
    if name == "f_yard" and far:
        return False
    if name == "k_house" and len(obj.data.vertices) == 42:
        return False
    if (group == "09b" and 2 < obj.location.y < 3.2 and
            middle < .22 and long > 1):
        return False
    if name == "f_brickwork" and long < .38:
        return False
    if name == "f_yard" and obj.name.startswith("Weeds"):
        return False
    if group == "04b" and obj.data.vertices and len(obj.data.vertices) == 42:
        return False
    if name == "f_bus" and group == "07" and obj.location.z < .103:
        return False
    if (name == "f_treehouse" and group == "11"
            and abs(obj.location.z - 2.284) < .016):
        return False
    if group == "11b" and centre.z < -.30:
        return False
    if name == "f_sauna" and group == "04" and long > 1.8 and middle < .12:
        return not far
    if name.startswith("k_") and obj.name.startswith(("Vegetables", "Leaves")):
        return False
    if name in ("k_bench", "k_beds", "k_second_bed", "k_picnic", "k_workbench",
                "k_playhouse", "f_picnic", "f_swing"):
        return (long >= .31 and middle >= .068) if far else long >= .09
    if name in ("f_bar", "f_hammock", "f_pier", "f_canopy", "f_treehouse",
                "f_treehouse_roof", "f_awning", "f_furnace"):
        if long > 2 and middle > .06:
            return True
    if far:
        return ((long > .51 and middle >= .17)
                or (long > 1.47 and middle >= .115))
    return (long > .19 and middle > .064) or (long >= 1.0 and middle >= .036)


def fence(batches, obj):
    """Raise each post from its own zero. Runtime supplies the slope."""
    # The source mesh has six-sided posts. Extract ordered XY stations and
    # spans only, dropping the source grade for the whole fence, rails too.
    data = obj.data
    posts = []
    end = -1
    for face in data.polygons:
        material = data.materials[face.material_index].name
        start = min(face.vertices)
        if material not in ("iron", "graywood") or start < end:
            continue
        def centre(i):
            return sum((data.vertices[j].co for j in range(i, i+6)),
                       Vector((0, 0, 0))) / 6
        a, b = centre(start), centre(start+6)
        height = b.z - a.z - .16
        if not 1.1 < height < 2:
            raise ValueError("Check fence profile before import")
        posts.append((a.x, a.y))
        end = start+12

    style = obj.name.split()[0]
    for level in range(3):
        part = batches["k_fences", level]
        for x, y in posts:
            if level < 2:
                part.post("k_graywood" if style == "timber" else "k_iron",
                          x, y, -.12, height+.07, .054, 6 if not level else 4)
        for (x, y), (a, b) in zip(posts, posts[1:]):
            w = hypot(a-x, b-y)
            yaw = atan2(b-y, a-x)
            mid = (x+a)*.5, (y+b)*.5
            if style == "tin" or (level and style == "timber"):
                key = "k_tin" if style == "tin" else "k_graywood"
                part.box(key, (*mid, height*.49), (w+.003, .037, height), yaw)
                if level:
                    continue
            if style != "tin" or not level:
                for h in [.1, height-.05]:
                    key = "k_brown" if style == "timber" else "k_wire"
                    part.box(key, (*mid, h), (w+.01, .059, .048), yaw)
            if level:
                continue
            steps = 14 if style == "timber" else 12
            for i in range(steps):
                t = (i+.5) / steps
                xy = x+(a-x)*t, y+(b-y)*t
                if style == "timber":
                    key = ("k_bark", "k_graywood", "k_brown")[i % 3]
                    part.box(key, (*xy, height*.5),
                             (w/steps-.021, .04, height), yaw)
                elif style == "wire":
                    part.box("k_wire", (*xy, height*.5),
                             (.011, .011, height-.11), yaw)
                else:
                    part.box("k_tin", (*xy, height*.51),
                             (.03, .061, height-.047), yaw)
            if style == "wire":
                for i in range(1, 5):
                    part.box("k_wire", (*mid, height*i/5),
                             (w, .009, .009), yaw)


def cloth_proxy(target, obj, axes, level, prefix):
    """Decimate regular draped grids without changing the boundary."""
    if obj.type != "MESH":
        return False
    count = len(obj.data.vertices)
    source = obj.data.vertices
    if count == 190 and obj.name.startswith("Tension sail"):
        # Rows of a triangular grid are successively one sample shorter.
        step = 3 if level == 1 else 6
        n = 18 // step
        def index(i, j):
            return i*19-i*(i-1)//2+j
        def out(i, j):
            return i*(n+1)-i*(i-1)//2+j
        ids = [index(i*step, j*step)
               for i in range(n+1) for j in range(n+1-i)]
        faces = [(out(i,j), out(i+1,j), out(i,j+1))
                 for i in range(n) for j in range(n-i)]
        faces += [(out(i,j+1), out(i+1,j), out(i+1,j+1))
                  for i in range(n) for j in range(n-i-1)]
    elif count in (153, 325) and obj.name.startswith(("Draped", "Reclaimed")):
        rows, cols = (17, 9) if count == 153 else (13, 25)
        step = 2 if level == 1 else 4
        ids = [i*cols+j for i in range(0,rows,step)
               for j in range(0,cols,step)]
        width = (cols-1)//step+1
        faces = [(i, i+width, i+width+1, i+1)
                 for i in range(len(ids)-width) if (i+1) % width]
        if count == 325:
            faces = [f[::-1] for f in faces]
    else:
        return False
    top = [tuple(axes @ source[i].co) for i in ids]
    bottom = [(x, y, z-.02) for x, y, z in top]
    key = prefix + obj.data.materials[0].name
    target.solid(top, faces, key)
    target.solid(bottom, [f[::-1] for f in faces], key)
    return True


def proxies(batches):
    # The footings sink into the bank below level benches and murals.
    for level in range(3):
        def foundation(name, u, v, length, yaw=0):
            x, z, back = ORIGINS[name]
            centre = (x+u, -back+v, z-.45)
            batches[name, level].box("f_stone", centre,
                                     (length, .208, .98), yaw)
        foundation("f_wall", 18.75, 0, 12.5)
        foundation("f_return", .03, -4.06, 8.13, pi/2)
        foundation("f_return", 2.5, -8.09, 5)
        foundation("f_tail", 12.215*cos(.18)-.15*sin(.18),
                   12.215*sin(.18)+.15*cos(.18), 24.43, .18)
    # At a distance the boards read as a single platform. These coarse
    # panels cover the same walking areas without hundreds of tiny gaps.
    for level in (1, 2):
        def rotated_box(name, angle, centre, size):
            x, z, back = ORIGINS[name]
            u, v, h = centre
            q = x+u*cos(angle)-v*sin(angle), -back+u*sin(angle)+v*cos(angle)
            batches[name, level].box("f_plank", (*q, z+h), size, angle)

        rotated_box("f_awning", .027, (-.212, 2.62, .591),
                    (5.66, 2.04, 1.08))
        rotated_box("f_bus", .008, (2.44, 0, .092), (10.49, 6, .087))
        rotated_box("f_treehouse", pi-.046, (0, .025, 2.284),
                    (4.60, 5.912, .089))
        batches["f_pallets", level].box("f_plank", (44.2, -9.99, -.37),
                                         (13.48, 7.49, .095))
        batches["f_brickwork", level].box("f_stone", (-5.08, 5.25, 1.43),
                                         (.098, 6.40, 2.7))
        batches["f_brickwork", level].box("f_stone", (5.76, 8.746, 1.38),
                                         (8.87, .08, 2.52))
        if level == 2:
            batches["f_yard", level].box("f_old", (12.15, 1.27, .244),
                                        (1.356, .825, .315))
            batches["f_sauna", level].box("f_oak", (-3.05, 1.901, .746),
                                          (3.99, .073, 1.021))


def collect(batches, study, prefix, groups):
    bpy.ops.wm.open_mainfile(filepath=str(study), load_ui=False,
                             use_scripts=False)
    remember_paints(prefix)
    if prefix == "k_":
        COLOURS["k_cream"] = COLOURS["k_ivory"]
        COLOURS["k_enamel"] = COLOURS["k_white"]
    objects = list(parts(prefix, groups))
    # Limit cable cross-sections and edge radii before evaluating anything.
    for _, _, obj in objects:
        if obj.type == "CURVE":
            obj.data.bevel_resolution = 0
            obj.data.resolution_u = 1
        for modifier in obj.modifiers:
            if modifier.type == "BEVEL":
                modifier.segments = 2 if modifier.width >= .05 else 1
    bpy.context.view_layer.update()
    graph = bpy.context.evaluated_depsgraph_get()
    indices = defaultdict(int)
    for name, group, obj in objects:
        if name == "k_fences" and "fence" in obj.name:
            fence(batches, obj)
            continue
        if prefix == "f_" and any(
                node.type == "TEX_IMAGE"
                for material in obj.data.materials if material.node_tree
                for node in material.node_tree.nodes):
            decals(batches, obj, group, indices)
            continue
        centre, size = extent(obj)
        name, axes = align_part(name, group, obj, centre)
        if name is None:
            continue
        curves = obj.type == "CURVE"
        sheet = any(m.type == "SOLIDIFY" for m in obj.modifiers)
        bevel = any(m.type == "BEVEL" and m.width >= .025
                    for m in obj.modifiers) and size[2] > .36
        cache = {}
        for level in range(3):
            if not visible(name, group, obj, centre, size, level):
                continue
            target = batches[name, level]
            if level and cloth_proxy(target, obj, axes, level, prefix):
                continue
            evaluate = curves or sheet or (not level and bevel)
            if evaluate not in cache:
                cache[evaluate] = source_geometry(obj, graph, axes, prefix,
                                                  evaluate, name)
            target.append(*cache[evaluate])
    if prefix == "f_" and indices["bay"] != 21:
        raise ValueError("Check the wall layout before importing")


def publish(batches):
    # Start over from factory settings. No source datablocks in this file.
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    # Blender's default Shading workspace stores a local browser directory.
    bpy.data.batch_remove(ids=[ws for ws in bpy.data.workspaces
                               if ws != bpy.context.workspace])
    bpy.data.orphans_purge(do_recursive=True)
    scene = bpy.context.scene
    scene.name = "River and orchard"
    scene.unit_settings.system = "METRIC"
    scene.view_settings.view_transform = "Standard"
    points = bpy.data.collections.new("Attachment points")
    scene.collection.children.link(points)
    for name, (x, y, z) in sorted(ORIGINS.items()):
        origin = Vector((x, -z, y))
        marker = empty(points, name + "_origin", origin)
        marker["moppe_point"] = name + "_origin"
    points.hide_select = True

    for level, suffix in enumerate(LEVELS):
        for prefix, title in [("f_", "River"), ("k_", "Orchard")]:
            collection = bpy.data.collections.new(f"{title} / LOD {level}")
            scene.collection.children.link(collection)
            # Preview LODs side by side. Export in each empty's local frame.
            offset = Vector((98 if prefix == "k_" else 0, 115*level, 0))
            for name, (x, y, z) in sorted(ORIGINS.items()):
                if name.startswith(prefix):
                    origin = Vector((x, -z, y))
                    batch = batches[name, level]
                    if not batch.faces:
                        raise ValueError(f"Missing assembly {name}{suffix}")
                    batch.publish(collection, name + suffix, origin, offset)
                    if name in ("k_barrow", "k_wheel"):
                        # The portable pieces export in their own +Z frame.
                        root = bpy.data.objects[name + suffix]
                        root.rotation_euler.z = yard.STORE - pi/2

    check()
    for area in bpy.context.screen.areas:
        if area.type == "VIEW_3D":
            view = area.spaces.active
            view.shading.color_type = "MATERIAL"
            view.shading.show_cavity = True
            view.overlay.show_overlays = False
            view.region_3d.view_distance = 88
            view.region_3d.view_location = (44, -3, 0)
    bpy.ops.wm.save_as_mainfile(filepath=str(OUT), compress=True)


def check():
    """Catch missing LODs and hidden or uninitialised origin markers."""
    bpy.context.view_layer.update()
    if bpy.data.texts or bpy.data.libraries or any(
            im.source == "FILE" for im in bpy.data.images):
        raise ValueError("External resource in kit")
    expected = {name + suffix for name in ORIGINS for suffix in LEVELS}
    actual = [o["moppe_mesh"] for o in bpy.data.objects if "moppe_mesh" in o]
    if sorted(actual) != sorted(expected):
        raise ValueError("Missing or duplicate assembly in kit")
    for name, (x, y, z) in ORIGINS.items():
        marker = bpy.data.objects[name + "_origin"]
        error = marker.matrix_world.translation - Vector((x, -z, y))
        if (marker.get("moppe_point") != name + "_origin" or
                not marker.visible_get() or
                error.length > .0001):
            raise ValueError(f"Unresolved origin for {name}")
        for suffix in LEVELS:
            root = bpy.data.objects[name + suffix]
            if not any(o.type == "MESH" and o.data.polygons
                       for o in root.children):
                raise ValueError(f"Empty assembly {root.name}")
    print(f"Checked {len(expected)} meshes and {len(ORIGINS)} origins")


def main():
    args = sys.argv[sys.argv.index("--")+1:] if "--" in sys.argv else []
    if args == ["--check"]:
        check()
        return
    if len(args) != 2:
        raise ValueError("Pass --check or two study files after --")
    river, orchard = (Path(arg).resolve() for arg in args)
    if OUT.resolve() in (river, orchard):
        raise ValueError("The game kit cannot be an input")
    batches = defaultdict(Batch)
    collect(batches, river, "f_", RIVER)
    collect(batches, orchard, "k_", ORCHARD)
    nose_decals(batches)
    orchard_posts(batches)
    for key, value in maple.BARK.items():
        COLOURS["k_" + key] = linear(value)
    for key, value in yard.PALETTE.items():
        COLOURS["k_" + key] = linear(value)
    for level in range(3):
        maple.build(batches["k_branches", level], level, ORIGINS["k_branches"])
        yard.build(batches, level)
    proxies(batches)
    publish(batches)


if __name__ == "__main__":
    main()
