"""Exports a rigid model's assemblies and points to Arrow bundles and C++.

    nix run .#blender -- -b models/bike.blend --python \\
      tools/figure/export_model.py -- bike_model

writes compressed Arrow IPC bundles under data/models/bike/
({vertices,triangles,paints[,film]}.arrows) using moppe_export + pyarrow,
and a tiny header-only moppe/game/bike_model.hh in namespace
moppe::game::bike_model carrying the named points and assembly slices.
A material's optional moppe_surface is a fine detail swatch layered over
its Principled finish. Only assemblies using a swatch need the atlas.

Every empty with a `moppe_mesh` property becomes a model_mesh::Mesh of
that name: its children's evaluated meshes (subdivision and bevels
applied) in the empty's own frame, converted to the game's (x right, y up,
z forward), with per-corner normals so smooth and hard-edged parts both
shade as modelled, baked per-vertex ambient occlusion from deterministic
cosine-weighted hemisphere raycasting, and a palette entry per material:
its viewport colour, unlit when the material's `moppe_unlit` is set, and
the rest of its Principled BSDF (metallic, roughness, clear coat,
transmission, index of refraction, sheen, emission) for the renderer to
shade by. A mesh with a "wear" corner attribute and a "film" UV map (a
weathered film, tools/figure/boat.py) writes film.arrows over the same
vertex domain. Every empty with a `moppe_point` property becomes a Vec3 of
its location in model space.
"""

from dataclasses import dataclass
import math
import os
import sys

import bpy
from mathutils.bvhtree import BVHTree
import moppe_export
import numpy as np
import pyarrow as pa

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.dirname(__file__))
from surface_detail import surface_detail  # noqa: E402
import collision  # noqa: E402

# Static, symmetric model-space assemblies that may occlude one another
# during AO baking (chassis + seats + cage).
# Spinning, articulated, removable, or single-instance mirrored parts
# (wheels, rotors, doors, hardtop, animal limbs) occlude only against
# themselves so they never carry asymmetric or rotating shadows.
STATIC_ASSEMBLIES = {
    "body", "chassis", "frame", "hull", "cage", "seats", "glider",
    # The near bathhouse shares one frame. Its roof lifts only for the
    # camera, so the rafters still shade the benches in the cutaway.
    "f_sauna", "f_brickwork", "f_hot_room", "f_lounge", "f_roof",
}

AO_RAYS = 64
_GOLDEN_ANGLE = math.pi * (3.0 - math.sqrt(5.0))
_HEMISPHERE = tuple(
    (math.sqrt((i + 0.5) / AO_RAYS) * math.cos(i * _GOLDEN_ANGLE),
     math.sqrt((i + 0.5) / AO_RAYS) * math.sin(i * _GOLDEN_ANGLE),
     math.sqrt(1.0 - (i + 0.5) / AO_RAYS))
    for i in range(AO_RAYS)
)


def game(v):
    return (v[0], v[2], -v[1])


def to_display(c):
    c = max(0.0, min(1.0, c))
    return c * 12.92 if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055


def f(x):
    s = f"{x:.4f}".rstrip("0")
    s = s + "0" if s.endswith(".") else s
    return ("0.0" if s in ("-0.0", "0.0") else s) + "f"


# Principled BSDF inputs written beside each paint's colour, with the value
# used when the material has no Principled BSDF.
SURFACE = (("metallic", "Metallic", 0.0),
           ("roughness", "Roughness", 0.8),
           ("coat", "Coat Weight", 0.0),
           ("coat_roughness", "Coat Roughness", 0.03),
           ("transmission", "Transmission Weight", 0.0),
           ("ior", "IOR", 1.5),
           ("sheen", "Sheen Weight", 0.0),
           ("emission", "Emission Strength", 0.0))
TRANSMISSION_INDEX = 4


def surface(mat):
    tree = mat.node_tree
    bsdf = next((n for n in tree.nodes if n.type == "BSDF_PRINCIPLED"),
                None) if tree else None
    values = []
    for _, socket, default in SURFACE:
        value = default
        if bsdf is not None and socket in bsdf.inputs:
            value = bsdf.inputs[socket].default_value
        elif socket == "Metallic":
            value = mat.metallic
        elif socket == "Roughness":
            value = mat.roughness
        values.append(round(float(value), 4))
    return tuple(values)


def is_glass_key(paint_key):
    _, _, unlit, props = paint_key
    return props[TRANSMISSION_INDEX] > 0.5 and not unlit


@dataclass
class ReceiverGrid:
    nu: int
    nv: int
    indices: list

    def triangles(self, ao=None):
        def index(x, y):
            return self.indices[y * (self.nu + 1) + x]

        def patch(x0, y0, x1, y1):
            a, b = index(x0, y0), index(x1, y0)
            c, d = index(x1, y1), index(x0, y1)
            w, h = x1 - x0, y1 - y0
            if ao is not None and (w > 1 or h > 1):
                # The GPU interpolates each of the two triangles. Keep a
                # subdivision only where that surface would miss the bake.
                def error(x, y):
                    u, v = (x - x0) / w, (y - y0) / h
                    value = ((1-u)*ao[a] + (u-v)*ao[b] + v*ao[c]
                             if u >= v else
                             (1-v)*ao[a] + (v-u)*ao[d] + u*ao[c])
                    return abs(ao[index(x, y)] - value)
                if any(error(x, y) > 0.06 for y in range(y0, y1 + 1)
                       for x in range(x0, x1 + 1)):
                    if w >= h:
                        mid = (x0 + x1) // 2
                        yield from patch(x0, y0, mid, y1)
                        yield from patch(mid, y0, x1, y1)
                    else:
                        mid = (y0 + y1) // 2
                        yield from patch(x0, y0, x1, mid)
                        yield from patch(x0, mid, x1, y1)
                    return
            yield a, b, c
            yield a, c, d

        if ao is None:
            for j in range(self.nv):
                for i in range(self.nu):
                    yield from patch(i, j, i + 1, j + 1)
        else:
            yield from patch(0, 0, self.nu, self.nv)


def sample_building_quad(corners, spacing, vertices, world_vertices,
                         vertex_opaque):
    """Sample broad flat receivers on a metric grid. Long thin battens get
    just one strip across their width. All new vertices stay on the face."""
    a, b, c, d = corners
    p, q, r, s = [vertices[i][0] for i in corners]
    if any(abs(x + z - y - w) > 0.001 for x, y, z, w in zip(p, q, r, s)):
        return None
    n = vertices[a][1]
    if any(math.dist(vertices[i][1], n) > 0.001 for i in corners):
        return None
    nu = math.ceil(math.dist(p, q) / spacing)
    nv = math.ceil(math.dist(p, s) / spacing)
    if max(nu, nv) < 2 or min(nu, nv) == 0:
        return None
    grid = []
    ends = {(0, 0): a, (nu, 0): b, (nu, nv): c, (0, nv): d}
    for j in range(nv + 1):
        for i in range(nu + 1):
            idx = ends.get((i, j))
            if idx is None:
                pos = tuple(o + (u-o)*i/nu + (v-o)*j/nv
                            for o, u, v in zip(p, q, s))
                idx = len(vertices)
                vertices.append((pos, n, None))
                world_vertices.append((pos, n))
                vertex_opaque.append(True)
            grid.append(idx)
    return ReceiverGrid(nu, nv, grid)


def export_mesh(empty, graph, palette, grids, spacing=None):
    to_local = empty.matrix_world.inverted()
    vertices, index, triangles = [], {}, []
    world_vertices, opaque_tris = [], []
    vertex_opaque = []
    for obj in sorted(empty.children, key=lambda o: o.name):
        if obj.type != "MESH":
            continue
        evaluated = obj.evaluated_get(graph)
        mesh = evaluated.to_mesh()
        world_m = obj.matrix_world
        world_turn = world_m.to_3x3().inverted().transposed()
        matrix = to_local @ world_m
        turn = matrix.to_3x3().inverted().transposed()
        mesh.calc_loop_triangles()
        normals = mesh.corner_normals
        worn = mesh.attributes.get("wear")
        flat = mesh.uv_layers.get("film")
        loops = {}
        first_tri = {}
        for t in mesh.loop_triangles:
            mat = mesh.materials[t.material_index]
            key = (mat.name,
                   tuple(round(to_display(c), 4)
                         for c in mat.diffuse_color[:3]),
                   bool(mat.get("moppe_unlit", False)), surface(mat))
            if key not in palette:
                palette.append(key)
            glass = is_glass_key(key)
            corners = []
            for loop in t.loops:
                v = mesh.loops[loop].vertex_index
                co = mesh.vertices[v].co
                p = game(matrix @ co)
                n = game((turn @ normals[loop].vector).normalized())
                wp = world_m @ co
                wn = (world_turn @ normals[loop].vector).normalized()
                film = None
                if worn is not None and flat is not None:
                    film = (round(worn.data[loop].value, 3),
                            tuple(round(x, 4) for x in flat.data[loop].uv))
                k = (obj.name, v, tuple(round(x, 3) for x in n), film)
                if k not in index:
                    index[k] = len(vertices)
                    vertices.append((p, n, film))
                    world_vertices.append((p, n) if spacing else
                                          (tuple(wp), tuple(wn)))
                    vertex_opaque.append(not glass)
                elif not glass:
                    vertex_opaque[index[k]] = True
                corners.append(index[k])
                if spacing:
                    loops[loop] = index[k]
            # Keep the original coarse triangles for ray intersections.
            # Only the receiving surface needs additional shading samples.
            if spacing and not glass and worn is None:
                poly = mesh.polygons[t.polygon_index]
                if poly.loop_total == 4:
                    if t.polygon_index not in first_tri:
                        first_tri[t.polygon_index] = corners
                        continue
                    quad = [loops[i] for i in poly.loop_indices]
                    opaque_tris.extend((first_tri[t.polygon_index], corners))
                    grid = sample_building_quad(quad, spacing, vertices,
                                                world_vertices, vertex_opaque)
                    paint = palette.index(key)
                    if grid:
                        grids[len(triangles)] = (grid, paint)
                        faces = grid.triangles()
                    else:
                        # Keep Blender's diagonal for nonplanar quads.
                        faces = (first_tri[t.polygon_index], corners)
                    triangles.extend((*face, paint) for face in faces)
                    continue
            triangles.append((*corners, palette.index(key)))
            if not glass:
                opaque_tris.append(tuple(corners))
        evaluated.to_mesh_clear()
    if len(vertices) > 65535:
        raise SystemExit(f"{empty.name}: too many vertices")
    return vertices, triangles, world_vertices, opaque_tris, vertex_opaque


def simplify_receivers(vertices, triangles, ao, grids):
    faces = []
    i = 0
    while i < len(triangles):
        if i in grids:
            grid, paint = grids[i]
            faces.extend((*face, paint) for face in grid.triangles(ao))
            i += 2 * grid.nu * grid.nv
        else:
            faces.append(triangles[i])
            i += 1
    used = sorted({v for a, b, c, _ in faces for v in (a, b, c)})
    ids = {v: i for i, v in enumerate(used)}
    return ([vertices[v] for v in used],
            [(ids[a], ids[b], ids[c], paint) for a, b, c, paint in faces],
            [ao[v] for v in used])


def build_bvh(groups):
    verts, polys = [], []
    for world_vertices, opaque_tris in groups:
        if not opaque_tris:
            continue
        base = len(verts)
        verts.extend(wp for wp, _ in world_vertices)
        polys.extend((base + a, base + b, base + c) for a, b, c in opaque_tris)
    if not polys:
        return None
    return BVHTree.FromPolygons(verts, polys)


def bake_ao(world_vertices, triangles, vertex_opaque, bvh, building=False):
    if bvh is None or not world_vertices:
        return [1.0] * len(world_vertices)
    xs = [wp[0] for wp, _ in world_vertices]
    ys = [wp[1] for wp, _ in world_vertices]
    zs = [wp[2] for wp, _ in world_vertices]
    diag = math.sqrt((max(xs) - min(xs)) ** 2
                     + (max(ys) - min(ys)) ** 2
                     + (max(zs) - min(zs)) ** 2)
    max_dist = max(0.35, min(1.5, diag * 0.35))
    eps = max(0.0015, max_dist * 0.0025)
    if building:
        # A barn floor can be several metres from the roof that shelters it.
        max_dist = 10.0
    inv_max = 1.0 / max_dist
    inv_rays = 1.0 / AO_RAYS
    ray_cast = bvh.ray_cast

    # Pull each vertex's sample point slightly onto its incident faces (up to
    # 8 cm on long coarse planks, capped at 25% of edge length on fine meshes)
    # projected onto the tangent plane. This keeps corners of long boxes
    # (trailer planks, barn walls) from sampling inside overlapping posts.
    n_verts = len(world_vertices)
    pull_x = [0.0] * n_verts
    pull_y = [0.0] * n_verts
    pull_z = [0.0] * n_verts
    pull_w = [0.0] * n_verts
    for a, b, c, _ in triangles:
        pa = world_vertices[a][0]
        pb = world_vertices[b][0]
        pc = world_vertices[c][0]
        cx = (pa[0] + pb[0] + pc[0]) / 3.0
        cy = (pa[1] + pb[1] + pc[1]) / 3.0
        cz = (pa[2] + pb[2] + pc[2]) / 3.0
        ux, uy, uz = pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2]
        vx, vy, vz = pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2]
        area = math.sqrt((uy * vz - uz * vy) ** 2
                         + (uz * vx - ux * vz) ** 2
                         + (ux * vy - uy * vx) ** 2)
        if area <= 1e-10:
            continue
        for idx, p in ((a, pa), (b, pb), (c, pc)):
            dx, dy, dz = cx - p[0], cy - p[1], cz - p[2]
            d = math.sqrt(dx * dx + dy * dy + dz * dz)
            if d > 1e-6:
                s = min(0.25, 0.08 / d) * area
                pull_x[idx] += dx * s
                pull_y[idx] += dy * s
                pull_z[idx] += dz * s
                pull_w[idx] += area

    out = []
    for idx, ((wp, wn), opaque) in enumerate(zip(world_vertices, vertex_opaque)):
        if not opaque:
            out.append(1.0)
            continue
        nx, ny, nz = wn
        px, py, pz = wp
        w = pull_w[idx]
        if w > 0.0:
            ix = pull_x[idx] / w
            iy = pull_y[idx] / w
            iz = pull_z[idx] / w
            dot_n = ix * nx + iy * ny + iz * nz
            px += ix - dot_n * nx
            py += iy - dot_n * ny
            pz += iz - dot_n * nz
        # Branchless orthonormal basis around the shading normal (Duff 2017).
        sign = 1.0 if nz >= 0.0 else -1.0
        a = -1.0 / (sign + nz)
        b = nx * ny * a
        tx = 1.0 + sign * nx * nx * a
        ty = sign * b
        tz = -sign * nx
        bx = b
        by = sign + ny * ny * a
        bz = -ny
        origin = (px + nx * eps, py + ny * eps, pz + nz * eps)
        occ = 0.0
        for lx, ly, lz in _HEMISPHERE:
            dx = tx * lx + bx * ly + nx * lz
            dy = ty * lx + by * ly + ny * lz
            dz = tz * lx + bz * ly + nz * lz
            direction = (dx, dy, dz)
            hit_loc, hit_norm, _, dist = ray_cast(origin, direction, max_dist)
            if dist is not None and dist < 0.08:
                # Vertex slightly embedded in an overlapping part: skip its
                # exit backface and continue from just outside.
                if dx * hit_norm.x + dy * hit_norm.y + dz * hit_norm.z > 0.0:
                    rem = max_dist - dist
                    if rem > eps:
                        next_origin = (hit_loc.x + dx * eps,
                                       hit_loc.y + dy * eps,
                                       hit_loc.z + dz * eps)
                        _, _, _, dist2 = ray_cast(next_origin, direction, rem)
                        dist = (dist + dist2) if dist2 is not None else None
                    else:
                        dist = None
            if building:
                # The ground returns some diffuse light. Include its near
                # contact at the local foundation datum (game Y up).
                ground_hit = -origin[1] / dy if dy < -0.0001 else max_dist
                ground = 0.48 * max(0.0, 1.0 - max(ground_hit, 0.0) / 1.5)
                blocked = 0.0 if dist is None else 1.0 - (dist * inv_max)**2
                occ += max(ground, blocked)
            elif dist is not None:
                occ += 1.0 - dist * inv_max
        ao = max(0.0, min(1.0, 1.0 - occ * inv_rays))
        # Snap to 1/256 steps so Fixed16 stores exact 8-bit smoothness and
        # compresses tightly under ZSTD.
        out.append(round(ao * 256.0) / 256.0)
    return out


def write_arrows(path, exported):
    batch = pa.record_batch(exported)
    options = pa.ipc.IpcWriteOptions(
        compression=pa.Codec("zstd", compression_level=19))
    with pa.OSFile(path, "wb") as sink:
        with pa.ipc.new_stream(sink, batch.schema, options=options) as writer:
            writer.write_batch(batch)


def main():
    stem = sys.argv[sys.argv.index("--") + 1]
    model = stem.removesuffix("_model")
    folder = "shared" if stem in {"riga_model", "wayside_model", "farm_model", "caddy_model"} else "game"
    out_hh = os.path.join(ROOT, "moppe", folder, f"{stem}.hh")
    out_dir = os.path.join(ROOT, "data", "models", model)
    blend = os.path.basename(bpy.data.filepath)
    graph = bpy.context.evaluated_depsgraph_get()
    collision.export(model, bpy.data.objects)

    palette, meshes = [], []
    receiver_grids = {}
    for empty in sorted(bpy.data.objects, key=lambda o: o.name):
        if empty.type == "EMPTY" and "moppe_mesh" in empty:
            name = empty["moppe_mesh"]
            spacing = empty.get("moppe_ao_spacing")
            if model == "farm" and "wheel" not in name:
                spacing = (2.5 if name.endswith("_far") else
                           1.0 if name.endswith("_mid") else 0.48)
            if model == "wayside":
                spacing = 0.22
            grids = {}
            meshes.append((name, *export_mesh(empty, graph, palette, grids,
                                              spacing)))
            if spacing:
                receiver_grids[name] = grids
    points = sorted((o["moppe_point"], game(o.matrix_world.translation))
                    for o in bpy.data.objects
                    if o.type == "EMPTY" and "moppe_point" in o)

    static_bvh = build_bvh([
        (wv, ot) for name, _, _, wv, ot, _ in meshes
        if name in STATIC_ASSEMBLIES
    ])

    # The preview lays the buildings and LODs side by side. Assemble the
    # actual inhabitants of each building frame for the bake. A roofless
    # ruin shares the authored stonework but receives light from above.
    farm_parts = {name: (wv, opaque) for name, _, _, wv, opaque, _ in meshes
                  if model == "farm" and name in receiver_grids}
    for name, *data in list(meshes):
        if name in farm_parts and "_base" in name:
            ruin = name.replace("_base", "_ruin")
            meshes.append((ruin, *data))
            receiver_grids[ruin] = receiver_grids[name]

    details = [surface_detail(bpy.data.materials[name])
               for name, *_ in palette]
    all_positions, all_normals, all_ao = [], [], []
    all_film_uvs, all_wear = [], []
    all_corners, all_paints = [], []
    slices = []
    has_film = False

    for name, vertices, triangles, world_vertices, opaque_tris, vertex_opaque in meshes:
        parts = [(world_vertices, opaque_tris)]
        if name in farm_parts:
            if "_base" in name:
                parts.append(farm_parts[name.replace("_base", "")])
            else:
                base = name.split("_")[0] + "_base"
                if name.endswith(("_mid", "_far")):
                    base += "_far"
                parts.append(farm_parts[base])
        bvh = static_bvh if name in STATIC_ASSEMBLIES else build_bvh(parts)
        ao_values = bake_ao(world_vertices, triangles, vertex_opaque, bvh,
                            building=name in receiver_grids)
        if name in receiver_grids:
            vertices, triangles, ao_values = simplify_receivers(
                vertices, triangles, ao_values, receiver_grids[name])
        if model == "wayside":
            # Keep runs with the same relief tile contiguous.
            triangles.sort(key=lambda t: t[3])
        first_vertex = len(all_positions)
        first_triangle = len(all_corners)
        for (p, n, film), ao in zip(vertices, ao_values):
            all_positions.append(p)
            all_normals.append(n)
            all_ao.append(ao)
            if film is not None and film[0] >= 0:
                has_film = True
                all_film_uvs.append(film[1])
                all_wear.append(film[0])
            else:
                all_film_uvs.append((0.0, 0.0))
                all_wear.append(-1.0)
        for a, b, c, paint in triangles:
            all_corners.append((a, b, c))
            all_paints.append(paint)
        slices.append((name, first_vertex, len(vertices),
                       first_triangle, len(triangles)))

    os.makedirs(out_dir, exist_ok=True)

    positions = np.ascontiguousarray(all_positions, dtype=np.float32).reshape(-1, 3)
    normals = np.ascontiguousarray(all_normals, dtype=np.float32).reshape(-1, 3)
    ao = np.ascontiguousarray(all_ao, dtype=np.float32).reshape(-1)
    write_arrows(os.path.join(out_dir, "vertices.arrows"),
                 moppe_export.vertices(positions, normals, ao))

    film_path = os.path.join(out_dir, "film.arrows")
    if has_film:
        uvs = np.ascontiguousarray(all_film_uvs, dtype=np.float32).reshape(-1, 2)
        wear = np.ascontiguousarray(all_wear, dtype=np.float32).reshape(-1)
        write_arrows(film_path, moppe_export.film(uvs, wear))
    elif os.path.exists(film_path):
        os.remove(film_path)

    corners = np.ascontiguousarray(all_corners, dtype=np.uint16).reshape(-1, 3)
    paints = np.ascontiguousarray(all_paints, dtype=np.uint8).reshape(-1)
    write_arrows(os.path.join(out_dir, "triangles.arrows"),
                 moppe_export.triangles(corners, paints))

    colours = np.ascontiguousarray([p[1] for p in palette], dtype=np.float32).reshape(-1, 3)
    unlit = np.ascontiguousarray([1 if p[2] else 0 for p in palette], dtype=np.uint8)
    bsdf = [np.ascontiguousarray([p[3][i] for p in palette], dtype=np.float32)
            for i in range(len(SURFACE))]
    write_arrows(os.path.join(out_dir, "paints.arrows"),
                 moppe_export.paints(colours, unlit, *bsdf))

    guard = f"MOPPE_GAME_{stem.upper()}_HH"
    film_flag = "true" if has_film else "false"
    hh = [
        f"// Generated by tools/figure/export_model.py from models/{blend}.",
        "// Do not edit; edit the model and re-export.",
        "",
        f"#ifndef {guard}",
        f"#define {guard}",
        "",
        "#include <moppe/shared/model_mesh.hh>",
        "",
        f"namespace moppe::game::{stem} {{",
    ]
    # A model can opt into explicit garage paint slots. A new detail
    # (more spokes or a large decal) must not change which parts tint.
    slots = {"body": [], "rim": []}
    for index, (name, *_) in enumerate(palette):
        role = bpy.data.materials[name].get("moppe_repaint")
        if role:
            slots[role].append(index)
    repaint = ""
    if any(slots.values()):
        groups = []
        for role, indices in slots.items():
            if indices:
                values = ", ".join(str(i) for i in indices)
                hh.append(f"  inline constexpr unsigned {role}_slots[]"
                          f" {{ {values} }};")
                groups.append(f"{role}_slots")
            else:
                groups.append("{}")
        hh.append(f"  inline constexpr model_mesh::PaintSlots repaint"
                  f" {{ {', '.join(groups)} }};")
        repaint = ", &repaint"
    if any(tag != "Plain" for tag in details):
        hh.append("  inline constexpr render::SurfaceDetail surface_tags[] {")
        for tag in details:
            hh.append(f"    render::SurfaceDetail::{tag},")
        hh.append("  };")
        hh.append("  inline constexpr model_mesh::SurfaceSlots surfaces"
                  " { surface_tags };")
    hh.append("  // Assemblies, each in its own frame.")
    for name, fv, nv, ft, nt in slices:
        options = repaint
        if any(details[p] != "Plain" for p in all_paints[ft:ft+nt]):
            options = (repaint or ", nullptr") + ", &surfaces"
        hh.append(
            f'  inline constexpr model_mesh::Mesh {name} {{ "{model}", '
            f"{fv}u, {nv}u, {ft}u, {nt}u, {film_flag}{options} }};"
        )
    for index, (name, *_) in enumerate(palette):
        if bpy.data.materials[name].get("moppe_named_paint"):
            hh.append(f"  inline constexpr unsigned paint_{name} = {index};")
    hh += ["", "  // Points in model space."]
    for name, p in points:
        hh.append(f"  inline const Vec3 {name} ({', '.join(f(x) for x in p)});")
    hh += ["}", "", "#endif", ""]

    with open(out_hh, "w") as out:
        out.write("\n".join(hh))

    total_bytes = sum(
        os.path.getsize(os.path.join(out_dir, fn))
        for fn in os.listdir(out_dir) if fn.endswith(".arrows")
    )
    ao_min = float(ao.min()) if len(ao) else 1.0
    ao_mean = float(ao.mean()) if len(ao) else 1.0
    counts = ", ".join(f"{n} {nt}" for n, _, _, _, nt in slices)
    print(f"wrote {out_dir} ({total_bytes} bytes, ao min={ao_min:.2f} "
          f"mean={ao_mean:.2f}) + {out_hh}: triangles {counts}; "
          f"{len(points)} points")


if __name__ == "__main__":
    main()
