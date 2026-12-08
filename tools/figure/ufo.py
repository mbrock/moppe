"""Builds models/ufo.blend: a flying saucer of the fifties, polished and
riveted, with a glass dome over its green pilot and a ring of coloured
lamps that turns round its rim.

    Blender -b --factory-startup --python tools/figure/ufo.py

The saucer is turned from one profile (tools/figure/bodywork.py's Shell):
a run of the profile is a band of its own, so the rolled lip of the rim,
the recessed belt the lamps run in, and the collar under the dome stay
crisp while the plating between them shades smoothly. Seams between the
plates -- rings and radial lines -- are laid in the skin no narrower than
the chase camera, 12 m off, holds. Three legs on round pads stand it on
the ground; the tractor beam's emitter glows in a ring under the belly.

The frame is the game's -- x to the pilot's left, y up, z forward -- with
the origin on the axis, on the ground. Assemblies: `body`, and `rim`, the
twelve lamps, which turns about y. Points: lamp 0 of the rim (the others
follow at twelfths of a turn about y), the dome's centre, and the
pilot's seat.

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, assembly, blob,  # noqa: E402
                    finest, part, tube)
from bodywork import M, Shell, make_material  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "ufo.blend")
FINE = finest(12.0)

R_RIM = 3.34
Y_BELT = (1.02, 1.15)
LAMP = V((3.30, 1.085, 0.0))
LAMPS = 12
DOME = V((0, 1.74, 0))
DOME_R = 1.30
PILOT = V((0, 1.74, 0.10))
SEGMENTS = 96

MATERIALS = {
    "silver": dict(colour=(0.80, 0.83, 0.88), metallic=0.65,
                   roughness=0.22, coat=0.5),
    "silver_dark": dict(colour=(0.55, 0.58, 0.65), metallic=0.65,
                        roughness=0.30, coat=0.3),
    "seam": dict(colour=(0.28, 0.30, 0.34), metallic=0.4, roughness=0.6),
    "belt": dict(colour=(0.16, 0.18, 0.23), metallic=0.5, roughness=0.4),
    "chrome": dict(colour=(0.88, 0.89, 0.91), metallic=1.0,
                   roughness=0.1),
    "glass": dict(colour=(0.14, 0.46, 0.44), roughness=0.02,
                  transmission=1.0, ior=1.5, tint=(0.78, 0.95, 0.90)),
    "green": dict(colour=(0.30, 0.86, 0.24), roughness=0.45, sheen=0.3),
    "eye": dict(colour=(0.03, 0.03, 0.04), roughness=0.05, coat=1.0),
    "seat": dict(colour=(0.40, 0.12, 0.45), roughness=0.8, sheen=0.4),
    "emitter": dict(colour=(0.20, 0.96, 0.82), roughness=0.08,
                    transmission=0.5, emission=0.8, unlit=True),
    "cyan": dict(colour=(0.12, 0.94, 0.98), roughness=0.08,
                 transmission=0.5, emission=0.8, unlit=True),
    "magenta": dict(colour=(0.96, 0.20, 0.88), roughness=0.08,
                    transmission=0.5, emission=0.8, unlit=True),
    "lime": dict(colour=(0.48, 0.98, 0.16), roughness=0.08,
                 transmission=0.5, emission=0.8, unlit=True),
    "pad": dict(colour=(0.20, 0.21, 0.24), roughness=0.7),
}
NEON = ("cyan", "magenta", "lime")


def angles(seams=()):
    """The turn sampled every SEGMENTS-th, and either side of each radial
    seam (centred on an angle, `FINE` wide at radius 2.6)."""
    out = [2 * math.pi * i / SEGMENTS for i in range(SEGMENTS)]
    half = FINE / 2 / 2.6
    for a in seams:
        out += [a - half, a + half]
    return sorted(set(round(a % (2 * math.pi), 7) for a in out))


# Twelve plates round each face, their seams midway between the lamps.
SEAM_ANGLES = [2 * math.pi * (i + 0.5) / LAMPS for i in range(LAMPS)]
TURN = angles(SEAM_ANGLES)


def radial_seam(t0, t1):
    mid = (t0 + t1) / 2
    half = FINE / 2 / 2.6
    return any(abs(mid - a) < half for a in SEAM_ANGLES)


def at(r, y, t):
    """The point at radius r, height y, angle t (turning from x toward
    -z, as the game's rotation about y does)."""
    return V((r * math.cos(t), y, -r * math.sin(t)))


def revolve(shell, runs):
    """Turns `runs` about y: each a list of (r, y, material) points, the
    material naming the band from that point to the next; a material
    ending in "/" carries the radial seams. Runs meet at shared positions
    but not shared vertices, so the edges between them stay crisp."""
    start = shell.mark()
    for run in runs:
        rows = [[at(r, y, t) for t in TURN] for r, y, _ in run]
        n = len(TURN)

        def mat(i, j, run=run):
            name = run[i][2]
            if name.endswith("/"):
                t1 = TURN[(j + 1) % n] if j + 1 < n else TURN[0] + 2 * math.pi
                return "seam" if radial_seam(TURN[j], t1) else name[:-1]
            return name
        shell.grid(rows, mat, wrap=True)
    shell.orient_closed(start)


def ring_seam(points, k, mat):
    """Splits the profile segment after point k with a seam FINE wide
    across its middle."""
    (r0, y0, m0), (r1, y1, _) = points[k], points[k + 1]
    length = math.hypot(r1 - r0, y1 - y0)
    a = 0.5 - FINE / 2 / length
    b = 0.5 + FINE / 2 / length
    pa = (r0 + (r1 - r0) * a, y0 + (y1 - y0) * a, "seam")
    pb = (r0 + (r1 - r0) * b, y0 + (y1 - y0) * b, mat)
    points[k + 1:k + 1] = [pa, pb]


def hull(shell):
    under = [(0.0, 0.50, "emitter"), (0.78, 0.50, "emitter"),
             (0.84, 0.50, "chrome"), (0.98, 0.52, "chrome"),
             (1.04, 0.56, "silver_dark/"), (1.70, 0.64, "silver_dark/"),
             (2.40, 0.75, "silver_dark/"), (2.95, 0.87, "silver_dark/"),
             (3.22, 0.95, "silver/")]
    ring_seam(under, 5, "silver_dark/")
    lip = [(3.22, 0.95, "silver"), (3.31, 0.98, "silver"),
           (R_RIM, Y_BELT[0] - 0.005, "silver"), (3.30, Y_BELT[0], None)]
    belt = [(3.30, Y_BELT[0], "belt"), (3.24, Y_BELT[0] + 0.01, "belt"),
            (3.24, Y_BELT[1] - 0.01, "belt"), (3.30, Y_BELT[1], None)]
    upper = [(3.30, Y_BELT[1], "silver"), (R_RIM, Y_BELT[1] + 0.005,
                                           "silver"),
             (3.34, 1.19, "silver"), (3.27, 1.23, "silver/"),
             (2.95, 1.32, "silver/"), (2.55, 1.43, "silver/"),
             (2.05, 1.55, "silver/"), (1.62, 1.63, "chrome"),
             (1.50, 1.66, "chrome"), (1.44, 1.72, "belt"),
             (1.36, DOME.y, "belt"), (0.0, DOME.y, None)]
    ring_seam(upper, 4, "silver/")
    revolve(shell, [under, lip, belt, upper])


def dome(shell):
    pts = [(DOME_R, DOME.y, "glass")]
    for i in range(1, 13):
        a = math.pi / 2 * i / 12
        pts.append((DOME_R * math.cos(a), DOME.y + 1.05 * math.sin(a),
                    "glass"))
    pts[-1] = (0.0, pts[-1][1], None)
    floor = [(0.0, DOME.y + 0.002, "belt"), (DOME_R, DOME.y + 0.002, None)]
    revolve(shell, [pts, floor])


def legs(b):
    for k in range(3):
        t = 2 * math.pi * (k + 0.25) / 3
        top = at(1.55, 0.60, t)
        foot = at(1.85, 0.14, t)
        part(b, f"leg{k}", tube([top, foot], 0.08, sides=12), M["chrome"],
             levels=0)
        part(b, f"knee{k}", blob(top, (0.14, 0.06, 0.14), 12, 5),
             M["silver_dark"], levels=0)
        pad = Shell()
        rows = [[foot + V((r * math.cos(s), y - foot.y, r * math.sin(s)))
                 for s in (2 * math.pi * i / 24 for i in range(24))]
                for r, y in ((0.0, 0.0), (0.30, 0.0), (0.32, 0.05),
                             (0.26, 0.14), (0.0, 0.14))]
        pad.grid(rows, "pad", wrap=True)
        pad.orient_closed(0)
        pad.build(b, f"pad{k}")


def alien(b):
    p = PILOT
    part(b, "seat", blob(p + V((0, 0.02, -0.18)), (0.40, 0.24, 0.20), 14, 6),
         M["seat"], levels=1)
    part(b, "alien_body", blob(p + V((0, 0.18, 0)), (0.22, 0.26, 0.18), 14,
                               7), M["green"], levels=1)
    head = p + V((0, 0.55, 0.04))
    part(b, "alien_head", blob(head, (0.30, 0.27, 0.27), 16, 8,
                               shape=lambda u, q: V((q.x, q.y * (1.0 if u.y
                                                                 > 0 else
                                                                 0.8),
                                                     q.z))),
         M["green"], levels=1)
    for s in (-1, 1):
        eye = head + V((s * 0.13, 0.0, 0.22))
        part(b, f"eye{s}", blob(eye, (0.10, 0.065, 0.06), 12, 6),
             M["eye"], levels=1)
        stalk = [head + V((s * 0.08, 0.22, 0)),
                 head + V((s * 0.15, 0.34, -0.02))]
        part(b, f"antenna{s}", tube(stalk, 0.02, sides=8), M["green"],
             levels=0)
        part(b, f"antenna_tip{s}", blob(stalk[-1], (0.05, 0.05, 0.05), 10,
                                        5), M["lime"], levels=0)


def rim(coll):
    """The twelve lamps, each a domed lens in a chrome bezel, standing
    out of the belt; the whole turns about y."""
    a = assembly("rim", coll, V((0, 0, 0)), mesh="rim")
    shell = Shell()
    for i in range(LAMPS):
        t = 2 * math.pi * i / LAMPS
        out = at(1, 0, t)
        c = at(LAMP.x, LAMP.y, t)
        side = UP.cross(out)
        start = shell.mark()
        rows = []
        for r, d, mat in ((0.0, -0.05, "chrome"), (0.075, -0.05, "chrome"),
                          (0.075, 0.03, "chrome"), (0.058, 0.035,
                                                    NEON[i % 3]),
                          (0.04, 0.07, NEON[i % 3]),
                          (0.0, 0.085, None)):
            rows.append(([c + out * d + side * (r * math.cos(s)) +
                          UP * (r * math.sin(s))
                          for s in (2 * math.pi * k / 16
                                    for k in range(16))], mat))
        shell.grid([r for r, _ in rows], lambda i, j: rows[i][1], wrap=True)
        shell.orient_closed(start)
    shell.build(a, "lamps")


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    coll = bpy.data.collections.new("ufo")
    scene.collection.children.link(coll)
    for name, spec in MATERIALS.items():
        M[name] = make_material(name, **spec)

    b = assembly("body", coll, V((0, 0, 0)), mesh="body")
    shell = Shell()
    hull(shell)
    shell.build(b, "hull")
    glass = Shell()
    dome(glass)
    glass.build(b, "dome")
    legs(b)
    alien(b)
    rim(coll)

    assembly("rim_lamp", coll, LAMP, point="rim_lamp")
    assembly("dome_centre", coll, DOME + UP * 0.45, point="dome")
    assembly("seat_pilot", coll, PILOT, point="seat_pilot")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


if __name__ == "__main__":
    build()
