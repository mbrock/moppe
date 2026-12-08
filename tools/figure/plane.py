"""Builds models/plane.blend: a four-seat high-wing bush plane, white with
a red cowling, cheat line, rudder, and wingtips, on tundra tyres.

    Blender -b --factory-startup --python tools/figure/plane.py

It is built the way tools/figure/police_car.py builds a car
(tools/figure/bodywork.py): the fuselage lofted from cross sections every
few centimetres, each run of a section -- the belly, the flank under the
cheat line, the line itself, the flank above it, the windows, and the
roof -- a band of its own, so the line, the glazing, and the cowling's
shut line stay crisp while the skin shades smoothly. The wing and the tail
are lofted from airfoil sections across their span, the control surfaces'
hinge lines laid on them as seams; the registration is set in Geomini on
the tail cone. It sits level on tricycle gear, as the game flies it.

The frame is the game's -- x to the pilot's left, y up, z forward -- with
the origin on the centre line on the ground under the wing. Assemblies:
`body`, and `propeller`, which turns about its hub's z. Points: the hub,
the wingtips' navigation lights, the landing lamp in the left wing, the
beacon on the fin, the smoke nozzle under the tail, and the pilot's seat.

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, assembly, blob,  # noqa: E402
                    finest, loft, part, slab, tube)
from bodywork import (M, Shell, body_loft, end_samples,  # noqa: E402
                      lettering, make_material, mirrored, samples)

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "plane.blend")
FONT = os.path.join(ROOT, "fonts", "Geomini-SemiBold.ttf")
# Seams and lines, at the chase camera's 12 m.
FINE = finest(12.0)

HUB = V((0, 1.24, 2.97))
PROP_RADIUS = 1.0
Z_FIRE = 1.50       # the firewall: the cowling's shut line
Z_NOSE = 2.90
SPAN = 5.0          # half the wing's span
Y_WING = 2.0        # the wing's root, on the roof
Z_LEAD = 1.15       # the wing's leading edge
NAV = (SPAN + 0.04, 2.21, 0.92)
LAMP = V((2.0, 2.10, Z_LEAD + 0.01))
BEACON = V((0, 2.76, -4.02))
SMOKE = V((0, 1.12, -4.38))
PILOT = V((0.25, 1.12, 0.45))
REGISTRATION = "SE-KUB"

MATERIALS = {
    "white": dict(colour=(0.93, 0.93, 0.91), roughness=0.32, coat=0.8),
    "red": dict(colour=(0.78, 0.10, 0.08), roughness=0.32, coat=0.8,
                sheen=0.2),
    "seam": dict(colour=(0.30, 0.31, 0.33), roughness=0.9),
    "glass": dict(colour=(0.12, 0.16, 0.20), roughness=0.02,
                  transmission=1.0, ior=1.5, tint=(0.80, 0.88, 0.92)),
    "dark": dict(colour=(0.10, 0.10, 0.11), roughness=0.6),
    "steel": dict(colour=(0.70, 0.72, 0.74), metallic=0.9,
                  roughness=0.3),
    "tyre": dict(colour=(0.07, 0.07, 0.07), roughness=0.92),
    "hub": dict(colour=(0.80, 0.81, 0.83), metallic=0.8, roughness=0.3),
    "prop": dict(colour=(0.09, 0.09, 0.10), roughness=0.45, coat=0.3),
    "tip": dict(colour=(0.96, 0.78, 0.10), roughness=0.35, coat=0.5),
    "seat": dict(colour=(0.30, 0.24, 0.18), roughness=0.9, sheen=0.4),
    "jacket": dict(colour=(0.14, 0.22, 0.38), roughness=0.9, sheen=0.4),
    "skin": dict(colour=(0.86, 0.66, 0.52), roughness=0.6),
    "ink": dict(colour=(0.06, 0.06, 0.07), roughness=0.5),
    "lens": dict(colour=(0.98, 0.96, 0.86), roughness=0.05,
                 transmission=0.6, emission=0.6, unlit=True),
    "port": dict(colour=(1.0, 0.15, 0.10), roughness=0.1,
                 transmission=0.5, emission=0.6, unlit=True),
    "starboard": dict(colour=(0.20, 1.0, 0.35), roughness=0.1,
                      transmission=0.5, emission=0.6, unlit=True),
    "beacon": dict(colour=(1.0, 0.25, 0.10), roughness=0.1,
                   transmission=0.5, emission=0.6, unlit=True),
}


def lerp_table(table, z):
    """Linear between the knots of (z, value...) rows."""
    if z <= table[0][0]:
        return table[0][1:]
    for a, b in zip(table, table[1:]):
        if z <= b[0]:
            t = (z - a[0]) / (b[0] - a[0])
            return tuple(p + (q - p) * t for p, q in zip(a[1:], b[1:]))
    return table[-1][1:]


# The fuselage's half width, keel, and roof along it: a straight tail cone
# (so its flanks are planes the registration lies flat on), the cabin, the
# windscreen falling to the cowling, and the cowling to the spinner.
FUSELAGE = [
    (-4.30, 0.07, 1.12, 1.40),
    (-0.95, 0.50, 0.80, 1.80),
    (-0.35, 0.50, 0.80, 1.98),
    (0.95, 0.50, 0.80, 1.98),
    (Z_FIRE, 0.50, 0.80, 1.64),
    (2.55, 0.38, 0.92, 1.56),
]


def dims(z):
    w, hb, ht = lerp_table(FUSELAGE, z)
    if z > 2.55:
        t = min(1.0, (z - 2.55) / 0.37)
        k = math.sqrt(max(0.0, 1 - t * t))
        w = 0.24 + (w - 0.24) * k
        hb = 1.02 + (hb - 1.02) * k
        ht = 1.46 + (ht - 1.46) * k
    return w, hb, ht


TAGS = ["belly"] * 4 + ["lower", "stripe", "upper", "window"] + ["roof"] * 4


def half_section(z):
    w, hb, ht = dims(z)
    r = min(0.10, 0.28 * (ht - hb), 0.5 * w)
    pts = [(0.0, hb)]
    for deg in (0, 30, 60, 90):
        t = math.radians(deg)
        pts.append((w - r + r * math.sin(t), hb + r - r * math.cos(t)))
    a, b = hb + r, ht - r
    d = b - a
    s0 = a + 0.30 * d
    s1 = s0 + min(0.075, 0.3 * d)
    w0 = s1 + 0.25 * (b - s1)
    pts += [(w, s0), (w, s1), (w, w0), (w, b)]
    for deg in (30, 60, 90):
        t = math.radians(deg)
        pts.append((w - r + r * math.cos(t), ht - r + r * math.sin(t)))
    pts.append((0.0, ht))
    return pts


SIDE_WINDOW = (-0.65, 1.30)
PILLAR = (0.26, 0.31)
DOOR_SEAMS = ((0.26, 0.26 + FINE), (1.30 - FINE, 1.30))
WINDSCREEN = (0.95, Z_FIRE - 0.05)
REAR_WINDOW = (-0.80, -0.42)
COWL_SEAM = (Z_FIRE, Z_FIRE + FINE)


def within(z, span):
    return span[0] < z < span[1]


def paint(tag, z):
    if within(z, COWL_SEAM):
        return "seam"
    if z > COWL_SEAM[1]:
        return "red"
    if tag == "window" and within(z, SIDE_WINDOW) and \
            not within(z, PILLAR):
        return "glass"
    if tag == "roof" and (within(z, WINDSCREEN) or within(z, REAR_WINDOW)):
        return "glass"
    if tag in ("lower", "stripe", "upper") and \
            any(within(z, s) for s in DOOR_SEAMS):
        return "seam"
    if tag == "stripe":
        return "red"
    return "white"


def fuselage(shell):
    edges = [e for span in (SIDE_WINDOW, PILLAR, WINDSCREEN, REAR_WINDOW,
                            COWL_SEAM) + DOOR_SEAMS for e in span]
    zs = samples(-4.30, Z_NOSE, 0.06,
                 extra=edges + [-0.95, -0.35, 0.95, 2.55] +
                 end_samples(Z_NOSE, 0.35, 1, 12))
    ring, tags = mirrored(half_section(0.0), TAGS)
    body_loft(shell, zs, lambda z: mirrored(half_section(z), TAGS)[0], tags,
              paint, ground=0.0, caps=("white", "dark"))
    # The registration on the tail cone's flanks, along their taper.
    slope = (0.50 - 0.07) / (4.30 - 0.95)
    zc, h = -1.95, 1.40
    w = dims(zc)[0]
    for s in (1, -1):
        # Reading from the nose aft on the left, from the tail forward on
        # the right, as seen from beside each.
        along = (V((-slope, 0, -1)) if s > 0 else V((-slope, 0, 1)))
        along.normalize()
        lettering(shell, REGISTRATION, 0.30, 0.003,
                  V((s * (w + 0.0008), h, zc)), along, UP, "ink",
                  font=FONT)


def airfoil(n=16, thickness=0.13, camber=0.03, seam=None):
    """A closed airfoil, (chord fraction, height over the chord line) from
    the trailing edge over the top to the leading edge and back under it,
    with the tags of its segments. `seam` is a span of chord fractions
    laid on the top as a hinge line."""
    xs = [0.5 - 0.5 * math.cos(math.pi * i / n) for i in range(n + 1)]
    if seam:
        xs = sorted(set(xs + list(seam)))

    def surface(x, sign):
        yt = 5 * thickness * (0.2969 * math.sqrt(x) - 0.1260 * x -
                              0.3516 * x * x + 0.2843 * x ** 3 -
                              0.1036 * x ** 4)
        p = 0.4
        yc = (camber / p ** 2 * (2 * p * x - x * x) if x < p else
              camber / (1 - p) ** 2 * ((1 - 2 * p) + 2 * p * x - x * x))
        return yc + sign * yt

    top = [(x, surface(x, 1)) for x in reversed(xs)]
    under = [(x, surface(x, -1)) for x in xs[1:-1]]
    ring = top + under
    tags = []
    for i in range(len(ring)):
        a, b = ring[i], ring[(i + 1) % len(ring)]
        on_top = i < len(top) - 1
        mid = (a[0] + b[0]) / 2
        tags.append("seam" if seam and on_top and seam[0] < mid < seam[1]
                    else "top" if on_top else "under")
    return ring, tags


def surface_loft(shell, stations, ring, tags, paint_at, place):
    """Lofts the airfoil `ring` through `stations` (s, chord, scale),
    placing each (chord fraction, height) by `place(s, cf, h)`; faces
    take `paint_at(s, tag)`."""
    start = shell.mark()
    rows = [[place(s, cf * 1.0, h * c * k) for cf, h in ring]
            for s, c, k in stations]
    shell.grid(rows, lambda i, j: paint_at(
        (stations[i][0] + stations[i + 1][0]) / 2, tags[j]), wrap=True)
    for row in (rows[0], rows[-1]):
        shell.polygon(row, paint_at(stations[0][0] if row is rows[0]
                                    else stations[-1][0], "top"))
    shell.orient_closed(start)


def wing(shell):
    ring, tags = airfoil(seam=(0.74, 0.756))
    tip, band = 4.35, 4.35

    def chord(x):
        a = abs(x)
        return 1.55 if a < 2.5 else 1.55 - 0.40 * (a - 2.5) / 2.35

    def paint_at(x, tag):
        a = abs(x)
        if a > band:
            return "red"
        if tag == "seam" and 0.55 < a < tip - 0.05:
            return "seam"
        return "white"

    xs = samples(-SPAN, SPAN, 0.25, extra=[-band, band, -2.5, 2.5,
                                            -0.55, 0.55,
                                            -(tip - 0.05), tip - 0.05])
    stations = [(x, chord(x), 1.0) for x in xs]
    for s in (-1, 1):
        end = (s * (SPAN + 0.04), chord(SPAN) * 0.94, 0.55)
        if s < 0:
            stations.insert(0, end)
        else:
            stations.append(end)

    def place(x, cf, h):
        a = abs(x)
        y = Y_WING + 0.035 * max(0.0, a - 0.5)
        c = chord(min(a, SPAN))
        lead = Z_LEAD - (0.03 if a > SPAN else 0.0)
        return V((x, y + h, lead - cf * c * (0.94 if a > SPAN else 1.0)))

    surface_loft(shell, stations, ring, tags, paint_at, place)


def tail(shell):
    ring, tags = airfoil(thickness=0.09, camber=0.0, seam=(0.62, 0.66))

    def stab_chord(x):
        return 0.85 - 0.25 * min(1.0, abs(x) / 1.75)

    xs = samples(-1.75, 1.75, 0.25)
    stations = [(x, stab_chord(x), 1.0) for x in xs]
    stations.insert(0, (-1.79, stab_chord(1.75) * 0.94, 0.5))
    stations.append((1.79, stab_chord(1.75) * 0.94, 0.5))

    def stab_place(x, cf, h):
        a = min(abs(x), 1.75)
        lead = -3.45 - 0.12 * a / 1.75
        return V((x, 1.30 + h, lead - cf * stab_chord(a)))

    surface_loft(shell, stations, ring, tags,
                 lambda x, tag: "seam" if tag == "seam" else "white",
                 stab_place)

    # The fin, swept back, its rudder red behind the hinge.
    ring, tags = airfoil(thickness=0.08, camber=0.0)
    tags = ["rudder" if (ring[i][0] + ring[(i + 1) % len(ring)][0]) / 2
            > 0.64 else t for i, t in enumerate(tags)]
    ys = samples(1.25, 2.70, 0.15)

    def fin_chord(y):
        return 1.15 - 0.53 * (y - 1.25) / 1.45

    def fin_lead(y):
        return -3.15 - 0.65 * (y - 1.25) / 1.45

    stations = [(y, fin_chord(y), 1.0) for y in ys]
    stations.append((2.74, fin_chord(2.70) * 0.94, 0.5))

    def fin_place(y, cf, h):
        yy = min(y, 2.70)
        lead = fin_lead(yy) - (0.03 if y > 2.70 else 0.0)
        return V((h, y, lead - cf * fin_chord(yy)))

    def fin_paint(y, tag):
        if tag == "rudder" or y > 2.70:
            return "red"
        return "white"

    surface_loft(shell, stations, ring, tags, fin_paint, fin_place)


def wheel(shell, centre, r, half, segments=24):
    """A tundra tyre on a polished hub, about the x axis."""
    profile = [(0.0, -0.40, "hub"), (0.45, -0.40, "hub"),
               (0.55, -0.55, "tyre"), (0.62, -0.88, "tyre"),
               (0.84, -1.0, "tyre"), (0.97, -0.82, "tyre"),
               (1.0, -0.40, "tyre"), (1.0, 0.40, "tyre"),
               (0.97, 0.82, "tyre"), (0.84, 1.0, "tyre"),
               (0.62, 0.88, "hub"), (0.55, 0.55, "hub"),
               (0.45, 0.40, "hub"), (0.0, 0.40, None)]
    rows = []
    for k, a, _ in profile:
        rows.append([centre + RIGHT * (a * half) +
                     UP * (k * r * math.cos(t)) +
                     FORWARD * (k * r * math.sin(t))
                     for t in (2 * math.pi * i / segments
                               for i in range(segments))])
    start = shell.mark()
    shell.grid(rows, lambda i, j: profile[i][2], wrap=True)
    shell.orient_closed(start)


def gear(b, shell):
    # The mains on spring-steel legs out from the belly.
    for s in (-1, 1):
        axle = V((s * 1.15, 0.34, -0.12))
        part(b, f"leg{s}", loft([(V((s * 0.42, 0.86, -0.06)), 0.07, 0.022),
                                 (axle + V((-s * 0.10, 0.02, 0)), 0.05,
                                  0.018)], FORWARD, sides=8),
             M["white"], levels=0)
        wheel(shell, axle, 0.34, 0.12)
    # The nose wheel under the cowling on its oleo and fork.
    axle = V((0, 0.27, 2.38))
    part(b, "oleo", tube([V((0, 0.96, 2.22)), V((0, 0.52, 2.34))], 0.045,
                         sides=10), M["steel"], levels=0)
    for s in (-1, 1):
        part(b, f"fork{s}", tube([V((s * 0.11, 0.56, 2.34)),
                                  axle + V((s * 0.11, 0, 0))], 0.022,
                                 sides=8), M["steel"], levels=0)
    part(b, "fork_crown", slab(V((0, 0.56, 2.34)), (0.13, 0.03, 0.05)),
         M["steel"], levels=0, bevel=0.012)
    wheel(shell, axle, 0.27, 0.08)


def cabin(b):
    """What shows through the glass: the panel, the seats, and the
    pilot."""
    part(b, "panel", slab(V((0, 1.35, 1.32)), (0.46, 0.13, 0.04)),
         M["dark"], levels=0, bevel=0.015)
    for x in (PILOT.x, -PILOT.x):
        part(b, f"cushion{x}", slab(V((x, 1.04, 0.45)), (0.20, 0.06, 0.22)),
             M["seat"], levels=1, bevel=0.03)
        part(b, f"seat_back{x}", slab(V((x, 1.40, 0.18)), (0.19, 0.32, 0.05)),
             M["seat"], levels=1, bevel=0.03)
    p = PILOT
    part(b, "pilot_torso", blob(p + V((0, 0.30, -0.02)), (0.19, 0.27, 0.14),
                                12, 6), M["jacket"], levels=1)
    part(b, "pilot_head", blob(p + V((0, 0.67, 0.02)), (0.10, 0.12, 0.11),
                               12, 6), M["skin"], levels=1)
    part(b, "headset", tube([p + V((0.11, 0.64, 0.02)),
                             p + V((0.08, 0.79, 0.02)),
                             p + V((-0.08, 0.79, 0.02)),
                             p + V((-0.11, 0.64, 0.02))], 0.025, sides=8),
         M["dark"], levels=0)


def struts(b):
    for s in (-1, 1):
        root = V((s * 0.50, 0.98, 0.40))
        top = V((s * 2.65, Y_WING + 0.035 * 2.15 - 0.01, 0.55))
        part(b, f"strut{s}", loft([(root, 0.060, 0.022),
                                   (top, 0.060, 0.022)], FORWARD, sides=8),
             M["white"], levels=0)


def lights(b):
    for s, mat in ((1, "port"), (-1, "starboard")):
        part(b, f"nav{s}", blob(V((s * NAV[0], NAV[1], NAV[2])),
                                (0.05, 0.035, 0.07), 10, 5), M[mat],
             levels=0)
    part(b, "lamp", blob(LAMP, (0.09, 0.05, 0.02), 12, 5), M["lens"],
         levels=0)
    part(b, "beacon_lamp", blob(BEACON, (0.05, 0.05, 0.06), 10, 5),
         M["beacon"], levels=0)
    part(b, "smoke_pipe", tube([SMOKE + V((0, 0.10, 0.25)), SMOKE],
                               0.035, sides=10), M["steel"], levels=0)
    part(b, "exhaust", tube([V((-0.30, 0.95, 1.80)), V((-0.34, 0.86, 1.72))],
                            0.04, sides=10), M["steel"], levels=0)


def propeller(coll):
    """Two blades on a white spinner, turning about the hub's z."""
    a = assembly("propeller", coll, HUB, mesh="propeller", point="prop_hub")
    shell = Shell()
    # The spinner.
    profile = [(0.0, -0.02), (0.24, -0.02), (0.24, 0.06), (0.22, 0.16),
               (0.17, 0.26), (0.09, 0.34), (0.0, 0.37)]
    rows = [[HUB + FORWARD * zz + RIGHT * (r * math.cos(t)) +
             UP * (r * math.sin(t))
             for t in (2 * math.pi * i / 28 for i in range(28))]
            for r, zz in profile]
    start = shell.mark()
    shell.grid(rows, "white", wrap=True)
    shell.orient_closed(start)
    # The blades: thin sections twisted from a coarse pitch at the root to
    # a fine one at the tip, yellow at their ends.
    foil, _ = airfoil(n=10, thickness=0.10, camber=0.02)
    for s in (-1, 1):
        out = UP * s
        rs = samples(0.14, PROP_RADIUS, 0.06, extra=[0.86])
        rows = []
        for r in rs:
            t = (r - 0.14) / (PROP_RADIUS - 0.14)
            chord = 0.15 + 0.05 * math.sin(math.pi * min(1, t * 1.3)) - \
                0.06 * t * t
            pitch = math.radians(38 - 26 * t)
            across = RIGHT * (-s)
            cdir = across * math.cos(pitch) + FORWARD * math.sin(pitch)
            ndir = across * -math.sin(pitch) + FORWARD * math.cos(pitch)
            c = HUB + FORWARD * 0.05 + out * r
            rows.append([c + cdir * ((cf - 0.35) * chord) +
                         ndir * (h * chord) for cf, h in foil])
        start = shell.mark()
        shell.grid(rows, lambda i, j: "tip" if rs[i] >= 0.86 else "prop",
                   wrap=True)
        shell.polygon(rows[0], "prop")
        shell.polygon(rows[-1], "tip")
        shell.orient_closed(start)
    shell.build(a, "propeller", origin=HUB)


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    coll = bpy.data.collections.new("plane")
    scene.collection.children.link(coll)
    for name, spec in MATERIALS.items():
        M[name] = make_material(name, **spec)

    b = assembly("body", coll, V((0, 0, 0)), mesh="body")
    shell = Shell()
    fuselage(shell)
    wing(shell)
    tail(shell)
    gear(b, shell)
    shell.build(b, "airframe")
    struts(b)
    cabin(b)
    lights(b)
    propeller(coll)

    for s, name in ((1, "nav_left"), (-1, "nav_right")):
        assembly(name, coll, V((s * NAV[0], NAV[1], NAV[2])), point=name)
    assembly("landing_lamp", coll, LAMP, point="landing_lamp")
    assembly("beacon", coll, BEACON, point="beacon")
    assembly("smoke", coll, SMOKE, point="smoke")
    assembly("seat_pilot", coll, PILOT, point="seat_pilot")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


if __name__ == "__main__":
    build()
