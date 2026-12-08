"""Builds models/nasa_shuttle.blend: the Space Shuttle orbiter Discovery
(OV-103) at 0.45 scale, as she flew after her 1990s refit -- the NASA
insignia on her left wing, the flag and USA on her right, the insignia,
her name, and the flag along the fuselage.

    Blender -b --factory-startup --python tools/figure/nasa_shuttle.py

She is built like the police car (tools/figure/police_car.py): the
fuselage lofted from cross sections every few centimetres
(tools/figure/bodywork.py), each run of a section a band of its own -- the
flat black belly, the rolled chine, the side, the crown -- so the edge
where the black heat shield meets the white stays crisp; the wings and
the fin lofted the same way from airfoil sections along their span, the
wings' leading edges grey carbon. The cockpit windows, the black mask
round them, the tile seams, the gear doors, the hatch, the thruster
ports, and the markings are laid on the skin. Seams and fine lines are no
narrower than shapes.finest of the chase camera's 22.5 m, or they crawl.

Moving parts are assemblies of their own, each in the frame of its hinge:
the payload bay doors (about the sills), the Canadarm's two booms
(shoulder and elbow), the split rudder's halves and the elevons (about
their hinge lines, each given by two points), the nose and main gear legs
(about their trunnions), and the gear doors. Points mark the hinges, the
main and OMS engines' throats and exits, the thrusters, the lights, and
the bay's floodlights, for the game to place plumes and glows by.

The frame is the game's -- x to the commander's left, y up, z forward --
with the origin on the centre line on the ground, ahead of the main
wheels, where the flight model (mov::FlightProfile::nasa_shuttle) has her
gear touch down.

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import V, RIGHT, UP, FORWARD, assembly, finest  # noqa: E402
from bodywork import (M, Shell, box, end_samples,  # noqa: E402
                      make_material, mirrored, rounded_rect, samples,
                      smoothstep, sweep, text)
import bodywork  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "nasa_shuttle.blend")
FONT = os.path.join(ROOT, "fonts", "Geomini-SemiBold.ttf")
# Seams and fine lines, at the chase camera's 22.5 m.
FINE = finest(22.5)

# The fuselage, metres.
W = 1.20            # half its width
Y_BELLY = 1.05      # the flat belly over the ground
Y_SILL = 2.55       # the sill longerons, where the bay doors hinge
Y_TIP = 1.80        # the nose cap's centre
Z_TIP = 8.65        # the nose
Z_CAP = 8.22        # where the grey carbon nose cap begins
Z_BAY_F = 2.80      # the payload bay's forward bulkhead
Z_BAY_A = -3.90     # its aft bulkhead
Z_BASE = -6.75      # the aft fuselage's base
Y_FLOOR = 1.48      # the bay's floor
RAIL = 0.07         # the sill's width
H_BLACK = 1.74      # where the black tiles end on the sides
DOOR_T = 0.06       # the bay doors' thickness

# The wing: its leading edge from the glove to the crank to the tip, the
# elevons' hinge line, and the trailing edge, straight across.
WING_ROOT = 1.00    # the innermost section, inside the fuselage
GLOVE = (W, 4.00)   # (x, z) of the leading edge where it leaves the side
CRANK = (1.95, -0.80)
TIP = (5.35, -4.15)
Z_HINGE = -4.85
Z_TE = -5.45
DIHEDRAL = 0.06     # the wing's rise outward, per metre
ELEVON_IN = W + 0.03

# The fin: leading edge swept 45 degrees, the rudder hinged 62% back.
FIN_ROOT, FIN_TOP = 3.55, 7.25
FIN_LE = -4.05      # the leading edge's z at the root
FIN_CHORD = (3.00, 1.20)
RUDDER_C = 0.62
RUDDER_LO, RUDDER_HI = 3.85, 7.10

# The gear: the trunnions the legs swing from, and the wheels.
NOSE_GEAR = V((0.0, 1.10, 5.15))
MAIN_GEAR = V((2.45, 1.16, -2.20))
NOSE_WHEEL = 0.20
MAIN_WHEEL = 0.30

# The Canadarm, stowed along the left sill.
SHOULDER = V((0.93, Y_SILL + 0.07, 2.55))
UPPER_BOOM = 2.40
LOWER_BOOM = 2.60

# The main engines: (name, throat, pitch up, yaw out), and the OMS pods'.
SSME = (("ssme_top", V((0.0, 2.95, Z_BASE)), 0.17, 0.0),
        ("ssme_l", V((0.62, 1.86, Z_BASE)), 0.09, 0.06),
        ("ssme_r", V((-0.62, 1.86, Z_BASE)), 0.09, -0.06))
BELL = 1.35
OMS_X, OMS_Y = 0.80, 3.42
Z_POD = (-3.95, -6.85)

MATERIALS = {
    # The white tiles and blankets of the upper surfaces are matte.
    "white": dict(colour=(0.90, 0.895, 0.87), roughness=0.78),
    "blanket": dict(colour=(0.93, 0.925, 0.90), roughness=0.86),
    "black": dict(colour=(0.095, 0.10, 0.11), roughness=0.84),
    "rcc": dict(colour=(0.34, 0.345, 0.36), roughness=0.62),
    # Seams: at the chase camera's distance a gap between tiles or panels
    # is a shade off the tiles round it more than a line.
    "seam_white": dict(colour=(0.68, 0.68, 0.66), roughness=0.9),
    "seam_black": dict(colour=(0.21, 0.21, 0.22), roughness=0.9),
    "glass": dict(colour=(0.17, 0.21, 0.26), metallic=0.6,
                  roughness=0.05, coat=1.0),
    "liner": dict(colour=(0.80, 0.80, 0.78), roughness=0.85),
    "bulkhead": dict(colour=(0.60, 0.61, 0.61), roughness=0.7),
    "radiator": dict(colour=(0.86, 0.88, 0.90), metallic=0.55,
                     roughness=0.22),
    "silver": dict(colour=(0.76, 0.78, 0.81), metallic=0.9,
                   roughness=0.3),
    "kapton": dict(colour=(0.86, 0.63, 0.18), metallic=0.8,
                   roughness=0.34),
    "solar": dict(colour=(0.08, 0.14, 0.32), metallic=0.4,
                  roughness=0.2, coat=0.6),
    "bell": dict(colour=(0.50, 0.51, 0.53), metallic=0.8, roughness=0.42),
    "bell_band": dict(colour=(0.30, 0.31, 0.33), metallic=0.8,
                      roughness=0.5),
    "soot": dict(colour=(0.08, 0.075, 0.07), roughness=0.9),
    "base": dict(colour=(0.52, 0.525, 0.53), roughness=0.85),
    "strut": dict(colour=(0.80, 0.82, 0.85), metallic=1.0, roughness=0.2),
    "well": dict(colour=(0.42, 0.44, 0.46), metallic=0.4, roughness=0.6),
    "tyre": dict(colour=(0.06, 0.06, 0.065), roughness=0.92),
    "hub": dict(colour=(0.62, 0.64, 0.66), metallic=0.8, roughness=0.35),
    "blue": dict(colour=(0.05, 0.20, 0.55), roughness=0.6),
    "red": dict(colour=(0.80, 0.12, 0.11), roughness=0.6),
    "decal": dict(colour=(0.96, 0.96, 0.95), roughness=0.6),
    "port": dict(colour=(1.0, 0.16, 0.10), roughness=0.1,
                 transmission=0.5, emission=0.6, unlit=True),
    "starboard": dict(colour=(0.20, 1.0, 0.40), roughness=0.1,
                      transmission=0.5, emission=0.6, unlit=True),
    "lens": dict(colour=(1.0, 0.96, 0.86), roughness=0.05,
                 transmission=0.6, emission=0.6, unlit=True),
}


def clamp(x, lo=0.0, hi=1.0):
    return max(lo, min(hi, x))


def ellipse_falloff(z, z0, z1):
    """1 before z0, falling along a quarter ellipse to 0 at z1."""
    t = clamp((z - z0) / (z1 - z0))
    return math.sqrt(max(0.0, 1.0 - t * t))


def pchip(points, x):
    """Monotone cubic interpolation through (x, y) `points`."""
    xs = [p[0] for p in points]
    ys = [p[1] for p in points]
    if x <= xs[0]:
        return ys[0]
    if x >= xs[-1]:
        return ys[-1]
    n = len(points)
    d = [(ys[i + 1] - ys[i]) / (xs[i + 1] - xs[i]) for i in range(n - 1)]
    m = [d[0]] + [0.0] * (n - 2) + [d[-1]]
    for i in range(1, n - 1):
        if d[i - 1] * d[i] > 0:
            m[i] = 2 / (1 / d[i - 1] + 1 / d[i])
    i = max(k for k in range(n - 1) if xs[k] <= x)
    h = xs[i + 1] - xs[i]
    t = (x - xs[i]) / h
    return (ys[i] * (2 * t ** 3 - 3 * t ** 2 + 1) +
            h * m[i] * (t ** 3 - 2 * t ** 2 + t) +
            ys[i + 1] * (-2 * t ** 3 + 3 * t ** 2) +
            h * m[i + 1] * (t ** 3 - t ** 2))


def cosine(n, c0=0.0, c1=1.0):
    """n + 1 fractions from c0 to c1, crowded toward both ends."""
    return [c0 + (c1 - c0) * (1 - math.cos(math.pi * i / n)) / 2
            for i in range(n + 1)]


# The fuselage's sections, as functions of the distance z along it.

def half_width(z):
    w = W + 0.03 * smoothstep(-5.4, Z_BASE, z)
    return w * ellipse_falloff(z, 5.0, Z_TIP)


def belly(z):
    return Y_TIP - (Y_TIP - Y_BELLY) * ellipse_falloff(z, 5.6, Z_TIP)


def sill(z):
    return Y_TIP + (Y_SILL - Y_TIP) * ellipse_falloff(z, 5.2, Z_TIP)


TOP_LINE = ((-7.0, 3.58), (Z_BAY_A, 3.70), (Z_BAY_F, 3.72), (3.30, 3.86),
            (4.45, 3.88), (4.78, 3.80), (5.55, 3.18))


def crown(z):
    """The top of the section: the aft fuselage, the bay doors, the crew
    cabin's roof, the windscreen's slope, and the nose over the cap."""
    if z <= 5.55:
        return pchip(TOP_LINE, z)
    return Y_TIP + (3.18 - Y_TIP) * ellipse_falloff(z, 5.55, Z_TIP)


def chine_radius(z):
    return min(0.25, 0.45 * (sill(z) - belly(z)), 0.45 * half_width(z))


def black_line(z):
    """The edge of the black tiles on the side, rising round the nose."""
    lo = belly(z) + chine_radius(z)
    h = H_BLACK + (sill(z) - H_BLACK) * smoothstep(5.0, 7.4, z)
    return max(lo, min(sill(z), h))


SQUARENESS = 2.6    # the crown's superellipse


def run_point(z, run, s):
    """The point (x, y) a fraction s along a run of the half section at
    z, which goes from the belly's centre round to the crown's."""
    w, yb, rc = half_width(z), belly(z), chine_radius(z)
    ys, yt, hb = sill(z), crown(z), black_line(z)
    if run == "belly":
        return (s * (w - rc), yb)
    if run == "chine":
        a = math.radians(-90 + 90 * s)
        return (w - rc + rc * math.cos(a), yb + rc + rc * math.sin(a))
    if run == "side_lo":
        return (w, yb + rc + s * (hb - yb - rc))
    if run == "side":
        return (w, hb + s * (ys - hb))
    if run == "top":
        t = math.radians(90 * s)
        e = 2 / SQUARENESS
        return (w * math.cos(t) ** e, ys + (yt - ys) * math.sin(t) ** e)
    raise ValueError(run)


RUNS = (("belly", 7), ("chine", 6), ("side_lo", 3), ("side", 5),
        ("top", 18))


def closed_half(z):
    pts, tags = [], []
    for run, n in RUNS:
        for i in range(n):
            pts.append(run_point(z, run, i / n))
            tags.append(run)
    pts.append(run_point(z, "top", 1.0))
    return pts, tags


def bay_half(z):
    """The open U of the payload bay: the outside up to the sill, then
    the sill's top, the wall inside it, and the floor."""
    pts, tags = [], []
    for run, n in RUNS[:-1]:
        for i in range(n):
            pts.append(run_point(z, run, i / n))
            tags.append(run)
    w = half_width(z)
    for p, tag in (((w, Y_SILL), "rail"), ((w - RAIL, Y_SILL), "wall"),
                   ((w - RAIL, Y_FLOOR + 0.12), "wall"),
                   ((w - RAIL - 0.12, Y_FLOOR), "floor"),
                   ((0.6, Y_FLOOR), "floor")):
        pts.append(p)
        tags.append(tag)
    pts.append((0.0, Y_FLOOR))
    return pts, tags


def surface(side, z, run, s, lift=0.0):
    """The point on the fuselage's skin at (z, run, s), on the left
    (side 1) or the right (side -1), lifted out along its normal."""
    x, y = run_point(z, run, s)
    e = 1e-3
    x0, y0 = run_point(z, run, max(0.0, s - e))
    x1, y1 = run_point(z, run, min(1.0, s + e))
    flat = V((y1 - y0, -(x1 - x0), 0.0))
    if flat.length < 1e-9:
        flat = V((0.0, 1.0 if y > Y_TIP else -1.0, 0.0))
    flat.normalize()
    # Along z the skin leans too: round the nose and down the windscreen.
    xa, ya = run_point(z + 0.01, run, s)
    xb, yb = run_point(z - 0.01, run, s)
    t_z = V((xa - xb, ya - yb, 0.02)).normalized()
    t_s = V((x1 - x0, y1 - y0, 0.0))
    n = flat
    if t_s.length > 1e-9:
        n = t_z.cross(t_s).normalized()
        if n.dot(flat) < 0:
            n = -n
    p = V((x, y, z)) + n * lift
    return V((side * p.x, p.y, p.z))


def run_length(z, run):
    pts = [run_point(z, run, i / 24) for i in range(25)]
    return sum(math.hypot(b[0] - a[0], b[1] - a[1])
               for a, b in zip(pts, pts[1:]))


def outward(c):
    """Away from the fuselage's spine, or from the nose's centre."""
    if c.z < 7.4:
        return V((c.x, c.y - 2.3, 0.0))
    return V((c.x, c.y - Y_TIP, c.z - 6.5))


def patch(shell, side, run, z0, z1, s0, s1, mat, lift, nz=None, ns=None):
    """A patch of skin over z0..z1 and s0..s1 of a run, lifted off it."""
    nz = nz or max(1, int(abs(z1 - z0) / 0.08) + 1)
    ns = ns or max(1, int(abs(s1 - s0) * run_length((z0 + z1) / 2, run) /
                          0.08) + 1)
    rows = [[surface(side, z0 + (z1 - z0) * i / nz, run,
                     s0 + (s1 - s0) * j / ns, lift) for j in range(ns + 1)]
            for i in range(nz + 1)]
    start = shell.mark()
    shell.grid(rows, mat)
    shell.orient(start, outward)


def seam_z(shell, side, run, z, s0, s1, mat, lift=0.003):
    """A seam round the section at z, across s0..s1 of a run."""
    patch(shell, side, run, z - FINE / 2, z + FINE / 2, s0, s1, mat, lift,
          nz=1)


def seam_s(shell, side, run, s, z0, z1, mat, lift=0.003):
    """A seam along the fuselage at a fixed s of a run."""
    ds = FINE / 2 / max(0.05, run_length((z0 + z1) / 2, run))
    patch(shell, side, run, z0, z1, s - ds, s + ds, mat, lift, ns=1)


# Airfoils: the wings, the fin, and their moving surfaces.

def naca(c):
    """A NACA four-digit half thickness, 1 at its peak at 30% chord."""
    c = max(c, 0.0)
    y = (0.2969 * math.sqrt(c) - 0.1260 * c - 0.3516 * c * c +
         0.2843 * c ** 3 - 0.1036 * c ** 4)
    return y / 0.150


def foil_ring(at, c0, c1, n, tag):
    """A closed section through an airfoil between chord fractions c0 and
    c1: one skin aft to fore, the other fore to aft, and the faces across
    at c0 (past the leading edge) and c1. at(c, upper) gives its (a, b)
    and tag(c, upper) names each run of the skin."""
    cs = cosine(n, c0, c1)
    pts, tags = [], []
    for c in reversed(cs):
        pts.append(at(c, False))
        tags.append(tag(c, False))
    if c0 > 0:
        tags[-1] = "face"
    for c in (cs if c0 > 0 else cs[1:]):
        pts.append(at(c, True))
        tags.append(tag(c, True))
    tags[-1] = "face"
    return pts, tags


def wing_le(x):
    if x <= GLOVE[0]:
        return GLOVE[1] + (GLOVE[0] - x) * (GLOVE[1] - CRANK[1]) / \
            (CRANK[0] - GLOVE[0])
    if x <= CRANK[0]:
        t = (x - GLOVE[0]) / (CRANK[0] - GLOVE[0])
        return GLOVE[1] + (CRANK[1] - GLOVE[1]) * t
    t = (x - CRANK[0]) / (TIP[0] - CRANK[0])
    return CRANK[1] + (TIP[1] - CRANK[1]) * t


def wing_chord(x):
    return wing_le(x) - Z_TE


def wing_base(x):
    """The wing's lower surface, rising outward."""
    return Y_BELLY + 0.02 + DIHEDRAL * max(0.0, x - W)


def wing_ratio(x):
    """Thickness over chord, the thin outer wing's chord short."""
    return 0.078 + 0.040 * clamp((x - W) / (TIP[0] - W))


def wing_surface(x, c, upper):
    """(z, y) of the wing's skin a fraction c back along its chord."""
    chord = wing_chord(x)
    t = wing_ratio(x) * chord
    n = naca(c)
    z = wing_le(x) - c * chord
    if upper:
        return z, wing_base(x) + 0.12 * t + 0.88 * t * n
    return z, wing_base(x) + 0.12 * t - 0.12 * t * n


def wing_hinge(x):
    return (wing_le(x) - Z_HINGE) / wing_chord(x)


def wing_point(side, x, z, upper, lift=0.0):
    """The point on the wing's upper or lower skin over (x, z)."""
    c = clamp((wing_le(x) - z) / wing_chord(x))
    _, y = wing_surface(x, c, upper)
    return V((side * x, y + (lift if upper else -lift), z))


def wing_tag(c, upper):
    if c < 0.035:
        return "le"
    if upper and c < 0.08:
        return "glove"
    return "upper" if upper else "lower"


WING_PAINT = {"le": "rcc", "glove": "black", "upper": "white",
              "lower": "black", "face": "black"}


def fin_le(y):
    return FIN_LE - (y - FIN_ROOT)


def fin_chord(y):
    t = (y - FIN_ROOT) / (FIN_TOP - FIN_ROOT)
    return FIN_CHORD[0] + (FIN_CHORD[1] - FIN_CHORD[0]) * t


def fin_surface(y, c, left):
    """(z, x) of the fin's skin a fraction c back along its chord."""
    t = 0.055 * fin_chord(y) * naca(c)
    return fin_le(y) - c * fin_chord(y), (t if left else -t)


def fin_hinge(y):
    return V((0.0, y, fin_le(y) - RUDDER_C * fin_chord(y)))


def fin_tag(c, upper):
    return "le" if c < 0.03 else "skin"


FIN_PAINT = {"le": "black", "skin": "white", "face": "white"}


def loft_along(shell, stations, ring, paint, place, caps):
    """Lofts the closed rings ring(station) -- ((a, b) points, tags) --
    through `stations`, each placed in the model by place(a, b, station),
    each run of tags a band of its own."""
    _, tags = ring(stations[0])
    bodywork.body_loft(shell, stations, lambda s: ring(s)[0], tags,
                       lambda tag, s: paint[tag], 0.0, caps=caps,
                       warp=lambda p: place(p.x, p.y, p.z))


# Shapes of revolution, sweeps, and decals.

def revolve(shell, profile, centre, axis, mats, segments=24, ref=None):
    """Revolves the closed `profile` of (radius, distance along axis)
    pairs about `axis` through `centre`; mats(i) names the band from
    profile point i to the next."""
    axis = axis.normalized()
    ref = ref or (UP if abs(axis.dot(UP)) < 0.9 else RIGHT)
    u = (ref - axis * ref.dot(axis)).normalized()
    v = axis.cross(u)
    start = shell.mark()
    rows = []
    for r, a in list(profile) + [profile[0]]:
        rows.append([centre + axis * a +
                     (u * math.cos(t) + v * math.sin(t)) * r
                     for t in (2 * math.pi * k / segments
                               for k in range(segments))])
    shell.grid(rows, lambda i, j: mats(i) if callable(mats) else mats,
               wrap=True)
    shell.orient_closed(start)


def cylinder(shell, a, b, r, mat, segments=16):
    axis = b - a
    revolve(shell, [(0.0, 0.0), (r, 0.0), (r, axis.length),
                    (0.0, axis.length)], a, axis, mat, segments)


def rod(shell, a, b, r, mat, sides=10):
    """A round rod from a to b."""
    d = (b - a).normalized()
    up = UP if abs(d.dot(UP)) < 0.9 else FORWARD
    sweep(shell, [a, b], [(r * math.cos(2 * math.pi * k / sides),
                           r * math.sin(2 * math.pi * k / sides))
                          for k in range(sides)], mat, up=up)


def decal(shell, place, outline, mat, d, out, rings=4):
    """The star-shaped `outline` of (u, v) points, laid through place(u,
    v, d) on a surface, in rings round its centre so it follows the
    surface's curve; its face turned toward `out`."""
    cu = sum(p[0] for p in outline) / len(outline)
    cv = sum(p[1] for p in outline) / len(outline)
    rows = [[place(cu + (u - cu) * k / rings, cv + (v - cv) * k / rings, d)
             for u, v in outline] for k in range(rings + 1)]
    start = shell.mark()
    shell.grid(rows, mat, wrap=True)
    shell.orient(start, lambda c: out)


def stripe(shell, place, u0, u1, v0, v1, mat, d, out, step=0.12):
    """A rectangle laid through place, cut finely enough to follow."""
    nu = max(1, int(abs(u1 - u0) / step) + 1)
    nv = max(1, int(abs(v1 - v0) / step) + 1)
    rows = [[place(u0 + (u1 - u0) * i / nu, v0 + (v1 - v0) * j / nv, d)
             for j in range(nv + 1)] for i in range(nu + 1)]
    start = shell.mark()
    shell.grid(rows, mat)
    shell.orient(start, lambda c: out)


def ring_band(shell, place, cu, cv, a, b, width, tilt, mat, d, out,
              n=40):
    """An elliptical band, its outer radii a and b, turned by tilt."""
    rows = []
    for k in (0.0, 1.0):
        row = []
        for i in range(n):
            t = 2 * math.pi * i / n
            ea, eb = a - width * k, b - width * k
            u, v = ea * math.cos(t), eb * math.sin(t)
            row.append(place(cu + u * math.cos(tilt) - v * math.sin(tilt),
                             cv + u * math.sin(tilt) + v * math.cos(tilt),
                             d))
        rows.append(row)
    start = shell.mark()
    shell.grid(rows, mat, wrap=True)
    shell.orient(start, lambda c: out)


def conformed(shell, body, size, place, mat, d, depth=0.002):
    """Sets `body` in Geomini through place(along, up, out)."""
    verts, faces = text(body, size, depth, font=FONT, resolution=4)
    shell.mesh([place(v.x, v.y, d + v.z + depth / 2) for v in verts],
               faces, mat)


def meatball(shell, place, cu, cv, r, out):
    """The NASA insignia: the blue disc, the white orbit, the red vector
    through it, and NASA across it. Its stars are finer than the chase
    camera holds."""
    decal(shell, place, [(cu + r * math.cos(2 * math.pi * k / 40),
                          cv + r * math.sin(2 * math.pi * k / 40))
                         for k in range(40)], "blue", 0.004, out)
    ring_band(shell, place, cu, cv, 0.98 * r, 0.40 * r, max(FINE, 0.07 * r),
              math.radians(-18), "decal", 0.007, out)
    for tri in (((-1.12, -0.55), (0.85, 0.62), (-0.15, -0.05)),
                ((0.85, 0.62), (0.18, -0.74), (-0.15, -0.05))):
        decal(shell, place, [(cu + u * r, cv + v * r) for u, v in tri],
              "red", 0.010, out, rings=2)
    conformed(shell, "NASA", 0.50 * r,
              lambda u, v, d: place(cu + u, cv + v, d), "decal", 0.012)


def flag(shell, place, u0, u1, v0, v1, out, hoist):
    """The flag of the United States over u0..u1 (the fly toward u1 when
    hoist is 1) and v0..v1, its canton plain blue."""
    h = (v1 - v0) / 13
    for k in range(13):
        stripe(shell, place, u0, u1, v1 - h * (k + 1), v1 - h * k,
               "red" if k % 2 == 0 else "decal", 0.004, out)
    w = 0.40 * (u1 - u0)
    cu0, cu1 = (u0, u0 + w) if hoist > 0 else (u1 - w, u1)
    stripe(shell, place, cu0, cu1, v1 - 7 * h, v1, "blue", 0.007, out)


def plate(shell, outer_rows, inner_rows, out_mat, in_mat, edge_mat, out_of):
    """A closed plate between two grids of the same points, out_of(c) the
    outward direction of its broad face."""
    start = shell.mark()
    shell.grid(outer_rows, out_mat)
    shell.orient(start, out_of)
    start = shell.mark()
    shell.grid(inner_rows, in_mat)
    shell.orient(start, lambda c: -out_of(c))
    loop_o = (outer_rows[0] + [r[-1] for r in outer_rows[1:]] +
              list(reversed(outer_rows[-1][:-1])) +
              [r[0] for r in reversed(outer_rows[1:-1])])
    loop_i = (inner_rows[0] + [r[-1] for r in inner_rows[1:]] +
              list(reversed(inner_rows[-1][:-1])) +
              [r[0] for r in reversed(inner_rows[1:-1])])
    centre = sum(loop_o, V((0, 0, 0))) / len(loop_o)
    start = shell.mark()
    shell.grid([loop_o, loop_i], edge_mat, wrap=True)
    shell.orient(start, lambda c: c - centre)


def wing_strip(shell, side, path, mat, upper, lift=0.003, width=FINE):
    """A strip `width` wide along `path`, (x, z) pairs, laid on a wing."""
    rows = []
    for i, (x, z) in enumerate(path):
        a = path[max(0, i - 1)]
        b = path[min(len(path) - 1, i + 1)]
        dx, dz = b[0] - a[0], b[1] - a[1]
        length = math.hypot(dx, dz)
        nx, nz = -dz / length * width / 2, dx / length * width / 2
        rows.append([wing_point(side, x + nx, z + nz, upper, lift),
                     wing_point(side, x - nx, z - nz, upper, lift)])
    start = shell.mark()
    shell.grid(rows, mat)
    shell.orient(start, lambda c: UP if upper else -UP)


def line(a, b, step=0.1):
    n = max(1, int(math.hypot(b[0] - a[0], b[1] - a[1]) / step))
    return [(a[0] + (b[0] - a[0]) * i / n, a[1] + (b[1] - a[1]) * i / n)
            for i in range(n + 1)]


def side_place(side, z0, h0, lift=0.002):
    """Places a decal on the fuselage's flat side: u along it toward the
    tail as read from beside it, v up, d out of the skin."""
    def place(u, v, d):
        return V((side * (W + lift + d), h0 + v, z0 - side * u))
    return place


def wing_place(side, x0, z0, lift=0.002):
    """Places a decal on a wing's top, read from above with the nose up."""
    def place(u, v, d):
        return wing_point(side, x0 - side * u, z0 + v, True, lift + d)
    return place


# Building.

def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    coll = bpy.data.collections.new("nasa_shuttle")
    scene.collection.children.link(coll)
    for name, spec in MATERIALS.items():
        M[name] = make_material(name, **spec)

    body = assembly("body", coll, V((0, 0, 0)), mesh="body")
    shell = Shell()
    fuselage(shell)
    cockpit(shell)
    tiles(shell)
    for side in (1, -1):
        wing(shell, side)
    fin(shell)
    oms_pods(shell)
    engines(shell, coll)
    bay(shell, coll)
    markings(shell)
    wells(shell)
    lights(shell, coll)
    shell.build(body, "orbiter")

    doors(coll)
    canadarm(coll)
    rudder(coll)
    elevons(coll)
    gear(coll)
    gear_doors(coll)

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


def fuselage(shell):
    def paint(tag, z):
        if z > Z_CAP:
            return "rcc"
        if tag in ("belly", "chine", "side_lo"):
            return "black"
        if tag == "rail":
            return "white"
        if tag in ("wall", "floor"):
            return "liner"
        return "white"

    def closed(z):
        return mirrored(*closed_half(z))[0]

    _, closed_tags = mirrored(*closed_half(0.0))
    nose = samples(Z_BAY_F, Z_TIP - 0.004, 0.05,
                   end_samples(Z_TIP - 0.004, 0.7, 1, 24) +
                   [Z_CAP, 4.78, 5.0, 5.2, 5.55, 5.6])
    bodywork.body_loft(shell, nose, closed, closed_tags, paint, 0.0,
                       caps=("bulkhead", "rcc"))
    _, bay_tags = mirrored(*bay_half(0.0))
    bodywork.body_loft(shell, samples(Z_BAY_A, Z_BAY_F, 0.1),
                       lambda z: mirrored(*bay_half(z))[0], bay_tags, paint,
                       0.0, caps=(None, None))
    aft = samples(Z_BASE, Z_BAY_A, 0.05, [-5.4])
    bodywork.body_loft(shell, aft, closed, closed_tags, paint, 0.0,
                       caps=("base", "bulkhead"))

    # The body flap under the base, its trailing edge rounded.
    def flap(x):
        z0, z1 = Z_BASE + 0.10, -7.70
        pts = [(z0, Y_BELLY + 0.02), (z1, Y_BELLY + 0.04)]
        for k in range(1, 6):
            a = math.pi * k / 6
            pts.append((z1 - 0.07 * math.sin(a),
                        Y_BELLY + 0.115 - 0.075 * math.cos(a)))
        pts += [(z1, Y_BELLY + 0.19), (z0, Y_BELLY + 0.24)]
        return pts, ["flap"] * len(pts)

    loft_along(shell, samples(-1.30, 1.30, 0.2), flap, {"flap": "black"},
               lambda a, b, x: V((x, b, a)), caps=("black", "black"))


def cockpit(shell):
    """The black mask round the flight deck's windows: six forward, two
    to each side, and two overhead; and the aft windows into the bay."""
    for side in (1, -1):
        patch(shell, side, "top", 4.52, 5.72, 0.0, 1.0, "black", 0.003)
        patch(shell, side, "top", 3.92, 4.46, 0.66, 0.97, "black", 0.003)
        for z0, z1, s0, s1 in ((4.86, 5.42, 0.80, 0.985),
                               (4.90, 5.44, 0.585, 0.775),
                               (4.95, 5.40, 0.37, 0.555),
                               (4.62, 5.02, 0.12, 0.32),
                               (3.98, 4.40, 0.71, 0.93)):
            patch(shell, side, "top", z0, z1, s0, s1, "glass", 0.006)
        box(shell, V((side * 0.12, 3.02, Z_BAY_F - 0.006)),
            V((side * 0.50, 3.38, Z_BAY_F - 0.001)), "glass")


def tiles(shell):
    """The seams between the heat shield's panels: a grid on the black
    belly, frames down the white sides, and the bay doors' ends."""
    for side in (1, -1):
        z = -6.3
        while z < 5.6:
            for run in ("belly", "chine"):
                seam_z(shell, side, run, z, 0.0, 1.0, "seam_black")
            z += 0.9
        for x in (0.45, 0.85):
            s = x / (W - 0.25)
            seam_s(shell, side, "belly", s, -6.6, 5.5, "seam_black")
        for z in (Z_BAY_F + FINE, Z_BAY_A - FINE):
            seam_z(shell, side, "side", z, 0.0, 1.0, "seam_white")
        for z in (Z_BAY_F + FINE / 2, Z_BAY_A - FINE / 2):
            seam_z(shell, side, "top", z, 0.0, 1.0, "seam_white")
        # The forward thrusters: three each side, two up each side.
        for k in range(3):
            z0 = 6.95 + 0.19 * k
            patch(shell, side, "top", z0, z0 + 0.11, 0.05, 0.17, "black",
                  0.004)
        for z0 in (7.02, 7.22):
            patch(shell, side, "top", z0, z0 + 0.11, 0.80, 0.90, "black",
                  0.004)
        # The crew hatch on the left, with its round window.
        if side == 1:
            place = side_place(1, 3.85, 2.18)
            ring_band(shell, place, 0, 0, 0.33, 0.33, FINE, 0.0,
                      "seam_white", 0.002, RIGHT)
            decal(shell, place, [(0.10 * math.cos(2 * math.pi * k / 20),
                                  0.10 * math.sin(2 * math.pi * k / 20))
                                 for k in range(20)], "glass", 0.003, RIGHT)


def wing(shell, side):
    xs = samples(WING_ROOT, TIP[0], 0.08, [W, CRANK[0]])

    def ring(x):
        return foil_ring(lambda c, up: wing_surface(x, c, up), 0.0,
                         wing_hinge(x), 20, wing_tag)

    loft_along(shell, xs, ring, WING_PAINT,
               lambda a, b, x: V((side * x, b, a)), caps=("black", "black"))

    # Seams in the tiles below, and in the white above.
    for z in (-3.6, -2.4, -1.2, 0.0, 1.2, 2.4):
        if z <= Z_HINGE + 0.05:
            continue
        x1 = W + 0.05
        while x1 + 0.05 < TIP[0] and wing_le(x1 + 0.05) - 0.15 > z:
            x1 += 0.05
        if x1 > W + 0.3:
            wing_strip(shell, side, line((W + 0.05, z), (x1, z)),
                       "seam_black", False)
    for x in (1.7, 2.5, 3.3, 4.1, 4.8):
        path = line((x, wing_le(x) - 0.14), (x, Z_HINGE + 0.03))
        wing_strip(shell, side, path, "seam_black", False)
    for x in (2.5, 4.1):
        path = line((x, wing_le(x) - 0.3), (x, Z_HINGE + 0.03))
        wing_strip(shell, side, path, "seam_white", True)


def fin(shell):
    def place(a, b, y):
        return V((b, y, a))

    def ring(c0, c1):
        return lambda y: foil_ring(lambda c, up: fin_surface(y, c, up),
                                   c0, c1, 16, fin_tag)

    root = FIN_ROOT - 0.12
    loft_along(shell, samples(root, FIN_TOP, 0.1, [RUDDER_LO, RUDDER_HI]),
               ring(0.0, RUDDER_C), FIN_PAINT, place,
               caps=("white", "black"))
    loft_along(shell, samples(root, RUDDER_LO - 0.01, 0.1),
               ring(RUDDER_C, 1.0), FIN_PAINT, place,
               caps=("white", "black"))
    loft_along(shell, samples(RUDDER_HI + 0.01, FIN_TOP, 0.05),
               ring(RUDDER_C, 1.0), FIN_PAINT, place,
               caps=("black", "black"))


def oms_pods(shell):
    """The two OMS pods astride the fin, their noses black."""
    nose, tail = Z_POD
    n = 20
    for side in (1, -1):
        def ring(z):
            f = ellipse_falloff(z, -5.3, nose)
            a, b = 0.52 * (0.35 + 0.65 * f), 0.42 * f
            cy = OMS_Y - 0.42 * (1 - f) ** 1.5
            pts = []
            for i in range(n):
                t = 2 * math.pi * i / n
                c, s = math.cos(t), math.sin(t)
                pts.append((side * OMS_X + a * math.copysign(abs(c) ** 0.8, c),
                            cy + b * math.copysign(abs(s) ** 0.8, s)))
            return pts

        zs = samples(tail, nose - 0.004, 0.06,
                     end_samples(nose - 0.004, 1.0, 1, 18))
        bodywork.body_loft(shell, zs, ring, ["pod"] * n,
                           lambda tag, z: "black" if z > -4.25 else "blanket",
                           0.0, caps=("base", "black"))
        for z in (-5.3, -6.1):
            start = shell.mark()
            rows = [[V((x, y, zz)) for x, y in ring(zz)]
                    for zz in (z - FINE / 2, z + FINE / 2)]
            rows = [[V((p.x + (p.x - side * OMS_X) * 0.012,
                        p.y + (p.y - OMS_Y) * 0.012, p.z)) for p in r]
                    for r in rows]
            shell.grid(rows, "seam_white", wrap=True)
            shell.orient(start, lambda c: V((c.x - side * OMS_X,
                                             c.y - OMS_Y, 0)))
        # The aft thrusters on the pod's outer side.
        x = side * (OMS_X + 0.50)
        for k in range(3):
            zc = -6.55 + 0.17 * k
            box(shell, V((x - 0.02, 3.30, zc - 0.05)),
                V((x + 0.02, 3.40, zc + 0.05)), "black")


def bell(shell, throat, d, length, r_t, r_e, thick):
    """An engine's bell from its throat along d, open at the exit."""
    def r(t):
        return r_t + (r_e - r_t) * (1 - (1 - t) ** 2)

    ts = [i / 10 for i in range(11)]
    outer = [(r(t) + thick, t * length) for t in ts]
    inner = [(r(t), t * length) for t in reversed(ts)]
    bands = {2, 5, 8}

    def mats(i):
        if i < 10:
            return "bell_band" if i in bands else "bell"
        return "bell_band" if i == 10 else "soot"

    revolve(shell, outer + inner, throat, d, mats, segments=24)
    cylinder(shell, throat - d * 0.10, throat + d * 0.04, r_t + 0.06,
             "bell_band", 24)


def engines(shell, coll):
    for name, throat, pitch, yaw in SSME:
        d = V((math.sin(yaw), math.sin(pitch), -1)).normalized()
        bell(shell, throat, d, BELL, 0.21, 0.52, 0.025)
        assembly(name, coll, throat, point=name)
        assembly(name + "_exit", coll, throat + d * BELL,
                 point=name + "_exit")
    for side, tag in ((1, "l"), (-1, "r")):
        throat = V((side * OMS_X, OMS_Y, Z_POD[1]))
        d = V((side * 0.08, 0.10, -1)).normalized()
        bell(shell, throat, d, 0.55, 0.09, 0.23, 0.015)
        assembly(f"oms_{tag}", coll, throat, point=f"oms_{tag}")
        assembly(f"oms_{tag}_exit", coll, throat + d * 0.55,
                 point=f"oms_{tag}_exit")


def bay(shell, coll):
    """The payload: the airlock and its docking ring forward, a pallet,
    and a telescope in gold foil in its cradle; the arm's pedestals and
    the floodlights on the walls."""
    cylinder(shell, V((0, Y_FLOOR, 2.15)), V((0, 2.90, 2.15)), 0.55,
             "bulkhead", 24)
    revolve(shell, [(v, u) for u, v in
                    rounded_rect(0.0, 0.18, 0.32, 0.46, 0.03, 3)],
            V((0, 2.90, 2.15)), UP, "silver", segments=28)
    cylinder(shell, V((0, 2.90, 2.15)), V((0, 2.93, 2.15)), 0.33, "soot",
             24)
    box(shell, V((-0.80, Y_FLOOR, 0.05)), V((0.80, 1.98, 1.35)),
        "bulkhead")
    box(shell, V((-0.76, 1.98, 0.10)), V((0.76, 2.02, 1.30)), "radiator")
    cylinder(shell, V((0, 2.20, -3.75)), V((0, 2.20, -3.30)), 0.66,
             "silver", 28)
    cylinder(shell, V((0, 2.20, -3.30)), V((0, 2.20, -0.70)), 0.62,
             "kapton", 28)
    cylinder(shell, V((0, 2.20, -0.70)), V((0, 2.20, -0.62)), 0.60,
             "silver", 28)
    for side in (1, -1):
        box(shell, V((side * 0.63, 1.80, -3.05)),
            V((side * 0.69, 2.62, -1.00)), "solar")
        for z in (-3.0, -1.2):
            rod(shell, V((side * 0.60, 2.20, z)),
                V((side * (W - RAIL), 2.20, z)), 0.04, "silver")
    for z in (-3.55, -1.05):
        box(shell, V((-1.0, Y_FLOOR, z - 0.08)), V((1.0, 1.62, z + 0.08)),
            "silver")
    for z in (1.0, -0.9):
        box(shell, V((SHOULDER.x - 0.06, Y_SILL - 0.05, z - 0.06)),
            V((SHOULDER.x + 0.06, SHOULDER.y - 0.06, z + 0.06)), "silver")
    box(shell, V((SHOULDER.x - 0.10, Y_SILL - 0.05, SHOULDER.z - 0.10)),
        V((SHOULDER.x + 0.10, SHOULDER.y - 0.08, SHOULDER.z + 0.10)),
        "silver")
    wx = W - RAIL
    for z, name in ((0.8, "bay_light_f"), (-2.4, "bay_light_a")):
        for side in (1, -1):
            box(shell, V((side * (wx - 0.04), 2.38, z - 0.07)),
                V((side * wx, 2.48, z + 0.07)), "lens")
        assembly(name, coll, V((0, 2.75, z)), point=name)


def markings(shell):
    """The insignia, the name, and the flag along the fuselage; the
    insignia on the left wing, the flag and USA on the right."""
    for side in (1, -1):
        out = V((side, 0, 0))
        meatball(shell, side_place(side, 1.95, 2.08), 0.0, 0.0, 0.42, out)
        conformed(shell, "Discovery", 0.40, side_place(side, -0.35, 2.06),
                  "black", 0.0)
        flag(shell, side_place(side, -2.80, 2.08), -0.50, 0.50, -0.31,
             0.31, out, side)
    meatball(shell, wing_place(1, 3.25, -3.45), 0.0, 0.0, 0.58, UP)
    flag(shell, wing_place(-1, 3.25, -3.15), -0.60, 0.60, -0.38, 0.38, UP,
         1)
    conformed(shell, "USA", 0.42, wing_place(-1, 3.25, -4.17), "black",
              0.004)


NOSE_WELL = (0.32, 3.95, 5.35)          # half width, z from, z to
MAIN_WELL = (2.09, 2.81, -2.60, -1.55)  # x from, x to, z from, z to


def nose_rows(side, lift):
    xw, z0, z1 = NOSE_WELL
    s1 = xw / (W - 0.25)
    return [[surface(side, z0 + (z1 - z0) * i / 8, "belly", s1 * j / 3,
                     lift) for j in range(4)] for i in range(9)]


def main_rows(side, lift):
    x0, x1, z0, z1 = MAIN_WELL
    return [[wing_point(side, x0 + (x1 - x0) * j / 4,
                        z0 + (z1 - z0) * i / 6, False, lift)
             for j in range(5)] for i in range(7)]


def wells(shell):
    """The wells the gear folds into, under its doors."""
    for side in (1, -1):
        for rows in (nose_rows(side, 0.0035), main_rows(side, 0.0035)):
            start = shell.mark()
            shell.grid(rows, "well")
            shell.orient(start, lambda c: -UP)


def lights(shell, coll):
    """The wingtips' navigation lights, the fin's strobe, and the points
    of the thrusters and the landing light."""
    for side, tag, mat in ((1, "port", "port"), (-1, "starboard",
                                                 "starboard")):
        _, y_lo = wing_surface(TIP[0], 0.3, False)
        _, y_hi = wing_surface(TIP[0], 0.3, True)
        y = (y_lo + y_hi) / 2
        z = wing_le(TIP[0]) - 0.3 * wing_chord(TIP[0])
        box(shell, V((side * TIP[0] - 0.02, y - 0.04, z - 0.10)),
            V((side * TIP[0] + 0.02, y + 0.04, z + 0.10)), mat)
        assembly(f"light_{tag}", coll, V((side * (TIP[0] + 0.04), y, z)),
                 point=f"light_{tag}")
    z = fin_le(FIN_TOP) - 0.35 * fin_chord(FIN_TOP)
    box(shell, V((-0.04, FIN_TOP - 0.01, z - 0.08)),
        V((0.04, FIN_TOP + 0.05, z + 0.08)), "lens")
    assembly("strobe", coll, V((0, FIN_TOP + 0.08, z)), point="strobe")
    assembly("landing_light", coll, V((0, Y_BELLY - 0.25, 5.45)),
             point="landing_light")
    for side, tag in ((1, "l"), (-1, "r")):
        assembly(f"rcs_nose_{tag}", coll,
                 surface(side, 7.18, "top", 0.11, 0.0),
                 point=f"rcs_nose_{tag}")
        assembly(f"rcs_up_{tag}", coll, surface(side, 7.18, "top", 0.85),
                 point=f"rcs_up_{tag}")
        assembly(f"rcs_aft_{tag}", coll,
                 V((side * (OMS_X + 0.52), 3.35, -6.38)),
                 point=f"rcs_aft_{tag}")


def doors(coll):
    """The payload bay doors, each hinged at its sill, white outside and
    lined with radiators."""
    n = 18
    for side, tag in ((1, "l"), (-1, "r")):
        hinge = V((side * W, Y_SILL, 0.0))
        asm = assembly(f"door_{tag}", coll, hinge, mesh=f"door_{tag}",
                       point=f"door_{tag}_hinge")
        shell = Shell()

        def ring(z):
            outer = [run_point(z, "top", i / n) for i in range(n + 1)]
            inner = []
            for i, (x, y) in enumerate(outer):
                a = outer[max(0, i - 1)]
                b = outer[min(n, i + 1)]
                tx, ty = b[0] - a[0], b[1] - a[1]
                length = math.hypot(tx, ty)
                inner.append((x - ty / length * DOOR_T,
                              y + tx / length * DOOR_T))
            inner[0] = (W - DOOR_T, Y_SILL)
            inner[-1] = (0.0, outer[-1][1] - DOOR_T)
            pts = outer + list(reversed(inner))
            return [(side * x, y) for x, y in pts]

        tags = ["outer"] * n + ["edge"] + ["inner"] * n + ["edge"]
        paint = {"outer": "blanket", "inner": "radiator", "edge": "white"}
        bodywork.body_loft(shell, samples(Z_BAY_A + 0.01, Z_BAY_F - 0.01,
                                          0.1), ring, tags,
                           lambda t, z: paint[t], 0.0,
                           caps=("white", "white"))
        length = Z_BAY_F - Z_BAY_A
        for k in (1, 2, 3):
            seam_z(shell, side, "top", Z_BAY_A + length * k / 4, 0.0, 1.0,
                   "seam_white")
        ds = FINE / 2 / run_length(0.0, "top")
        patch(shell, side, "top", Z_BAY_A + 0.01, Z_BAY_F - 0.01, 1 - ds,
              1.0, "seam_white", 0.003, ns=1)
        shell.build(asm, f"door_{tag}", origin=hinge)


def canadarm(coll):
    """The arm in two booms, folded along the left sill: the upper from
    the shoulder, the lower from the elbow, with the wrist and its end
    effector."""
    back = -FORWARD
    elbow = SHOULDER + back * UPPER_BOOM
    upper = assembly("arm_upper", coll, SHOULDER, mesh="arm_upper",
                     point="shoulder")
    shell = Shell()
    cylinder(shell, SHOULDER - RIGHT * 0.12, SHOULDER + RIGHT * 0.12, 0.11,
             "silver", 16)
    cylinder(shell, SHOULDER + back * 0.08, SHOULDER + back * 0.30, 0.10,
             "silver", 16)
    cylinder(shell, SHOULDER + back * 0.30, elbow - back * 0.12, 0.075,
             "blanket", 16)
    for t in (0.35, 0.65):
        cylinder(shell, SHOULDER + back * (UPPER_BOOM * t - FINE / 2),
                 SHOULDER + back * (UPPER_BOOM * t + FINE / 2), 0.079,
                 "black", 16)
    shell.build(upper, "arm_upper", origin=SHOULDER)

    lower = assembly("arm_lower", coll, elbow, mesh="arm_lower",
                     point="elbow")
    shell = Shell()
    wrist = elbow + back * LOWER_BOOM
    cylinder(shell, elbow - RIGHT * 0.11, elbow + RIGHT * 0.11, 0.10,
             "silver", 16)
    box(shell, elbow + V((-0.06, 0.09, -0.05)), elbow + V((0.06, 0.20, 0.08)),
        "bulkhead")
    cylinder(shell, elbow + back * 0.10, wrist - back * 0.20, 0.068,
             "blanket", 16)
    cylinder(shell, wrist - back * 0.20, wrist, 0.085, "silver", 16)
    cylinder(shell, wrist - RIGHT * 0.09, wrist + RIGHT * 0.09, 0.085,
             "silver", 16)
    cylinder(shell, wrist, wrist + back * 0.34, 0.10, "bulkhead", 16)
    cylinder(shell, wrist + back * 0.34, wrist + back * 0.36, 0.10, "black",
             16)
    shell.build(lower, "arm_lower", origin=elbow)


def rudder(coll):
    """The rudder in two halves, which turn together to steer and apart
    as the speed brake, about the hinge line from rudder_hinge to
    rudder_top."""
    lo, hi = fin_hinge(RUDDER_LO), fin_hinge(RUDDER_HI)
    assembly("rudder_hinge", coll, lo, point="rudder_hinge")
    assembly("rudder_top", coll, hi, point="rudder_top")
    for side, tag in ((1, "l"), (-1, "r")):
        asm = assembly(f"rudder_{tag}", coll, lo, mesh=f"rudder_{tag}")
        shell = Shell()

        def ring(y):
            cs = cosine(12, RUDDER_C, 1.0)
            pts = [fin_surface(y, c, side > 0) for c in cs]
            pts += [(pts[-1][0], 0.0), (pts[0][0], 0.0)]
            tags = ["skin"] * 12 + ["face", "mid", "face"]
            return pts, tags

        loft_along(shell, samples(RUDDER_LO + 0.01, RUDDER_HI - 0.01, 0.1),
                   ring, {"skin": "white", "mid": "white", "face": "black"},
                   lambda a, b, y: V((b, y, a)), caps=("black", "black"))
        shell.build(asm, f"rudder_{tag}", origin=lo)


def elevons(coll):
    """The elevons, each about its hinge line from elevon_l_hinge to
    elevon_l_tip (or _r)."""
    for side, tag in ((1, "l"), (-1, "r")):
        ends = []
        for x in (ELEVON_IN, TIP[0]):
            c = wing_hinge(x)
            y = (wing_surface(x, c, True)[1] + wing_surface(x, c, False)[1])
            ends.append(V((side * x, y / 2, Z_HINGE)))
        asm = assembly(f"elevon_{tag}", coll, ends[0], mesh=f"elevon_{tag}",
                       point=f"elevon_{tag}_hinge")
        assembly(f"elevon_{tag}_tip", coll, ends[1],
                 point=f"elevon_{tag}_tip")
        shell = Shell()

        def ring(x):
            return foil_ring(lambda c, up: wing_surface(x, c, up),
                             wing_hinge(x), 1.0, 10, wing_tag)

        loft_along(shell, samples(ELEVON_IN, TIP[0], 0.08, [CRANK[0]]),
                   ring, WING_PAINT, lambda a, b, x: V((side * x, b, a)),
                   caps=("black", "black"))
        mid = (ELEVON_IN + TIP[0]) / 2
        for upper in (True, False):
            wing_strip(shell, side,
                       line((mid, Z_HINGE - 0.01), (mid, Z_TE + 0.01)),
                       "seam_white" if upper else "seam_black", upper)
        shell.build(asm, f"elevon_{tag}", origin=ends[0])


def leg(shell, top, wheel_r, wheel_w, track, brace):
    """A gear leg from its trunnion at `top` down to two wheels standing
    on the ground; `brace` is the way its drag brace leans."""
    axle = V((top.x, wheel_r, top.z))
    down = -UP
    cylinder(shell, top + down * 0.44, top + UP * 0.02, 0.10, "white", 16)
    cylinder(shell, axle + UP * 0.04, top + down * 0.40, 0.06, "strut", 16)
    rod(shell, top + down * 0.48, top + down * 0.05 + FORWARD * brace * 0.42,
        0.035, "well")
    cylinder(shell, axle - RIGHT * (track + wheel_w / 2),
             axle + RIGHT * (track + wheel_w / 2), 0.045, "well", 12)
    for s in (-1, 1):
        c = axle + RIGHT * (s * track)
        tyre = rounded_rect(-wheel_w / 2, wheel_w / 2, 0.58 * wheel_r,
                            wheel_r, 0.35 * wheel_w, 3)
        revolve(shell, [(v, u) for u, v in tyre], c, RIGHT, "tyre", 28)
        h = wheel_w / 2 + 0.004
        revolve(shell, [(0.0, -h), (0.60 * wheel_r, -h),
                        (0.60 * wheel_r, h), (0.0, h)], c, RIGHT, "hub", 20)


def gear(coll):
    """The nose and main gear legs, each folding about its trunnion; the
    two main legs are one mesh."""
    nose = assembly("nose_gear", coll, NOSE_GEAR, mesh="nose_gear",
                    point="nose_trunnion")
    shell = Shell()
    leg(shell, NOSE_GEAR, NOSE_WHEEL, 0.10, 0.13, -1)
    shell.build(nose, "nose_gear", origin=NOSE_GEAR)
    main = assembly("main_gear", coll, MAIN_GEAR, mesh="main_gear",
                    point="main_trunnion_l")
    shell = Shell()
    leg(shell, MAIN_GEAR, MAIN_WHEEL, 0.16, 0.20, 1)
    shell.build(main, "main_gear", origin=MAIN_GEAR)
    assembly("main_gear_r", coll, V((-MAIN_GEAR.x, MAIN_GEAR.y,
                                     MAIN_GEAR.z)), point="main_trunnion_r")


def gear_doors(coll):
    """The gear doors, black, each hinged along its outer edge."""
    for side, tag in ((1, "l"), (-1, "r")):
        for name, rows in (("nose_door", nose_rows), ("main_door",
                                                      main_rows)):
            outer, inner = rows(side, 0.030), rows(side, 0.005)
            edge = [r[-1] for r in inner]
            hinge = (edge[0] + edge[-1]) / 2
            asm = assembly(f"{name}_{tag}", coll, hinge,
                           mesh=f"{name}_{tag}", point=f"{name}_{tag}_hinge")
            shell = Shell()
            plate(shell, outer, inner, "black", "well", "black",
                  lambda c: -UP)
            shell.build(asm, f"{name}_{tag}", origin=hinge)


if __name__ == "__main__":
    build()
