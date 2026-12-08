"""The forward-control lorry the work trucks share: its cab, chassis,
wheels, seats, steering, and glass.

tools/figure/garbage_truck.py and tools/figure/timber_truck.py build on it,
each adding its paints, its body behind the cab, and its equipment. Both
ride mov::fire_truck_rig, so the lorry is built to its measures: 0.50 m
wheels on axles 1.85 m either side of the origin, the front wheels 1.04 m
from the centre line and the rear twins' pair centred there too, and the
driver's seat at (0.52, 0.92, 1.85).

The cab is lofted like the Caddy and the police car
(tools/figure/bodywork.py): a U of doors and floor over the front wheels,
its front corners rounded and its sills and arches rolled, with a band
round it at a height each truck chooses; the greenhouse is planar, its
windows in sides that lean in a little and a windscreen raked a little,
under a lofted roof that overhangs the screen as a peak.

The frame is the game's -- x to the driver's left, y up, z forward --
with the origin on the centre line midway between the axles at their
height. Heights here are measured from the ground, a wheel radius below
the origin; `P` places them. Contrasting lines are no narrower than
FINE, what the chase camera at 11.5 m still holds.
"""

import math
import os
import sys

from mathutils import Vector, geometry

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, assembly, blob,  # noqa: E402
                    finest, loft, merge, part, slab, torus, tube)
from bodywork import (M, Shell, arch_samples, box, end_samples,  # noqa
                      inset, lathe, lettering, make_material, mirrored,
                      plate, prism, samples, smoothstep, sweep, text)
import bodywork  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
FONT = os.path.join(ROOT, "fonts", "Geomini-SemiBold.ttf")
FINE = finest(11.5)

# mov::fire_truck_rig's measures.
R = 0.50            # the wheels' radius
AXLE = 1.85         # the origin to either axle
TRACK = 1.04        # the centre line to a wheel's (or a twin pair's) centre
SEAT = 0.52         # the driver's seat from the centre line
SEAT_Z = 1.85
SEAT_H = 1.42       # the cushion's top, where the rider sits

# The cab; heights above the ground.
W = 1.20            # half the cab's width
ZF = 3.02           # the front face, behind the bumper
ZB = 1.12           # the cab's back
Z_DOOR = 1.40       # the doors' back edge
Z_DOOR_F = 2.84     # and their front edge
H_UNDER = 0.98      # the cab's underside and the sills
H_FLOOR = 1.00
H_DOOR = 1.24       # the doors' bottom edge, over the arch
H_BELT = 1.80       # the window sills and the windscreen's foot
H_EAVE = 2.62
H_ROOF = 2.86
X_IN = 1.09         # the door cards
X_HOUSE = 0.80      # the inner faces of the front wheel housings
FRONT_ARCH = (AXLE, R, 0.62)

TYRE = 0.150        # half a front tyre's width
TWIN = 0.150        # a rear tyre's centre from its pair's
TYRE_R = 0.135      # half a rear tyre's width

STEERING_HUB = None  # set below, once P is defined
COLUMN = V((0, -0.66, 0.75)).normalized()
STEERING_RADIUS = 0.23

BASE_MATERIALS = {
    "black": dict(colour=(0.075, 0.075, 0.08), roughness=0.55),
    "rubber": dict(colour=(0.045, 0.045, 0.05), roughness=0.85),
    # A panel gap at the chase camera's distance is the groove's shadow.
    "seam": dict(colour=(0.24, 0.25, 0.27), roughness=0.9),
    "tyre": dict(colour=(0.075, 0.07, 0.07), roughness=0.92),
    "under": dict(colour=(0.10, 0.10, 0.105), roughness=0.9),
    "frame": dict(colour=(0.13, 0.135, 0.14), metallic=0.3, roughness=0.7),
    "glass": dict(colour=(0.11, 0.14, 0.17), roughness=0.02,
                  transmission=1.0, ior=1.52, tint=(0.80, 0.86, 0.90)),
    "chrome": dict(colour=(0.82, 0.83, 0.85), metallic=1.0, roughness=0.12),
    "mirror": dict(colour=(0.78, 0.80, 0.82), metallic=1.0, roughness=0.02),
    "alu": dict(colour=(0.72, 0.74, 0.76), metallic=0.85, roughness=0.32),
    "tread": dict(colour=(0.58, 0.60, 0.62), metallic=0.8, roughness=0.45),
    "hub": dict(colour=(0.22, 0.22, 0.23), metallic=0.5, roughness=0.5),
    "drum": dict(colour=(0.30, 0.28, 0.26), metallic=0.6, roughness=0.6),
    "lens": dict(colour=(0.96, 0.95, 0.88), roughness=0.05,
                 transmission=0.6, emission=0.6, unlit=True),
    "amber": dict(colour=(1.0, 0.55, 0.10), roughness=0.1,
                  transmission=0.5, emission=0.6, unlit=True),
    "beacon": dict(colour=(1.0, 0.58, 0.08), roughness=0.06,
                   transmission=0.4, emission=0.6, unlit=True),
    "tail_light": dict(colour=(0.85, 0.10, 0.08), roughness=0.1,
                       transmission=0.5, emission=0.6, unlit=True),
    "reverse": dict(colour=(0.92, 0.92, 0.90), roughness=0.1,
                    transmission=0.5, emission=0.4, unlit=True),
    "trim": dict(colour=(0.20, 0.205, 0.21), roughness=0.7),
    "dash": dict(colour=(0.10, 0.10, 0.105), roughness=0.6),
    "seat": dict(colour=(0.17, 0.17, 0.18), roughness=0.95, sheen=0.5),
    "seat_insert": dict(colour=(0.30, 0.31, 0.34), roughness=0.95,
                        sheen=0.6),
    "headliner": dict(colour=(0.62, 0.62, 0.60), roughness=0.9, sheen=0.3),
    "mat": dict(colour=(0.06, 0.06, 0.06), roughness=0.9),
    "gauge": dict(colour=(0.03, 0.03, 0.035), roughness=0.1),
    "plate": dict(colour=(0.93, 0.93, 0.90), roughness=0.4),
    "ink": dict(colour=(0.04, 0.04, 0.04), roughness=0.5),
}


def P(x, h, z):
    """The model-space point `h` above the ground."""
    return V((x, h - R, z))


STEERING_HUB = P(SEAT, 1.88, 2.30)


def make_materials(own):
    for name, spec in {**BASE_MATERIALS, **own}.items():
        M[name] = make_material(name, **spec)


def body_loft(*args, **kwargs):
    return bodywork.body_loft(*args, ground=R, **kwargs)


def ramp(z, zc, r1, r2):
    """1 within r1 of zc, falling smoothly to 0 at r2."""
    return 1.0 - smoothstep(r1, r2, abs(z - zc))


def two_sided(shell, points, mat, normal):
    """A flat panel seen from both sides, its back a little behind it."""
    for n, back in ((normal, 0.0), (-normal, 0.004)):
        start = shell.mark()
        shell.polygon([p - normal * back for p in points], mat)
        shell.orient(start, lambda c, n=n: n)


# The cab's profiles.

def half_width(z):
    w = W
    for end, r, sign in ((ZF, 0.08, 1), (ZB, 0.05, -1)):
        d = (z - (end - sign * r)) * sign
        if d > 0:
            d = min(r, d)
            w -= r - math.sqrt(r * r - d * d)
    return w


def arch_top(z, arch):
    zc, hc, r = arch
    d = abs(z - zc)
    return hc + math.sqrt(r * r - d * d) if d < r else None


def bottom(z):
    top = arch_top(z, FRONT_ARCH)
    return H_UNDER if top is None else max(H_UNDER, top)


def well(z):
    return 0.20 * ramp(z, AXLE, 0.56, 0.62)


def house(z):
    return 0.22 * ramp(z, AXLE, 0.56, 0.62)


def outer(z, band):
    """The cab's skin, bottom to top: the rolled lip under the sill or
    round the arch, the flank, the band, and the shoulder rounding in to
    the window sill. Returns runs of (tag, points)."""
    w, hb = half_width(z), bottom(z)
    b0, b1 = band
    h0 = hb + 0.03
    return [
        ("lip", [(w - 0.045, hb + 0.004), (w - 0.035, hb + 0.014),
                 (w - 0.03, h0)]),
        ("lower", [(w - 0.03 * (1 - s) ** 1.4, h0 + (b0 - h0) * s)
                   for s in (0.25, 0.5, 0.75, 1.0)]),
        ("band", [(w, (b0 + b1) / 2), (w, b1)]),
        ("upper", [(w, (b1 + H_BELT - 0.03) / 2), (w - 0.004, H_BELT - 0.03),
                   (w - 0.014, H_BELT - 0.01), (w - 0.03, H_BELT)]),
    ]


def cab_half(z, band):
    pts = [(0.0, H_UNDER)]
    tags = []

    def run(tag, ps):
        pts.extend(ps)
        tags.extend([tag] * len(ps))

    w, hb = half_width(z), bottom(z)
    run("under", [(X_HOUSE + 0.03, H_UNDER)])
    run("well", [(X_HOUSE + 0.03, H_UNDER + well(z)), (w - 0.06, hb)])
    for tag, ps in outer(z, band):
        run(tag, ps)
    run("rail", [(X_IN + 0.012, H_BELT), (X_IN + 0.003, H_BELT - 0.004),
                 (X_IN, H_BELT - 0.012)])
    run("inner", [(X_IN, H_FLOOR + house(z))])
    run("house_top", [(X_HOUSE, H_FLOOR + house(z))])
    run("house_wall", [(X_HOUSE, H_FLOOR)])
    run("floor", [(0.0, H_FLOOR)])
    return pts, tags


def skin_x(z, h, band):
    prof = [p for _, ps in outer(z, band) for p in ps]
    for (x0, h0), (x1, h1) in zip(prof, prof[1:]):
        if h0 <= h <= h1 and h1 > h0:
            t = (h - h0) / (h1 - h0)
            return x0 + (x1 - x0) * t, (x1 - x0) / (h1 - h0)
    return prof[-1][0], 0.0


def skin_point(side, z, h, band, lift=0.003):
    x, slope = skin_x(z, h, band)
    n = V((1, -slope, 0)).normalized()
    return P(side * (x + n.x * lift), h + n.y * lift, z)


def skin_strip(shell, side, path, width, mat, band, lift=0.003):
    """A strip `width` wide along `path`, (z, h) pairs, on the cab's
    skin: a door's shut line."""
    rows = []
    for i, (z, h) in enumerate(path):
        a = path[max(0, i - 1)]
        b = path[min(len(path) - 1, i + 1)]
        dz, dh = b[0] - a[0], b[1] - a[1]
        length = math.hypot(dz, dh)
        nz, nh = -dh / length * width / 2, dz / length * width / 2
        rows.append([skin_point(side, z + nz, h + nh, band, lift),
                     skin_point(side, z - nz, h - nh, band, lift)])
    start = shell.mark()
    shell.grid(rows, mat)
    shell.orient(start, lambda c: V((side, 0, 0)))


def on_door(side, z0, h0, band, lift=0.003):
    """Places lettering on a door: u along it toward the back (read from
    beside it), v up, d out of the skin."""
    def place(u, v, d):
        z, h = z0 - side * u, h0 + v
        return P(side * (skin_x(z, h, band)[0] + lift + d), h, z)
    return place


def conformed(shell, body, size, depth, place, mat):
    """Sets `body` in Geomini through `place`, which maps the text's own
    frame (along, up, out of the face) onto a surface."""
    verts, faces = text(body, size, depth, font=FONT, resolution=4)
    shell.mesh([place(v.x, v.y, v.z + depth / 2) for v in verts], faces,
               mat)


# The greenhouse's planes.

def xs(h):
    return 1.165 - 0.05 * (h - H_BELT) / (H_EAVE - H_BELT)


def zws(h):
    return ZF - 0.06 - 0.10 * (h - H_BELT) / (H_EAVE - H_BELT)


SIDE_NORMAL = V((1, 0.05 / (H_EAVE - H_BELT), 0)).normalized()
WS_NORMAL = V((0, 0.10 / (H_EAVE - H_BELT), 1)).normalized()
Z_ROOF_F = zws(H_EAVE) + 0.10


# Building the cab.

def cab(shell, body, band, paint):
    """The lofted cab. `paint(tag)` names the material of each run of the
    skin: "lip", "lower", "band", "upper"."""
    lower_cab(shell, band, paint)
    greenhouse(shell, body, band)
    cab_details(shell, body, band)
    dashboard(body)


def lower_cab(shell, band, paint):
    def ring(z):
        return mirrored(*cab_half(z, band))[0]

    _, tags = mirrored(*cab_half(AXLE, band))

    def colour(tag, z):
        if tag in ("under", "well"):
            return "under"
        if tag in ("rail", "inner"):
            return "trim"
        if tag in ("floor", "house_top", "house_wall"):
            return "mat"
        return paint(tag)

    zs = samples(ZB, ZF, 0.03,
                 arch_samples(FRONT_ARCH, 0.56, 0.62) +
                 end_samples(ZF, 0.08, 1, 10) + end_samples(ZB, 0.05, -1, 6))
    body_loft(shell, zs, ring, tags, colour, caps=(None, None))
    # The front face and the cab's back close the U across its whole
    # outline, up to the window sills.
    for z, n in ((ZF, FORWARD), (ZB, -FORWARD)):
        pts, tags = cab_half(z, band)
        half = pts[:tags.index("rail") + 1]
        outline = half + [(-x, h) for x, h in reversed(half[1:])]
        two_sided(shell, [P(x, h, z) for x, h in outline], paint("upper"),
                  n)


def greenhouse(shell, body, band):
    cab_paint = "cab"
    # The roof, lofted from the cab's back to a peak over the screen.
    xe = xs(H_EAVE) + 0.012

    def roof_half(z):
        pts = [(0.0, H_EAVE - 0.02), (xe, H_EAVE - 0.02),
               (xe + 0.008, H_EAVE + 0.03), (xe + 0.004, H_EAVE + 0.10),
               (xe - 0.02, H_ROOF - 0.05), (xe - 0.06, H_ROOF - 0.015),
               (xe - 0.11, H_ROOF - 0.002)]
        xt = xe - 0.11
        pts += [(xt * k, H_ROOF + 0.02 * (1 - k * k))
                for k in (0.8, 0.6, 0.4, 0.2, 0.0)]
        return pts

    roof_tags = ["headliner"] + ["roof"] * 10
    z0, z1 = ZB - 0.015, Z_ROOF_F

    def roof_ring(z):
        ring, _ = mirrored(roof_half(z), roof_tags)
        for end, r, sign in ((z1, 0.06, 1), (z0, 0.03, -1)):
            d = (z - (end - sign * r)) * sign
            if d > 0:
                d = min(r, d)
                ring = inset(ring, r - math.sqrt(r * r - d * d))
        return ring

    _, tags = mirrored(roof_half(0), roof_tags)
    body_loft(shell, samples(z0, z1, 0.04, end_samples(z1, 0.06, 1, 8) +
                             end_samples(z0, 0.03, -1, 5)),
              roof_ring, tags,
              lambda tag, z: "headliner" if tag == "headliner" else
              cab_paint, caps=(cab_paint, cab_paint))

    hs = [H_BELT + 0.005 + (H_EAVE - H_BELT - 0.005) * i / 6
          for i in range(7)]
    for s in (1, -1):
        side_n = V((s * SIDE_NORMAL.x, SIDE_NORMAL.y, 0))

        def on_side(z, h, lift=0.004):
            return P(s * xs(h), h, z) + side_n * lift

        # The A-pillar, black, along the edge between screen and side.
        bis = (side_n + WS_NORMAL).normalized()
        across = (side_n - WS_NORMAL).normalized()
        path = [P(s * xs(h), h, zws(h)) + bis * 0.010 for h in hs]
        part(body, f"a_pillar{s}", loft([(p, 0.045, 0.020) for p in path],
                                        across, sides=8), M["black"])
        # The B-pillar behind the door's window, black; the quarter
        # behind it, and the cab's back above the belt, in the cab's paint.
        two_sided(shell, [on_side(z, h, 0.006) for z, h in
                          ((Z_DOOR - 0.03, H_BELT), (Z_DOOR + 0.045, H_BELT),
                           (Z_DOOR + 0.045, H_EAVE), (Z_DOOR - 0.03,
                                                       H_EAVE))],
                  "black", side_n)
        two_sided(shell, [on_side(z, h, 0.004) for z, h in
                          ((ZB, H_BELT), (Z_DOOR - 0.03, H_BELT),
                           (Z_DOOR - 0.03, H_EAVE), (ZB, H_EAVE))],
                  cab_paint, side_n)
        # The window's rubber along its sill, and the rear corner's post.
        part(body, f"sill_seal{s}", tube(
            [P(s * (xs(H_BELT) + 0.006), H_BELT + 0.006, z)
             for z in (Z_DOOR + 0.04, 2.0, 2.6, zws(H_BELT) - 0.03)],
            0.012, sides=6), M["rubber"], levels=0)
        part(body, f"back_post{s}", tube(
            [P(s * (xs(h) - 0.01), h, ZB + 0.012) for h in
             (H_BELT - 0.005, H_EAVE + 0.005)], 0.022, sides=8),
             M[cab_paint], levels=0)
    two_sided(shell, [P(s * xs(h), h, ZB + 0.002) for s, h in
                      ((1, H_BELT), (-1, H_BELT), (-1, H_EAVE),
                       (1, H_EAVE))], cab_paint, -FORWARD)
    # A small window in the cab's back.
    box(shell, P(-0.32, 2.12, ZB - 0.008), P(0.32, 2.46, ZB - 0.001),
        "glass")
    # The cowl in front of the screen, and the wipers parked along it.
    box(shell, P(-X_IN, H_BELT - 0.04, zws(H_BELT) - 0.01),
        P(X_IN, H_BELT + 0.006, ZF), cab_paint)
    for x in (-0.62, 0.12):
        pivot = P(x, H_BELT + 0.02, zws(H_BELT) + 0.025)
        h0 = H_BELT + 0.05
        part(body, f"wiper_arm{x}", tube(
            [pivot, P(x + 0.07, h0, zws(h0) + 0.02),
             P(x + 0.56, h0 + 0.02, zws(h0 + 0.02) + 0.016)], 0.012,
            sides=6), M["black"], levels=0)
        part(body, f"wiper_blade{x}", tube(
            [P(x + 0.05, h0 + 0.005, zws(h0) + 0.012),
             P(x + 0.60, h0 + 0.025, zws(h0 + 0.025) + 0.012)], 0.012,
            sides=6), M["rubber"], levels=0)


def cab_details(shell, body, band):
    for s in (1, -1):
        # The doors' shut lines, over the arch.
        skin_strip(shell, s, [(Z_DOOR_F, h) for h in
                              (H_DOOR, 1.4, 1.6, H_BELT - 0.02)], FINE,
                   "seam", band)
        skin_strip(shell, s, [(Z_DOOR, h) for h in
                              (H_DOOR, 1.4, 1.6, H_BELT - 0.02)], FINE,
                   "seam", band)
        skin_strip(shell, s, [(z, H_DOOR) for z in
                              samples(Z_DOOR, Z_DOOR_F, 0.2)], FINE, "seam",
                   band)
        # The door's handle, and the grab rail behind it.
        a, b = (skin_point(s, 1.52, 1.64, band, 0.012),
                skin_point(s, 1.70, 1.64, band, 0.012))
        part(body, f"handle{s}", tube([a, (a + b) / 2 + V((s * 0.01, 0, 0)),
                                       b], 0.014, sides=8), M["black"])
        part(body, f"grab{s}", tube(
            [skin_point(s, 1.30, h, band, 0.05) for h in (1.30, 1.55)] +
            [P(s * (xs(h) + 0.05), h, 1.30) for h in (2.0, 2.4)], 0.018,
            sides=8), M["alu"], levels=0)
        # The arch's black flare, rolled round the wheel.
        w = W - 0.02
        pts = []
        for i in range(19):
            a_ = math.radians(180 * i / 18)
            pts.append(P(s * w, R + 0.635 * math.sin(a_),
                         AXLE + 0.635 * math.cos(a_)))
        part(body, f"arch_flare{s}", tube(pts, 0.032, sides=8), M["black"],
             levels=0)
        # Two steps ahead of the front wheel, on black hangers.
        for h in (0.56, 0.80):
            box(shell, P(s * 0.92, h - 0.035, 2.52), P(s * 1.17, h,
                                                        2.94), "tread")
        for z in (2.56, 2.90):
            box(shell, P(s * 1.10, 0.52, z - 0.02), P(s * 1.14, H_UNDER,
                                                       z + 0.02), "black")
        # The side repeater over the arch's front.
        p = skin_point(s, 2.62, 1.40, band, 0.004)
        box(shell, p + V((-0.006, -0.02, -0.04)), p + V((0.006, 0.02, 0.04)),
            "amber")
        mirrors(body, s)


def mirrors(body, s):
    """The big mirror on its two arms off the screen's corner, and the
    wide-angle one under it."""
    top = P(s * (xs(2.45) - 0.01), 2.45, zws(2.45) - 0.03)
    low = P(s * (xs(1.88) - 0.01), 1.88, zws(1.88) - 0.03)
    head = P(s * 1.44, 2.20, 2.82)
    part(body, f"mirror_arms{s}", merge(
        tube([top, top + V((s * 0.12, 0, -0.04)), head + V((0, 0.17, 0))],
             0.016, sides=6),
        tube([low, low + V((s * 0.12, 0, -0.04)), head - V((0, 0.34, 0))],
             0.016, sides=6)), M["black"], levels=0)
    part(body, f"mirror_head{s}", slab(head, (0.11, 0.21, 0.04)),
         M["black"], bevel=0.02)
    part(body, f"mirror_glass{s}", slab(head - FORWARD * 0.040,
                                        (0.094, 0.19, 0.005)),
         M["mirror"], levels=0, bevel=0.004)
    small = head - V((0, 0.34, 0))
    part(body, f"wide_head{s}", slab(small, (0.10, 0.08, 0.04)),
         M["black"], bevel=0.018)
    part(body, f"wide_glass{s}", slab(small - FORWARD * 0.040,
                                      (0.085, 0.066, 0.005)), M["mirror"],
         levels=0, bevel=0.004)


def front_end(shell, body, grille_bar, badge, registration, plate_h=0.80):
    """The front face's grille, lamps, and badge, and the bumper."""
    zf = ZF
    box(shell, P(-0.64, 1.12, zf - 0.01), P(0.64, 1.52, zf + 0.008), "black")
    for i in range(4):
        h = 1.16 + 0.09 * i
        box(shell, P(-0.62, h, zf), P(0.62, h + 0.04, zf + 0.026),
            grille_bar)
    part(body, "grille_frame", merge(*[
        slab(P(0, h, zf + 0.02), (0.66, 0.018, 0.02)) for h in (1.11, 1.53)
    ] + [slab(P(x, 1.32, zf + 0.02), (0.018, 0.21, 0.02))
         for x in (-0.66, 0.66)]), M[grille_bar], levels=0, bevel=0.006)
    lettering(shell, badge, 0.15, 0.012, P(0, 1.665, zf + 0.002),
              RIGHT, UP, "chrome", font=FONT)
    for s in (1, -1):
        # The headlamp in its black bezel, and the indicator over it.
        x0, x1 = 0.72 * s, 1.06 * s
        lo, hi = min(x0, x1), max(x0, x1)
        box(shell, P(lo - 0.012, 1.05, zf - 0.01), P(hi + 0.012, 1.36,
                                                      zf + 0.012), "black")
        box(shell, P(lo, 1.07, zf), P(hi, 1.27, zf + 0.022), "lens")
        box(shell, P(lo, 1.29, zf), P(hi, 1.345, zf + 0.022), "amber")
        xm = 0.89 * s
        box(shell, P(xm - FINE / 2, 1.07, zf + 0.02),
            P(xm + FINE / 2, 1.27, zf + 0.028), "chrome")
    bumper(shell)
    for s in (1, -1):
        c = P(0.86 * s, 0.70, ZF + 0.13)
        part(body, f"fog_bezel{s}", torus(c, FORWARD, UP, 0.06,
                                          (0.012, 0.01), 24, 6), M["black"],
             levels=0)
        part(body, f"fog_lens{s}", loft([(c - FORWARD * 0.006, 0.058, 0.058),
                                         (c + FORWARD * 0.006, 0.052,
                                          0.052)], UP, sides=20),
             M["lens"], levels=0)
    plate(shell, P(0, plate_h, ZF + 0.132), RIGHT, FORWARD, registration)
    box(shell, P(-0.50, 0.60, ZF + 0.12), P(0.50, 0.64, ZF + 0.135),
        "black")


def bumper_path(h):
    xr, rc = 1.17, 0.14
    zf = ZF + 0.06
    half = [(xr, z) for z in (2.56, 2.75, zf - rc)]
    for a in range(1, 9):
        t = math.radians(90 * a / 9)
        half.append((xr - rc + rc * math.cos(t), zf - rc + rc * math.sin(t)))
    across = [(x, zf) for x in (xr - rc, 0.5, 0.0, -0.5, -(xr - rc))]
    return ([P(-x, h, z) for x, z in half + across] +
            [P(x, h, z) for x, z in reversed(half)])


def bumper(shell):
    """The steel bumper round the front, from arch to arch, its black
    rubbing strip, and the skid plate under it."""
    body = [(-0.05, -0.23), (0.045, -0.23), (0.062, -0.205), (0.068, -0.16),
            (0.068, 0.17), (0.06, 0.205), (0.04, 0.225), (-0.05, 0.225)]
    strip = [(0.060, -0.03), (0.078, -0.026), (0.084, -0.012),
             (0.084, 0.012), (0.078, 0.026), (0.060, 0.03)]
    sweep(shell, bumper_path(0.795), body, "bumper")
    sweep(shell, bumper_path(0.93), strip, "black")
    box(shell, P(-0.80, 0.50, ZF - 0.05), P(0.80, 0.57, ZF + 0.10), "frame")


def dashboard(body):
    part(body, "dash", prism([(1.36 - R, 2.80), (1.44 - R, 2.62),
                              (1.72 - R, 2.56), (H_BELT - R, 2.60),
                              (H_BELT - R, ZF - 0.02), (1.36 - R, ZF - 0.02)],
                             -X_IN, X_IN), M["dash"], levels=0, bevel=0.01)
    part(body, "binnacle", slab(P(SEAT, 1.83, 2.60), (0.22, 0.05, 0.08)),
         M["dash"], bevel=0.025)
    for dx in (-0.09, 0.09):
        c = P(SEAT + dx, 1.74, 2.555)
        part(body, f"dial{dx}", loft([(c + FORWARD * 0.004, 0.06, 0.06),
                                      (c, 0.058, 0.058)], UP, sides=16),
             M["gauge"], levels=0)
        part(body, f"dial_ring{dx}", torus(c - FORWARD * 0.003, FORWARD, UP,
                                           0.06, (0.006, 0.006), 20, 4),
             M["chrome"], levels=0)
    part(body, "tunnel", slab(P(0, 1.10, 2.30), (0.28, 0.10, 0.50)),
         M["mat"], bevel=0.04)
    part(body, "gear_lever", tube([P(0.20, 1.18, 2.10), P(0.22, 1.48, 2.02)],
                                  0.012, sides=6), M["black"], levels=0)
    part(body, "gear_knob", blob(P(0.22, 1.50, 2.02), (0.03, 0.03, 0.03),
                                 10, 6), M["black"])
    for s in (1, -1):
        part(body, f"visor{s}", slab(P(s * 0.50, H_EAVE - 0.05,
                                       zws(H_EAVE) - 0.12),
                                     (0.40, 0.01, 0.09)), M["headliner"],
             bevel=0.008)


# Underneath.

def chassis(shell, body, z_rear, tank_z=(-1.20, 0.95)):
    """The ladder frame, the axles on their leaf springs, the engine under
    the cab, the fuel tank on the left and the batteries and air tanks on
    the right, and the side guards between the axles."""
    for s in (1, -1):
        x0, x1 = 0.38 * s, 0.48 * s
        lo, hi = min(x0, x1), max(x0, x1)
        box(shell, P(lo, 0.80, z_rear + 0.05), P(hi, 1.06, ZF - 0.02),
            "frame")
        for zc in (AXLE, -AXLE):
            # The springs: leaves under the rail, the axle clamped under.
            for k in range(4):
                h = 0.74 - 0.035 * k
                half = 0.62 - 0.12 * k
                box(shell, P(lo + 0.005, h - 0.03, zc - half),
                    P(hi - 0.005, h, zc + half), "frame")
            box(shell, P(lo - 0.01, 0.55, zc - 0.09), P(hi + 0.01, 0.62,
                                                         zc + 0.09), "hub")
    for z in (z_rear + 0.12, -0.6, 0.4, 2.8):
        box(shell, P(-0.38, 0.84, z - 0.05), P(0.38, 1.02, z + 0.05),
            "frame")
    # The front axle's beam and the rear axle's housing with its
    # differential.
    part(body, "front_beam", slab(P(0, R - 0.02, AXLE), (0.86, 0.06, 0.05)),
         M["frame"], levels=0, bevel=0.012)
    part(body, "rear_axle", tube([P(-0.74, R, -AXLE), P(0.74, R, -AXLE)],
                                 0.075, sides=12), M["frame"], levels=0)
    part(body, "differential", blob(P(0, R, -AXLE + 0.02),
                                     (0.22, 0.22, 0.20), 12, 7), M["frame"])
    part(body, "prop_shaft", tube([P(0, 0.70, 1.20), P(0, 0.55, -AXLE + 0.2)],
                                  0.05, sides=8), M["drum"], levels=0)
    # The engine and gearbox under the cab.
    box(shell, P(-0.36, 0.62, 1.10), P(0.36, H_UNDER, 2.70), "under")
    box(shell, P(-0.62, 0.78, 2.72), P(0.62, H_UNDER + 0.3, 2.90), "under")
    # The tank, strapped to the left rail, and its filler.
    z0, z1 = tank_z
    part(body, "fuel_tank", slab(P(0.80, 0.80, (z0 + z1) / 2),
                                 (0.27, 0.22, (z1 - z0) / 2 - 0.05)),
         M["alu"], levels=1, bevel=0.06)
    for z in (z0 + 0.25, z1 - 0.25):
        part(body, f"tank_strap{z}", torus(P(0.80, 0.80, z), FORWARD, UP,
                                           0.255, (0.012, 0.03), 24, 4),
             M["black"], levels=0)
    part(body, "filler", loft([(P(0.86, 1.02, z1 - 0.35), 0.05, 0.05),
                               (P(0.86, 1.05, z1 - 0.35), 0.05, 0.05)], RIGHT,
                              sides=12), M["black"], levels=0)
    # The battery box and two air tanks on the right.
    box(shell, P(-1.02, 0.62, z1 - 0.70), P(-0.50, 1.02, z1 - 0.05),
        "black")
    for h in (0.68, 0.92):
        part(body, f"air_tank{h}", loft([(P(-0.75, h, z0 + 0.10), 0.10,
                                          0.10),
                                         (P(-0.75, h, z1 - 0.80), 0.10,
                                          0.10)], RIGHT, sides=12),
             M["frame"])
    # The side guards: two aluminium rails on black brackets.
    for s in (1, -1):
        for h in (0.55, 0.85):
            part(body, f"guard{s}{h}", slab(P(s * 1.17, h, (z0 + z1) / 2),
                                            (0.015, 0.05,
                                             (z1 - z0) / 2 + 0.05)),
                 M["alu"], levels=0, bevel=0.006)
        for z in (z0 + 0.1, (z0 + z1) / 2, z1 - 0.1):
            box(shell, P(s * 0.48, 0.52, z - 0.025), P(s * 1.16, 0.90,
                                                        z + 0.025), "black")
    # Mud flaps behind each wheel.
    for s in (1, -1):
        for zc, x0, x1 in ((AXLE, 0.88, 1.20), (-AXLE, 0.74, 1.33)):
            box(shell, P(s * x0, 0.18, zc - 0.64), P(s * x1, 1.02,
                                                     zc - 0.62), "rubber")


def rear_guards(shell, body, mat="black"):
    """The quarter-round mudguards over the rear twins."""
    for s in (1, -1):
        path = []
        for i in range(13):
            a = math.radians(20 + 140 * i / 12)
            path.append(P(s * TRACK, R + 0.60 * math.sin(a),
                          -AXLE - 0.60 * math.cos(a)))
        profile = [(-0.012, -0.31), (0.012, -0.31), (0.012, 0.31),
                   (-0.012, 0.31)]
        sweep(shell, path, profile, mat, up=RIGHT, smooth=False)


def rear_bar(shell, body, z, registration):
    """The underrun bar across the back, with the lamp clusters at its
    ends and the plate between them."""
    box(shell, P(-1.10, 0.42, z - 0.10), P(1.10, 0.60, z), "frame")
    for s in (1, -1):
        box(shell, P(s * 0.42, 0.58, z - 0.02), P(s * 0.48, 1.0, z + 0.4),
            "frame")
        lo, hi = sorted((0.66 * s, 1.08 * s))
        box(shell, P(lo - 0.01, 0.62, z - 0.03), P(hi + 0.01, 0.78, z + 0.05),
            "black")
        for (a, b), mat in (((0.0, 0.14), "amber"), ((0.14, 0.28), "tail_light"),
                            ((0.28, 0.42), "reverse")):
            u0, u1 = sorted((s * (1.08 - a), s * (1.08 - b)))
            box(shell, P(u0 + 0.008, 0.64, z - 0.04),
                P(u1 - 0.008, 0.76, z - 0.025), mat)
    plate(shell, P(0, 0.70, z - 0.04), -RIGHT, -FORWARD, registration)


# The wheels.

def tyre_profile(tw, grooves):
    """A closed (radius, outward) loop round a tyre's section: the bead,
    the sidewall bulging out, the shoulder, the tread cut by `grooves`
    circumferential grooves, and back."""
    side = [(0.290, tw - 0.02), (0.300, tw), (0.34, tw + 0.012),
            (0.39, tw + 0.016), (0.44, tw + 0.010), (0.472, tw - 0.010),
            (0.490, tw - 0.030), (0.4975, tw - 0.050)]
    tread = []
    a0, a1 = tw - 0.05, -(tw - 0.05)
    gw = 0.026
    cuts = [a0 + (a1 - a0) * (k + 1) / (grooves + 1) for k in range(grooves)]
    tread.append((0.500, a0 - 0.008))
    for c in cuts:
        tread += [(0.500, c + gw / 2), (0.478, c + gw / 2 - 0.003),
                  (0.478, c - gw / 2 + 0.003), (0.500, c - gw / 2)]
    tread.append((0.500, a1 + 0.008))
    inner = [(r, -a) for r, a in reversed(side)]
    return side + tread + inner + [(0.285, -(tw - 0.02)), (0.285, tw - 0.02)]


def tyre(shell, centre, tw, grooves, lugs=0):
    start = shell.mark()
    prof = tyre_profile(tw, grooves)
    lathe(shell, [(r, a + centre) for r, a in prof] +
          [(prof[0][0], prof[0][1] + centre)], "tyre", 72)
    shell.orient_closed(start)
    out = -RIGHT
    # Drive lugs across the tread, staggered in two rows.
    for k in range(lugs):
        for a0, a1, shift in ((-tw + 0.05, -0.012, 0.0),
                              (0.012, tw - 0.05, 0.5)):
            t0 = 2 * math.pi * (k + shift) / lugs
            t1 = t0 + 2 * math.pi * 0.55 / lugs
            pts = []
            for r in (0.497, 0.515):
                for a in (a0 + centre, a1 + centre):
                    for t in (t0, t1):
                        pts.append(out * a + UP * (r * math.cos(t)) +
                                   FORWARD * (r * math.sin(t)))
            start = shell.mark()
            for f in ((0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1),
                      (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)):
                shell.polygon([pts[i] for i in f], "tyre")
            shell.orient_closed(start)


def disc_wheel(shell, asm, rim, edge_in, edge_out, disc, hub_out, hub_mat,
               nuts_mat):
    """A steel disc wheel: its barrel from `edge_in` to `edge_out`
    (outward offsets), the disc at `disc` with eight hand holes, ten nuts,
    and the hub standing out to `hub_out`."""
    out = -RIGHT
    start = shell.mark()
    barrel = [(0.300, edge_out), (0.306, edge_out - 0.006),
              (0.300, edge_out - 0.016), (0.284, edge_out - 0.024),
              (0.278, edge_out - 0.04), (0.278, edge_in + 0.04),
              (0.284, edge_in + 0.024), (0.300, edge_in + 0.016),
              (0.306, edge_in + 0.006), (0.300, edge_in),
              (0.270, edge_in + 0.01), (0.270, edge_out - 0.01)]
    lathe(shell, barrel + [barrel[0]], rim, 72)
    shell.orient_closed(start)
    # The disc, dished a little, with its hand holes.
    r0, r1 = 0.272, 0.118

    def dish(r):
        return disc + (r0 - r) * 0.12

    holes = []
    for k in range(8):
        t = 2 * math.pi * (k + 0.5) / 8
        loop = []
        for i in range(16):
            u = 2 * math.pi * i / 16
            rr = 0.205 + 0.030 * math.cos(u)
            loop.append((rr, t + 0.17 * math.sin(u)))
        holes.append(loop)
    circles = [[(r, 2 * math.pi * i / 72) for i in range(72)]
               for r in (r0, r1)]
    flat = [[Vector((r * math.cos(t), r * math.sin(t), 0)) for r, t in lp]
            for lp in circles + holes]
    tris = geometry.tessellate_polygon(flat)
    allpts = [p for lp in flat for p in lp]

    def disc_point(p, back=0.0):
        r = math.hypot(p.x, p.y)
        return out * (dish(r) - back) + UP * p.x + FORWARD * p.y

    start = shell.mark()
    shell.mesh([disc_point(p) for p in allpts], tris, rim, smooth=True)
    shell.orient(start, lambda c: out)
    start = shell.mark()
    shell.mesh([disc_point(p, 0.008) for p in allpts], tris, rim,
               smooth=True)
    shell.orient(start, lambda c: -out)
    for loop in holes:
        ring = [Vector((r * math.cos(t), r * math.sin(t), 0))
                for r, t in loop]
        start = shell.mark()
        shell.grid([[disc_point(p) for p in ring],
                    [disc_point(p, 0.008) for p in ring]], rim, wrap=True)
        c = disc_point(sum(ring, Vector((0, 0, 0))) / len(ring))
        shell.orient(start, lambda q, c=c: c - q)
    # The hub, its flange, and the nuts round it.
    d = dish(r1)
    hub = [(0.0, hub_out), (0.055, hub_out), (0.07, hub_out - 0.015),
           (0.08, d + 0.04), (0.125, d + 0.02), (0.125, d - 0.01),
           (0.0, d - 0.01)]
    start = shell.mark()
    lathe(shell, hub + [hub[0]], hub_mat, 32)
    shell.orient_closed(start)
    for k in range(10):
        t = 2 * math.pi * k / 10
        c = out * (d + 0.02) + UP * (0.10 * math.cos(t)) + \
            FORWARD * (0.10 * math.sin(t))
        part(asm, f"nut{k}", loft([(c, 0.016, 0.016),
                                   (c + out * 0.026, 0.016, 0.016),
                                   (c + out * 0.032, 0.010, 0.010)],
                                  UP, sides=6), M[nuts_mat], levels=0)
    # The brake drum behind.
    start = shell.mark()
    lathe(shell, [(0.0, d - 0.012), (0.23, d - 0.012), (0.24, d - 0.03),
                  (0.24, edge_in), (0.0, edge_in), (0.0, d - 0.012)],
          "drum", 40)
    shell.orient_closed(start)


def wheels(coll, rim, hub="hub", nuts="chrome", rear_lugs=0):
    """The right front wheel, a single, and the right rear pair, twins;
    each exports about its axle with its face toward -x, and the
    left-hand ones only display them."""
    first = assembly("wheel", coll, P(-TRACK, R, AXLE), mesh="wheel",
                     point="wheel_fr")
    shell = Shell()
    tyre(shell, 0.0, TYRE, 4)
    disc_wheel(shell, first, rim, -0.135, 0.135, 0.03, 0.125, hub, nuts)
    shell.build(first, "wheel_parts")
    copy_wheel(coll, first, "wheel_fl", P(TRACK, R, AXLE))

    rear = assembly("wheel_rear", coll, P(-TRACK, R, -AXLE),
                    mesh="wheel_rear", point="wheel_rr")
    shell = Shell()
    for c in (-TWIN, TWIN):
        tyre(shell, c, TYRE_R, 3 if not rear_lugs else 0, rear_lugs)
    disc_wheel(shell, rear, rim, -TWIN - 0.12, TWIN + 0.12, 0.02, 0.13,
               hub, nuts)
    shell.build(rear, "wheel_parts")
    copy_wheel(coll, rear, "wheel_rl", P(TRACK, R, -AXLE))


def copy_wheel(coll, first, name, at):
    other = assembly(name, coll, at, point=name)
    if at.x > 0:
        other.rotation_euler = (0, 0, math.pi)
    for child in first.children:
        dup = child.copy()
        coll.objects.link(dup)
        dup.parent = other


# Inside.

def seats(coll):
    """Two sprung high-backed seats, the pedals, and the floor's mats."""
    s_asm = assembly("seats", coll, V((0, 0, 0)), mesh="seats")
    back = (UP - FORWARD * 0.14).normalized()
    out = RIGHT.cross(back)
    for s in (-1, 1):
        x = SEAT * s
        part(s_asm, f"cushion{s}", slab(P(x, SEAT_H - 0.06, SEAT_Z),
                                        (0.25, 0.06, 0.25)), M["seat"],
             bevel=0.04)
        part(s_asm, f"cushion_insert{s}", slab(P(x, SEAT_H + 0.001, SEAT_Z),
                                               (0.13, 0.004, 0.19)),
             M["seat_insert"], bevel=0.003)
        part(s_asm, f"back{s}", slab(P(x, SEAT_H + 0.40, SEAT_Z - 0.28),
                                     (0.25, 0.38, 0.07),
                                     axes=(RIGHT, back, out)), M["seat"],
             bevel=0.04)
        part(s_asm, f"back_insert{s}", slab(
            P(x, SEAT_H + 0.40, SEAT_Z - 0.28) + out * 0.07,
            (0.13, 0.27, 0.004), axes=(RIGHT, back, out)),
             M["seat_insert"], bevel=0.003)
        part(s_asm, f"suspension{s}", merge(
            slab(P(x, 1.19, SEAT_Z), (0.17, 0.10, 0.18)),
            slab(P(x, 1.06, SEAT_Z), (0.21, 0.03, 0.22))), M["black"],
             levels=0, bevel=0.01)
    for dx, w in ((0.13, 0.04), (0.04, 0.04), (-0.08, 0.03)):
        x = SEAT + dx
        part(s_asm, f"pedal{dx}", slab(P(x, 1.12, 2.42), (w, 0.05, 0.008),
                                       axes=(RIGHT, (UP - FORWARD * 0.6)
                                             .normalized(),
                                             (FORWARD + UP * 0.6)
                                             .normalized())),
             M["rubber"], levels=0, bevel=0.004)


def steering(coll):
    hub = STEERING_HUB
    column = assembly("column", coll, V((0, 0, 0)), mesh="column")
    part(column, "shaft", tube([hub + COLUMN * 0.04, hub + COLUMN * 0.42],
                               0.03, sides=8), M["black"], levels=0)
    part(column, "shroud", loft([(hub + COLUMN * 0.08, 0.07, 0.06),
                                 (hub + COLUMN * 0.30, 0.07, 0.07)],
                                RIGHT, sides=8), M["dash"])
    w = assembly("steering_wheel", coll, hub, mesh="steering_wheel",
                 point="steering_hub")
    o = V((0, 0, 0))
    radius = STEERING_RADIUS
    part(w, "rim", torus(o, COLUMN, RIGHT, radius, (0.018, 0.018), 32, 8),
         M["dash"])
    down = RIGHT.cross(COLUMN).normalized()
    spokes = []
    for a in (0, 180, 90):
        t = math.radians(a)
        d = RIGHT * math.cos(t) + down * math.sin(t)
        spokes.append(tube([COLUMN * 0.04 + d * 0.06, d * (radius - 0.01)],
                           0.014, sides=6))
    part(w, "spokes", merge(*spokes), M["dash"], levels=0)
    part(w, "boss", loft([(COLUMN * 0.07, 0.07, 0.07),
                          (COLUMN * 0.02, 0.075, 0.075),
                          (COLUMN * 0.005, 0.05, 0.05)], RIGHT, sides=12),
         M["dash"], levels=0)
    assembly("steering_column", coll, hub + COLUMN, point="steering_column")
    assembly("grip_left", coll, hub + RIGHT * radius, point="grip_left")
    assembly("grip_right", coll, hub - RIGHT * radius, point="grip_right")


def glass(coll):
    g = assembly("glass", coll, V((0, 0, 0)), mesh="glass")
    shell = Shell()
    rows = []
    for i in range(7):
        h = H_BELT + 0.006 + (H_EAVE - H_BELT - 0.006) * i / 6
        xe = xs(h) - 0.02
        rows.append([P(xe * (2 * j / 8 - 1), h, zws(h) - 0.006)
                     for j in range(9)])
    start = shell.mark()
    shell.grid(rows, "glass")
    shell.orient(start, lambda c: WS_NORMAL)
    for s in (1, -1):
        top, low = H_EAVE - 0.006, H_BELT + 0.006
        pts = [P(s * (xs(h) - 0.006), h, z) for z, h in
               ((Z_DOOR + 0.02, low), (zws(low) - 0.03, low),
                (zws(top) - 0.03, top), (Z_DOOR + 0.02, top))]
        start = shell.mark()
        shell.polygon(pts, "glass")
        shell.orient(start, lambda c, s=s: V((s, 0, 0)))
    shell.build(g, "glass_panes")


def points(coll):
    assembly("seat_driver", coll, P(SEAT, SEAT_H, SEAT_Z),
             point="seat_driver")
    assembly("seat_passenger", coll, P(-SEAT, SEAT_H, SEAT_Z),
             point="seat_passenger")
    for s in (1, -1):
        side = "left" if s > 0 else "right"
        tag = "l" if s > 0 else "r"
        assembly(f"pedal_{side}", coll, P(SEAT + 0.11 * s, 1.06, 2.34),
                 point=f"pedal_{side}")
        assembly(f"footrest_{side}", coll, P(-SEAT + 0.11 * s, 1.06, 2.34),
                 point=f"footrest_{side}")
        assembly(f"headlight_{tag}", coll, P(0.89 * s, 1.17, ZF + 0.03),
                 point=f"headlight_{tag}")
