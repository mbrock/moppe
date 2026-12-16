"""Exports models/hiker.blend to Arrow bundles and moppe/game/hiker_model.hh.

    nix run .#blender -- -b models/hiker.blend --python tools/figure/export.py

Evaluates every mesh parented to the rig with its modifiers (subdivision,
bevels) in the rig's rest pose, and writes compressed Arrow IPC bundles under
data/models/hiker/{vertices,triangles,paints,skin,shapes}.arrows in the game's frame
(x right, y up, z forward): each vertex with its smooth normal and up to four
bone weights, triangles with a paint index, and the palette as display colours.
The shapes bundle holds the blink, grip, focused expression and open jaw.
Writes the 16 bone rest frames, material names, and assembly slices to the tiny
header-only moppe/game/hiker_model.hh. The game skins by mapping every rest
frame onto the frame it builds from the posed skeleton; see game/figure.hh.
"""

import math
import os
import struct

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree
import moppe_export
import numpy as np
import pyarrow as pa

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT_HH = os.path.join(ROOT, "moppe", "game", "hiker_model.hh")
OUT_DIR = os.path.join(ROOT, "data", "models", "hiker")

# The order of figure::Bone. Blender's .L is the figure's left, which is
# side -1 and index 0 of the skeleton's pairs.
BONES = [
    "pelvis", "spine", "chest", "head",
    "thigh.L", "thigh.R", "shin.L", "shin.R", "foot.L", "foot.R",
    "upper_arm.L", "upper_arm.R", "forearm.L", "forearm.R",
    "hand.L", "hand.R",
]
INFLUENCES = 4

# Contiguous runs allow a cap or a beard to come off without per-face
# visibility tests. The names double as C++ identifiers.
GROUPS = ("clothes", "harness", "kerchief", "tails", "arms", "legs",
          "boots", "pack", "tabs", "face", "eyes", "pupils",
          "lids", "fingers", "expression", "jaw", "beard", "moustache",
          "goatee", "cap", "crop", "quiff", "bun", "long_hair", "tresses",
          "frames", "lenses", "skates", "skis")
SHAPES = {"lids": "Blink", "fingers": "Grip", "expression": "Focus",
          "jaw": "Bite", "beard": "Bite", "moustache": "Bite", "goatee": "Bite"}


def visibility(positions, normals, triangles):
    """Short-range ambient visibility in the bind pose.

    Keep the reach short enough that e.g. the hands beside the thighs
    don't leave a shadow on the shorts when the arms swing away.
    """
    tree = BVHTree.FromPolygons(positions, triangles, all_triangles=True)
    rays = 32
    reach = .072
    samples = []
    for i in range(rays):
        angle = math.pi * (3 - math.sqrt(5)) * i
        r = math.sqrt((i+.5) / rays)
        samples.append((r*math.cos(angle), r*math.sin(angle),
                        math.sqrt(1-r*r)))
    values = []
    for p, n in zip(positions, normals):
        n = Vector(n)
        x = n.orthogonal().normalized()
        y = n.cross(x)
        origin = Vector(p) + .0015*n
        shade = 0
        for a, b, c in samples:
            distance = tree.ray_cast(origin, x*a+y*b+n*c, reach)[3]
            if distance is not None:
                shade += (1-distance/reach)**2
        values.append(1 - .85*shade/rays)
    return np.array(values, dtype=np.float32)


def game(v):
    return (v[0], v[2], -v[1])


def to_display(c):
    c = max(0.0, min(1.0, c))
    return c * 12.92 if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055


def f(x):
    s = f"{x:.4f}".rstrip("0")
    s = s + "0" if s.endswith(".") else s
    return ("0.0" if s in ("-0.0", "0.0") else s) + "f"


def triple(v):
    return "{ " + ", ".join(f(x) for x in v) + " }"


def write_arrows(path, batch):
    if not isinstance(batch, pa.RecordBatch):
        batch = pa.record_batch(batch)
    options = pa.ipc.IpcWriteOptions(
        compression=pa.Codec("zstd", compression_level=19))
    with pa.OSFile(path, "wb") as sink:
        with pa.ipc.new_stream(sink, batch.schema, options=options) as writer:
            writer.write_batch(batch)


def fixed16_grid(values):
    """Matches spatial::fixed16_grid for a 1D float32 array."""
    lo_val = float(values.min()) if len(values) else 0.0
    hi_val = float(values.max()) if len(values) else 0.0
    for exponent in range(-40, 41):
        low = math.floor(math.ldexp(lo_val, -exponent))
        high = math.ldexp(hi_val, -exponent)
        if high - low <= 65535.0 and abs(low) + 65535.0 < 16777216.0:
            return exponent, int(low)
    return None


def make_skin_batch(bones, weights):
    """Fallback SkinBundle builder matching moppe_export.skin() schema."""
    n = len(bones)
    fields = []
    arrays = []
    for k in range(INFLUENCES):
        spec = f"moppe::game::model_mesh::bone_index_{k}"
        fields.append(pa.field(spec, pa.uint8(), nullable=True, metadata={
            b"moppe.quantity.kind": b"quantity",
            b"moppe.quantity.unit": b"",
            b"moppe.quantity.dimension": b"1",
            b"moppe.quantity.spec": spec.encode(),
            b"moppe.quantity.storage": b"scalar",
        }))
        arrays.append(pa.array(bones[:, k], type=pa.uint8()))
    for k in range(INFLUENCES):
        spec = f"moppe::game::model_mesh::bone_weight_{k}"
        col = weights[:, k]
        grid = fixed16_grid(col)
        if grid is not None:
            exp, origin = grid
            steps = np.rint(np.ldexp(col.astype(np.float64), -exp) - origin)
            codes = np.clip(steps, 0.0, 65535.0).astype(np.uint16)
            fields.append(pa.field(spec, pa.uint16(), nullable=True, metadata={
                b"moppe.quantity.kind": b"quantity",
                b"moppe.quantity.unit": b"",
                b"moppe.quantity.dimension": b"1",
                b"moppe.quantity.spec": spec.encode(),
                b"moppe.quantity.storage": b"fixed16",
                b"moppe.fixed.exponent": str(exp).encode(),
                b"moppe.fixed.origin": str(origin).encode(),
            }))
            arrays.append(pa.array(codes, type=pa.uint16()))
        else:
            fields.append(pa.field(spec, pa.float32(), nullable=True, metadata={
                b"moppe.quantity.kind": b"quantity",
                b"moppe.quantity.unit": b"",
                b"moppe.quantity.dimension": b"1",
                b"moppe.quantity.spec": spec.encode(),
                b"moppe.quantity.storage": b"scalar",
            }))
            arrays.append(pa.array(col, type=pa.float32()))
    schema = pa.schema(fields, metadata={
        b"moppe.bundle.version": b"1",
        b"moppe.domain.type": b"moppe::game::model_mesh::VertexDomain",
        b"moppe.domain": struct.pack("<Q", n).hex().encode(),
    })
    return pa.RecordBatch.from_arrays(arrays, schema=schema)


def main():
    rig = bpy.data.objects["hiker_rig"]
    rig.data.pose_position = "REST"
    palette = []
    positions = []
    normals = []
    bone_indices = []
    bone_weights = []
    corners = []
    paint_ids = []

    def group(obj):
        return obj.get("hiker_group", "clothes")

    ranges = {}
    parts = sorted((o for o in rig.children if o.type == "MESH"),
                   key=lambda o: (GROUPS.index(group(o)), o.name))
    # Include wardrobe pieces hidden in the editor. Evaluate the
    # shape keys separately from the basis, in identical vertex order.
    keys = [(o, o.data.shape_keys.key_blocks[SHAPES[group(o)]])
            for o in parts if group(o) in SHAPES]
    for obj in parts:
        obj.hide_set(False)
    for obj, key in keys:
        key.value = 1.0
    graph = bpy.context.evaluated_depsgraph_get()
    graph.update()
    shape_positions, shape_normals = [], []
    for obj, key in keys:
        evaluated = obj.evaluated_get(graph)
        mesh = evaluated.to_mesh()
        to_rig = rig.matrix_world.inverted() @ obj.matrix_world
        turn = to_rig.to_3x3()
        for v in mesh.vertices:
            shape_positions.append(game(to_rig @ v.co))
            shape_normals.append(game((turn @ v.normal).normalized()))
        evaluated.to_mesh_clear()
    for obj, key in keys:
        key.value = 0.0
    graph.update()
    for obj in parts:
        ranges.setdefault(group(obj), [len(positions), len(corners)])
        evaluated = obj.evaluated_get(graph)
        mesh = evaluated.to_mesh()
        to_rig = rig.matrix_world.inverted() @ obj.matrix_world
        turn = to_rig.to_3x3()
        groups = {g.index: g.name for g in obj.vertex_groups}
        base = len(positions)
        for v in mesh.vertices:
            weights = sorted(((g.weight, BONES.index(groups[g.group]))
                              for g in v.groups
                              if g.weight > 0 and g.group in groups and
                              groups[g.group] in BONES),
                             reverse=True)[:INFLUENCES]
            if not weights:
                raise SystemExit(f"{obj.name}: vertex {v.index} has no bone")
            total = sum(w for w, _ in weights)
            weights = [(w / total, b) for w, b in weights]
            while len(weights) < INFLUENCES:
                weights.append((0.0, weights[0][1]))
            normal = (turn @ v.normal).normalized()
            positions.append(game(to_rig @ v.co))
            normals.append(game(normal))
            bone_indices.append([b for _, b in weights])
            bone_weights.append([w for w, _ in weights])
        mesh.calc_loop_triangles()
        # Runtime packs one colour per skinned vertex. Split seams on
        # multi-material objects while retaining the smooth normal.
        owners = {}
        splits = {}
        for t in mesh.loop_triangles:
            mat = mesh.materials[t.material_index]
            colour = tuple(round(to_display(c), 4)
                           for c in mat.diffuse_color[:3])
            if (mat.name, colour) not in palette:
                palette.append((mat.name, colour))
            paint = palette.index((mat.name, colour))
            triangle = []
            for local in t.vertices:
                index = base + local
                if owners.setdefault(index, paint) != paint:
                    key = (index, paint)
                    if key not in splits:
                        splits[key] = len(positions)
                        for stream in (positions, normals, bone_indices,
                                       bone_weights):
                            stream.append(stream[index])
                    index = splits[key]
                triangle.append(index)
            corners.append(tuple(triangle))
            paint_ids.append(paint)
        ranges[group(obj)][2:] = [len(positions), len(corners)]
        evaluated.to_mesh_clear()
    rig.data.pose_position = "POSE"

    if len(positions) > 65535:
        raise SystemExit(f"{len(positions)} vertices overflow 16-bit indices")

    frames = []
    for name in BONES:
        m = rig.data.bones[name].matrix_local
        frames.append((game(m.col[3]), game(m.col[0]), game(m.col[1]),
                       game(m.col[2])))

    os.makedirs(OUT_DIR, exist_ok=True)

    pos_arr = np.ascontiguousarray(positions, dtype=np.float32).reshape(-1, 3)
    norm_arr = np.ascontiguousarray(normals, dtype=np.float32).reshape(-1, 3)
    # Optional pieces must not leave shadows on the face or shirt.
    # The bag still casts on its own pockets and the webbing.
    fixed = [t for name in ("clothes", "arms", "legs", "face", "eyes",
                             "pupils", "lids", "fingers", "expression", "jaw")
             for t in corners[ranges[name][1]:ranges[name][3]]]
    ao_arr = visibility(positions, normals, fixed)
    lo, hi = ranges["pack"][0], ranges["tabs"][2]
    packed = corners[ranges["pack"][1]:ranges["tabs"][3]]
    ao_arr[lo:hi] = visibility(positions[lo:hi], normals[lo:hi],
                               [tuple(v-lo for v in t) for t in packed])
    # Shoes occupy the same space. Never bake one into the other.
    for name in ("boots", "skates", "skis"):
        lo, first, hi, end = ranges[name]
        ao_arr[lo:hi] = visibility(positions[lo:hi], normals[lo:hi],
                                   [tuple(v-lo for v in t)
                                    for t in corners[first:end]])
    write_arrows(os.path.join(OUT_DIR, "vertices.arrows"),
                 moppe_export.vertices(pos_arr, norm_arr, ao_arr))

    lo, hi = ranges["lids"][0], ranges["goatee"][2]
    if len(shape_positions) != hi - lo:
        raise SystemExit("shape keys require matching single-material runs")
    write_arrows(os.path.join(OUT_DIR, "shapes.arrows"),
                 moppe_export.vertices(
                     np.ascontiguousarray(shape_positions, dtype=np.float32),
                     np.ascontiguousarray(shape_normals, dtype=np.float32),
                     ao_arr[lo:hi]))

    corners_arr = np.ascontiguousarray(corners, dtype=np.uint16).reshape(-1, 3)
    paints_arr = np.ascontiguousarray(paint_ids, dtype=np.uint8).reshape(-1)
    write_arrows(os.path.join(OUT_DIR, "triangles.arrows"),
                 moppe_export.triangles(corners_arr, paints_arr))

    colours_arr = np.ascontiguousarray(
        [c for _, c in palette], dtype=np.float32).reshape(-1, 3)
    unlit_arr = np.zeros(len(palette), dtype=np.uint8)
    inputs = [bpy.data.materials[name].node_tree.nodes["Principled BSDF"].inputs
              for name, _ in palette]
    bsdf = [np.array([shader[key].default_value for shader in inputs],
                     dtype=np.float32)
            for key in ("Metallic", "Roughness", "Coat Weight",
                        "Coat Roughness", "Transmission Weight", "IOR",
                        "Sheen Weight", "Emission Strength")]
    write_arrows(os.path.join(OUT_DIR, "paints.arrows"),
                 moppe_export.paints(colours_arr, unlit_arr, *bsdf))

    bones_arr = np.ascontiguousarray(
        bone_indices, dtype=np.uint8).reshape(-1, INFLUENCES)
    weights_arr = np.ascontiguousarray(
        bone_weights, dtype=np.float32).reshape(-1, INFLUENCES)
    skin_data = (moppe_export.skin(bones_arr, weights_arr)
                 if hasattr(moppe_export, "skin")
                 else make_skin_batch(bones_arr, weights_arr))
    write_arrows(os.path.join(OUT_DIR, "skin.arrows"), skin_data)

    hh = [
        "// Generated by tools/figure/export.py from models/hiker.blend.",
        "// Do not edit; edit the model and re-export.",
        "",
        "#ifndef MOPPE_GAME_HIKER_MODEL_HH",
        "#define MOPPE_GAME_HIKER_MODEL_HH",
        "",
        "#include <moppe/game/figure.hh>",
        "#include <moppe/game/model_mesh.hh>",
        "",
        "#include <array>",
        "",
        "namespace moppe::game::hiker_model {",
        f'  inline constexpr model_mesh::Mesh body {{ "hiker", 0u, '
        f"{len(positions)}u, 0u, {len(corners)}u, false }};",
        "",
        "  inline constexpr std::array<figure::Frame, figure::bone_count>"
        " rest_frames { {",
    ]
    slices = []
    for name in GROUPS:
        v, t, end_v, end_t = ranges[name]
        slices.append(f'  inline constexpr model_mesh::Mesh {name} {{ '
                      f'"hiker", {v}u, {end_v-v}u, {t}u, {end_t-t}u, false }};')
    hh[-2:-2] = [""] + slices
    for name, (o, x, y, z) in zip(BONES, frames):
        hh.append(f"    // {name}")
        hh.append(f"    {{ {triple(o)},")
        hh.append(f"      {triple(x)},")
        hh.append(f"      {triple(y)},")
        hh.append(f"      {triple(z)} }},")
    hh += [
        "  } };",
        "",
        f"  inline constexpr std::array<const char*, {len(palette)}>"
        " palette_names {",
    ]
    for name, _ in palette:
        hh.append(f'    "{name}",')
    hh += [
        "  };",
        "}",
        "",
        "#endif",
        "",
    ]
    with open(OUT_HH, "w") as out:
        out.write("\n".join(hh))

    total_bytes = sum(
        os.path.getsize(os.path.join(OUT_DIR, fn))
        for fn in os.listdir(OUT_DIR) if fn.endswith(".arrows")
    )
    print(f"wrote {OUT_DIR} ({total_bytes} bytes) + {OUT_HH}: "
          f"{len(parts)} parts, {len(positions)} vertices, "
          f"{len(corners)} triangles, {len(palette)} colours")


if __name__ == "__main__":
    main()
