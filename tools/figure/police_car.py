"""Builds models/police_car.blend: a Swedish police estate car (polisbil).

    Blender -b --factory-startup --python tools/figure/police_car.py

A modern Scandinavian police estate after the big Volvo wagons: a smooth
lofted white body with arched wheel openings, a long tinted greenhouse
with black B and C pillars and a chrome beltline, a blue LED light bar on
the roof, blue strobes in the grille, T-shaped daytime running lights,
tall rear lamps, and the national livery: two rows of reflective blue and
yellow Battenburg checks along the doors with POLIS above them, on the
bonnet, and on the tailgate.

Model space is the game's frame -- x to the driver's left, y up, z forward
-- with origin midway between the axles at axle height (road at
y = -WHEEL_RADIUS). The livery film has a slight sheen (it is
retroreflective foil), which also keeps the paint customizer from taking
it for the body colour.

Rebuilding discards hand edits to the .blend.
"""

import bisect
import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, Cage, assembly,  # noqa
                    loft, material, merge, part, slab, torus, tube)

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "police_car.blend")

WHEEL_RADIUS = 0.345
TRACK = 0.80
AXLE = 1.45
ARCH_RADIUS = 0.415

Z_NOSE = 2.44
Z_TAIL = -2.50

SEAT_X = 0.38
SEAT_Y = 0.12
SEAT_Z = -0.30
STEERING_HUB = V((SEAT_X, 0.50, 0.26))
COLUMN = V((0.0, -0.14, 0.54)).normalized()
STEERING_RADIUS = 0.18

O = V((0.0, 0.0, 0.0))

# The body's cross sections, nose to tail: z, the underside, the shoulder
# (the beltline along the cabin, the bonnet's edge ahead of it), the top
# (bonnet or the shelf under the glass), and the half widths at the sill
# and at the shoulder.
STATIONS = [
    (2.44, -0.10, 0.300, 0.315, 0.70, 0.760),
    (2.41, -0.14, 0.370, 0.390, 0.80, 0.840),
    (2.34, -0.16, 0.420, 0.445, 0.85, 0.885),
    (2.20, -0.17, 0.455, 0.480, 0.88, 0.915),
    (1.90, -0.17, 0.490, 0.515, 0.895, 0.930),
    (1.45, -0.17, 0.520, 0.545, 0.90, 0.935),
    (1.00, -0.17, 0.545, 0.570, 0.90, 0.935),
    (0.95, -0.17, 0.550, 0.555, 0.90, 0.935),
    (-1.00, -0.17, 0.580, 0.585, 0.90, 0.935),
    (-2.05, -0.17, 0.600, 0.605, 0.895, 0.930),
    (-2.30, -0.16, 0.600, 0.605, 0.88, 0.915),
    (-2.42, -0.13, 0.595, 0.600, 0.85, 0.890),
    (-2.50, -0.08, 0.580, 0.585, 0.79, 0.840),
]

# The greenhouse: windshield foot, roof front, roof rear, and tailgate
# glass foot, as (y, z), with its half widths at the belt and the roof.
GH_BF = (0.53, 0.98)
GH_TF = (1.08, 0.12)
GH_TR = (1.06, -2.00)
GH_BR = (0.58, -2.36)
GH_W_BELT = 0.86
GH_W_ROOF = 0.66
ROOF_Y = 1.11
LIGHTBAR_Z = -0.30

COLOURS = {
    "police_white":  (0.930, 0.935, 0.940),
    "livery_blue":   (0.040, 0.180, 0.600),
    "livery_yellow": (0.980, 0.830, 0.040),
    "trim_black":    (0.045, 0.047, 0.052),
    "chassis":       (0.060, 0.062, 0.068),
    "chrome":        (0.850, 0.870, 0.900),
    "rim_silver":    (0.720, 0.740, 0.770),
    "tire":          (0.050, 0.052, 0.056),
    "lamp_housing":  (0.090, 0.095, 0.110),
    "glass":         (0.200, 0.260, 0.300),
    "headlight":     (1.000, 0.980, 0.920),
    "drl":           (0.920, 0.960, 1.000),
    "tail_light":    (0.900, 0.060, 0.050),
    "amber":         (0.980, 0.560, 0.050),
    "beacon_blue":   (0.100, 0.300, 0.980),
    "strobe_lens":   (0.700, 0.760, 0.880),
    "plate_white":   (0.940, 0.940, 0.920),
    "plate_blue":    (0.050, 0.200, 0.700),
    "seat":          (0.100, 0.102, 0.110),
    "dash":          (0.115, 0.118, 0.125),
    "rubber":        (0.080, 0.082, 0.090),
}

LAMPS = {"headlight", "drl", "tail_light", "amber"}
FILM = {"livery_blue", "livery_yellow"}


def materials():
    out = {}
    for name, col in COLOURS.items():
        if name == "glass":
            out[name] = material(
                name, col, roughness=0.02, transmission=1.0, ior=1.52,
                tint=(0.78, 0.84, 0.88))
        elif name in LAMPS:
            out[name] = material(name, col, roughness=0.12, coat=0.5,
                                 emit=True)
        elif name in FILM:
            out[name] = material(name, col, roughness=0.38, coat=0.35,
                                 sheen=0.22)
        elif name in ("chrome", "rim_silver"):
            out[name] = material(
                name, col, roughness=0.14 if name == "chrome" else 0.28,
                metallic=0.95 if name == "chrome" else 0.82, coat=0.3)
        elif name == "police_white":
            out[name] = material(name, col, roughness=0.20, metallic=0.06,
                                 coat=0.85, coat_roughness=0.05)
        elif name in ("beacon_blue", "strobe_lens", "lamp_housing"):
            out[name] = material(name, col, roughness=0.08, coat=1.0,
                                 coat_roughness=0.02)
        elif name in ("plate_white", "plate_blue"):
            out[name] = material(name, col, roughness=0.45)
        else:
            out[name] = material(
                name, col,
                roughness=0.86 if name in ("tire", "rubber", "seat") else 0.55,
                metallic=0.08 if name in ("trim_black", "chassis") else 0.0)
    return out


def crisp(obj, degrees=30.0):
    """Shades smooth across gentle curves and hard across creases."""
    obj.data.set_sharp_from_angle(angle=math.radians(degrees))
    return obj


def newell(points):
    n = V((0, 0, 0))
    for i, p in enumerate(points):
        n += p.cross(points[(i + 1) % len(points)])
    return n


def lerp(a, b, t):
    return a + (b - a) * t


def station(z):
    """The body's section parameters at z, between the stations."""
    zs = [s[0] for s in reversed(STATIONS)]
    i = max(1, min(len(zs) - 1, bisect.bisect_left(zs, z)))
    lo, hi = STATIONS[len(STATIONS) - i], STATIONS[len(STATIONS) - 1 - i]
    t = (z - lo[0]) / (hi[0] - lo[0])
    return tuple(lerp(a, b, t) for a, b in zip(lo[1:], hi[1:]))


def section_heights(yb, ys):
    """The heights of the sill round, the widest crease, and the top of
    the shoulder, kept in order however shallow the side is."""
    rise = ys - yb
    return (yb + min(0.06, 0.25 * rise), yb + 0.72 * rise,
            ys - min(0.035, 0.2 * rise))


def ring(z, underside=None):
    yb, ys, yt, wb, ws = station(z)
    if underside is not None:
        yb = underside
    y1, y2, y3 = section_heights(yb, ys)
    half = [(wb - 0.07, yb), (wb, y1), (ws, y2), (ws - 0.012, y3),
            (ws - 0.07, ys), (0.5 * ws, yt)]
    pts = [V((0.0, yb, z))]
    pts += [V((x, y, z)) for x, y in half]
    pts.append(V((0.0, yt, z)))
    pts += [V((-x, y, z)) for x, y in reversed(half)]
    return pts


def arch_height(z):
    """The top of the wheel opening over z, or None outside both arches."""
    for centre in (AXLE, -AXLE):
        dz = z - centre
        if abs(dz) < ARCH_RADIUS:
            return math.sqrt(ARCH_RADIUS ** 2 - dz ** 2)
    return None


def shell_cage():
    """The body below the glass: sections lofted nose to tail, the
    underside lifting over each wheel into an arched opening with
    upright ends."""
    zs = {round(s[0], 4) for s in STATIONS}
    z = Z_TAIL
    while z < Z_NOSE:
        zs.add(round(z, 4))
        z += 0.10
    edges = []
    for centre in (AXLE, -AXLE):
        lo, hi = centre - ARCH_RADIUS, centre + ARCH_RADIUS
        zs = {q for q in zs if not lo - 0.03 < q < hi + 0.03}
        n = 18
        for i in range(1, n):
            zs.add(round(lo + (hi - lo) * i / n, 4))
        edges += [(hi + 0.0015, None), (hi - 0.0015, 0.0),
                  (lo + 0.0015, 0.0), (lo - 0.0015, None)]
    rings = [(q, None) for q in zs] + edges
    rings.sort(key=lambda r: -r[0])

    cage = Cage()
    loops = []
    for q, under in rings:
        if under is None:
            under = arch_height(q)
        pts = ring(q, under)
        loops.append(list(range(len(cage.verts),
                                len(cage.verts) + len(pts))))
        cage.verts += pts
    n = len(loops[0])
    for a, b in zip(loops, loops[1:]):
        for k in range(n):
            j = (k + 1) % n
            cage.faces.append([a[k], b[k], b[j], a[j]])
    for loop, out in ((loops[0], 1.0), (loops[-1], -1.0)):
        cap = list(loop)
        if newell([cage.verts[i] for i in cap]).z * out < 0:
            cap.reverse()
        cage.faces.append(cap)
    return cage


def side_at(z, y, s):
    """The point on the body's flank at (z, y), on side s, and the way
    out of it there."""
    yb, ys, _, wb, ws = station(z)
    y1, y2, y3 = section_heights(yb, ys)
    if y <= y2:
        (xa, ya), (xb, yb2) = (wb, y1), (ws, y2)
    else:
        (xa, ya), (xb, yb2) = (ws, y2), (ws - 0.012, y3)
    t = (y - ya) / (yb2 - ya)
    x = lerp(xa, xb, t)
    out = V((yb2 - ya, -(xb - xa), 0.0)).normalized()
    return V((s * x, y, z)), V((s * out.x, out.y, 0.0))


def decal(centre, along, up, half_along, half_up, out, proud=0.004,
          thick=0.0018):
    """A thin film lying on a surface, `proud` off it."""
    normal = out.normalized()
    return slab(centre + normal * proud, (half_along, half_up, thick),
                axes=(along.normalized(), up.normalized(), normal))


GLYPHS = {
    "P": (5, [(0, 0, 1, 7), (1, 6, 4, 7), (1, 3, 4, 4), (4, 3, 5, 7)]),
    "O": (5, [(0, 0, 1, 7), (4, 0, 5, 7), (1, 0, 4, 1), (1, 6, 4, 7)]),
    "L": (4, [(0, 0, 1, 7), (1, 0, 4, 1)]),
    "I": (1, [(0, 0, 1, 7)]),
    "S": (5, [(0, 6, 5, 7), (0, 4, 1, 6), (0, 3, 5, 4), (4, 1, 5, 3),
              (0, 0, 5, 1)]),
}


def lettering(text, centre, reading, up, out, height, proud=0.004):
    """Block capitals on a 7-unit-high grid, centred on `centre`, reading
    along `reading`."""
    unit = height / 7.0
    total = sum(GLYPHS[c][0] for c in text) + len(text) - 1
    reading, up = reading.normalized(), up.normalized()
    cages = []
    x = -total / 2.0
    for c in text:
        width, rects = GLYPHS[c]
        for x0, y0, x1, y1 in rects:
            mid = centre + reading * ((x + 0.5 * (x0 + x1)) * unit) + \
                up * ((0.5 * (y0 + y1) - 3.5) * unit)
            cages.append(decal(mid, reading, up, 0.5 * (x1 - x0) * unit,
                               0.5 * (y1 - y0) * unit, out, proud))
        x += width + 1
    return merge(*cages)


def frustum(profile, half_widths):
    """A solid swept across x from a side profile of (y, z) points, each
    point with its own half width: the greenhouse's tumblehome."""
    cage = Cage()
    n = len(profile)
    for s in (1, -1):
        for (y, z), w in zip(profile, half_widths):
            cage.verts.append(V((s * w, y, z)))
    cage.faces.append(list(range(n)))
    cage.faces.append(list(reversed(range(n, 2 * n))))
    for i in range(n):
        j = (i + 1) % n
        cage.faces.append([i, n + i, n + j, j])
    cy = sum(p[0] for p in profile) / n
    cz = sum(p[1] for p in profile) / n
    cage.orient(lambda _: V((0.0, cy, cz)))
    return cage


def greenhouse_point(z_bottom, z_top, t, s, inset=0.0):
    """A point on the greenhouse's side, t of the way from the belt at
    z_bottom up to the roof at z_top."""
    def edge(a, b, z):
        u = (z - a[1]) / (b[1] - a[1])
        return V((0.0, lerp(a[0], b[0], u), z))
    bottom = edge(GH_BF, GH_BR, z_bottom)
    bottom.x = s * (GH_W_BELT - inset)
    top = edge(GH_TF, GH_TR, z_top)
    top.x = s * (GH_W_ROOF - inset)
    return lerp(bottom, top, t)


def greenhouse_strip(z_bottom, z_top, width, s, proud=0.010):
    bottom = greenhouse_point(z_bottom, z_top, 0.0, s)
    top = greenhouse_point(z_bottom, z_top, 1.0, s)
    along = top - bottom
    normal = along.cross(V((0, 0, -1.0)) * s).normalized()
    if normal.x * s < 0:
        normal = -normal
    across = normal.cross(along).normalized()
    return slab(lerp(bottom, top, 0.5) + normal * proud,
                (0.5 * along.length, 0.5 * width, 0.004),
                axes=(along.normalized(), across, normal))


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    coll = bpy.context.scene.collection
    m = materials()

    body(coll, m)
    wheel(coll, m)
    seats(coll, m)
    steering(coll, m)
    glass(coll, m)

    for tag, sx, sz in (("fl", 1, 1), ("fr", -1, 1), ("rl", 1, -1),
                        ("rr", -1, -1)):
        assembly(f"wheel_{tag}", coll, V((sx * TRACK, 0.0, sz * AXLE)),
                 point=f"wheel_{tag}")
    assembly("seat_driver", coll, V((SEAT_X, SEAT_Y, SEAT_Z)),
             point="seat_driver")
    assembly("seat_passenger", coll, V((-SEAT_X, SEAT_Y, SEAT_Z)),
             point="seat_passenger")
    assembly("pedal_left", coll, V((SEAT_X + 0.12, -0.02, 0.66)),
             point="pedal_left")
    assembly("pedal_right", coll, V((SEAT_X - 0.12, -0.02, 0.66)),
             point="pedal_right")
    assembly("footrest_left", coll, V((-SEAT_X + 0.16, -0.04, 0.62)),
             point="footrest_left")
    assembly("footrest_right", coll, V((-SEAT_X - 0.16, -0.04, 0.62)),
             point="footrest_right")

    bar_y = ROOF_Y + 0.095
    for tag, x in (("beacon_ll", 0.42), ("beacon_l", 0.16),
                   ("beacon_r", -0.16), ("beacon_rr", -0.42)):
        assembly(tag, coll, V((x, bar_y, LIGHTBAR_Z)), point=tag)
    for tag, s in (("l", 1), ("r", -1)):
        assembly(f"headlight_{tag}", coll, V((0.60 * s, 0.235, Z_NOSE + 0.02)),
                 point=f"headlight_{tag}")
        assembly(f"strobe_{tag}", coll, V((0.40 * s, 0.07, Z_NOSE + 0.02)),
                 point=f"strobe_{tag}")
        assembly(f"taillight_{tag}", coll,
                 V((0.75 * s, 0.40, Z_TAIL - 0.02)),
                 point=f"taillight_{tag}")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}")


def body(coll, m):
    b = assembly("body", coll, O, mesh="body")

    crisp(part(b, "shell", shell_cage(), m["police_white"], levels=0))
    part(b, "floor", slab(V((0.0, -0.10, 0.0)), (0.62, 0.06, 2.25)),
         m["chassis"], levels=0)

    # Black liners inside the wheel openings.
    for centre in (AXLE, -AXLE):
        for s in (-1, 1):
            liner = Cage()
            n = 16
            for i in range(n + 1):
                a = math.pi * i / n
                r = ARCH_RADIUS - 0.006
                for x in (0.62, 0.90):
                    liner.verts.append(V((s * x, r * math.sin(a),
                                          centre + r * math.cos(a))))
                if i:
                    k = 2 * i
                    face = [k - 2, k - 1, k + 1, k]
                    liner.faces.append(face)
            liner.orient(lambda p, c=centre: V((p.x, 0.0, c)))
            liner.faces = [f[::-1] for f in liner.faces]
            part(b, f"arch_liner_{centre:+.0f}_{s}", liner, m["chassis"],
                 levels=0, smooth=False)

    livery(b, m)
    front(b, m)
    rear(b, m)
    roof(b, m)
    dashboard(b, m)


def livery(b, m):
    """Battenburg checks, POLIS on the doors, door shuts and handles,
    mirrors, and the chrome beltline."""
    rows, cols = 2, 12
    size = 0.16
    z0, z1 = 0.98, -0.98
    step = (z0 - z1) / cols
    for s in (-1, 1):
        blue, yellow = [], []
        for r in range(rows):
            y = 0.0 + size * (r + 0.5)
            for c in range(cols):
                z = z0 - step * (c + 0.5)
                at, out = side_at(z, y, s)
                up = V((out.y, -out.x, 0.0)) * -s if s < 0 else \
                    V((-out.y, out.x, 0.0))
                if up.y < 0:
                    up = -up
                tile = decal(at, FORWARD, up, 0.5 * step, 0.5 * size, out)
                (blue if (r + c) % 2 == 0 else yellow).append(tile)
        part(b, f"checks_blue_{s}", merge(*blue), m["livery_blue"],
             levels=0, smooth=False)
        part(b, f"checks_yellow_{s}", merge(*yellow), m["livery_yellow"],
             levels=0, smooth=False)

        # A thin blue rule over the checks, and POLIS above it.
        at, out = side_at(0.0, 0.345, s)
        part(b, f"rule_{s}", decal(at, FORWARD, UP, 0.98, 0.012, out),
             m["livery_blue"], levels=0, smooth=False)
        at, out = side_at(0.0, 0.445, s)
        reading = V((0, 0, -1.0)) if s > 0 else FORWARD
        part(b, f"polis_{s}", lettering("POLIS", at, reading, UP, out, 0.13),
             m["livery_blue"], levels=0, smooth=False)

        # Door shuts and handles.
        for z in (0.97, -0.06, -0.99):
            bottom, out = side_at(z, -0.10, s)
            top, _ = side_at(z, 0.52, s)
            part(b, f"shut_{z:+.2f}_{s}",
                 decal(lerp(bottom, top, 0.5), top - bottom, FORWARD,
                       0.5 * (top - bottom).length, 0.003, out, proud=0.006,
                       thick=0.0015),
                 m["trim_black"], levels=0, smooth=False)
        for z in (0.40, -0.62):
            at, out = side_at(z, 0.47, s)
            part(b, f"handle_{z:+.2f}_{s}",
                 decal(at, FORWARD, UP, 0.085, 0.014, out, proud=0.010,
                       thick=0.008),
                 m["chrome"], levels=0, bevel=0.004)

        # Chrome beltline along the foot of the side glass.
        rail = []
        for i in range(9):
            z = lerp(0.92, -2.28, i / 8)
            ys = station(z)[1]
            rail.append(V((s * 0.862, ys - 0.004, z)))
        part(b, f"belt_chrome_{s}", tube(rail, 0.011, sides=6),
             m["chrome"], levels=0)

        # Mirror: black arm, white cap, glass, and an amber repeater.
        part(b, f"mirror_arm_{s}",
             tube([V((s * 0.84, 0.585, 0.84)), V((s * 0.95, 0.63, 0.80))],
                  0.018, sides=6),
             m["trim_black"], levels=0)
        part(b, f"mirror_cap_{s}",
             slab(V((s * 1.00, 0.645, 0.78)), (0.075, 0.052, 0.055)),
             m["police_white"], levels=0, bevel=0.022)
        part(b, f"mirror_glass_{s}",
             slab(V((s * 1.00, 0.645, 0.722)), (0.062, 0.040, 0.003)),
             m["chrome"], levels=0)
        part(b, f"mirror_repeater_{s}",
             slab(V((s * 1.02, 0.605, 0.79)), (0.045, 0.006, 0.035)),
             m["amber"], levels=0)


def front(b, m):
    """Grille with the diagonal badge, blue strobes, T-shaped running
    lights, lower intake, and the plate."""
    zf = Z_NOSE
    # Grille frame (four chrome bars) around a black mesh with slats.
    gx, gy, gh, gw = 0.0, 0.15, 0.095, 0.30
    for name, centre, half in (
        ("top", V((gx, gy + gh, zf + 0.008)), (gw + 0.012, 0.012, 0.010)),
        ("bottom", V((gx, gy - gh, zf + 0.008)), (gw + 0.012, 0.012, 0.010)),
        ("left", V((gx + gw, gy, zf + 0.008)), (0.012, gh - 0.012, 0.010)),
        ("right", V((gx - gw, gy, zf + 0.008)), (0.012, gh - 0.012, 0.010)),
    ):
        part(b, f"grille_{name}", slab(centre, half), m["chrome"], levels=0)
    part(b, "grille_mesh",
         slab(V((gx, gy, zf + 0.003)), (gw - 0.01, gh - 0.01, 0.003)),
         m["trim_black"], levels=0)
    slats = [slab(V((gx + gw * (i / 3.5), gy, zf + 0.008)),
                  (0.006, gh - 0.012, 0.006)) for i in range(-3, 4)]
    part(b, "grille_slats", merge(*slats), m["chrome"], levels=0)
    badge = math.radians(34)
    diag = V((math.cos(badge), math.sin(badge), 0.0))
    part(b, "badge_band",
         slab(V((gx, gy, zf + 0.016)), (gw - 0.02, 0.011, 0.004),
              axes=(diag, V((-diag.y, diag.x, 0.0)), FORWARD)),
         m["chrome"], levels=0)
    part(b, "badge_ring",
         torus(V((gx, gy, zf + 0.02)), FORWARD, UP, 0.045, (0.008, 0.006),
               20, 6),
         m["chrome"], levels=0)

    for s in (-1, 1):
        # Headlamp: smoked housing, projector, and the T of the running
        # light.
        part(b, f"headlamp_{s}",
             slab(V((s * 0.60, 0.235, zf + 0.004)), (0.15, 0.048, 0.006)),
             m["lamp_housing"], levels=0, bevel=0.008)
        part(b, f"projector_{s}",
             loft([(V((s * 0.66, 0.235, zf + 0.008)), 0.028, 0.028),
                   (V((s * 0.66, 0.235, zf + 0.014)), 0.024, 0.024)],
                  RIGHT, sides=12),
             m["headlight"], levels=0)
        part(b, f"drl_bar_{s}",
             slab(V((s * 0.58, 0.235, zf + 0.012)), (0.115, 0.007, 0.003)),
             m["drl"], levels=0)
        part(b, f"drl_stem_{s}",
             slab(V((s * 0.47, 0.235, zf + 0.012)), (0.007, 0.036, 0.003)),
             m["drl"], levels=0)
        part(b, f"indicator_{s}",
             slab(V((s * 0.73, 0.235, zf + 0.008)), (0.018, 0.032, 0.003)),
             m["amber"], levels=0)
        # Blue strobe beside the intake.
        part(b, f"strobe_{s}",
             slab(V((s * 0.40, 0.07, zf + 0.008)), (0.06, 0.016, 0.006)),
             m["strobe_lens"], levels=0, bevel=0.004)

    part(b, "intake",
         slab(V((0.0, -0.035, zf + 0.004)), (0.50, 0.035, 0.006)),
         m["trim_black"], levels=0, bevel=0.01)
    plate(b, m, V((0.0, -0.035, zf + 0.016)), FORWARD, "front")

    # POLIS on the bonnet, for whoever is in front.
    za, zb = 2.05, 1.92
    ya, yb = station(za)[2], station(zb)[2]
    up = V((0.0, yb - ya, zb - za)).normalized()
    out = RIGHT.cross(up)
    centre = V((0.0, 0.5 * (ya + yb), 0.5 * (za + zb)))
    part(b, "polis_bonnet", lettering("POLIS", centre, RIGHT, up, out, 0.12),
         m["livery_blue"], levels=0, smooth=False)


def plate(b, m, centre, normal, tag):
    """A Swedish plate: white, with the blue strip at the reader's left."""
    reading = normal.cross(UP) * -1.0
    part(b, f"plate_{tag}", slab(centre, (0.26, 0.055, 0.004),
                                 axes=(RIGHT, UP, FORWARD)),
         m["plate_white"], levels=0)
    part(b, f"plate_strip_{tag}",
         slab(centre - reading * 0.235 + normal * 0.002,
              (0.022, 0.050, 0.003), axes=(RIGHT, UP, FORWARD)),
         m["plate_blue"], levels=0)


def rear(b, m):
    """Tall lamps, tailgate POLIS, plate, bumper, and handle."""
    zr = Z_TAIL
    back = V((0, 0, -1.0))
    for s in (-1, 1):
        part(b, f"tail_upright_{s}",
             slab(V((s * 0.75, 0.31, zr - 0.006)), (0.055, 0.21, 0.008)),
             m["tail_light"], levels=0, bevel=0.006)
        part(b, f"tail_arm_{s}",
             slab(V((s * 0.61, 0.49, zr - 0.006)), (0.09, 0.028, 0.008)),
             m["tail_light"], levels=0, bevel=0.006)
        part(b, f"reflector_{s}",
             slab(V((s * 0.66, -0.02, zr - 0.012)), (0.06, 0.012, 0.003)),
             m["tail_light"], levels=0)
    reading = V((-1.0, 0, 0))
    part(b, "polis_tailgate",
         lettering("POLIS", V((0.0, 0.37, zr)), reading, UP, back, 0.085),
         m["livery_blue"], levels=0, smooth=False)
    part(b, "tailgate_handle",
         slab(V((0.0, 0.28, zr - 0.008)), (0.11, 0.012, 0.006)),
         m["chrome"], levels=0, bevel=0.003)
    plate(b, m, V((0.0, 0.17, zr - 0.006)), back, "rear")
    part(b, "rear_bumper",
         slab(V((0.0, -0.03, zr - 0.004)), (0.78, 0.04, 0.006)),
         m["trim_black"], levels=0, bevel=0.008)
    for s in (-1, 1):
        part(b, f"exhaust_{s}",
             loft([(V((s * 0.45, -0.10, zr + 0.10)), 0.035, 0.022),
                   (V((s * 0.45, -0.10, zr - 0.012)), 0.037, 0.024)],
                  RIGHT, sides=10),
             m["chrome"], levels=0)


def roof(b, m):
    """Roof panel with its little spoiler, pillars, the light bar, and the
    antenna."""
    profile = [(1.060, 0.18), (ROOF_Y + 0.005, 0.08), (ROOF_Y - 0.012, -2.02),
               (1.040, -2.09)]
    crisp(part(b, "roof_panel",
               frustum(profile, [0.685, 0.64, 0.64, 0.685]),
               m["police_white"], levels=0, bevel=0.012))

    for s in (-1, 1):
        bf = V((s * GH_W_BELT, GH_BF[0], GH_BF[1]))
        tf = V((s * GH_W_ROOF, GH_TF[0], GH_TF[1]))
        br = V((s * GH_W_BELT, GH_BR[0], GH_BR[1]))
        tr = V((s * GH_W_ROOF, GH_TR[0], GH_TR[1]))
        part(b, f"a_pillar_{s}", tube([bf, tf], 0.036, sides=8),
             m["police_white"], levels=0)
        part(b, f"d_pillar_{s}", tube([br, tr], 0.045, sides=8),
             m["police_white"], levels=0)
        part(b, f"b_pillar_{s}", greenhouse_strip(-0.08, -0.16, 0.09, s),
             m["trim_black"], levels=0)
        part(b, f"c_pillar_{s}", greenhouse_strip(-1.22, -1.24, 0.07, s),
             m["trim_black"], levels=0)
        part(b, f"d_panel_{s}", greenhouse_strip(-2.14, -1.88, 0.16, s,
                                                 proud=0.012),
             m["police_white"], levels=0)
    part(b, "rear_wiper",
         tube([V((0.0, 0.66, -2.31)), V((0.32, 0.84, -2.18))], 0.008,
              sides=5),
         m["trim_black"], levels=0)

    # The light bar: a black base with a blue lens to each side and a
    # dark centre module.
    roof_at = ROOF_Y + 0.005 - 0.017 * (0.08 - LIGHTBAR_Z) / 2.10
    base_y = roof_at + 0.032
    part(b, "lightbar_feet",
         merge(*[slab(V((s * 0.48, roof_at + 0.006, LIGHTBAR_Z)),
                      (0.035, 0.012, 0.10)) for s in (-1, 1)]),
         m["trim_black"], levels=0)
    part(b, "lightbar_base",
         slab(V((0.0, base_y, LIGHTBAR_Z)), (0.60, 0.022, 0.125)),
         m["trim_black"], levels=0, bevel=0.015)
    for s in (-1, 1):
        part(b, f"lightbar_lens_{s}",
             slab(V((s * 0.31, base_y + 0.048, LIGHTBAR_Z)),
                  (0.275, 0.032, 0.112)),
             m["beacon_blue"], levels=0, bevel=0.022)
    part(b, "lightbar_centre",
         slab(V((0.0, base_y + 0.046, LIGHTBAR_Z)), (0.032, 0.030, 0.108)),
         m["lamp_housing"], levels=0, bevel=0.01)

    part(b, "antenna_fin",
         frustum([(ROOF_Y - 0.01, -1.70), (ROOF_Y + 0.055, -1.86),
                  (ROOF_Y - 0.01, -1.90)], [0.03, 0.012, 0.03]),
         m["trim_black"], levels=0, bevel=0.006)


def dashboard(b, m):
    part(b, "dashboard",
         slab(V((0.0, 0.52, 0.64)), (0.80, 0.09, 0.17)),
         m["dash"], levels=0, bevel=0.03)
    part(b, "screen",
         slab(V((0.0, 0.63, 0.60)), (0.10, 0.06, 0.008),
              axes=(RIGHT, V((0, 1.0, 0.25)).normalized(),
                    V((0, -0.25, 1.0)).normalized())),
         m["trim_black"], levels=0)
    # A cage between the front seats and the back, for the arrested.
    part(b, "partition",
         slab(V((0.0, 0.64, -0.68)), (0.76, 0.26, 0.012)),
         m["trim_black"], levels=0)


def wheel(coll, m):
    """A 235/55 tyre on a five double-spoke silver alloy."""
    w = assembly("wheel", coll, O, mesh="wheel")
    r_out = WHEEL_RADIUS
    r_rim = 0.225
    half_w = 0.118
    r_tube = 0.5 * (r_out - r_rim + 0.025)
    part(w, "tyre", torus(O, RIGHT, UP, r_out - r_tube, (r_tube, half_w),
                          32, 12),
         m["tire"], levels=0)
    grooves = [torus(V((x, 0, 0)), RIGHT, UP, r_out - 0.004, (0.006, 0.008),
                     40, 4) for x in (-0.04, 0.04)]
    part(w, "tread_grooves", merge(*grooves), m["trim_black"], levels=0)
    part(w, "rim_barrel",
         loft([(V((-half_w + 0.02, 0, 0)), r_rim, r_rim),
               (V((half_w - 0.02, 0, 0)), r_rim, r_rim)],
              UP, sides=32, close=(False, False)),
         m["trim_black"], levels=0)
    part(w, "rim_lip",
         torus(V((-half_w + 0.03, 0, 0)), RIGHT, UP, r_rim, (0.014, 0.012),
               28, 6),
         m["rim_silver"], levels=0)
    spokes = []
    for i in range(5):
        for off in (-0.13, 0.13):
            a = 2.0 * math.pi * i / 5 + off
            rad = V((0.0, math.cos(a), math.sin(a)))
            tan = V((0.0, -math.sin(a), math.cos(a)))
            spokes.append(slab(V((-0.075, 0, 0)) + rad * 0.135,
                               (0.016, 0.085, 0.013),
                               axes=(RIGHT, rad, tan)))
    part(w, "spokes", merge(*spokes), m["rim_silver"], levels=0, bevel=0.004)
    part(w, "hub",
         loft([(V((-0.095, 0, 0)), 0.060, 0.060),
               (V((-0.04, 0, 0)), 0.064, 0.064)], UP, sides=16),
         m["rim_silver"], levels=0)
    part(w, "centre_cap",
         loft([(V((-0.100, 0, 0)), 0.030, 0.030),
               (V((-0.094, 0, 0)), 0.032, 0.032)], UP, sides=12),
         m["plate_blue"], levels=0)
    for i in range(5):
        a = 2 * math.pi * (i + 0.5) / 5
        y, z = 0.045 * math.cos(a), 0.045 * math.sin(a)
        part(w, f"nut_{i}",
             loft([(V((-0.104, y, z)), 0.009, 0.009),
                   (V((-0.094, y, z)), 0.009, 0.009)], UP, sides=6),
             m["chrome"], levels=0, smooth=False)


def seats(coll, m):
    s_asm = assembly("seats", coll, O, mesh="seats")
    for tag, sx in (("driver", SEAT_X), ("pass", -SEAT_X)):
        part(s_asm, f"cushion_{tag}",
             slab(V((sx, SEAT_Y - 0.03, SEAT_Z + 0.06)), (0.24, 0.06, 0.25)),
             m["seat"], levels=0, bevel=0.025)
        part(s_asm, f"back_{tag}",
             slab(V((sx, SEAT_Y + 0.30, SEAT_Z - 0.17)), (0.23, 0.33, 0.06),
                  axes=(RIGHT, V((0, 1.0, -0.12)).normalized(),
                        V((0, 0.12, 1.0)).normalized())),
             m["seat"], levels=0, bevel=0.03)
        part(s_asm, f"headrest_{tag}",
             slab(V((sx, SEAT_Y + 0.71, SEAT_Z - 0.23)), (0.13, 0.08, 0.05)),
             m["seat"], levels=0, bevel=0.025)
    part(s_asm, "rear_bench",
         slab(V((0.0, SEAT_Y + 0.25, -1.35)), (0.76, 0.30, 0.07)),
         m["seat"], levels=0, bevel=0.03)


def steering(coll, m):
    col = assembly("column", coll, O, mesh="column")
    part(col, "shaft",
         tube([STEERING_HUB + COLUMN * 0.04, STEERING_HUB + COLUMN * 0.40],
              0.03, sides=10),
         m["dash"], levels=0)

    w = assembly("steering_wheel", coll, STEERING_HUB,
                 mesh="steering_wheel", point="steering_hub")
    up_w = COLUMN.cross(RIGHT).normalized()
    ring_pts = [RIGHT * (STEERING_RADIUS * math.cos(a)) +
                up_w * (STEERING_RADIUS * math.sin(a))
                for a in (2.0 * math.pi * i / 22 for i in range(22))]
    ring_pts.append(ring_pts[0])
    part(w, "rim", tube(ring_pts, 0.018, sides=8), m["rubber"], levels=0)
    spokes = [
        tube([O, RIGHT * (STEERING_RADIUS - 0.01)], 0.015, sides=6),
        tube([O, -RIGHT * (STEERING_RADIUS - 0.01)], 0.015, sides=6),
        tube([O, -up_w * (STEERING_RADIUS - 0.01)], 0.016, sides=6),
    ]
    part(w, "spokes", merge(*spokes), m["chrome"], levels=0)
    part(w, "boss",
         loft([(COLUMN * 0.05, 0.05, 0.05), (COLUMN * -0.025, 0.056, 0.056)],
              RIGHT, sides=14),
         m["rubber"], levels=0)

    assembly("steering_column", coll, STEERING_HUB + COLUMN,
             point="steering_column")
    assembly("grip_left", coll, STEERING_HUB + RIGHT * STEERING_RADIUS,
             point="grip_left")
    assembly("grip_right", coll, STEERING_HUB - RIGHT * STEERING_RADIUS,
             point="grip_right")


def glass(coll, m):
    """The greenhouse, one tinted solid from windshield to tailgate."""
    g = assembly("glass", coll, O, mesh="glass")
    profile = [GH_BF, GH_TF, GH_TR, GH_BR]
    widths = [GH_W_BELT, GH_W_ROOF, GH_W_ROOF, GH_W_BELT]
    part(g, "greenhouse", frustum(profile, widths), m["glass"], levels=0,
         smooth=False)


if __name__ == "__main__":
    build()
