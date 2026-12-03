"""Builds models/pickup.blend: a classic rugged 4x4 Nordic open-bed pickup truck.

    build/blender-nix/bin/blender -b --factory-startup --python tools/figure/pickup.py

A late-80s / 90s body-on-frame 4x4 utility pickup (Toyota Hilux / Nissan King Cab
class): 4.98 m long, 1.80 m wide, 2.96 m wheelbase, 31" all-terrain tyres on deep
steel 6-lug rims, classic two-tone Nordic steel-blue & warm cream paint with
chrome trim, chrome front grille and bumpers, bolted matte-black fender flares,
tubular side steps, extended cab with tinted glass and detailed interior, open
ribbed cargo bed with varnished timber side rails, tailgate, tow hitch, and a
black steel roll bar behind the cab topped with twin chrome off-road spot lamps.

Authored life size in the game's frame -- x to the driver's left, y up, z
forward -- with its origin on the centre line, midway between the axles and at
axle height (WHEEL_RADIUS = 0.40 m above the road).

Assemblies exported by tools/figure/export_model.py:
  - body: ladder frame, axles, nose, cab shell, open cargo bed, timber rails,
    tailgate, roll bar, roof spot lamps, chrome bumpers, mirrors, and exhaust
  - seats: contoured driver & passenger bucket seats, console, shifters, pedals
  - column: steering column
  - steering_wheel: 3-spoke off-road steering wheel, about its hub
  - wheel: right-hand 31x10.5R15 all-terrain tyre on a 6-lug steel rim (the game
    turns it about for the left side)
  - glass: raked windshield, side door windows, quarter glass, and cab rear glass

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, Cage, assembly, blob,  # noqa
                    blender, loft, material, merge, part, slab, torus, tube)

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "pickup.blend")

# Key dimensions (metres); y = 0 is axle height (road at y = -WHEEL_RADIUS).
WHEEL_RADIUS = 0.40
TRACK = 0.78
AXLE = 1.48
ARCH_R = 0.49

W = 0.89              # half body width at beltline
W_ROOF = 0.73         # half roof width (tumblehome)
Z_NOSE = 2.38         # front fascia before bumper
Z_COWL = 0.96         # windshield foot / firewall
Z_HEADER = 0.56       # windshield top
Z_CAB_BACK = -0.44    # back wall of cab
Z_BED_FRONT = -0.48   # front wall of cargo bed (4 cm cab-bed gap)
Z_TAIL = -2.44        # tailgate face

Y_SILL = 0.08         # lower body rocker edge (0.48 m above road)
Y_TRIM = 0.44         # two-tone stripe / chrome molding line
Y_BELT = 0.76         # window sill / bed rail top
Y_EAVE = 1.43         # cab roof eave
Y_ROOF = 1.49         # cab roof crown (1.89 m above road)
Y_FLOOR = 0.24        # cab interior floor
Y_BED = 0.36          # cargo bed floor

SEAT_X = 0.40         # left-hand drive
SEAT_Z = 0.06
SEAT_Y = 0.44         # top of seat cushion
STEERING_HUB = V((SEAT_X, 0.83, 0.54))
COLUMN = (V((SEAT_X, 0.56, 0.88)) - STEERING_HUB).normalized()
STEERING_RADIUS = 0.19

PALETTE = {
    "blue": (0.10, 0.36, 0.78),
    "blue_dark": (0.06, 0.22, 0.54),
    "blue_lower": (0.08, 0.30, 0.68),
    "bedliner": (0.10, 0.105, 0.115),
    "wood": (0.52, 0.32, 0.16),
    "wood_dark": (0.38, 0.22, 0.10),
    "chrome": (0.85, 0.87, 0.89),
    "steel": (0.58, 0.60, 0.63),
    "dark_steel": (0.12, 0.13, 0.15),
    "chassis": (0.08, 0.085, 0.095),
    "rubber": (0.055, 0.055, 0.06),
    "tire": (0.065, 0.065, 0.07),
    "seat": (0.28, 0.24, 0.21),
    "seat_trim": (0.17, 0.15, 0.14),
    "dash": (0.12, 0.125, 0.135),
    "lining": (0.34, 0.33, 0.31),
    "glass": (0.12, 0.17, 0.20),
    "mirror": (0.80, 0.83, 0.86),
    "headlight": (1.0, 0.96, 0.84),
    "fog_lamp": (1.0, 0.88, 0.46),
    "amber": (1.0, 0.56, 0.07),
    "tail_light": (0.96, 0.11, 0.08),
    "reverse": (0.96, 0.97, 0.98),
    "tow_red": (0.76, 0.10, 0.08),
    "white": (0.94, 0.94, 0.92),
    "plate_blue": (0.09, 0.24, 0.68),
    "gauge_face": (0.94, 0.94, 0.90),
}

LAMPS = ("headlight", "fog_lamp", "amber", "tail_light", "reverse")

FINISH = {
    "blue": dict(metallic=0.22, roughness=0.28, coat=0.75, coat_roughness=0.04),
    "blue_dark": dict(metallic=0.20, roughness=0.34, coat=0.55),
    "blue_lower": dict(metallic=0.22, roughness=0.30, coat=0.70, coat_roughness=0.04),
    "bedliner": dict(roughness=0.90),
    "wood": dict(roughness=0.58, coat=0.25),
    "wood_dark": dict(roughness=0.66),
    "chrome": dict(metallic=1.0, roughness=0.09),
    "steel": dict(metallic=0.80, roughness=0.30),
    "dark_steel": dict(metallic=0.45, roughness=0.52),
    "chassis": dict(metallic=0.30, roughness=0.72),
    "rubber": dict(roughness=0.86),
    "tire": dict(roughness=0.92),
    "seat": dict(roughness=0.72, sheen=0.35),
    "seat_trim": dict(roughness=0.68, sheen=0.25),
    "dash": dict(roughness=0.58),
    "lining": dict(roughness=0.84),
    "glass": dict(roughness=0.02, transmission=1.0, ior=1.52,
                  tint=(0.82, 0.90, 0.92)),
    "mirror": dict(metallic=1.0, roughness=0.02),
    "tow_red": dict(roughness=0.36, coat=0.4),
    "white": dict(roughness=0.30, coat=0.4),
    "plate_blue": dict(roughness=0.35),
    "gauge_face": dict(roughness=0.40),
}

O = V((0, 0, 0))


def prism(pts_yz, x0, x1):
    """Extrudes a 2D (y, z) polygon between x = x0 and x = x1."""
    if x0 > x1:
        x0, x1 = x1, x0
    n = len(pts_yz)
    cage = Cage()
    for y, z in pts_yz:
        cage.verts.append(V((x0, y, z)))
    for y, z in pts_yz:
        cage.verts.append(V((x1, y, z)))
    cage.faces.append(list(range(n)))
    cage.faces.append(list(reversed(range(n, 2 * n))))
    for i in range(n):
        j = (i + 1) % n
        cage.faces.append([i, j, n + j, n + i])
    cx = 0.5 * (x0 + x1)
    cy = sum(p[0] for p in pts_yz) / n
    cz = sum(p[1] for p in pts_yz) / n
    cage.orient(lambda _: V((cx, cy, cz)))
    return cage


def side_panel_with_arch(z_start, z_end, y_bot, y_top, z_arch, r_arch,
                         x_in, x_out, segs=12):
    """Builds a crisp side panel from z_start..z_end with a circular wheel-arch
    cutout centred at (y=0, z=z_arch) of radius r_arch."""
    pts = [(y_top, z_start), (y_bot, z_start)]
    z_a = max(z_start + 0.02, z_arch - r_arch)
    z_b = min(z_end - 0.02, z_arch + r_arch)
    if z_b > z_a:
        pts.append((y_bot, z_a))
        for i in range(segs + 1):
            t = i / segs
            ang = math.pi * (1.0 - t)
            za = z_arch + r_arch * math.cos(ang)
            ya = max(y_bot, r_arch * math.sin(ang))
            pts.append((min(y_top - 0.03, ya), za))
        pts.append((y_bot, z_b))
    pts.append((y_bot, z_end))
    pts.append((y_top, z_end))
    return prism(pts, x_in, x_out)


def arch_flare(z_arch, r_in, r_out, x_in, x_out, segs=14):
    """Bolted matte-black wheel-arch fender flare curving over one wheel."""
    cage = Cage()
    rings = []
    for i in range(segs + 1):
        ang = math.pi * (0.04 + 0.92 * i / segs)
        ca, sa = math.cos(ang), math.sin(ang)
        z0 = z_arch + r_in * ca
        y0 = max(Y_SILL - 0.02, r_in * sa)
        z1 = z_arch + r_out * ca
        y1 = max(Y_SILL - 0.02, r_out * sa)
        base = len(cage.verts)
        cage.verts.extend([
            V((x_in, y0, z0)),
            V((x_out, y0, z0)),
            V((x_out, y1, z1)),
            V((x_in, y1, z1)),
        ])
        rings.append(list(range(base, base + 4)))
    for r0, r1 in zip(rings, rings[1:]):
        for k in range(4):
            kn = (k + 1) % 4
            cage.faces.append([r0[k], r0[kn], r1[kn], r1[k]])
    cage.faces.append(list(reversed(rings[0])))
    cage.faces.append(rings[-1])
    xc = 0.5 * (x_in + x_out)
    cage.orient(lambda p: V((xc, 0.5 * (p.y + 0.15), z_arch)))
    return cage


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    coll = bpy.data.collections.new("pickup")
    scene.collection.children.link(coll)
    m = {name: material(name, col, emit=name in LAMPS, **FINISH.get(name, {}))
         for name, col in PALETTE.items()}

    body(coll, m)
    wheel(coll, m)
    seats_and_pedals(coll, m)
    steering(coll, m)
    glass(coll, m)

    # Named points for C++ pickup_render.cc & car_render.cc.
    for tag, z in (("f", AXLE), ("r", -AXLE)):
        for side, x in (("l", TRACK), ("r", -TRACK)):
            assembly(f"wheel_{tag}{side}", coll, V((x, 0.0, z)),
                     point=f"wheel_{tag}{side}")
    assembly("seat_driver", coll, V((SEAT_X, SEAT_Y, SEAT_Z)),
             point="seat_driver")
    assembly("seat_passenger", coll, V((-SEAT_X, SEAT_Y, SEAT_Z)),
             point="seat_passenger")
    assembly("pedal_left", coll, V((SEAT_X + 0.11, Y_FLOOR + 0.10, 0.80)),
             point="pedal_left")
    assembly("pedal_right", coll, V((SEAT_X - 0.11, Y_FLOOR + 0.10, 0.80)),
             point="pedal_right")
    assembly("footrest_left", coll, V((-SEAT_X + 0.11, Y_FLOOR + 0.06, 0.78)),
             point="footrest_left")
    assembly("footrest_right", coll, V((-SEAT_X - 0.11, Y_FLOOR + 0.06, 0.78)),
             point="footrest_right")
    assembly("tow_ball", coll, V((0.0, 0.03, Z_TAIL - 0.16)),
             point="tow_ball")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT)
    print(f"wrote {OUT}")


def body(coll, m):
    b = assembly("body", coll, O, mesh="body")

    # ------------------------------------------------------------------
    # 1. Heavy ladder chassis, solid 4x4 axles, transfer case, exhaust
    # ------------------------------------------------------------------
    for s in (-1, 1):
        # Main longitudinal steel C-channel rails.
        part(b, f"rail_{s}",
             slab(V((0.40 * s, 0.02, -0.04)), (0.055, 0.075, 2.38)),
             m["chassis"], levels=0)
        # Rear leaf-spring packs.
        part(b, f"leaf_{s}",
             tube([V((0.48 * s, 0.02, -AXLE + 0.52)),
                   V((0.48 * s, -0.05, -AXLE)),
                   V((0.48 * s, 0.02, -AXLE - 0.52))], 0.026, sides=6),
             m["dark_steel"], levels=0)
        # Front coil-over shocks.
        part(b, f"coil_{s}",
             loft([(V((0.48 * s, 0.04, AXLE)), 0.052, 0.052),
                   (V((0.48 * s, 0.34, AXLE)), 0.052, 0.052)],
                  FORWARD, sides=10),
             m["dark_steel"], levels=0)
    # Crossmembers.
    for idx, zc in enumerate((2.20, 0.90, -0.30, -1.48, -2.35)):
        part(b, f"xmem_{idx}",
             slab(V((0.0, 0.02, zc)), (0.44, 0.055, 0.055)),
             m["chassis"], levels=0)
    # Solid front & rear differential axles + pumpkin housings.
    for tag, za in (("front", AXLE), ("rear", -AXLE)):
        part(b, f"axle_{tag}",
             loft([(V((-TRACK + 0.14, 0.0, za)), 0.052, 0.052),
                   (V((TRACK - 0.14, 0.0, za)), 0.052, 0.052)], UP, sides=10),
             m["chassis"], levels=0)
        part(b, f"diff_{tag}",
             blob(V((0.12 if tag == "front" else -0.06, 0.0, za)),
                  (0.14, 0.13, 0.14), 10, 8),
             m["dark_steel"], levels=0)
    # Driveshafts & transfer case.
    part(b, "transfer_case",
         slab(V((0.0, 0.01, 0.12)), (0.20, 0.14, 0.36)),
         m["dark_steel"], levels=0, bevel=0.02)
    part(b, "shaft_rear",
         tube([V((0.0, 0.01, -0.22)), V((-0.06, 0.0, -AXLE + 0.12))],
              0.032, sides=8), m["steel"], levels=0)
    part(b, "shaft_front",
         tube([V((0.06, 0.01, 0.44)), V((0.12, 0.0, AXLE - 0.12))],
              0.028, sides=8), m["steel"], levels=0)
    # Front steel skid plate angled up to bumper.
    part(b, "skid_plate",
         slab(V((0.0, -0.02, 2.02)), (0.42, 0.016, 0.34),
              axes=(RIGHT, V((0, 0.88, -0.47)).normalized(),
                    V((0, 0.47, 0.88)).normalized())),
         m["steel"], levels=0)
    # Aluminized steel exhaust tailpipe behind rear-right wheel.
    part(b, "exhaust_pipe",
         tube([V((-0.34, 0.04, -1.60)),
               V((-0.52, 0.02, -2.02)),
               V((-0.82, 0.00, -2.14))], 0.032, sides=10),
         m["steel"], levels=0)

    # ------------------------------------------------------------------
    # 2. Front nose, sculpted bonnet, fenders, wheel arches & two-tone trim
    # ------------------------------------------------------------------
    # Inner engine bay core + dark firewall.
    part(b, "engine_core",
         slab(V((0.0, 0.40, 1.66)), (0.52, 0.32, 0.64)),
         m["chassis"], levels=0)
    # Sculpted sloping hood (slight center power-bulge & bevelled edges).
    hood_y_back = Y_BELT + 0.03
    hood_y_front = Y_BELT - 0.06
    hood_dir = V((0.0, hood_y_front - hood_y_back, Z_NOSE - Z_COWL)).normalized()
    hood_up = hood_dir.cross(RIGHT).normalized()
    hood_len = (V((0.0, hood_y_front, Z_NOSE)) -
                V((0.0, hood_y_back, Z_COWL))).length
    part(b, "hood_main",
         slab(V((0.0, 0.5 * (hood_y_back + hood_y_front) - 0.01,
                 0.5 * (Z_COWL + Z_NOSE))),
              (W - 0.06, 0.042, 0.5 * hood_len),
              axes=(RIGHT, hood_up, hood_dir)),
         m["blue"], levels=0, bevel=0.028)
    # Subtle raised center hood crest.
    part(b, "hood_crest",
         slab(V((0.0, 0.5 * (hood_y_back + hood_y_front) + 0.022,
                 0.5 * (Z_COWL + Z_NOSE) - 0.04)),
              (0.42, 0.022, 0.44 * hood_len),
              axes=(RIGHT, hood_up, hood_dir)),
         m["blue"], levels=0, bevel=0.018)
    # Cowl vent strip at base of windshield.
    part(b, "cowl_panel",
         slab(V((0.0, Y_BELT + 0.015, Z_COWL + 0.05)), (W - 0.05, 0.032, 0.09)),
         m["blue_dark"], levels=0, bevel=0.012)
    part(b, "cowl_grille",
         slab(V((0.0, Y_BELT + 0.045, Z_COWL + 0.05)), (0.52, 0.010, 0.045)),
         m["dark_steel"], levels=0)

    # Front left/right fenders with crisp wheel-arch cutouts + cream lower band.
    for s in (-1, 1):
        x0, x1 = (W - 0.14) * s, W * s
        # Upper metallic blue fender panel.
        part(b, f"front_fender_top_{s}",
             side_panel_with_arch(Z_COWL, Z_NOSE, Y_TRIM, Y_BELT - 0.01,
                                  AXLE, ARCH_R, x0, x1),
             m["blue"], levels=0, smooth=False)
        # Lower cream two-tone fender panel.
        part(b, f"front_fender_bot_{s}",
             side_panel_with_arch(Z_COWL, Z_NOSE, Y_SILL, Y_TRIM,
                                  AXLE, ARCH_R, x0, x1),
             m["blue_lower"], levels=0, smooth=False)
        # Front chrome side trim molding.
        for z0, z1 in ((Z_COWL + 0.02, AXLE - ARCH_R - 0.05),
                       (AXLE + ARCH_R + 0.05, Z_NOSE - 0.02)):
            if z1 > z0 + 0.03:
                part(b, f"f_trim_{s}_{z0:.2f}",
                     slab(V(((W + 0.008) * s, Y_TRIM, 0.5 * (z0 + z1))),
                          (0.012, 0.018, 0.5 * (z1 - z0))),
                     m["chrome"], levels=0)
        # Bolted matte-black front fender flare.
        part(b, f"f_flare_{s}",
             arch_flare(AXLE, ARCH_R - 0.01, ARCH_R + 0.068,
                        (W - 0.01) * s, (W + 0.062) * s),
             m["rubber"], levels=0, smooth=False)
        # Front rubber mudflap behind front wheel.
        part(b, f"f_mudflap_{s}",
             slab(V((TRACK * s, -0.02, AXLE - ARCH_R - 0.04)),
                  (0.15, 0.16, 0.014)),
             m["rubber"], levels=0)

    # ------------------------------------------------------------------
    # 3. Front grille, halogen headlamps, chrome bumper, tow hooks
    # ------------------------------------------------------------------
    # Front valence panel below grille.
    part(b, "front_valence",
         slab(V((0.0, 0.24, Z_NOSE - 0.03)), (W - 0.04, 0.15, 0.04)),
         m["blue_lower"], levels=0)
    # Recessed dark radiator backing + chrome outer grille bezel.
    part(b, "grille_back",
         slab(V((0.0, 0.54, Z_NOSE - 0.02)), (0.56, 0.16, 0.03)),
         m["chassis"], levels=0)
    # Chrome perimeter frame.
    part(b, "grille_top",
         slab(V((0.0, 0.70, Z_NOSE)), (0.58, 0.020, 0.028)),
         m["chrome"], levels=0)
    part(b, "grille_bot",
         slab(V((0.0, 0.39, Z_NOSE)), (0.58, 0.020, 0.028)),
         m["chrome"], levels=0)
    for s in (-1, 1):
        part(b, f"grille_side_{s}",
             slab(V((0.57 * s, 0.545, Z_NOSE)), (0.020, 0.165, 0.028)),
             m["chrome"], levels=0)
    # Horizontal chrome grille slats + center badge bar.
    for row in range(4):
        gy = 0.44 + row * 0.072
        part(b, f"grille_slat_{row}",
             slab(V((0.0, gy, Z_NOSE + 0.004)), (0.55, 0.010, 0.018)),
             m["chrome"], levels=0)
    part(b, "grille_badge",
         slab(V((0.0, 0.545, Z_NOSE + 0.016)), (0.14, 0.034, 0.014)),
         m["blue_dark"], levels=0, bevel=0.005)
    part(b, "grille_badge_rim",
         slab(V((0.0, 0.545, Z_NOSE + 0.012)), (0.155, 0.044, 0.010)),
         m["chrome"], levels=0)

    # Rectangular chrome-bezel halogen headlights + amber corner markers.
    for s in (-1, 1):
        part(b, f"headlamp_bezel_{s}",
             slab(V((0.70 * s, 0.545, Z_NOSE - 0.005)), (0.125, 0.115, 0.026)),
             m["chrome"], levels=0, bevel=0.008)
        part(b, f"headlamp_lens_{s}",
             slab(V((0.70 * s, 0.545, Z_NOSE + 0.010)), (0.105, 0.095, 0.014)),
             m["headlight"], levels=0)
        part(b, f"corner_marker_{s}",
             slab(V((0.865 * s, 0.545, Z_NOSE - 0.04)), (0.035, 0.105, 0.045)),
             m["amber"], levels=0, bevel=0.008)
        # Bumper-mounted amber turn indicator (proud of front bumper).
        part(b, f"bumper_turn_{s}",
             slab(V((0.56 * s, 0.21, Z_NOSE + 0.124)), (0.09, 0.030, 0.016)),
             m["amber"], levels=0)

    # Chunky wraparound chrome front bumper + black rubber end caps & guards.
    part(b, "front_bumper",
         slab(V((0.0, 0.20, Z_NOSE + 0.06)), (W + 0.04, 0.088, 0.065)),
         m["chrome"], levels=0, bevel=0.016)
    for s in (-1, 1):
        part(b, f"f_bumper_cap_{s}",
             slab(V(((W + 0.02) * s, 0.20, Z_NOSE - 0.03)),
                  (0.045, 0.085, 0.11)),
             m["rubber"], levels=0, bevel=0.012)
        part(b, f"f_overrider_{s}",
             slab(V((0.36 * s, 0.22, Z_NOSE + 0.125)), (0.032, 0.10, 0.030)),
             m["rubber"], levels=0, bevel=0.008)
        # Red front recovery tow hooks beneath bumper.
        part(b, f"tow_hook_{s}",
             torus(V((0.40 * s, 0.06, Z_NOSE + 0.04)), RIGHT, FORWARD,
                   0.045, (0.014, 0.014), 12, 6),
             m["tow_red"], levels=0)
    # Front Swedish license plate.
    part(b, "front_plate",
         slab(V((0.0, 0.19, Z_NOSE + 0.13)), (0.24, 0.055, 0.008)),
         m["white"], levels=0)
    part(b, "front_plate_eu",
         slab(V((0.208, 0.19, Z_NOSE + 0.136)), (0.028, 0.052, 0.006)),
         m["plate_blue"], levels=0)

    # ------------------------------------------------------------------
    # 4. Extended Cab (doors, floor, dash, pillars, roof, mirrors, steps)
    # ------------------------------------------------------------------
    # Cab floor pan & firewall.
    part(b, "cab_floor",
         slab(V((0.0, Y_FLOOR - 0.03, 0.5 * (Z_COWL + Z_CAB_BACK))),
              (W - 0.04, 0.04, 0.5 * (Z_COWL - Z_CAB_BACK))),
         m["chassis"], levels=0)
    part(b, "firewall",
         slab(V((0.0, 0.50, Z_COWL)), (W - 0.06, 0.28, 0.035)),
         m["chassis"], levels=0)

    # Cab doors & rocker panels (two-tone blue upper + cream lower + chrome).
    for s in (-1, 1):
        # Upper blue door skin.
        part(b, f"door_top_{s}",
             slab(V(((W - 0.04) * s, 0.5 * (Y_TRIM + Y_BELT),
                     0.5 * (Z_COWL + Z_CAB_BACK))),
                  (0.045, 0.5 * (Y_BELT - Y_TRIM),
                   0.5 * (Z_COWL - Z_CAB_BACK))),
             m["blue"], levels=0, bevel=0.010)
        # Lower cream door skin.
        part(b, f"door_bot_{s}",
             slab(V(((W - 0.04) * s, 0.5 * (Y_SILL + Y_TRIM),
                     0.5 * (Z_COWL + Z_CAB_BACK))),
                  (0.045, 0.5 * (Y_TRIM - Y_SILL),
                   0.5 * (Z_COWL - Z_CAB_BACK))),
             m["blue_lower"], levels=0, bevel=0.010)
        # Door chrome belt trim strip.
        part(b, f"door_trim_{s}",
             slab(V(((W + 0.008) * s, Y_TRIM, 0.5 * (Z_COWL + Z_CAB_BACK))),
                  (0.012, 0.018, 0.5 * (Z_COWL - Z_CAB_BACK) - 0.02)),
             m["chrome"], levels=0)
        # Chrome door handle.
        part(b, f"door_handle_{s}",
             slab(V(((W + 0.018) * s, Y_BELT - 0.11, -0.05)),
                  (0.018, 0.022, 0.085)),
             m["chrome"], levels=0, bevel=0.006)
        # Tubular black steel side step / rock slider below cab doors.
        part(b, f"side_step_{s}",
             tube([V(((W - 0.14) * s, Y_SILL - 0.06, Z_COWL - 0.14)),
                   V(((W + 0.05) * s, Y_SILL - 0.09, Z_COWL - 0.24)),
                   V(((W + 0.05) * s, Y_SILL - 0.09, Z_CAB_BACK + 0.16)),
                   V(((W - 0.14) * s, Y_SILL - 0.06, Z_CAB_BACK + 0.06))],
                  0.034, sides=10),
             m["dark_steel"], levels=0)
        # Interior door card.
        part(b, f"door_card_{s}",
             slab(V(((W - 0.095) * s, 0.52, 0.5 * (Z_COWL + Z_CAB_BACK))),
                  (0.020, 0.22, 0.5 * (Z_COWL - Z_CAB_BACK) - 0.05)),
             m["lining"], levels=0)

    # Cab back bulkhead below rear window (inset slightly in Z to avoid
    # coplanar overlap with door rear edges).
    part(b, "cab_back_top",
         slab(V((0.0, 0.5 * (Y_TRIM + Y_BELT), Z_CAB_BACK + 0.042)),
              (W - 0.02, 0.5 * (Y_BELT - Y_TRIM), 0.032)),
         m["blue"], levels=0)
    part(b, "cab_back_bot",
         slab(V((0.0, 0.5 * (Y_SILL + Y_TRIM), Z_CAB_BACK + 0.042)),
              (W - 0.02, 0.5 * (Y_TRIM - Y_SILL), 0.032)),
         m["blue_lower"], levels=0)

    # Greenhouse pillars (raked A-pillars, B-pillars, C-pillars) with tumblehome.
    for s in (-1, 1):
        # Raked A-pillar.
        part(b, f"a_pillar_{s}",
             tube([V(((W - 0.03) * s, Y_BELT - 0.02, Z_COWL - 0.02)),
                   V(((W_ROOF + 0.02) * s, Y_EAVE, Z_HEADER))],
                  0.036, sides=8),
             m["blue"], levels=0)
        # B-pillar between door glass and extended-cab quarter glass.
        part(b, f"b_pillar_{s}",
             tube([V(((W - 0.03) * s, Y_BELT - 0.02, -0.14)),
                   V(((W_ROOF + 0.02) * s, Y_EAVE, -0.16))],
                  0.038, sides=8),
             m["blue"], levels=0)
        # Thick C-pillar framing rear cab corners.
        c_pts = [
            (Y_BELT - 0.02, Z_CAB_BACK),
            (Y_BELT - 0.02, Z_CAB_BACK + 0.14),
            (Y_EAVE + 0.01, Z_CAB_BACK + 0.12),
            (Y_EAVE + 0.01, Z_CAB_BACK),
        ]
        part(b, f"c_pillar_{s}",
             prism(c_pts, (W_ROOF - 0.04) * s, (W - 0.02) * s),
             m["blue"], levels=0, smooth=False)
        # Roof side drip rail.
        part(b, f"drip_rail_{s}",
             tube([V(((W_ROOF + 0.02) * s, Y_EAVE, Z_HEADER)),
                   V(((W_ROOF + 0.02) * s, Y_EAVE, Z_CAB_BACK + 0.02))],
                  0.028, sides=8),
             m["blue"], levels=0)

    # Rear cab header bar above rear window.
    part(b, "rear_header",
         slab(V((0.0, Y_EAVE - 0.02, Z_CAB_BACK + 0.04)),
              (W_ROOF, 0.055, 0.045)),
         m["blue"], levels=0)
    # Windshield top header bar.
    part(b, "front_header",
         slab(V((0.0, Y_EAVE - 0.01, Z_HEADER + 0.02)),
              (W_ROOF + 0.02, 0.045, 0.05)),
         m["blue"], levels=0)
    # Gently crowned cab roof panel + headliner.
    part(b, "cab_roof",
         slab(V((0.0, Y_ROOF - 0.02, 0.5 * (Z_HEADER + Z_CAB_BACK))),
              (W_ROOF + 0.02, 0.040, 0.5 * (Z_HEADER - Z_CAB_BACK) + 0.02)),
         m["blue"], levels=0, bevel=0.026)

    # Door-mounted side mirrors on chrome brackets + windshield wipers + antenna.
    for s in (-1, 1):
        part(b, f"mirror_arm_{s}",
             tube([V(((W + 0.01) * s, Y_BELT + 0.06, 0.68)),
                   V(((W + 0.16) * s, Y_BELT + 0.12, 0.66)),
                   V(((W + 0.16) * s, Y_BELT + 0.25, 0.66))], 0.012, sides=6),
             m["chrome"], levels=0)
        part(b, f"mirror_head_{s}",
             slab(V(((W + 0.17) * s, Y_BELT + 0.20, 0.67)),
                  (0.032, 0.095, 0.024)),
             m["chrome"], levels=0, bevel=0.008)
        part(b, f"mirror_glass_{s}",
             slab(V(((W + 0.17) * s, Y_BELT + 0.20, 0.648)),
                  (0.024, 0.084, 0.006)),
             m["mirror"], levels=0)
        # Windshield wipers.
        part(b, f"wiper_{s}",
             tube([V((0.28 * s, Y_BELT + 0.04, Z_COWL - 0.02)),
                   V((0.28 * s + 0.26, Y_BELT + 0.18, Z_COWL - 0.12))],
                  0.009, sides=6),
             m["rubber"], levels=0)
    # Whip radio antenna on front-right A-pillar/fender.
    part(b, "antenna",
         tube([V((-(W - 0.05), Y_BELT + 0.02, Z_COWL + 0.06)),
               V((-(W - 0.04), Y_ROOF + 0.32, Z_COWL - 0.04))],
              0.006, sides=6),
         m["steel"], levels=0)

    # Dashboard, instrument cluster & glovebox inside the cab.
    part(b, "dashboard",
         slab(V((0.0, 0.72, 0.80)), (W - 0.09, 0.11, 0.17)),
         m["dash"], levels=0, bevel=0.025)
    part(b, "gauge_hood",
         slab(V((SEAT_X, 0.83, 0.80)), (0.20, 0.065, 0.13)),
         m["dash"], levels=0, bevel=0.018)
    for gx in (-0.09, 0.0, 0.09):
        part(b, f"dial_{gx:.2f}",
             loft([(V((SEAT_X + gx, 0.82, 0.675)), 0.032, 0.032),
                   (V((SEAT_X + gx, 0.82, 0.662)), 0.030, 0.030)], UP, sides=10),
             m["gauge_face"], levels=0)

    # ------------------------------------------------------------------
    # 5. Open ribbed cargo bed, timber stake rails, tailgate & rear bumper
    # ------------------------------------------------------------------
    # Dark textured bedliner floor + longitudinal stiffening ribs.
    part(b, "bed_floor",
         slab(V((0.0, Y_BED - 0.025, 0.5 * (Z_BED_FRONT + Z_TAIL))),
              (W - 0.06, 0.032, 0.5 * (Z_BED_FRONT - Z_TAIL))),
         m["bedliner"], levels=0)
    for rx in (-0.54, -0.36, -0.18, 0.0, 0.18, 0.36, 0.54):
        part(b, f"bed_rib_{rx:.2f}",
             slab(V((rx, Y_BED + 0.012, 0.5 * (Z_BED_FRONT + Z_TAIL) + 0.02)),
                  (0.028, 0.010, 0.5 * (Z_BED_FRONT - Z_TAIL) - 0.06)),
             m["dark_steel"], levels=0)
    # Cargo bed front bulkhead wall (behind cab).
    part(b, "bed_front_wall",
         slab(V((0.0, 0.5 * (Y_BED + Y_BELT), Z_BED_FRONT - 0.03)),
              (W - 0.04, 0.5 * (Y_BELT - Y_BED), 0.032)),
         m["bedliner"], levels=0)

    # Outer & inner cargo bed side walls with sculpted rear wheel arches.
    for s in (-1, 1):
        # Upper metallic blue bed side panel.
        part(b, f"bed_side_top_{s}",
             side_panel_with_arch(Z_TAIL, Z_BED_FRONT, Y_TRIM, Y_BELT,
                                  -AXLE, ARCH_R, (W - 0.10) * s, W * s),
             m["blue"], levels=0, smooth=False)
        # Lower cream two-tone bed side panel.
        part(b, f"bed_side_bot_{s}",
             side_panel_with_arch(Z_TAIL, Z_BED_FRONT, Y_SILL, Y_TRIM,
                                  -AXLE, ARCH_R, (W - 0.10) * s, W * s),
             m["blue_lower"], levels=0, smooth=False)
        # Inner dark bedliner side wall.
        part(b, f"bed_inner_{s}",
             slab(V(((W - 0.115) * s, 0.5 * (Y_BED + Y_BELT),
                     0.5 * (Z_BED_FRONT + Z_TAIL))),
                  (0.022, 0.5 * (Y_BELT - Y_BED),
                   0.5 * (Z_BED_FRONT - Z_TAIL) - 0.02)),
             m["bedliner"], levels=0)
        # Interior rear wheel-well housing box inside the open bed.
        part(b, f"wheel_tub_{s}",
             slab(V(((W - 0.24) * s, Y_BED + 0.14, -AXLE)),
                  (0.14, 0.14, 0.44)),
             m["bedliner"], levels=0, bevel=0.03)
        # Dark rubber top bed-rail cap.
        part(b, f"bed_cap_{s}",
             slab(V(((W - 0.05) * s, Y_BELT + 0.015,
                     0.5 * (Z_BED_FRONT + Z_TAIL))),
                  (0.060, 0.018, 0.5 * (Z_BED_FRONT - Z_TAIL))),
             m["rubber"], levels=0, bevel=0.008)
        # Varnished Nordic timber side stake rails along the cargo bed!
        for p_idx, pz in enumerate((-0.62, -1.48, -2.30)):
            part(b, f"stake_post_{s}_{p_idx}",
                 slab(V(((W - 0.05) * s, Y_BELT + 0.15, pz)),
                      (0.024, 0.14, 0.026)),
                 m["dark_steel"], levels=0)
        for slat_y in (Y_BELT + 0.11, Y_BELT + 0.24):
            part(b, f"wood_rail_{s}_{slat_y:.2f}",
                 slab(V(((W - 0.05) * s, slat_y, -1.46)),
                      (0.022, 0.042, 0.88)),
                 m["wood"], levels=0, bevel=0.006)
        # Chrome side molding strips along bed.
        for z0, z1 in ((Z_TAIL + 0.03, -AXLE - ARCH_R - 0.05),
                       (-AXLE + ARCH_R + 0.05, Z_BED_FRONT - 0.02)):
            if z1 > z0 + 0.03:
                part(b, f"b_trim_{s}_{z0:.2f}",
                     slab(V(((W + 0.008) * s, Y_TRIM, 0.5 * (z0 + z1))),
                          (0.012, 0.018, 0.5 * (z1 - z0))),
                     m["chrome"], levels=0)
        # Bolted matte-black rear fender flare + mudflap.
        part(b, f"r_flare_{s}",
             arch_flare(-AXLE, ARCH_R - 0.01, ARCH_R + 0.068,
                        (W - 0.01) * s, (W + 0.062) * s),
             m["rubber"], levels=0, smooth=False)
        part(b, f"r_mudflap_{s}",
             slab(V((TRACK * s, -0.02, -AXLE - ARCH_R - 0.04)),
                  (0.15, 0.16, 0.014)),
             m["rubber"], levels=0)
        # Fuel filler door on driver-side rear quarter.
        if s == 1:
            part(b, "fuel_door",
                 slab(V(((W + 0.004) * s, 0.60, -0.82)),
                      (0.008, 0.075, 0.085)),
                 m["blue_dark"], levels=0, bevel=0.004)

    # Tailgate (blue upper + cream lower + inner bedliner + chrome handle).
    part(b, "tailgate_top",
         slab(V((0.0, 0.5 * (Y_TRIM + Y_BELT), Z_TAIL + 0.03)),
              (W - 0.10, 0.5 * (Y_BELT - Y_TRIM), 0.038)),
         m["blue"], levels=0, bevel=0.010)
    part(b, "tailgate_bot",
         slab(V((0.0, 0.5 * (Y_BED + Y_TRIM) - 0.04, Z_TAIL + 0.03)),
              (W - 0.10, 0.5 * (Y_TRIM - Y_BED) + 0.04, 0.038)),
         m["blue_lower"], levels=0, bevel=0.010)
    part(b, "tailgate_inner",
         slab(V((0.0, 0.5 * (Y_BED + Y_BELT), Z_TAIL + 0.070)),
              (W - 0.12, 0.5 * (Y_BELT - Y_BED), 0.012)),
         m["bedliner"], levels=0)
    part(b, "tailgate_cap",
         slab(V((0.0, Y_BELT + 0.015, Z_TAIL + 0.035)),
              (W - 0.08, 0.018, 0.046)),
         m["rubber"], levels=0, bevel=0.006)
    part(b, "tailgate_trim",
         slab(V((0.0, Y_TRIM, Z_TAIL - 0.012)), (W - 0.11, 0.018, 0.010)),
         m["chrome"], levels=0)
    part(b, "tailgate_handle",
         slab(V((0.0, Y_BELT - 0.10, Z_TAIL - 0.015)), (0.095, 0.026, 0.018)),
         m["chrome"], levels=0, bevel=0.006)

    # Vertical wraparound rear tail lights (red brake, amber turn, white rev).
    for s in (-1, 1):
        part(b, f"tail_housing_{s}",
             slab(V(((W - 0.05) * s, 0.55, Z_TAIL + 0.03)),
                  (0.055, 0.17, 0.055)),
             m["dark_steel"], levels=0, bevel=0.008)
        part(b, f"tail_red_{s}",
             slab(V(((W - 0.05) * s, 0.63, Z_TAIL - 0.022)),
                  (0.046, 0.072, 0.016)),
             m["tail_light"], levels=0)
        part(b, f"tail_amber_{s}",
             slab(V(((W - 0.05) * s, 0.51, Z_TAIL - 0.022)),
                  (0.046, 0.044, 0.016)),
             m["amber"], levels=0)
        part(b, f"tail_rev_{s}",
             slab(V(((W - 0.05) * s, 0.43, Z_TAIL - 0.022)),
                  (0.046, 0.034, 0.016)),
             m["reverse"], levels=0)

    # Rear chrome step bumper, rubber step pad, rear plate & tow ball hitch.
    part(b, "rear_bumper",
         slab(V((0.0, 0.19, Z_TAIL - 0.06)), (W + 0.03, 0.088, 0.070)),
         m["chrome"], levels=0, bevel=0.014)
    part(b, "rear_step_pad",
         slab(V((0.0, 0.282, Z_TAIL - 0.065)), (0.56, 0.012, 0.055)),
         m["rubber"], levels=0)
    part(b, "rear_plate",
         slab(V((0.0, 0.20, Z_TAIL - 0.132)), (0.24, 0.055, 0.008)),
         m["white"], levels=0)
    part(b, "rear_plate_eu",
         slab(V((0.208, 0.20, Z_TAIL - 0.138)), (0.028, 0.052, 0.006)),
         m["plate_blue"], levels=0)
    # Tow hitch receiver + chrome tow ball.
    part(b, "tow_bar",
         slab(V((0.0, 0.06, Z_TAIL - 0.10)), (0.045, 0.035, 0.09)),
         m["dark_steel"], levels=0)
    part(b, "tow_neck",
         loft([(V((0.0, 0.07, Z_TAIL - 0.16)), 0.020, 0.020),
               (V((0.0, 0.13, Z_TAIL - 0.16)), 0.016, 0.016)],
              FORWARD, sides=10),
         m["chrome"], levels=0)
    part(b, "tow_ball_mesh",
         blob(V((0.0, 0.15, Z_TAIL - 0.16)), (0.032, 0.032, 0.032), 10, 8),
         m["chrome"], levels=0)

    # ------------------------------------------------------------------
    # 6. Sports tubular black roll bar & twin chrome roof off-road lamps
    # ------------------------------------------------------------------
    rb_z = Z_BED_FRONT - 0.12
    rb_top = Y_ROOF + 0.04
    # Main hoop rising from bed floor inside the bed rails.
    part(b, "rollbar_hoop",
         tube([V((-(W - 0.16), Y_BED, rb_z)),
               V((-(W - 0.16), Y_BELT + 0.08, rb_z)),
               V((-0.66, rb_top, rb_z)),
               V((0.66, rb_top, rb_z)),
               V(((W - 0.16), Y_BELT + 0.08, rb_z)),
               V(((W - 0.16), Y_BED, rb_z))], 0.036, sides=10),
         m["dark_steel"], levels=0)
    # Sweeping rear kicker struts bracing down onto the wheel tubs.
    for s in (-1, 1):
        part(b, f"rollbar_kicker_{s}",
             tube([V((0.58 * s, rb_top - 0.02, rb_z)),
                   V((0.68 * s, Y_BELT + 0.24, rb_z - 0.34)),
                   V((0.72 * s, Y_BED + 0.26, -AXLE + 0.16))],
                  0.032, sides=10),
             m["dark_steel"], levels=0)
    # Twin round chrome off-road fog/spot lamps on top of the roll bar!
    for sx in (-0.34, 0.34):
        part(b, f"spot_stalk_{sx:.2f}",
             slab(V((sx, rb_top + 0.055, rb_z)), (0.022, 0.040, 0.022)),
             m["dark_steel"], levels=0)
        part(b, f"spot_bucket_{sx:.2f}",
             loft([(V((sx, rb_top + 0.15, rb_z - 0.07)), 0.048, 0.048),
                   (V((sx, rb_top + 0.15, rb_z + 0.04)), 0.095, 0.095)],
                  UP, sides=14),
             m["chrome"], levels=0)
        part(b, f"spot_lens_{sx:.2f}",
             loft([(V((sx, rb_top + 0.15, rb_z + 0.035)), 0.086, 0.086),
                   (V((sx, rb_top + 0.15, rb_z + 0.055)), 0.076, 0.076)],
                  UP, sides=14),
             m["fog_lamp"], levels=0)


def wheel(coll, m):
    """Right-hand 31x10.5R15 all-terrain tyre on a deep 6-lug steel rim."""
    w = assembly("wheel", coll, O, mesh="wheel")
    half_w = 0.135
    # Chunky all-terrain tire carcass.
    part(w, "tyre",
         torus(O, RIGHT, UP, WHEEL_RADIUS - 0.115, (0.115, half_w), 28, 14),
         m["tire"], levels=0)
    # Sculpted knobby outer tread shoulder lugs.
    lugs = []
    n_lugs = 20
    for i in range(n_lugs):
        a = 2.0 * math.pi * i / n_lugs
        ca, sa = math.cos(a), math.sin(a)
        up_r = V((0.0, ca, sa))
        tan_r = V((0.0, -sa, ca))
        for side_x in (-0.075, 0.075):
            shift_a = 0.0 if side_x < 0 else math.pi / n_lugs
            ca2, sa2 = math.cos(a + shift_a), math.sin(a + shift_a)
            u2 = V((0.0, ca2, sa2))
            t2 = V((0.0, -sa2, ca2))
            lugs.append(
                slab(V((side_x, 0.0, 0.0)) + u2 * (WHEEL_RADIUS - 0.012),
                     (0.048, 0.018, 0.042), axes=(RIGHT, u2, t2)))
    part(w, "tread_lugs", merge(*lugs), m["tire"], levels=0)
    # Deep-dish off-road steel wheel barrel + rim lip.
    part(w, "rim_barrel",
         loft([(V((-0.11, 0, 0)), 0.215, 0.215),
               (V((0.09, 0, 0)), 0.215, 0.215)], UP, sides=20),
         m["steel"], levels=0)
    part(w, "rim_lip",
         torus(V((-0.10, 0, 0)), RIGHT, UP, 0.215, (0.016, 0.016), 20, 8),
         m["chrome"], levels=0)
    # Recessed wheel center disc + 6 chrome lug nuts + locking 4x4 hub.
    part(w, "rim_disc",
         loft([(V((-0.07, 0, 0)), 0.195, 0.195),
               (V((-0.03, 0, 0)), 0.195, 0.195)], UP, sides=18),
         m["steel"], levels=0)
    lugs_nuts = []
    for i in range(6):
        a = 2.0 * math.pi * i / 6.0
        lugs_nuts.append(
            loft([(V((-0.09, 0.105 * math.cos(a), 0.105 * math.sin(a))),
                   0.013, 0.013),
                  (V((-0.06, 0.105 * math.cos(a), 0.105 * math.sin(a))),
                   0.014, 0.014)], UP, sides=6))
    part(w, "lug_nuts", merge(*lugs_nuts), m["chrome"], levels=0)
    part(w, "locking_hub",
         loft([(V((-0.125, 0, 0)), 0.056, 0.056),
               (V((-0.055, 0, 0)), 0.068, 0.068)], UP, sides=12),
         m["dark_steel"], levels=0)
    part(w, "hub_dial",
         loft([(V((-0.135, 0, 0)), 0.038, 0.038),
               (V((-0.120, 0, 0)), 0.044, 0.044)], UP, sides=10),
         m["chrome"], levels=0)


def seats_and_pedals(coll, m):
    s = assembly("seats", coll, O, mesh="seats")
    for side in (-1, 1):
        cx = SEAT_X * side
        # Seat base pedestal.
        part(s, f"seat_base_{side}",
             slab(V((cx, Y_FLOOR + 0.09, SEAT_Z)), (0.18, 0.09, 0.18)),
             m["dark_steel"], levels=0)
        # Contoured cushion + side bolsters.
        part(s, f"cushion_{side}",
             slab(V((cx, SEAT_Y - 0.05, SEAT_Z + 0.04)), (0.23, 0.065, 0.24)),
             m["seat"], levels=0, bevel=0.030)
        # Reclined backrest.
        back_up = V((0.0, 0.96, -0.28)).normalized()
        back_fwd = RIGHT.cross(back_up).normalized()
        part(s, f"backrest_{side}",
             slab(V((cx, SEAT_Y + 0.26, SEAT_Z - 0.20)),
                  (0.22, 0.29, 0.062), axes=(RIGHT, back_up, back_fwd)),
             m["seat"], levels=0, bevel=0.032)
        # Headrest + twin chrome posts.
        part(s, f"headrest_{side}",
             slab(V((cx, SEAT_Y + 0.62, SEAT_Z - 0.30)),
                  (0.115, 0.085, 0.048)),
             m["seat_trim"], levels=0, bevel=0.022)
        for px in (-0.045, 0.045):
            part(s, f"hr_post_{side}_{px:.2f}",
                 tube([V((cx + px, SEAT_Y + 0.50, SEAT_Z - 0.27)),
                       V((cx + px, SEAT_Y + 0.58, SEAT_Z - 0.29))],
                      0.008, sides=6),
                 m["chrome"], levels=0)
    # Center console + main gearshift & 4WD transfer-case lever.
    part(s, "console",
         slab(V((0.0, Y_FLOOR + 0.12, 0.16)), (0.13, 0.12, 0.44)),
         m["dash"], levels=0, bevel=0.02)
    part(s, "gearshift",
         tube([V((0.03, Y_FLOOR + 0.20, 0.36)),
               V((0.08, Y_FLOOR + 0.46, 0.30))], 0.012, sides=6),
         m["chrome"], levels=0)
    part(s, "shift_knob",
         blob(V((0.08, Y_FLOOR + 0.48, 0.30)), (0.028, 0.032, 0.028), 10, 8),
         m["rubber"], levels=0)
    part(s, "transfer_lever",
         tube([V((-0.05, Y_FLOOR + 0.20, 0.44)),
               V((-0.06, Y_FLOOR + 0.38, 0.42))], 0.010, sides=6),
         m["dark_steel"], levels=0)
    part(s, "transfer_knob",
         blob(V((-0.06, Y_FLOOR + 0.40, 0.42)), (0.022, 0.024, 0.022), 8, 6),
         m["rubber"], levels=0)
    # Pedals (clutch, brake, accelerator).
    for idx, px in enumerate((SEAT_X + 0.12, SEAT_X, SEAT_X - 0.11)):
        part(s, f"pedal_{idx}",
             slab(V((px, Y_FLOOR + 0.11, 0.80)), (0.034, 0.045, 0.014)),
             m["rubber"], levels=0)


def steering(coll, m):
    col = assembly("column", coll, O, mesh="column")
    part(col, "shaft",
         tube([STEERING_HUB + COLUMN * 0.02, STEERING_HUB + COLUMN * 0.42],
              0.032, sides=10),
         m["dark_steel"], levels=0)

    w = assembly("steering_wheel", coll, STEERING_HUB, mesh="steering_wheel",
                 point="steering_hub")
    part(w, "rim",
         torus(O, COLUMN, RIGHT, STEERING_RADIUS, (0.019, 0.019), 24, 8),
         m["rubber"], levels=0)
    up_w = COLUMN.cross(RIGHT).normalized()
    spokes = [
        tube([COLUMN * 0.02, RIGHT * (STEERING_RADIUS - 0.014)], 0.013,
             sides=6),
        tube([COLUMN * 0.02, -RIGHT * (STEERING_RADIUS - 0.014)], 0.013,
             sides=6),
        tube([COLUMN * 0.02, -up_w * (STEERING_RADIUS - 0.014)], 0.016,
             sides=6),
    ]
    part(w, "spokes", merge(*spokes), m["steel"], levels=0)
    part(w, "boss",
         loft([(COLUMN * 0.05, 0.058, 0.058),
               (COLUMN * -0.02, 0.066, 0.066)], RIGHT, sides=14),
         m["dash"], levels=0)

    assembly("steering_column", coll, STEERING_HUB + COLUMN,
             point="steering_column")
    assembly("grip_left", coll, STEERING_HUB + RIGHT * STEERING_RADIUS,
             point="grip_left")
    assembly("grip_right", coll, STEERING_HUB - RIGHT * STEERING_RADIUS,
             point="grip_right")


def glass(coll, m):
    """Raked front windshield, side cab door & quarter windows, and rear cab
    window."""
    g = assembly("glass", coll, O, mesh="glass")
    ws_dir = V((0.0, Y_EAVE - Y_BELT, Z_HEADER - Z_COWL)).normalized()
    ws_fwd = RIGHT.cross(ws_dir).normalized()
    ws_len = (V((0.0, Y_EAVE, Z_HEADER)) - V((0.0, Y_BELT, Z_COWL))).length
    part(g, "windshield",
         slab(V((0.0, 0.5 * (Y_BELT + Y_EAVE), 0.5 * (Z_COWL + Z_HEADER))),
              (W_ROOF - 0.02, 0.48 * ws_len, 0.008),
              axes=(RIGHT, ws_dir, ws_fwd)),
         m["glass"], levels=0)

    # Side cab windows (trapezoidal door glass hugging the raked A-pillar, plus
    # extended-cab rear quarter window, leaning inward cleanly with tumblehome).
    for s in (-1, 1):
        side_up = V(((W_ROOF - W + 0.04) * s, Y_EAVE - Y_BELT, 0.0)).normalized()
        side_out = (FORWARD.cross(side_up) * s).normalized()
        # Four corners in (y, z) interpolated onto the leaning side plane.
        def side_pt(y, z, off=0.0):
            t = (y - Y_BELT) / (Y_EAVE - Y_BELT)
            x = ((W - 0.03) * (1.0 - t) + (W_ROOF + 0.01) * t) * s
            return V((x, y, z)) + side_out * off

        def leaning_quad(name, yz_corners):
            cage = Cage()
            n = len(yz_corners)
            for y, z in yz_corners:
                cage.verts.append(side_pt(y, z, -0.006))
            for y, z in yz_corners:
                cage.verts.append(side_pt(y, z, 0.006))
            cage.faces.append(list(range(n)))
            cage.faces.append(list(reversed(range(n, 2 * n))))
            for i in range(n):
                j = (i + 1) % n
                cage.faces.append([i, j, n + j, n + i])
            cy = sum(p[0] for p in yz_corners) / n
            cz = sum(p[1] for p in yz_corners) / n
            cage.orient(lambda _: side_pt(cy, cz, 0.0))
            part(g, name, cage, m["glass"], levels=0, smooth=False)

        leaning_quad(f"door_glass_{s}", [
            (Y_BELT + 0.01, -0.14),
            (Y_EAVE - 0.01, -0.16),
            (Y_EAVE - 0.01, Z_HEADER),
            (Y_BELT + 0.01, Z_COWL - 0.03),
        ])
        leaning_quad(f"quarter_glass_{s}", [
            (Y_BELT + 0.01, Z_CAB_BACK + 0.13),
            (Y_EAVE - 0.01, Z_CAB_BACK + 0.11),
            (Y_EAVE - 0.01, -0.17),
            (Y_BELT + 0.01, -0.15),
        ])

    # Wide rear cab window looking out over the open cargo bed.
    part(g, "rear_window",
         slab(V((0.0, 0.5 * (Y_BELT + Y_EAVE) - 0.01, Z_CAB_BACK + 0.04)),
              (W_ROOF - 0.09, 0.5 * (Y_EAVE - Y_BELT) - 0.05, 0.008)),
         m["glass"], levels=0)


if __name__ == "__main__":
    build()
