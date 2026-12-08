"""Coachwork: the mesh-building helpers the car scripts share.

A car's body is lofted from cross-sections taken every few centimetres
along it (body_loft), each section a ring of points whose runs -- a
crease, an arch's rolled lip, a wing's crest -- are kept apart as bands of
their own so the edges between them stay crisp while the panels shade
smoothly. Everything is collected in a Shell, one mesh whose faces each
name a material of M, which the script fills with make_material before it
builds. Sweeps make bumpers and seals, lathes the wheels and lamps, and
lettering sets real type into the skin.

Shapes are in the game's frame (x left, y up, z forward, metres).
"""

import math

import bpy
from mathutils import Vector

from shapes import V, RIGHT, UP, Cage, blender, to_linear, tube

# The materials a script makes, by name; faces of a Shell name them.
M = {}


def make_material(name, colour, metallic=0.0, roughness=0.8, coat=0.0,
                  transmission=0.0, ior=1.5, emission=0.0, sheen=0.0,
                  unlit=False, tint=None):
    """`colour` is what the game draws (the viewport colour); `tint`,
    when given, is the BSDF's own, as for glass, which the game shows
    dark but Blender renders clear."""
    mat = bpy.data.materials.new(name)
    lin = tuple(to_linear(c) for c in colour) + (1.0,)
    bsdf_colour = tuple(to_linear(c) for c in (tint or colour)) + (1.0,)
    mat.diffuse_color = lin
    mat.metallic = metallic
    mat.roughness = roughness
    if mat.node_tree is None:
        mat.use_nodes = True
    bsdf = next(n for n in mat.node_tree.nodes
                if n.type == "BSDF_PRINCIPLED")
    inputs = bsdf.inputs
    inputs["Base Color"].default_value = bsdf_colour
    inputs["Metallic"].default_value = metallic
    inputs["Roughness"].default_value = roughness
    inputs["Coat Weight"].default_value = coat
    inputs["Coat Roughness"].default_value = 0.04
    inputs["Transmission Weight"].default_value = transmission
    inputs["IOR"].default_value = ior
    inputs["Sheen Weight"].default_value = sheen
    if emission > 0:
        inputs["Emission Color"].default_value = lin
        inputs["Emission Strength"].default_value = emission
    if transmission >= 0.99:
        mat.use_raytrace_refraction = True
        mat.surface_render_method = "DITHERED"
    mat["moppe_unlit"] = unlit
    return mat


def clamp(x, lo=0.0, hi=1.0):
    return max(lo, min(hi, x))


def smoothstep(e0, e1, x):
    t = clamp((x - e0) / (e1 - e0))
    return t * t * (3 - 2 * t)


def newell(points):
    n = V((0, 0, 0))
    for i, p in enumerate(points):
        n += p.cross(points[(i + 1) % len(points)])
    return n


class Shell:
    """A mesh built point by point, each face with its own material."""

    def __init__(self):
        self.verts = []
        self.faces = []
        self.mats = []
        self.smooth = []

    def mark(self):
        return len(self.faces)

    def add(self, points):
        base = len(self.verts)
        self.verts += points
        return base

    def face(self, idx, mat, smooth=True):
        out = []
        for i in idx:
            if out and (self.verts[out[-1]] - self.verts[i]).length < 1e-7:
                continue
            out.append(i)
        while len(out) > 2 and \
                (self.verts[out[0]] - self.verts[out[-1]]).length < 1e-7:
            out.pop()
        if len(out) < 3:
            return
        if newell([self.verts[i] for i in out]).length < 1e-10:
            return
        self.faces.append(out)
        self.mats.append(mat)
        self.smooth.append(smooth)

    def grid(self, rows, mat, wrap=False, smooth=True):
        """Quads between consecutive rows of points; `mat` may be a
        function of the row and column that names a material, or None to
        leave a hole."""
        n = len(rows[0])
        base = self.add([p for r in rows for p in r])
        for i in range(len(rows) - 1):
            for j in range(n if wrap else n - 1):
                k = (j + 1) % n
                m = mat(i, j) if callable(mat) else mat
                if m:
                    self.face([base + i * n + j, base + i * n + k,
                               base + (i + 1) * n + k, base + (i + 1) * n + j],
                              m, smooth)

    def polygon(self, points, mat, smooth=False):
        base = self.add(list(points))
        self.face(list(range(base, base + len(points))), mat, smooth)

    def mesh(self, verts, faces, mat, smooth=False):
        base = self.add(list(verts))
        for f in faces:
            self.face([base + i for i in f], mat, smooth)

    def orient(self, start, toward):
        """Turns each face since `start` to face `toward(centre)`."""
        for k in range(start, len(self.faces)):
            pts = [self.verts[i] for i in self.faces[k]]
            centre = sum(pts, V((0, 0, 0))) / len(pts)
            if newell(pts).dot(toward(centre)) < 0:
                self.faces[k] = list(reversed(self.faces[k]))

    def orient_closed(self, start):
        """Turns the closed surface made since `start` outward."""
        volume = 0.0
        for f in self.faces[start:]:
            a = self.verts[f[0]]
            for i in range(1, len(f) - 1):
                volume += a.dot(self.verts[f[i]].cross(self.verts[f[i + 1]]))
        if volume < 0:
            for k in range(start, len(self.faces)):
                self.faces[k] = list(reversed(self.faces[k]))

    def build(self, asm, name, origin=V((0, 0, 0)), extra=()):
        names = []
        for m in list(self.mats) + list(extra):
            if m not in names:
                names.append(m)
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata([tuple(blender(v - origin)) for v in self.verts],
                         [], self.faces)
        for m in names:
            mesh.materials.append(M[m])
        for poly, m, s in zip(mesh.polygons, self.mats, self.smooth):
            poly.material_index = names.index(m)
            poly.use_smooth = s
        mesh.validate()
        mesh.update()
        obj = bpy.data.objects.new(name, mesh)
        asm.users_collection[0].objects.link(obj)
        obj.parent = asm
        return obj


def mirrored(half, tags):
    ring = list(half) + [(-x, h) for x, h in reversed(half[1:-1])]
    return ring, list(tags) + list(reversed(tags))


def inset(ring, d, weights=None):
    """The closed ring moved inward by d (each point by d times its
    weight)."""
    n = len(ring)
    area = sum(ring[i][0] * ring[(i + 1) % n][1] -
               ring[(i + 1) % n][0] * ring[i][1] for i in range(n))
    sign = 1.0 if area > 0 else -1.0
    vec = [Vector(p) for p in ring]
    out = []
    for i in range(n):
        wt = 1.0 if weights is None else weights[i]
        p = vec[i]
        if wt == 0 or d == 0:
            out.append(tuple(p))
            continue
        j = (i - 1) % n
        while j != i and (vec[j] - p).length < 1e-7:
            j = (j - 1) % n
        k = (i + 1) % n
        while k != i and (vec[k] - p).length < 1e-7:
            k = (k + 1) % n
        t1 = (p - vec[j]).normalized()
        t2 = (vec[k] - p).normalized()
        n1 = Vector((-t1.y, t1.x))
        n2 = Vector((-t2.y, t2.x))
        m = n1 + n2
        m = m.normalized() if m.length > 1e-6 else n1
        c = max(0.35, m.dot(n1))
        q = p + m * (sign * d * wt / c)
        out.append((q.x, q.y))
    return out


def body_loft(shell, zs, ring_at, tags, paint, ground,
              caps=("under", "under"), warp=None):
    """Lofts the rings `ring_at(z)` -- closed lists of (x, h), h above the
    ground, which lies `ground` below the origin -- through `zs`, each run
    of segments sharing a tag a band of its own (so the edges between runs
    stay sharp), coloured `paint(tag, z)`, and closes the ends."""
    start = shell.mark()
    rings = [ring_at(z) for z in zs]
    n = len(tags)

    def point(x, h, z):
        p = V((x, h - ground, z))
        return warp(p) if warp else p

    s0 = next((i for i in range(n) if tags[i] != tags[i - 1]), 0)
    runs, cur = [], [s0]
    for k in range(1, n):
        i = (s0 + k) % n
        if tags[i] == tags[cur[-1]]:
            cur.append(i)
        else:
            runs.append(cur)
            cur = [i]
    runs.append(cur)
    for run in runs:
        cols = run + [(run[-1] + 1) % n]
        rows = [[point(*ring[c], z) for c in cols]
                for ring, z in zip(rings, zs)]
        tag = tags[run[0]]
        shell.grid(rows, lambda i, j, tag=tag:
                   paint(tag, (zs[i] + zs[i + 1]) / 2))
    # The first cap runs round against the bands' first edges, the last
    # with them, so that the whole stays wound one way.
    for ring, z, mat in ((list(reversed(rings[0])), zs[0], caps[0]),
                         (rings[-1], zs[-1], caps[1])):
        if mat:
            shell.polygon([point(x, h, z) for x, h in ring], mat)
    shell.orient_closed(start)


def samples(z0, z1, step, extra=()):
    n = max(1, math.ceil((z1 - z0) / step))
    zs = [z0 + (z1 - z0) * i / n for i in range(n + 1)]
    zs += [z for z in extra if z0 < z < z1]
    zs.sort()
    out = [zs[0]]
    for z in zs[1:]:
        if z - out[-1] > 4e-5:
            out.append(z)
    return out


def arch_samples(arch, r1, r2):
    zc, _, r = arch
    out = [zc + r * math.cos(math.pi * i / 48) for i in range(49)]
    for s in (-1, 1):
        out += [zc + s * (r - 2e-4), zc + s * (r + 2e-4)]
        out += [zc + s * (r1 + (r2 - r1) * t / 4) for t in range(5)]
    return out


def end_samples(z_end, r, sign, n=10):
    """Samples rounding an end over r, finest at the end itself."""
    return [z_end - sign * (r - r * math.sin(math.pi / 2 * i / n))
            for i in range(n + 1)]


def rounded_rect(u0, u1, v0, v1, r, n=5):
    """A rounded rectangle's outline, counter-clockwise in (u, v)."""
    pts = []
    for cu, cv, a0 in ((u1 - r, v0 + r, -90), (u1 - r, v1 - r, 0),
                       (u0 + r, v1 - r, 90), (u0 + r, v0 + r, 180)):
        for i in range(n + 1):
            a = math.radians(a0 + 90 * i / n)
            pts.append((cu + r * math.cos(a), cv + r * math.sin(a)))
    return pts


def loop_tube(points, radius, sides=6):
    """A tube round the closed loop `points`."""
    pts = list(points) + [points[0], points[1]]
    return tube(pts, radius, sides=sides, close=(False, False))


def sweep(shell, path, profile, mat, up=UP, caps=True, smooth=True):
    """Sweeps the closed `profile` of (out, up) pairs along `path`: out is
    square to the path and to `up`, on the right of the way it goes."""
    start = shell.mark()
    rows = []
    for i, p in enumerate(path):
        a = path[max(0, i - 1)]
        b = path[min(len(path) - 1, i + 1)]
        t = (b - a).normalized()
        out = t.cross(up).normalized()
        u = out.cross(t).normalized()
        rows.append([p + out * o + u * v for o, v in profile])
    shell.grid(rows, mat, wrap=True, smooth=smooth)
    if caps:
        shell.polygon(rows[0], mat)
        shell.polygon(rows[-1], mat)
    shell.orient_closed(start)


def prism(profile, x0, x1):
    """The polygon `profile`, given as (y, z) pairs, swept from x0 to x1."""
    cage = Cage()
    x0, x1 = min(x0, x1), max(x0, x1)
    area = sum(a[0] * b[1] - a[1] * b[0]
               for a, b in zip(profile, profile[1:] + profile[:1]))
    if area < 0:
        profile = list(reversed(profile))
    n = len(profile)
    for x in (x0, x1):
        cage.verts += [V((x, y, z)) for y, z in profile]
    cage.faces.append(list(reversed(range(n))))
    cage.faces.append(list(range(n, 2 * n)))
    for i in range(n):
        j = (i + 1) % n
        cage.faces.append([i, j, n + j, n + i])
    return cage


def text(body, size, depth, condense=1.0, font=None, resolution=None):
    """The vertices (text frame: x along the line, y up, z out of the
    face, centred) and faces of `body` set in Blender's own face, or in
    the font file `font`, its curves cut in `resolution` segments."""
    curve = bpy.data.curves.new("text", type="FONT")
    if font:
        curve.font = bpy.data.fonts.load(font, check_existing=True)
    curve.body = body
    curve.size = size
    curve.extrude = depth / 2
    curve.align_x = "CENTER"
    curve.align_y = "CENTER"
    if resolution:
        curve.resolution_u = resolution
    obj = bpy.data.objects.new("text", curve)
    bpy.context.scene.collection.objects.link(obj)
    graph = bpy.context.evaluated_depsgraph_get()
    mesh = bpy.data.meshes.new_from_object(obj.evaluated_get(graph))
    verts = [V((v.co.x * condense, v.co.y, v.co.z)) for v in mesh.vertices]
    faces = [list(p.vertices) for p in mesh.polygons]
    bpy.data.objects.remove(obj)
    bpy.data.curves.remove(curve)
    bpy.data.meshes.remove(mesh)
    return verts, faces


def lettering(shell, body, size, depth, origin, along, up, mat,
              condense=1.0, font=None):
    """Sets `body` at `origin`, reading along `along`, its face toward
    along x up."""
    verts, faces = text(body, size, depth, condense, font)
    out = along.cross(up)
    shell.mesh([origin + along * v.x + up * v.y + out * (v.z + depth / 2)
                for v in verts], faces, mat)


def decal(shell, outline, place, mat, steps=3, outward=None):
    """Lays the polygon `outline`, (u, v) pairs, onto a surface through
    `place(u, v)`, each of its triangles cut `steps` times along a side so
    that it follows the surface's curve; `outward(centre)` turns it."""
    from mathutils import geometry
    flat = [Vector((u, v, 0)) for u, v in outline]
    verts, faces, index = [], [], {}

    def vertex(p):
        key = (round(p.x, 6), round(p.y, 6))
        if key not in index:
            index[key] = len(verts)
            verts.append(place(p.x, p.y))
        return index[key]

    for a, b, c in geometry.tessellate_polygon([flat]):
        pa, pb, pc = flat[a], flat[b], flat[c]
        grid = {(i, j): vertex((pa * i + pb * j + pc * (steps - i - j)) /
                               steps)
                for i in range(steps + 1) for j in range(steps + 1 - i)}
        for i in range(steps):
            for j in range(steps - i):
                faces.append([grid[i, j], grid[i + 1, j], grid[i, j + 1]])
                if i + j + 1 < steps:
                    faces.append([grid[i + 1, j], grid[i + 1, j + 1],
                                  grid[i, j + 1]])
    start = shell.mark()
    shell.mesh(verts, faces, mat, smooth=True)
    if outward:
        shell.orient(start, outward)


def box(shell, lo, hi, mat):
    """An axis-aligned box between the corners lo and hi."""
    start = shell.mark()
    c = [V((x, y, z)) for z in (lo.z, hi.z) for y in (lo.y, hi.y)
         for x in (lo.x, hi.x)]
    for f in ((0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6),
              (0, 2, 6, 4), (1, 5, 7, 3)):
        shell.polygon([c[i] for i in f], mat)
    shell.orient_closed(start)


def lathe(shell, profile, mat, segments, axis_out=-RIGHT, turn=0.0):
    """Revolves `profile`, (radius, distance outward) pairs, about the
    wheel's axle."""
    side = UP
    ahead = axis_out.cross(side)
    rows = []
    for r, a in profile:
        rows.append([axis_out * a + side * (r * math.cos(t)) +
                     ahead * (r * math.sin(t))
                     for t in (turn + 2 * math.pi * k / segments
                               for k in range(segments))])
    shell.grid(rows, mat, wrap=True)


def plate(shell, centre, along, out, registration):
    """A Swedish number plate of 1973 to 2002: black on white, 480 by
    110 mm, three letters and three digits, `registration`."""
    up = out.cross(along)
    w, h = 0.24, 0.055
    corners = [centre + along * u + up * v
               for u, v in ((-w, -h), (w, -h), (w, h), (-w, h))]
    start = shell.mark()
    back = [p - out * 0.004 for p in corners]
    shell.polygon(corners, "plate")
    shell.orient(start, lambda c: out)
    start = shell.mark()
    shell.grid([back, corners], "plate", wrap=True)
    shell.orient(start, lambda c: (c - centre) - out * (c - centre).dot(out))
    border = rounded_rect(-w + 0.006, w - 0.006, -h + 0.006, h - 0.006,
                          0.004, 2)
    inner = rounded_rect(-w + 0.010, w - 0.010, -h + 0.010, h - 0.010,
                         0.002, 2)
    start = shell.mark()
    shell.grid([[centre + along * u + up * v + out * 0.0008
                 for u, v in border],
                [centre + along * u + up * v + out * 0.0008
                 for u, v in inner]], "ink", wrap=True)
    shell.orient(start, lambda c: out)
    lettering(shell, registration, 0.092, 0.0012,
              centre + out * 0.0005 - up * 0.001, along, up, "ink",
              condense=0.84)
