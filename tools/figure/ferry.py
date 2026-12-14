"""Builds models/ferry.blend: the passenger ferry under the lift bridge.

    Blender -b --factory-startup --python tools/figure/ferry.py

A double-ended motor ferry of the kind the Swedish road and canal boards
ran across sounds too narrow for a bridge of their own in the fifties:
ten metres of riveted steel, three in the beam, drawing sixty
centimetres, the same at either end so that she shuttles without
turning. A varnished mahogany saloon stands amidships with a row of
windows down each side, the wheelhouse on its roof looks both ways, and
the open decks at the ends carry slatted benches, bollards, lifebuoys,
and a gate in the rail where the jetty meets her. She wears a white hull
over a black boot-top and oxide red below, a navy sheer strake with her
name on it, and an ochre funnel with a black top, after the bridge's own
paint.

Her mast is what the bridge lifts for. It is a separate assembly a metre
tall from its tabernacle, which the game stretches to the height the
crossing needs, with the masthead -- the yard, its lamps, and the
pennant -- drawn at its top.

It is authored life size in the game's frame -- x to port, y up, z
along her course -- with its origin on the centre line at the still
waterline, amidships. The empties marked as points are the benches'
seats (seat_01 to seat_08, from the +z end), their foot rests, the
wheelhouse's eye, the mast's foot, and the lamps.

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, assembly, blob,  # noqa: E402
                    loft, merge, part, slab, torus, tube)
from bodywork import (M, Shell, body_loft, box, end_samples,  # noqa: E402
                      lettering, make_material, mirrored, samples, smoothstep,
                      sweep)

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "ferry.blend")
FONT = os.path.join(ROOT, "fonts", "Geomini-SemiBold.ttf")

# Key dimensions, metres; heights above the still waterline.
L = 5.0             # half her length over all
B = 1.52            # half her beam at the sheer, amidships
KEEL = -0.60        # the keel's bottom amidships
SHEER = 1.00        # the sheer amidships
SPRING = 0.22       # how much it rises to either end
CAMBER = 0.06       # the deck's crown over its half breadth
BOOT = (-0.05, 0.10)  # the boot-top's band
STRAKE = 0.24       # the sheer strake's depth below the sheer
HOUSE = 2.55        # half the saloon's length
HOUSE_W = 1.08      # half its breadth
HOUSE_TOP = 2.72    # its roof's underside
WHEEL = 0.80        # half the wheelhouse's length
WHEEL_W = 0.78      # half its breadth
WHEEL_TOP = 4.30    # its roof's underside
MAST_FOOT = V((0.0, WHEEL_TOP + 0.10, 0.20))
FUNNEL = V((0.0, HOUSE_TOP + 0.10, -1.45))

MATERIALS = {
    "hull": dict(colour=(0.93, 0.92, 0.88), roughness=0.42, coat=0.3),
    "strake": dict(colour=(0.07, 0.17, 0.30), roughness=0.38, coat=0.4),
    "boot": dict(colour=(0.06, 0.06, 0.065), roughness=0.55),
    "bottom": dict(colour=(0.52, 0.15, 0.09), roughness=0.75),
    "deck": dict(colour=(0.55, 0.47, 0.37), roughness=0.85),
    "caulk": dict(colour=(0.16, 0.14, 0.12), roughness=0.9),
    "teak": dict(colour=(0.44, 0.22, 0.10), roughness=0.32, coat=0.8),
    "cream": dict(colour=(0.96, 0.92, 0.80), roughness=0.45, coat=0.3),
    "roof": dict(colour=(0.80, 0.80, 0.77), roughness=0.7),
    "glass": dict(colour=(0.10, 0.15, 0.18), roughness=0.03,
                  transmission=1.0, ior=1.52, tint=(0.80, 0.88, 0.90)),
    "frame": dict(colour=(0.96, 0.95, 0.92), roughness=0.4, coat=0.3),
    "steel": dict(colour=(0.70, 0.72, 0.73), metallic=0.8, roughness=0.3),
    "iron": dict(colour=(0.14, 0.15, 0.16), metallic=0.4, roughness=0.6),
    "brass": dict(colour=(0.82, 0.64, 0.30), metallic=1.0, roughness=0.25),
    "ochre": dict(colour=(1.0, 0.68, 0.10), roughness=0.4, coat=0.4),
    "oxide": dict(colour=(0.69, 0.18, 0.10), roughness=0.5, coat=0.3),
    "black": dict(colour=(0.05, 0.05, 0.055), roughness=0.6),
    "rubber": dict(colour=(0.08, 0.08, 0.085), roughness=0.9),
    "rope": dict(colour=(0.72, 0.62, 0.44), roughness=0.95, sheen=0.4),
    "buoy": dict(colour=(1.0, 0.36, 0.08), roughness=0.55),
    "white": dict(colour=(0.97, 0.97, 0.95), roughness=0.5),
    "letter": dict(colour=(0.97, 0.95, 0.88), roughness=0.4),
    "slat": dict(colour=(0.62, 0.40, 0.20), roughness=0.5, coat=0.5),
    "flag_blue": dict(colour=(0.0, 0.32, 0.62), roughness=0.9, sheen=0.3),
    "flag_yellow": dict(colour=(1.0, 0.80, 0.0), roughness=0.9, sheen=0.3),
    "lamp_white": dict(colour=(1.0, 0.97, 0.86), roughness=0.1,
                       transmission=0.5, emission=0.8, unlit=True),
    "lamp_red": dict(colour=(0.95, 0.12, 0.08), roughness=0.1,
                     transmission=0.5, emission=0.8, unlit=True),
    "lamp_green": dict(colour=(0.10, 0.85, 0.30), roughness=0.1,
                       transmission=0.5, emission=0.8, unlit=True),
}


# The lines.

def half_beam(z):
    """The sheer's half breadth: full amidships, drawn in to a narrow,
    rounded stem at either end."""
    t = min(1.0, abs(z) / L)
    return max(0.12, B * (1.0 - t ** 3.2) ** 0.55)


def keel_y(z):
    """The bottom sweeps up into the forefoot at either end."""
    return KEEL + 0.52 * smoothstep(0.50 * L, L, abs(z))


def sheer_y(z):
    return SHEER + SPRING * (abs(z) / L) ** 2


def deck_y(x, z):
    """The deck's top, crowned across."""
    b = half_beam(z)
    return sheer_y(z) + CAMBER * (1.0 - min(1.0, (x / b) ** 2))


def hull_ring(z):
    """Half a section from the keel round the bilge to the sheer and back
    over the deck to the centre line, with the bands' edges kept."""
    b, yk, ys = half_beam(z), keel_y(z), sheer_y(z)
    floor = yk + 0.30
    half = [(0.0, yk), (0.38 * b, yk + 0.005), (0.74 * b, yk + 0.05),
            (0.92 * b, yk + 0.16), (0.985 * b, floor)]
    tags = ["bottom"] * 4
    lo = floor
    for k, (y, tag) in enumerate(((BOOT[0], "bottom"), (BOOT[1], "boot"),
                                  (ys - STRAKE, "hull"), (ys, "strake"))):
        y = max(y, lo + 0.012)
        lo = y
        flare = 0.985 + 0.03 * (y - floor) / max(0.1, ys - floor)
        half.append((b * flare, y))
        tags.append(tag)
    top = half[-1][0]
    half += [(0.55 * top, ys + 0.7 * CAMBER), (0.0, ys + CAMBER)]
    tags += ["deck", "deck"]
    return mirrored(half, tags)


def hull(h):
    zs = samples(-L, L, 0.2, end_samples(L, 0.8, 1) +
                 end_samples(-L, 0.8, -1))
    shell = Shell()
    tags = hull_ring(0.0)[1]
    body_loft(shell, zs, lambda z: hull_ring(z)[0], tags,
              lambda tag, z: tag, 0.0, caps=("strake", "strake"))
    # The rubbing strake: a half-round iron band down each side and round
    # either stem, a hand's breadth under the sheer.
    for side in (-1, 1):
        path = [V((side * (half_beam(z) * 1.012 + 0.035),
                   sheer_y(z) - 0.12, z))
                for z in samples(-L + 0.05, L - 0.05, 0.25)]
        sweep(shell, path, [(0.0, -0.05), (0.035, -0.03), (0.045, 0.0),
                            (0.035, 0.03), (0.0, 0.05), (-0.02, 0.0)],
              "rubber")
    # Plank seams in the deck, fore and aft.
    for k in range(-6, 7):
        x = k * 0.21
        pts = [V((x, deck_y(x, z) + 0.004, z))
               for z in samples(-L + 0.2, L - 0.2, 0.4)
               if abs(x) < half_beam(z) - 0.12]
        if len(pts) > 2:
            sweep(shell, pts, [(-0.008, 0.0), (0.008, 0.0), (0.008, 0.003),
                               (-0.008, 0.003)], "caulk", smooth=False)
    shell.build(h, "hull_shell")


# The deckhouses.

def plan_half(z, half_len, half_w, n=6):
    """A superellipse in plan: flat sides, rounded ends."""
    t = min(1.0, abs(z) / half_len)
    return max(0.04, half_w * (1.0 - t ** n) ** (1.0 / n))


def house_loft(shell, half_len, half_w, bands, top, caps="roof"):
    """Lofts a deckhouse's walls: `bands` is [(y, tag), ...] up from its
    foot, the last its eaves; the roof closes it at `top`."""
    zs = samples(-half_len, half_len, 0.15,
                 end_samples(half_len, 0.6, 1) +
                 end_samples(-half_len, 0.6, -1))

    def ring(z):
        w = plan_half(z, half_len, half_w)
        half = [(0.0, bands[0][0])] + [(w, y) for y, _ in bands]
        half.append((0.0, top))
        return mirrored(half, ["deck"] + [t for _, t in bands[1:]] +
                        [caps])

    tags = ring(0.0)[1]
    body_loft(shell, zs, lambda z: ring(z)[0], tags,
              lambda tag, z: tag, 0.0, caps=(bands[1][1], bands[1][1]))


def end_z(x, half_len, half_w, n=6):
    """Where the rounded end of a deckhouse stands, `x` off the centre
    line."""
    t = min(0.999, abs(x) / half_w)
    return half_len * (1.0 - t ** n) ** (1.0 / n)


def saloon(s, glass, h):
    house_loft(s, HOUSE, HOUSE_W,
               [(0.98, None), (1.60, "teak"), (1.68, "frame"),
                (HOUSE_TOP, "cream")], HOUSE_TOP + 0.02)
    # The roof, overhanging the walls a hand's breadth all round.
    house_loft(s, HOUSE + 0.14, HOUSE_W + 0.12,
               [(HOUSE_TOP, None), (HOUSE_TOP + 0.09, "cream")],
               HOUSE_TOP + 0.11)
    # A row of windows down each side, each pane in a white frame.
    zs = [-1.61 + 0.46 * i for i in range(8)]
    for side in (-1, 1):
        for zc in zs:
            x = side * (plan_half(zc, HOUSE, HOUSE_W) + 0.004)
            y0, y1, hw = 1.86, 2.46, 0.18
            corners = [V((x, y0, zc - hw)), V((x, y0, zc + hw)),
                       V((x, y1, zc + hw)), V((x, y1, zc - hw))]
            start = glass.mark()
            glass.polygon(corners, "glass")
            glass.orient(start, lambda c, s=side: V((s, 0, 0)))
            for a, b in ((0, 1), (1, 2), (2, 3), (3, 0)):
                lo = V((min(corners[a].x, corners[b].x),
                        min(corners[a].y, corners[b].y),
                        min(corners[a].z, corners[b].z)))
                hi = V((max(corners[a].x, corners[b].x),
                        max(corners[a].y, corners[b].y),
                        max(corners[a].z, corners[b].z)))
                pad = V((0.012, 0.03, 0.03))
                box(s, lo - pad, hi + pad, "frame")
    # A door in either end, half glazed, with a brass handle; a lifebuoy
    # and a brass bell beside it.
    for end in (-1, 1):
        z = end * (HOUSE + 0.01)
        box(s, V((-0.40, 0.98, min(z, z + end * 0.03))),
            V((0.40, 2.50, max(z, z + end * 0.03))), "teak")
        box(s, V((-0.46, 2.50, min(z, z + end * 0.05))),
            V((0.46, 2.58, max(z, z + end * 0.05))), "frame")
        zg = z + end * 0.035
        start = glass.mark()
        glass.polygon([V((-0.28, 1.78, zg)), V((0.28, 1.78, zg)),
                       V((0.28, 2.36, zg)), V((-0.28, 2.36, zg))], "glass")
        glass.orient(start, lambda c, e=end: V((0, 0, e)))
        hz = z + end * 0.06
        box(s, V((0.26, 1.58, min(hz, hz + end * 0.03))),
            V((0.33, 1.62, max(hz, hz + end * 0.03))), "brass")
        for side in (-1, 1):
            x = side * 0.75
            zw = end * (end_z(x, HOUSE, HOUSE_W) + 0.06)
            buoy = torus(V((x, 1.95, zw)), V((0, 0, end)), RIGHT, 0.22,
                         (0.05, 0.05), 20, 8)
            part(h, f"lifebuoy_{end}_{side}", buoy, M["buoy"])
            for k in range(4):
                a = math.pi / 4 + k * math.pi / 2
                d = V((math.cos(a), math.sin(a), 0))
                part(h, f"buoy_band_{end}_{side}_{k}",
                     torus(V((x, 1.95, zw)) + d * 0.22, V((-d.y, d.x, 0)),
                           V((0, 0, 1)), 0.055, (0.01, 0.025), 10, 4),
                     M["white"], levels=0)
    # The bell, hung from a bracket on the +z end.
    bz = HOUSE + 0.12
    part(h, "bell_bracket", slab(V((-0.55, 2.47, HOUSE + 0.06)),
                                 (0.02, 0.02, 0.08)), M["iron"], levels=0)
    part(h, "bell", loft([(V((-0.55, 2.42, bz)), 0.035, 0.035),
                          (V((-0.55, 2.36, bz)), 0.06, 0.06),
                          (V((-0.55, 2.26, bz)), 0.085, 0.085),
                          (V((-0.55, 2.24, bz)), 0.09, 0.09)],
                         RIGHT, sides=16), M["brass"], levels=0)


def wheelhouse(s, glass, h):
    base = HOUSE_TOP + 0.11
    house_loft(s, WHEEL, WHEEL_W, [(base, None), (3.50, "teak")], 3.50,
               caps="deck")
    house_loft(s, WHEEL, WHEEL_W, [(4.16, None), (WHEEL_TOP, "cream")],
               WHEEL_TOP, caps="deck")
    # Its roof, overhanging more at the ends as a visor over the panes.
    house_loft(s, WHEEL + 0.30, WHEEL_W + 0.10,
               [(WHEEL_TOP, None), (WHEEL_TOP + 0.08, "roof")],
               WHEEL_TOP + 0.10)
    # Windows all round, between mullions.
    zs = samples(-WHEEL, WHEEL, 0.05, end_samples(WHEEL, 0.4, 1) +
                 end_samples(-WHEEL, 0.4, -1))
    for side in (-1, 1):
        rows = [[V((side * (plan_half(z, WHEEL, WHEEL_W) - 0.01), y, z))
                 for z in zs] for y in (3.50, 4.16)]
        start = glass.mark()
        glass.grid(rows, "glass")
        glass.orient(start, lambda c, s=side: V((s * 3, 0, c.z)))
    mullions = []
    for k in range(14):
        a = 2 * math.pi * k / 14
        z, x = WHEEL * math.cos(a) * 1.02, WHEEL_W * math.sin(a)
        x = math.copysign(plan_half(z, WHEEL, WHEEL_W), x)
        mullions.append(slab(V((x, 3.83, z)), (0.03, 0.34, 0.03)))
    part(h, "mullions", merge(*mullions), M["frame"], levels=0)
    # Side lights in their screens: red to port, green to starboard.
    for side, mat in ((1, "lamp_red"), (-1, "lamp_green")):
        x = side * (WHEEL_W + 0.06)
        part(h, f"screen_{side}", slab(V((x, 3.62, 0.0)),
                                       (0.02, 0.14, 0.22)),
             M["black"], levels=0)
        part(h, f"side_light_{side}", loft([(V((x + side * 0.08, 3.55, 0)),
                                             0.06, 0.06),
                                            (V((x + side * 0.08, 3.70, 0)),
                                             0.06, 0.06)],
                                           RIGHT, sides=10), M[mat],
             levels=0)
    # A searchlight and a horn on the roof, and the mast's tabernacle.
    top = WHEEL_TOP + 0.10
    part(h, "searchlight", loft([(V((0.45, top + 0.22, 0.45)), 0.10, 0.10),
                                 (V((0.45, top + 0.22, 0.62)), 0.12, 0.12)],
                                RIGHT, sides=14), M["steel"], levels=0)
    part(h, "searchlight_lens", loft([(V((0.45, top + 0.22, 0.62)),
                                       0.10, 0.10),
                                      (V((0.45, top + 0.22, 0.625)),
                                       0.10, 0.10)], RIGHT, sides=14),
         M["lamp_white"], levels=0)
    part(h, "searchlight_post", tube([V((0.45, top, 0.53)),
                                      V((0.45, top + 0.16, 0.53))], 0.025),
         M["iron"], levels=0)
    part(h, "horn", loft([(V((-0.40, top + 0.18, -0.35)), 0.025, 0.025),
                          (V((-0.40, top + 0.18, -0.05)), 0.07, 0.07)],
                         RIGHT, sides=12), M["brass"], levels=0)
    part(h, "tabernacle", slab(MAST_FOOT + V((0, -0.02, 0)),
                               (0.13, 0.14, 0.13)), M["iron"], bevel=0.02)


def funnel(h):
    sections = []
    for i in range(7):
        t = i / 6
        c = FUNNEL + V((0, 1.20 * t, -0.16 * t))
        sections.append((c, 0.30 - 0.02 * t, 0.42 - 0.03 * t))
    part(h, "funnel", loft(sections[:6], RIGHT, sides=16), M["ochre"],
         levels=0)
    part(h, "funnel_top", loft(sections[5:], RIGHT, sides=16), M["black"],
         levels=0)
    part(h, "funnel_band", loft([(FUNNEL + V((0, 0.62, -0.083)), 0.305,
                                  0.425),
                                 (FUNNEL + V((0, 0.76, -0.101)), 0.305,
                                  0.425)], RIGHT, sides=16),
         M["strake"], levels=0)


# On deck.

GATE = 0.58         # half the gap left in the rail at either end
RAIL = 0.95         # the rail's height over the deck


def rails(h):
    """A rail of galvanised tube down each side on stanchions, open at
    either end where she lies against the jetty."""
    tubes, posts = [], []
    for side in (-1, 1):
        zs = [z for z in samples(-L, L, 0.1)
              if half_beam(z) - 0.08 > GATE]
        pts = [(V((side * (half_beam(z) - 0.08), 0, z))) for z in zs]
        for k, lift in ((0, RAIL), (1, RAIL * 0.52)):
            line = [p + V((0, deck_y(p.x, p.z) + lift, 0)) for p in pts]
            tubes.append(tube(line, 0.022 if k == 0 else 0.014, sides=6))
        count = 13
        for i in range(count):
            p = pts[round(i * (len(pts) - 1) / (count - 1))]
            y = deck_y(p.x, p.z)
            posts.append(tube([V((p.x, y, p.z)), V((p.x, y + RAIL, p.z))],
                              0.018, sides=6))
    part(h, "rails", merge(*tubes), M["steel"], levels=0)
    part(h, "stanchions", merge(*posts), M["steel"], levels=0)


# Benches across the open decks, facing out over either end: two rows
# of two seats at each, the seats numbered from the +z end.
BENCH_ROWS = (3.85, 3.05)
SEAT_X = (0.42, -0.42)
SEAT_H = 0.46       # the seat's top over the deck


def seat_points():
    out = []
    for end in (1, -1):
        for zr in BENCH_ROWS:
            for x in SEAT_X:
                z = end * zr
                out.append((V((end * x, deck_y(x, z) + SEAT_H, z)), end))
    return out


def benches(s, h):
    for end in (1, -1):
        for zr in BENCH_ROWS:
            z = end * zr
            y = deck_y(0.0, z)
            for k in range(4):
                zz = z - end * (0.06 + 0.11 * k)
                box(s, V((-0.95, y + SEAT_H - 0.03, min(zz, zz + 0.09))),
                    V((0.95, y + SEAT_H, max(zz, zz + 0.09))), "slat")
            for k in range(3):
                yy = y + SEAT_H + 0.12 + 0.13 * k
                zz = z - end * 0.52
                box(s, V((-0.95, yy, min(zz, zz + end * 0.03))),
                    V((0.95, yy + 0.09, max(zz, zz + end * 0.03))), "slat")
            for x in (-0.85, 0.85):
                part(h, f"bench_leg_{end}_{zr}_{x}",
                     merge(tube([V((x, y, z - end * 0.05)),
                                 V((x, y + SEAT_H, z - end * 0.05)),
                                 V((x, y + SEAT_H + 0.45, z - end * 0.55))],
                                0.02, sides=6),
                           tube([V((x, y, z - end * 0.48)),
                                 V((x, y + SEAT_H, z - end * 0.40))],
                                0.02, sides=6)),
                     M["iron"], levels=0)


def fittings(s, h):
    for end in (1, -1):
        # A pair of bollards each side of the gate, and a rope fender
        # round the stem.
        for side in (-1, 1):
            x, z = side * 0.95, end * (L - 1.05)
            y = deck_y(x, z)
            for dz in (-0.14, 0.14):
                part(h, f"bollard_{end}_{side}_{dz}",
                     loft([(V((x, y, z + dz)), 0.07, 0.07),
                           (V((x, y + 0.22, z + dz)), 0.065, 0.065),
                           (V((x, y + 0.25, z + dz)), 0.09, 0.09),
                           (V((x, y + 0.28, z + dz)), 0.09, 0.09)],
                          RIGHT, sides=12), M["iron"], levels=0)
        part(h, f"stem_fender_{end}",
             blob(V((0, sheer_y(L) - 0.30, end * (L + 0.04))),
                  (0.26, 0.13, 0.15), 12, 6), M["rope"], levels=1)
        # The deck lantern on a post at the gate.
        for side in (-1, 1):
            x, z = side * (GATE + 0.06), end * (L - 0.55)
            y = deck_y(x, z)
            part(h, f"gate_post_{end}_{side}",
                 tube([V((x, y, z)), V((x, y + 1.05, z))], 0.035, sides=8),
                 M["steel"], levels=0)
    # Tyres hung over the side on lanyards.
    for side in (-1, 1):
        for z in (-2.2, 0.0, 2.2):
            x = side * (half_beam(z) + 0.075)
            y = sheer_y(z) - 0.44
            part(h, f"tyre_{side}_{z}",
                 torus(V((x, y, z)), V((1, 0, 0)), UP, 0.15, (0.055, 0.045),
                       18, 6), M["rubber"], levels=0)
            part(h, f"lanyard_{side}_{z}",
                 tube([V((x, y + 0.20, z)),
                       V((side * (half_beam(z) - 0.05),
                          sheer_y(z) + 0.55, z))], 0.012, sides=5),
                 M["rope"], levels=0)
    # Her name down either side of the sheer strake.
    for side in (-1, 1):
        along = -FORWARD if side > 0 else FORWARD
        lettering(s, "BJÖRKÖ", 0.24, 0.006,
                  V((side * (B * 1.016 + 0.003), SHEER - 0.105, 0.0)),
                  along, UP, "letter", font=FONT)


def mast(coll):
    """A metre of tapering spruce mast from its tabernacle; the game
    stretches it."""
    m = assembly("mast", coll, MAST_FOOT, mesh="mast", point="mast_foot")
    part(m, "spar", loft([(V((0, 0, 0)), 0.075, 0.075),
                          (V((0, 1.0, 0)), 0.055, 0.055)],
                         RIGHT, sides=12, close=(True, True)),
         M["cream"], levels=0, origin=MAST_FOOT)
    top = MAST_FOOT + UP * 1.0
    head = assembly("masthead", coll, top, mesh="masthead")
    o = V((0, 0, 0))

    def at(x, y, z):
        return o + V((x, y, z))

    part(head, "truck", loft([(at(0, -0.02, 0), 0.06, 0.06),
                              (at(0, 0.04, 0), 0.08, 0.08),
                              (at(0, 0.08, 0), 0.05, 0.05)],
                             RIGHT, sides=12), M["cream"], levels=0)
    part(head, "yard", tube([at(-0.75, -0.75, 0), at(0.75, -0.75, 0)],
                            0.035, sides=8), M["cream"], levels=0)
    part(head, "lantern", loft([(at(0, -0.45, 0.07), 0.07, 0.07),
                                (at(0, -0.28, 0.07), 0.07, 0.07)],
                               RIGHT, sides=12), M["lamp_white"], levels=0)
    part(head, "lantern_cap", loft([(at(0, -0.28, 0.07), 0.08, 0.08),
                                    (at(0, -0.22, 0.07), 0.03, 0.03)],
                                   RIGHT, sides=12), M["black"], levels=0)
    part(head, "lantern_foot", slab(at(0, -0.47, 0.07), (0.08, 0.02, 0.08)),
         M["black"], levels=0)
    # A blue pennant with a yellow fly, streaming from the truck.
    for name, (a, b), mat in (("pennant", (0.0, 0.70), "flag_blue"),
                              ("pennant_fly", (0.70, 1.10), "flag_yellow")):
        s = Shell()
        rows = []
        for t in (a + (b - a) * i / 6 for i in range(7)):
            half = 0.11 * (1.0 - t / 1.25)
            z = -t
            sag = -0.10 * t * t
            ripple = 0.03 * math.sin(6.0 * t)
            rows.append([at(ripple, -0.05 - half + sag, z),
                         at(ripple, -0.05 + half + sag, z)])
        s.grid(rows, mat)
        s.build(head, name)
    assembly("masthead_lamp", coll, top + at(0, -0.36, 0.07),
             point="masthead_lamp")


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    coll = bpy.data.collections.new("ferry")
    scene.collection.children.link(coll)
    for name, spec in MATERIALS.items():
        M[name] = make_material(name, **spec)

    h = assembly("hull", coll, V((0, 0, 0)), mesh="hull")
    g = assembly("glass", coll, V((0, 0, 0)), mesh="glass")
    s, glass = Shell(), Shell()
    hull(h)
    saloon(s, glass, h)
    wheelhouse(s, glass, h)
    funnel(h)
    rails(h)
    benches(s, h)
    fittings(s, h)
    s.build(h, "fittings")
    glass.build(g, "panes")
    mast(coll)
    for i, (p, end) in enumerate(seat_points()):
        assembly(f"seat_{i + 1:02d}", coll, p, point=f"seat_{i + 1:02d}")
    assembly("wheel_eye", coll, V((0.0, 3.80, 0.0)), point="wheel_eye")
    for end, tag in ((1, "fore"), (-1, "aft")):
        assembly(f"gate_{tag}", coll, V((0.0, deck_y(0, end * (L - 0.4)),
                                         end * (L - 0.4))),
                 point=f"gate_{tag}")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


if __name__ == "__main__":
    build()
