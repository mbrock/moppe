"""Builds models/helicopter.blend: a small red two-seat helicopter.

    Blender -b --factory-startup --python tools/figure/helicopter.py

The helicopter is authored life size in the game's frame -- x to the
pilot's left, y up, z forward -- with its origin on the centre line under
the rotor mast, level with the bottom of the skids, so that it stands on
the ground it is placed at. Its assemblies are the body (cabin, canopy,
tail, skids, and the cockpit inside), the main rotor, which turns about
its mast, and the tail rotor, which turns about its own axle;
tools/figure/export_model.py writes each in its empty's own frame, and
the empties marked as points -- the two hubs, the seats, the pilot's
cyclic, collective, and pedals, and the beacon -- as model-space
locations the game places them by.

The cabin is one continuous surface, from the keel across the glazing
and back. A lightweight inner skin frames the first-person view. The
cyclic and the artificial horizon are separate, moving assemblies.

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys

import bmesh
import bpy
from mathutils.bvhtree import BVHTree

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, assembly, blender,  # noqa: E402
                    blob, loft, material, part, slab, torus, tube)
from bodywork import M, Shell, box, prism, rounded_rect  # noqa: E402
import bodywork  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "helicopter.blend")

# Key dimensions, metres.
ROTOR_HUB = V((0, 2.68, 0))
ROTOR_RADIUS = 4.8
TAIL_HUB = V((0.30, 1.86, -5.95))
TAIL_RADIUS = 0.78
BEACON = V((0, 2.456, -0.991))
SKID = 1.05        # the centre line to a skid
SEAT = 0.33        # a seat's distance from the centre line
PILOT = V((-SEAT, 0.92, 0.10))      # on the right, as pilots sit
PASSENGER = V((SEAT, 0.92, 0.10))

PALETTE = {
    "paint": (0.87, 0.129, 0.092),
    "navy": (0.069, 0.12, 0.18),
    "charcoal": (0.18, 0.202, 0.220),
    "alloy": (0.755, 0.772, 0.78),
    "brass": (0.707, 0.501, 0.24),
    "hot": (0.347, 0.282, 0.233),
    "fabric": (0.265, 0.347, 0.421),
    "fluor": (1.0, 0.55, 0.078),
    "paint_dark": (0.50, 0.07, 0.06),
    "white": (0.92, 0.92, 0.90),
    "glass": (0.17, 0.25, 0.31),
    "steel": (0.55, 0.57, 0.60),
    "black": (0.06, 0.06, 0.07),
    "rotor": (0.13, 0.13, 0.14),
    "tip": (0.96, 0.78, 0.10),
    "seat": (0.22, 0.22, 0.25),
    "panel": (0.09, 0.09, 0.10),
    "dial": (0.81, 0.85, 0.80),
    "pointer": (1.0, 0.59, 0.137),
    "sky": (0.173, 0.545, 0.752),
    "earth": (0.556, 0.262, 0.122),
    "green": (0.078, 0.487, 0.345),
    "lens": (1.0, 0.95, 0.72),
    "port": (1.0, 0.15, 0.10),
    "starboard": (0.20, 1.0, 0.35),
    "beacon": (1.0, 0.25, 0.10),
}

# How each paint finishes, as the rest of its Principled BSDF: glossy
# aviation paint under a clear coat, a glazed canopy that shows the cabin
# through it, bright steel, composite blades, cloth seats, and glazed
# dials; the lamps let light through.
FINISH = {
    "paint": dict(roughness=0.32, coat=0.66),
    "navy": dict(roughness=0.37, metallic=0.27, coat=0.56),
    "charcoal": dict(roughness=0.48, metallic=0.35),
    "alloy": dict(roughness=0.25, metallic=0.82),
    "brass": dict(roughness=0.35, metallic=0.66),
    "hot": dict(roughness=0.51, metallic=0.87),
    "fabric": dict(roughness=0.81, sheen=0.5),
    "fluor": dict(roughness=0.31, coat=0.5),
    "paint_dark": dict(roughness=0.4, coat=0.4),
    "white": dict(roughness=0.36, coat=0.45),
    "glass": dict(roughness=0.02, transmission=1.0, ior=1.5,
                  tint=(0.80, 0.90, 0.92)),
    "steel": dict(metallic=0.85, roughness=0.3),
    "black": dict(roughness=0.6),
    "rotor": dict(roughness=0.45, coat=0.3),
    "tip": dict(roughness=0.35, coat=0.6),
    "seat": dict(roughness=0.9, sheen=0.4),
    "panel": dict(roughness=0.6),
    "dial": dict(roughness=0.22, coat=0.5),
    "pointer": dict(roughness=0.42),
    "sky": dict(roughness=0.52),
    "earth": dict(roughness=0.52),
    "green": dict(roughness=0.24),
    "lens": dict(roughness=0.05, transmission=0.6, emission=0.6),
    "port": dict(roughness=0.1, transmission=0.5, emission=0.6),
    "starboard": dict(roughness=0.1, transmission=0.5, emission=0.6),
    "beacon": dict(roughness=0.1, transmission=0.5, emission=0.6),
}


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    coll = bpy.data.collections.new("helicopter")
    scene.collection.children.link(coll)
    m = {name: material(name, c,
                        emit=name in ("lens", "port", "starboard", "beacon",
                                      "dial", "sky", "earth", "pointer",
                                      "green"),
                        **FINISH[name])
         for name, c in PALETTE.items()}

    M.update(m)
    m["paint"]["moppe_repaint"] = "body"
    m["paint_dark"]["moppe_repaint"] = "body"
    body(coll, m)
    main_rotor(coll, m)
    tail_rotor(coll, m)

    assembly("seat_pilot", coll, PILOT, point="seat_pilot")
    assembly("seat_passenger", coll, PASSENGER, point="seat_passenger")
    assembly("beacon", coll, BEACON, point="beacon")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


# The pod from nose to tail. Each section gives z, half width, keel,
# window sill and crown. The wingtips of the fairing blend into the last
# four sections. The two open spans either side of the door are its posts.
POD = [
    (2.103, 0.118, 0.899, 0.995, 1.087),
    (2.088, 0.256, 0.840, 1.012, 1.146),
    (2.035, 0.412, 0.777, 1.035, 1.254),
    (1.932, 0.534, 0.695, 1.054, 1.395),
    (1.740, 0.673, 0.601, 1.068, 1.602),
    (1.461, 0.782, 0.537, 1.084, 1.872),
    (1.17, 0.833, 0.493, 1.104, 2.043),
    (0.828, 0.859, 0.473, 1.128, 2.151),
    (0.755, 0.862, 0.469, 1.133, 2.165),
    (0.38, 0.875, 0.466, 1.157, 2.214),
    (0.025, 0.877, 0.467, 1.177, 2.222),
    (-0.307, 0.864, 0.487, 1.201, 2.206),
    (-0.469, 0.848, 0.513, 1.217, 2.187),
    (-0.735, 0.803, 0.575, 1.261, 2.157),
    (-0.972, 0.736, 0.662, 1.318, 2.109),
    (-1.145, 0.678, 0.767, 1.377, 2.071),
    (-1.416, 0.556, 0.975, 1.473, 2.038),
    (-1.660, 0.418, 1.169, 1.573, 2.002),
    (-1.942, 0.234, 1.425, 1.703, 1.905),
]


def cabin_section(z, w, low, sill, high):
    # The cream stripe, its piped lower seam and the belly are rails
    # of this same surface. It stays smooth across paint changes.
    lower = [(0, 0), (0.5, 0.019), (0.712, 0.102), (0.842, 0.251),
             (0.902, 0.375), (0.920, 0.425), (0.975, 0.68),
             (0.985, 0.766), (0.994, 0.89)]
    upper = [(1, 0), (0.999, 0.245), (0.964, 0.527), (0.875, 0.735),
             (0.722, 0.877), (0.595, 0.931), (0.431, 0.972),
             (0.218, 0.995), (0, 1)]
    half = [(w * x, low + (sill - low) * h) for x, h in lower]
    half += [(w * x, sill + (high - sill) * h) for x, h in upper]
    return [V((x, h, z)) for x, h in half] + [
        V((-x, h, z)) for x, h in reversed(half[1:-1])]


def cabin_skin(b):
    def paint(i, j):
        # Both halves count from the keel. Three separated bays: the
        # wraparound windscreen, the two doors and the rear quarter lights.
        k = min(j, 33 - j)
        z = (POD[i][0] + POD[i + 1][0]) / 2
        if k >= 9:
            if 0.828 < z < 2.035:
                return "glass"
            if -0.307 < z < 0.755 and (k < 13 or 14 <= k < 16):
                return "glass"
            if -0.972 < z < -0.469 and 9 <= k < 13:
                return "glass"
        if k < 4:
            return "navy"
        if k == 4:
            return "tip"
        if k == 5:
            return "white"
        return "paint"

    shell = Shell()
    rows = [cabin_section(*station) for station in POD]
    shell.grid(rows, paint, wrap=True)
    shell.polygon(list(reversed(rows[0])), "paint")
    shell.polygon(rows[-1], "paint")
    shell.orient_closed(0)
    pod = shell.build(b, "cabin", extra=("black",))
    mesh = pod.data
    bm = bmesh.new()
    bm.from_mesh(mesh)
    glass = mesh.materials.find("glass")
    rubber = mesh.materials.find("black")
    panes = [face for face in bm.faces if face.material_index == glass]
    # The same control net extends from the aircraft skin over the lip and
    # inside the step to the glass. Round over both with Catmull-Clark.
    for width, depth, slot in ((0.027, 0.0, rubber), (0.025, -0.012, rubber),
                               (0.018, 0, glass)):
        lip = bmesh.ops.inset_region(bm, faces=panes, thickness=width,
                                      depth=depth, use_even_offset=True)
        for f in lip["faces"]:
            f.material_index = slot
    bm.to_mesh(mesh)
    bm.free()
    mesh.update()
    subd = pod.modifiers.new("Flush glazing", "SUBSURF")
    # Make the inward-facing lining from the finished skin. Omit the
    # panes so the cabin does not tint the view through both sides.
    subd.levels = subd.render_levels = 1
    graph = bpy.context.evaluated_depsgraph_get()
    inner = pod.evaluated_get(graph).data
    verts = [v.co - v.normal * 0.013 for v in inner.vertices]
    lining = Shell()
    lining.mesh([V((p.x, p.z, -p.y)) for p in verts],
                [list(reversed(f.vertices)) for f in inner.polygons
                 if f.material_index != glass], "charcoal", smooth=True)
    lining.build(b, "liner")
    # Fit the seams and stencils to the subdivided body, not the cage.
    graph = bpy.context.evaluated_depsgraph_get()
    return BVHTree.FromObject(pod, graph)


def project(surface, origin, ray, lift=0.005):
    p, n, _, _ = surface.ray_cast(blender(origin), blender(ray))
    if p is None:
        raise ValueError(f"Missed airframe from {origin} along {ray}")
    q = p + n * lift
    return V((q.x, q.z, -q.y))


def body(coll, m):
    b = assembly("body", coll, V((0, 0, 0)), mesh="body")
    skin = cabin_skin(b)

    # Narrow central rail between the windscreen wipers.
    centre = [project(skin, V((0, 1.036 + 0.041 * i, 3)), -FORWARD, 0.004)
              for i in range(28)]
    centre += [V((0, 2.163, 0.726))]
    part(b, "screen_bar", tube(centre, 0.015, ref=RIGHT, sides=8),
         m["navy"], levels=0)

    doors(b, m, skin)
    engine(b, m)
    tail(b, m)
    undercarriage(b, m)
    cockpit(b, m)


def doors(b, m, skin):
    shell = Shell()
    for s in (-1, 1):
        def at(z, y, d=0.005, s=s):
            return project(skin, V((1.7 * s, y, z)), -s * RIGHT, d)

        # Door shuts follow the shoulder of the pod down and around the
        # footwell. Sample straight spans too; the door curves in both axes.
        path = rounded_rect(-0.385, 0.79, 0.805, 2.013, 0.132, 4)
        line = []
        for (z0, y0), (z1, y1) in zip(path, path[1:] + path[:1]):
            count = math.ceil(math.hypot(y1 - y0, z1 - z0) / 0.068)
            for i in range(count):
                t = i / count
                z = z0 + t * (z1 - z0)
                y = y0 + t * (y1 - y0)
                line.append(at(z, y - 0.051 * z, 0.003))
        part(b, f"door_seam{s}", bodywork.loop_tube(line, 0.006, sides=5),
             m["charcoal"], levels=0)
        # Recessed latch, lock button, two hinges and the cabin step.
        plate = at(-0.214, 1.114, 0.004)
        bodywork.bezel(shell, plate, -FORWARD * s, UP, 0.18, 0.066, 0.03,
                       [(0.007, 0.008, "paint_dark"),
                        (0.014, 0.006, "charcoal")], "black")
        part(b, f"handle{s}", tube([at(z, 1.113, d) for z, d in
                                    [(-0.165, 0.011), (-0.194, 0.027),
                                     (-0.282, 0.024)]], 0.013, sides=8),
             m["alloy"], levels=0)
        for i, y in enumerate((0.978, 1.696)):
            part(b, f"hinge{s}_{i}", tube([at(0.79, y + a, 0.01)
                                            for a in (-0.066, 0, 0.066)],
                                           0.015, sides=8),
                 m["steel"], levels=0)
        # Rescue-yellow handrail, bolted aft of the crew door.
        grab = [at(z, y, d) for z, y, d in
                ((-0.423, 1.16, 0.002), (-0.425, 1.19, 0.067),
                 (-0.427, 1.24, 0.075), (-0.427, 1.46, 0.075),
                 (-0.427, 1.50, 0.06), (-0.427, 1.518, -0.003))]
        part(b, f"grab{s}", tube(grab, 0.014, ref=FORWARD, sides=8),
             m["tip"], levels=0)
        for p in (grab[0], grab[-1]):
            part(b, f"grab_foot{s}",
                 tube([p - s * RIGHT * 0.012, p + s * RIGHT * 0.021],
                      0.029, ref=UP, sides=10), m["charcoal"], levels=0)
        # Service access and cooling slots, conforming to the afterbody.
        for i in range(6):
            z = -1.104 - 0.048 * i
            points = [at(z - y * 0.25, 1.766 + y, 0.005) for y in
                      (0, 0.07, 0.118)]
            part(b, f"louvre{s}_{i}",
                 loft([(p, 0.013, 0.009) for p in points],
                      FORWARD, sides=6), m["charcoal"], levels=0)
        # Stencilled fleet number under the quarter light. Break up long
        # strokes to keep the figures on the skin at glancing angles.
        verts, faces = bodywork.text("07", 0.290, 0, resolution=3)
        for indices in faces:
            pts = [(-0.794 - s * verts[i].x, 1.141 + verts[i].y)
                   for i in indices]
            bodywork.decal(shell, pts, lambda u, v: at(u, v, 0.008), "white",
                           steps=2, outward=lambda c, s=s: s * RIGHT)
        # The wiper blade tracks the screen, with a slim arm from the cowl.

        def screen(x, y, d=0.018, s=s):
            return project(skin, V((s * x, y, 3)), -FORWARD, d)

        part(b, f"wiper{s}", tube([screen(x, 1.172 + x * 0.042)
                                    for x in (0.077, 0.19, 0.30, 0.41, 0.51)],
                                   0.011), m["black"], levels=0)
        part(b, f"arm{s}", tube([screen(0.13, 1.009, 0.004),
                                 screen(0.13, 1.04, 0.048),
                                 screen(0.302, 1.19, 0.026)], 0.009),
             m["charcoal"], levels=0)
    shell.build(b, "door_furniture")


def engine(b, m):
    # The transmission cover, lobes either side with screened inlets, and
    # a turbine exhaust with a rolled edge under the tail of the fairing.
    fairing = [(0.586, 2.115, 0.247, 0.109), (0.397, 2.165, 0.414, 0.218),
               (-0.19, 2.188, 0.535, 0.239), (-0.96, 2.13, 0.516, 0.314),
               (-1.354, 2.101, 0.413, 0.264), (-1.628, 2.077, 0.292, 0.178)]
    part(b, "cowling", loft([(V((0, h, z)), w, r) for z, h, w, r in fairing],
                             RIGHT, sides=16), m["paint"], levels=1)
    for s in (-1, 1):
        ducts = [(0.012, 2.245, 0.416, 0.124, 0.111),
                 (-0.078, 2.232, 0.424, 0.163, 0.137),
                 (-0.501, 2.196, 0.422, 0.166, 0.159),
                 (-1.10, 2.08, 0.41, 0.143, 0.143),
                 (-1.4, 2.036, 0.31, 0.09, 0.09)]
        part(b, f"duct{s}",
             loft([(V((s * x, h, z)), a, c) for z, h, x, a, c in ducts],
                  RIGHT, sides=12), m["paint"], levels=1)
        p = V((s * 0.433, 2.242, 0.008))
        part(b, f"inlet{s}", tube([p - FORWARD * 0.067, p], 0.119,
                                   ref=UP, sides=18), m["black"], levels=0)
        part(b, f"intake_lip{s}", torus(p, FORWARD, UP, 0.115,
                                          (0.016, 0.022), 20, 6),
             m["alloy"], levels=0)
        for k in range(-2, 3):
            y = 0.036 * k
            x = math.sqrt(0.104 ** 2 - y ** 2)
            part(b, f"mesh{s}_{k}", tube([p + V((a, y, 0.006))
                                           for a in (-x, x)], 0.005),
                 m["charcoal"], levels=0)
        # Port covers and latches.
        for k in range(4):
            q = V((s * (0.568 - k * 0.009), 2.15 - k * 0.013, -0.59 - k * 0.10))
            part(b, f"cooler{s}_{k}", loft([
                (q + V((0, -0.087, -0.027)), 0.021, 0.014),
                (q, 0.026, 0.026),
                (q + V((0, 0.086, 0.026)), 0.021, 0.014)],
                FORWARD, sides=6), m["charcoal"], levels=0)

    axis = V((0, 0.29, -1)).normalized()
    p = V((0, 2.145, -1.545))
    part(b, "heat_shield", loft([(p + axis * z, r, r) for z, r in
                                  [(-0.13, 0.211), (0.014, 0.198),
                                   (0.058, 0.168)]], RIGHT, sides=20),
         m["steel"], levels=0)
    part(b, "exhaust", loft([(p + axis * z, r, r) for z, r in
                              [(0.04, 0.158), (0.211, 0.162), (0.334, 0.19)]],
                             RIGHT, sides=22, close=(False, False)),
         m["hot"], levels=0)
    part(b, "exhaust_lip", torus(p + axis * 0.333, axis, RIGHT,
                                 0.188, (0.014, 0.018), 24, 5),
         m["steel"], levels=0)
    part(b, "throat", tube([p + axis * 0.16, p + axis * 0.23], 0.164,
                            ref=UP, sides=20), m["black"], levels=0)
    # A short mast and the stationary part of the swashplate.
    for i, (h, r, span, mat) in enumerate((
            (2.37, 0.232, 0.096, "charcoal"), (2.415, 0.198, 0.035, "steel"),
            (2.498, 0.073, 0.202, "alloy"), (2.480, 0.19, 0.039, "black"),
            (2.51, 0.18, 0.019, "steel"))):
        part(b, f"mast{i}", tube([UP * (h + end * span / 2)
                                   for end in (-1, 1)], r, ref=RIGHT, sides=20),
             m[mat], levels=0)
    for i in range(3):
        a = i * math.tau / 3
        d = V((math.cos(a), 0, math.sin(a)))
        part(b, f"servo{i}", tube([UP * 2.301 + d * 0.291,
                                   UP * 2.488 + d * 0.163], 0.018, sides=8),
             m["alloy"], levels=0)
    part(b, "anti_collision", tube([BEACON - UP * 0.122, BEACON],
                                   0.062, sides=12), m["charcoal"], levels=0)
    part(b, "beacon_lamp", blob(BEACON, (0.055, 0.067, 0.055), 10, 5),
         m["beacon"], levels=0)


def tail(b, m):
    # Tapering boom, with the driveshaft fairing and two inspection bands.
    shell = Shell()

    def station(z):
        f = (-z - 1.60) / 4.38
        shoulder = max(0, 1 - 4.0 * f) ** 2
        return (V((0, 1.675 + 0.175 * f, z)), 0.228 - 0.136 * f +
                0.101 * shoulder, 0.262 - 0.161 * f + 0.078 * shoulder)

    def stripe(i, j):
        z = (zs[i] + zs[i + 1]) / 2
        if z < -5.22:
            return "tip" if -5.37 < z < -5.30 else "paint"
        if -4.58 < z < -4.18:
            return "white" if z < -4.405 or z > -4.345 else "paint"
        edge = min(j, 23 - j)
        if edge >= 9:
            return "navy"
        return "white" if edge in (7, 8) else "paint"

    zs = [-1.6, -1.78, -2.01, -2.22, -2.41, -2.66, -3.64, -4.18,
          -4.345, -4.405, -4.58, -4.82, -5.22, -5.30, -5.37, -5.78, -5.98]
    rows = []
    fairing = []
    for z in zs:
        c, w, h = station(z)
        rows.append([c + V((w * math.sin(t), h * math.cos(t), 0)) for t in
                     (math.tau * k / 24 for k in range(24))])
        fairing.append(c + UP * (h - 0.003))
    shell.grid(rows, stripe, wrap=True)
    shell.polygon(list(reversed(rows[0])), "paint")
    shell.polygon(rows[-1], "paint")
    shell.orient_closed(0)
    part(b, "spine", loft([(p, 0.039, 0.032) for p in fairing], RIGHT,
                          sides=8), m["paint_dark"], levels=0)
    for z in (-2.22, -3.875, -5.17):
        c, w, h = station(z)
        part(b, f"band{z}", loft([(c + FORWARD * t, w + dr, h + dr)
                                   for t, dr in ((-0.022, -0.003), (-0.014,
                                  0.005), (0.014, 0.005), (0.022, -0.003))],
                                 RIGHT, sides=24, close=(False, False)),
             m["paint_dark"], levels=0)
    # The registration follows the cone, and reads forward on both sides.
    verts, faces = bodywork.text("SE-MOP", 0.213, 0.0, resolution=3)
    for s in (-1, 1):
        def stamp(u, v, s=s):
            c, w, h = station(-3.033 - s * u)
            y = v + 0.039
            return c + V((s * (w * math.sqrt(1 - (y / h) ** 2) + 0.006),
                          y, 0))

        for face in faces:
            pts = [(verts[j].x, verts[j].y) for j in face]
            bodywork.decal(shell, pts, stamp, "white", steps=2,
                           outward=lambda c, s=s: s * RIGHT)

    # The swept fin, the sacrificial skid under it and the rotor gearbox.
    for name, profile, w, mat in (
            ("fin", [(1.775, -5.425), (2.766, -6.122), (2.751, -6.364),
                     (1.775, -6.123)], 0.05, "paint"),
            ("cap", [(2.597, -5.992), (2.771, -6.11),
                     (2.765, -6.376), (2.585, -6.336)], 0.056, "white"),
            ("flash", [(2.479, -5.91), (2.544, -5.958),
                       (2.535, -6.319), (2.464, -6.301)], 0.054, "tip"),
            ("ventral", [(1.828, -5.542), (1.235, -6.004),
                         (1.301, -6.189), (1.831, -6.104)], 0.038, "navy")):
        part(b, name, prism(profile, -w, w), m[mat], levels=0, bevel=0.009,
             smooth=False)
    part(b, "tail_skid", tube([V((0, 1.342, -6.09)), V((0, 1.179, -6.25)),
                               V((0, 1.137, -6.397)), V((0, 1.152, -6.49))],
                              0.019, sides=7), m["alloy"], levels=0)
    part(b, "tail_drive", loft([(TAIL_HUB - RIGHT * x, r, r) for x, r in
                                [(0.51, 0.04), (0.43, 0.096), (0.31, 0.143),
                                 (0.21, 0.113), (0.134, 0.092), (0, 0.052)]],
                               UP, sides=14), m["steel"], levels=0)
    for s, light in ((1, "port"), (-1, "starboard")):
        # A tapered stabilizer and its turned-up end plate.
        part(b, f"tailplane{s}", loft([
            (V((s * x, y, z)), chord, thick)
            for x, y, z, chord, thick in
            ((0.034, 1.811, -4.832, 0.247, 0.044),
             (0.511, 1.832, -4.89, 0.182, 0.032),
             (0.747, 1.855, -4.941, 0.156, 0.027))],
             FORWARD, sides=10), m["paint"], levels=0)
        part(b, f"fence{s}", prism([(1.792, -4.79), (2.02, -4.994),
                                    (2.02, -5.095), (1.755, -5.087)],
                                   s * 0.719, s * 0.752),
             m["white"], levels=0, bevel=0.008)
        p = V((s * 0.738, 1.876, -4.837))
        part(b, f"nav_base{s}", slab(p, (0.033, 0.034, 0.062)),
             m["navy"], bevel=0.016, levels=0)
        part(b, f"nav_light{s}", blob(p + V((s * 0.021, 0.005, 0.047)),
                                      (0.031, 0.028, 0.043), 8, 5),
             m[light], levels=0)
    shell.build(b, "boom")


def undercarriage(b, m):
    # Leave the runners exactly at the physical contact points. The shoes,
    # cross-tube collars and perforated boarding step sit just above them.
    shell = Shell()
    for s in (-1, 1):
        x = SKID * s
        runner = [V((x, h, z)) for h, z in
                  [(0.05, -1.483), (0.05, 1.265), (0.065, 1.477),
                   (0.098, 1.573), (0.169, 1.692), (0.284, 1.786)]]
        part(b, f"runner{s}", tube(runner, 0.05, ref=RIGHT, sides=12),
             m["navy"], levels=0)
        part(b, f"runner_end{s}", tube(runner[-2:], 0.052, ref=RIGHT,
                                        sides=12), m["tip"], levels=0)
        part(b, f"wear_strip{s}",
             slab(V((x, 0.013, -0.082)), (0.038, 0.013, 1.235)),
             m["steel"], levels=0, bevel=0.009)
        for z in (0.92, -0.687):
            part(b, f"shoe{s}_{z}",
                 tube([V((x, 0.064, z + d)) for d in (-0.139, 0.139)],
                      0.063, ref=RIGHT, sides=12), m["charcoal"], levels=0)
            for end in (-0.092, 0.092):
                part(b, f"collar{s}_{z}_{end}",
                     tube([V((x, 0.066, z + end + d)) for d in (-0.015, 0.015)],
                          0.065, ref=RIGHT, sides=12), m["alloy"], levels=0)
        # A high step below the door, with a bright outer nosing.
        step = V((1.038 * s, 0.303, 0.127))
        part(b, f"step{s}", slab(step, (0.108, 0.017, 0.465)), m["charcoal"],
             levels=0, bevel=0.01)
        part(b, f"step_edge{s}", slab(step + s * RIGHT * 0.107,
                                      (0.005, 0.014, 0.435)),
             m["tip"], levels=0, bevel=0.004)
        for i in range(-9, 10):
            p = step + V((0, 0.015, i * 0.045))
            box(shell, p + V((-0.08, 0, -0.011)), p + V((0.08, 0.007, 0.011)),
                "black")
        for z in (-0.255, 0.51):
            part(b, f"mount{s}_{z}",
                 tube([V((x, 0.068, z - 0.043)), V((x, 0.272, z)),
                       V((s * 0.96, 0.302, z))], 0.022), m["steel"], levels=0)
    for z in (0.92, -0.687):
        arch = [(1.05, 0.082), (0.985, 0.343), (0.933, 0.439),
                (0.838, 0.526), (0.731, 0.557), (0.431, 0.582)]
        path = [V((x, y, z)) for x, y in arch]
        path += [V((-x, y, z)) for x, y in reversed(arch)]
        part(b, f"crossbar{z}", tube(path, 0.049, ref=FORWARD, sides=10),
             m["navy"], levels=0)
        for s in (-1, 1):
            part(b, f"brace{z}_{s}",
                 loft([(V((s * x, y, z)), w, h) for x, y, w, h in
                       [(0.798, 0.54, 0.08, 0.063), (0.667, 0.583, 0.117,
                         0.088), (0.468, 0.629, 0.188, 0.111)]], FORWARD,
                      sides=10), m["paint"], levels=0)
    # The cargo hook is under the mast. A guide catches the sling as
    # it comes out from the attachment at (0, .55, .05).
    p = V((0, 0.404, 0.05))
    part(b, "load_cell", slab(p + UP * 0.073, (0.199, 0.081, 0.17)),
         m["charcoal"], levels=0, bevel=0.037)
    part(b, "swivel", torus(p - UP * 0.064, RIGHT, FORWARD, 0.098,
                             (0.024, 0.021), 16, 6), m["fluor"], levels=0)
    # Landing lamps below the nose, under the windshield wipers.
    for s in (-1, 1):
        c = V((s * 0.126, 0.828, 2.046))
        n = V((0, -0.494, 0.869)).normalized()
        part(b, f"light_pod{s}", loft([(c + n * f, r, r) for f, r in
                                        [(-0.175, 0.133), (-0.038, 0.114),
                                         (0, 0.103)]], RIGHT, sides=14),
             m["navy"], levels=0)
        part(b, f"ring{s}", torus(c, n, RIGHT, 0.092, (0.011, 0.012), 20, 6),
             m["alloy"], levels=0)
        bodywork.sealed_beam(shell, c, 0.086, n)
    shell.build(b, "running_gear")


def cockpit(b, m):
    """The deck, two seats, bulkhead, rescue pack and the control runs."""
    part(b, "floor", slab(V((0, 0.673, 0.264)), (0.538, 0.036, 0.929)),
         m["charcoal"], levels=0, bevel=0.024)
    part(b, "bulkhead", slab(V((0, 1.316, -0.812)), (0.604, 0.633, 0.042)),
         m["charcoal"], levels=0, bevel=0.041)
    part(b, "locker", slab(V((0, 0.982, -0.622)), (0.539, 0.264, 0.139)),
         m["navy"], levels=0, bevel=0.022)
    part(b, "rescue_pack", slab(V((0.253, 1.438, -0.613)),
                                (0.228, 0.204, 0.136)),
         m["fluor"], bevel=0.066)
    for x in (0.136, 0.37):
        part(b, f"webbing{x}", slab(V((x, 1.437, -0.613)),
                                     (0.02, 0.208, 0.14)),
             m["black"], levels=0, bevel=0.017)
    heel_to_toe = (FORWARD + UP * 0.40).normalized()
    pedal_normal = heel_to_toe.cross(RIGHT)
    back = (UP - FORWARD * 0.175).normalized()
    out = RIGHT.cross(back)
    for p, s in ((PILOT, -1), (PASSENGER, 1)):
        part(b, f"cushion{s}", slab(p - UP * 0.064, (0.245, 0.067, 0.236)),
             m["seat"], bevel=0.048)
        seat = p + V((0, 0.304, -0.224))
        part(b, f"back{s}", slab(seat, (0.228, 0.353, 0.063),
                                 axes=(RIGHT, back, out)),
             m["seat"], bevel=0.043)
        part(b, f"insert{s}", slab(seat + out * 0.064,
                                   (0.172, 0.282, 0.02),
                                   axes=(RIGHT, back, out)),
             m["fabric"], levels=0, bevel=0.018)
        part(b, f"headrest{s}", slab(seat + back * 0.42, (0.163, 0.119, 0.07),
                                     axes=(RIGHT, back, out)),
             m["seat"], bevel=0.054)
        part(b, f"seat_base{s}", slab(p - UP * 0.19, (0.18, 0.084, 0.192)),
             m["black"], levels=0, bevel=0.022)
        for side in (-1, 1):
            part(b, f"support{s}_{side}", tube([
                seat + RIGHT * side * 0.186 + back * a for a in
                (-0.341, 0.31)], 0.021), m["steel"], levels=0)
            foot = p + V((side * 0.127, -0.159, 0.769))
            name = ("pilot" if s < 0 else "crew") + (
                "_left" if side > 0 else "_right")
            assembly(name, b.users_collection[0], foot, point=name)
            part(b, f"pedal{name}", slab(foot, (0.054, 0.021, 0.107),
                                         axes=(RIGHT, pedal_normal,
                                               heel_to_toe)),
                 m["black"], levels=0, bevel=0.011)
            part(b, f"bar{name}",
                 tube([foot + heel_to_toe * 0.072 + RIGHT * k
                       + pedal_normal * 0.021
                       for k in (-0.054, 0.054)], 0.014), m["alloy"], levels=0)

    # The collective, between the seats, and the cyclic, a separate mesh
    # so the control grip can move with the pilot's hand in a bank.
    collective = V((-0.046, 1.073, 0.357))
    part(b, "collective", tube([V((-0.046, 0.761, 0.018)),
                                V((-0.046, 0.851, 0.08)), collective], 0.021),
         m["steel"], levels=0)
    part(b, "throttle", tube([collective + V((0, 0.036 * i, 0.065 * i))
                              for i in (-1, 1)], 0.026, sides=10),
         m["black"], levels=0)
    part(b, "quadrant", slab(V((0, 0.838, 0.533)), (0.078, 0.132, 0.139)),
         m["navy"], levels=0, bevel=0.022)
    for i in range(-2, 3):
        part(b, f"toggle{i}", tube([V((i * 0.024, h, z)) for h, z in
                                     ((0.963, 0.521), (0.998, 0.513))], 0.007),
             m["port" if i == 2 else "steel"], levels=0)
    origin = V((-0.331, 0.714, 0.585))
    grip = V((-0.36, 1.217, 0.466))
    coll = b.users_collection[0]
    assembly("collective_grip", coll, collective, point="collective_grip")
    assembly("stick_grip", coll, grip, point="stick_grip")
    stick = assembly("cyclic", coll, origin, mesh="cyclic", point="stick_pivot")
    part(stick, "lever", tube([V((0, 0, 0)), V((0, 0.22, -0.008)),
                               V((-0.024, 0.364, -0.103)), grip - origin],
                              0.017, sides=9), m["steel"], levels=0)
    end = grip - origin
    part(stick, "grip", tube([end - UP * 0.085, end + UP * 0.062], 0.027,
                              sides=10), m["black"], levels=0)
    part(stick, "switchbox", slab(end + UP * 0.073,
                                  (0.038, 0.034, 0.032)),
         m["charcoal"], levels=0, bevel=0.015)
    part(stick, "trim_button",
         tube([end + V((0, 0.08, z)) for z in (-0.02, -0.036)],
              0.012, ref=UP, sides=8), m["port"], levels=0)
    instrument_panel(b, m)


def instrument_panel(b, m):
    # The panel inclines towards the crew. The ball behind the centre
    # bezel turns independently in pitch and bank.
    face = (-FORWARD + UP * 0.35).normalized()
    across = -RIGHT
    up = face.cross(across)
    centre = V((0, 1.208, 1.235))
    axes = (across, up, face)
    shell = Shell()
    part(b, "panel", slab(centre, (0.562, 0.181, 0.061), axes), m["panel"],
         levels=0, bevel=0.041)
    part(b, "shade", slab(centre + up * 0.179 + face * 0.024,
                           (0.572, 0.014, 0.119), axes), m["charcoal"],
         levels=0, bevel=0.013)
    part(b, "pedestal", slab(V((0, 0.899, 1.135)), (0.158, 0.245, 0.114)),
         m["panel"], levels=0, bevel=0.035)

    def gauge(c, r, name, needle=None):
        horizon = name == "attitude"
        part(b, "rim_" + name, torus(c, face, up, r, (0.007, 0.009), 24, 6),
             m["steel"], levels=0)
        if not horizon:
            part(b, name, tube([c - face * 0.013, c], r - 0.004,
                              sides=20), m["black"], levels=0)
        for i in range(16 if name == "compass" else 13):
            a = math.radians(-135 + i * 22.5)
            d = math.cos(a) * up + math.sin(a) * across
            edge = d.cross(face) * 0.0017
            outer, inner = (c + face * 0.004 + d * r * k for k in (0.89, 0.709))
            shell.polygon([outer - edge, outer + edge, inner + edge,
                           inner - edge], "dial")
        if needle is not None:
            d = across * math.sin(needle) + up * math.cos(needle)
            edge = d.cross(face) * 0.003
            pivot = c + face * 0.005
            shell.polygon([pivot + edge, pivot + r * d * 0.882, pivot - edge],
                          "pointer")

    # The side closest to the pilot is positive along 'across'.
    dial = centre + 0.071 * face
    c = dial + across * 0.317 + up * 0.051
    gauge(c, 0.084, "attitude")
    origin = c - face * 0.041
    coll = b.users_collection[0]
    orb = assembly("horizon", coll, origin, mesh="horizon", point="gyro")
    assembly("panel_up", coll, origin + up, point="panel_up")
    sphere = Shell()
    latitudes = [-89, -77, -63, -49, -32, -21, -10, -1, 1, 10, 21, 32, 49,
                 63, 77, 89]
    rows = []
    for deg in latitudes:
        a = math.radians(deg)
        rows.append([V((math.sin(t) * math.cos(a), math.sin(a),
                        math.cos(t) * math.cos(a))) * 0.080
                     for t in (math.tau * i / 32 for i in range(32))])
    sphere.grid(rows, lambda i, j: "sky" if i > 7 else (
        "earth" if i < 7 else "dial"), wrap=True)
    sphere.polygon(rows[0], "earth")
    sphere.polygon(rows[-1], "sky")
    sphere.orient(0, lambda c: c)
    sphere.build(orb, "attitude_globe")
    for s in (-1, 1):
        p = c + face * 0.043
        part(b, f"wing{s}", tube([p + across * s * 0.009 - up * 0.007,
                                  p + across * s * 0.018,
                                  p + across * s * 0.06], 0.003),
             m["pointer"], levels=0)
    for i, (x, needle, label) in enumerate((
            (-0.461, 1.31, "F"), (-0.309, -0.62, "T"),
            (-0.158, 0.32, "P"), (0.47, 0.94, "V"))):
        c = dial + across * x + up * 0.054
        gauge(c, 0.056, f"dial{i}", needle)
        bodywork.lettering(shell, label, 0.019, 0.001,
                           c + face * 0.003 - up * 0.022, across, up, "dial")
        part(b, f"boss{i}", tube([c, c + 0.008 * face], 0.006,
                                 sides=8), m["steel"], levels=0)

    c = dial + across * 0.157 + up * 0.054
    gauge(c, 0.056, "compass")
    rose = assembly("compass", coll, c + face * 0.008,
                    mesh="compass", point="compass_pin")
    card = Shell()
    for s, mat in ((1, "port"), (-1, "dial")):
        card.polygon([across * s * 0.009, up * s * 0.032,
                      -across * s * 0.009], mat)
    bodywork.lettering(card, "N", 0.016, 0.001, up * 0.038, across, up,
                       "port")
    card.build(rose, "needle")
    part(rose, "pin", tube([-face * 0.005, face * 0.004], 0.004,
                           sides=8), m["steel"], levels=0)

    # Battery of rocker switches, central radios and two rotary tuners.
    for s in (-1, 1):
        p = dial + across * (0.316 * s) - up * 0.091
        bodywork.bezel(shell, p, across, up, 0.381, 0.083, 0.012,
                       [(0.007, 0.003, "steel")], "black")
        for i in range(-4, 5):
            part(b, f"rocker{s}_{i}",
                 slab(p + across * 0.037 * i + face * 0.007,
                      (0.013, 0.022, 0.009), axes),
                 m[("fluor", "charcoal", "steel", "charcoal")[i % 4]],
                 levels=0, bevel=0.004)
        part(b, f"radio_knob{s}", tube([dial + across * 0.061 * s +
                                         face * d - up * 0.076
                                         for d in (0.002, 0.035)],
                                        0.018, sides=10), m["steel"], levels=0)
    bodywork.bezel(shell, dial, across, up, 0.184, 0.271, 0.016,
                   [(0.006, 0.005, "steel")], "black")
    for i in range(5):
        bodywork.bezel(shell, dial + face * 0.006 + up * (0.096 - i * 0.026),
                       across, up, 0.156, 0.021, 0.005,
                       [(0.002, 0.002, "charcoal")], "green" if i == 1
                       else "panel")
    shell.orient(0, lambda c: face)
    shell.build(b, "instruments")


def aerofoil(shell, span, up, profile, colours):
    """Sweep a rounded leading edge and fine trailing edge through the
    blade stations. The thin erosion shield follows the leading edge."""
    start = shell.mark()
    fore = span.cross(up)
    section = [(0.512, 0), (0.484, 0.51), (0.365, 0.880), (0.156, 1),
               (-0.219, 0.48), (-0.5, 0.021), (-0.5, -0.162),
               (-0.098, -0.54), (0.325, -0.626), (0.478, -0.433)]
    rows = []
    for r, chord, height, sweep in profile:
        centre = span * r + up * height - fore * sweep
        rows.append([centre + chord * (fore * x + up * (0.075 * h + 0.046 * x))
                     for x, h in section])

    def material_at(i, j):
        if j in (0, 9) and i < len(colours) - 2:
            return "steel"
        return colours[i]

    shell.grid(rows, material_at, wrap=True)
    shell.polygon(list(reversed(rows[0])), colours[0])
    shell.polygon(rows[-1], colours[-1])
    shell.orient_closed(start)


def main_rotor(coll, m):
    """Three blades. The pitch links and upper swashplate turn with them."""
    r = assembly("main_rotor", coll, ROTOR_HUB, mesh="main_rotor",
                 point="rotor_hub")
    shell = Shell()
    for i, (h, radius, length, mat) in enumerate((
            (-0.137, 0.154, 0.033, "steel"), (-0.064, 0.092, 0.146, "navy"),
            (0, 0.169, 0.078, "steel"), (0.044, 0.127, 0.039, "charcoal"),
            (0.086, 0.074, 0.055, "alloy"))):
        part(r, f"boss{i}", tube([UP * (h + t * length)
                                   for t in (-0.5, 0.5)], radius,
                                  ref=RIGHT, sides=18), m[mat], levels=0)
    part(r, "hub_cap", blob(UP * 0.125, (0.164, 0.043, 0.164), 16, 5),
         m["paint"], levels=0)
    for k in range(3):
        angle = k * math.tau / 3 + 1.14
        span = V((math.cos(angle), 0, math.sin(angle)))
        chord = span.cross(UP)
        axes = (span, UP, chord)
        part(r, f"grip{k}", loft([(span * t, a, b) for t, a, b in
                                    ((0.11, 0.086, 0.062), (0.211, 0.069, 0.05),
                                     (0.315, 0.058, 0.048), (0.386, 0.107,
                                      0.043))], chord, sides=10),
             m["charcoal"], levels=0)
        for t in (0.22, 0.292):
            part(r, f"bearing{k}_{t}",
                 tube([span * (t + d) for d in (-0.013, 0.013)], 0.071,
                      sides=12), m["steel"], levels=0)
        for s in (-1, 1):
            p = span * 0.418 + UP * 0.036 * s
            part(r, f"fork{k}_{s}", slab(p, (0.102, 0.015, 0.096), axes),
                 m["steel"], levels=0, bevel=0.012, smooth=False)
        arm = span * 0.306 + chord * 0.152
        part(r, f"pitch_horn{k}", tube([span * 0.34, arm], 0.019),
             m["steel"], levels=0)
        part(r, f"pitch_link{k}", tube([arm, span * 0.067 + chord * 0.101 -
                                        UP * 0.137], 0.013),
             m["alloy"], levels=0)
        for i, offset in enumerate((-0.052, 0.052)):
            p = span * 0.434 + chord * offset
            part(r, f"hinge_pin{k}_{i}",
                 tube([p + UP * h for h in (-0.061, 0.061)], 0.021, sides=6),
                 m["brass"], levels=0)
        aerofoil(shell, span, UP,
                 [(0.397, 0.159, 0, 0), (0.56, 0.178, 0.007, 0),
                  (0.826, 0.287, 0.019, 0), (2.1, 0.295, 0.043, 0),
                  (3.77, 0.262, 0.081, 0.012), (4.11, 0.252, 0.091, 0.022),
                  (4.232, 0.246, 0.093, 0.025), (4.39, 0.233, 0.097, 0.03),
                  (4.64, 0.221, 0.101, 0.068),
                  (ROTOR_RADIUS, 0.142, 0.087, 0.153)],
                 ["rotor", "navy", "rotor", "rotor", "rotor", "white",
                  "rotor", "tip", "tip"])
    shell.build(r, "rotor_blades")


def tail_rotor(coll, m):
    """Two high-visibility blades and the pitch spider at the tail."""
    t = assembly("tail_rotor", coll, TAIL_HUB, mesh="tail_rotor",
                 point="tail_hub")
    shell = Shell()
    part(t, "hub", tube([-RIGHT * 0.035, RIGHT * 0.09], 0.061, ref=UP,
                         sides=12), m["charcoal"], levels=0)
    part(t, "spider", tube([RIGHT * 0.069, RIGHT * 0.093], 0.094,
                            ref=UP, sides=10), m["steel"], levels=0)
    for s in (-1, 1):
        p = UP * s
        part(t, f"grip{s}", slab(p * 0.093, (0.031, 0.097, 0.045)),
             m["steel"], levels=0, bevel=0.014)
        part(t, f"tail_link{s}",
             tube([p * 0.061 + RIGHT * 0.082, p * 0.178 + RIGHT * 0.016],
                  0.012), m["brass"], levels=0)
        aerofoil(shell, p, RIGHT,
                 [(0.142, 0.074, 0, 0), (0.273, 0.139, 0.004, 0),
                  (0.47, 0.143, 0.009, 0), (0.546, 0.14, 0.01, 0),
                  (0.604, 0.139, 0.011, 0), (0.700, 0.128, 0.012, 0.009),
                  (TAIL_RADIUS, 0.097, 0.012, 0.024)],
                 ["navy", "white", "paint", "white", "paint", "white"])
    shell.build(t, "tail_blades")


if __name__ == "__main__":
    build()
