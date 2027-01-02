"""Builds models/fire_truck.blend: a Nordic 4x4 forestry fire engine.

    Blender -b --factory-startup --python tools/figure/fire_truck.py

A heavy Swedish/Nordic 4x4 municipal & forestry fire tender (Scania P-series /
Volvo FMX class släckbil): 6.5 m long, 2.32 m wide, forward-control rounded
steel cab with raked panoramic windscreen, chrome multi-bar grille, wraparound
steel bumper and tubular forestry bullbar, boarding steps, dual wing mirrors,
vertical chrome exhaust stack, sculpted wheel arches over chunky off-road tyres,
three recessed brushed-aluminum roll-up locker bays per side, Swedish reflective
white band and yellow/red rear safety chevrons, recessed rear pump panel with
pressure gauges, valve handles, brass Storz couplings, and booster hose reel,
roof walkway with extension ladder, suction hoses, rear access ladder, low-
profile LED blue emergency lightbar, rear corner beacons, and an articulated
roof-mounted high-pressure water monitor.

Authored life size in the game's frame -- x to the driver's left, y up, z
forward -- with its origin on the centre line, midway between the axles and at
axle height (WHEEL_RADIUS = 0.50 m above the road).

Assemblies exported by tools/figure/export_model.py:
  - body: chassis, axles, cab shell, tank superstructure, lockers, pump bay,
    ladders, suction hoses, roof lightbar, and monitor pedestal
  - seats: contoured high-back driver & passenger air-ride seats + shifter
  - column: steering column
  - steering_wheel: 3-spoke heavy truck wheel, about its hub
  - wheel: right-hand 14.00R20 forestry tyre on a deep red steel rim (the game
    turns it about for the left side)
  - glass: raked windshield, side door glass, and translucent lightbar domes
  - cannon_turret: roof monitor swivel yoke, pivoted at cannon_base
  - cannon_barrel: tapered monitor barrel + brass nozzle, pivoted at
    barrel_pivot

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, Cage, assembly, blob,  # noqa
                    blender, loft, material, merge, part, slab,
                    torus, tube)

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "fire_truck.blend")

# Key dimensions (metres); y = 0 is axle height (road at y = -WHEEL_RADIUS).
WHEEL_RADIUS = 0.50
TRACK = 1.04
AXLE = 1.85
ARCH_R = 0.62          # wheel-arch cutout radius around each axle

W_CAB = 1.13           # half width of cab at belt
W_BODY = 1.16          # half width of rear apparatus body
ROOF_Y = 2.38          # roof deck height above axle (2.88 m above road)

# Opening centre and half extents (z, half width, y, half height).
LOCKERS = (("fore", -0.20, 0.59, 1.28, 0.71),
           ("mid", -1.85, 0.61, 1.50, 0.49),
           ("aft", -2.79, 0.28, 1.28, 0.71))

SEAT_X = 0.52          # left-hand drive
SEAT_Z = 1.72
SEAT_Y = 0.88          # top of seat cushion
STEERING_HUB = V((SEAT_X, 1.38, 2.22))
COLUMN = (V((SEAT_X, 1.04, 2.54)) - STEERING_HUB).normalized()
STEERING_RADIUS = 0.22

CANNON_BASE = V((0.0, ROOF_Y + 0.04, -0.22))
BARREL_PIVOT = V((0.0, ROOF_Y + 0.34, -0.22))
NOZZLE_TIP = V((0.0, ROOF_Y + 0.34, 0.74))

PALETTE = {
    "red": (0.78, 0.115, 0.075),
    "red_dark": (0.52, 0.045, 0.04),
    "white": (0.94, 0.94, 0.92),
    "high_vis": (0.95, 0.82, 0.06),
    "chrome": (0.84, 0.86, 0.88),
    "aluminum": (0.68, 0.71, 0.74),
    "shutter": (0.79, 0.79, 0.77),
    "steel": (0.36, 0.38, 0.41),
    "dark_steel": (0.12, 0.13, 0.15),
    "chassis": (0.08, 0.085, 0.095),
    "rubber": (0.105, 0.11, 0.12),
    "tire": (0.15, 0.145, 0.14),
    "brass": (0.84, 0.65, 0.22),
    "seat": (0.16, 0.17, 0.19),
    "seat_accent": (0.62, 0.10, 0.09),
    "dash": (0.11, 0.115, 0.125),
    "lining": (0.28, 0.29, 0.31),
    "glass": (0.13, 0.18, 0.21),
    "mirror": (0.80, 0.83, 0.86),
    "blue_dome": (0.08, 0.36, 0.98),
    "blue_led": (0.35, 0.72, 1.0),
    "headlight": (1.0, 0.96, 0.84),
    "amber": (1.0, 0.56, 0.07),
    "tail_light": (1.0, 0.12, 0.08),
    "reverse": (0.96, 0.97, 0.98),
    "gauge_face": (0.95, 0.95, 0.92),
    "valve_blue": (0.12, 0.42, 0.86),
    "plate_blue": (0.09, 0.24, 0.68),
}

LAMPS = ("headlight", "amber", "tail_light", "reverse", "blue_led")

FINISH = {
    "red": dict(roughness=0.31, coat=0.67, coat_roughness=0.16),
    "red_dark": dict(roughness=0.35, coat=0.4),
    "white": dict(roughness=0.26, coat=0.55),
    "high_vis": dict(roughness=0.28, coat=0.45),
    "chrome": dict(metallic=1.0, roughness=0.10),
    "aluminum": dict(metallic=0.82, roughness=0.32),
    "shutter": dict(metallic=0.76, roughness=0.46),
    "steel": dict(metallic=0.72, roughness=0.40),
    "dark_steel": dict(metallic=0.45, roughness=0.55),
    "chassis": dict(metallic=0.30, roughness=0.72),
    "rubber": dict(roughness=0.65),
    "tire": dict(roughness=0.83),
    "brass": dict(metallic=0.92, roughness=0.22),
    "seat": dict(roughness=0.68, sheen=0.30),
    "seat_accent": dict(roughness=0.62, sheen=0.25),
    "dash": dict(roughness=0.58),
    "lining": dict(roughness=0.82),
    "glass": dict(roughness=0.02, transmission=1.0, ior=1.52,
                  tint=(0.76, 0.88, 0.90)),
    "mirror": dict(metallic=1.0, roughness=0.02),
    "blue_dome": dict(roughness=0.06, transmission=0.82, ior=1.49,
                      tint=(0.14, 0.48, 1.0)),
    "blue_led": dict(roughness=0.12, emission=1.2),
    "headlight": dict(roughness=0.05, transmission=0.5, emission=0.8),
    "amber": dict(roughness=0.10, transmission=0.5, emission=0.7),
    "tail_light": dict(roughness=0.10, transmission=0.5, emission=0.75),
    "reverse": dict(roughness=0.08, transmission=0.4, emission=0.5),
    "gauge_face": dict(roughness=0.35, emission=0.15),
    "valve_blue": dict(roughness=0.32, coat=0.3),
    "plate_blue": dict(roughness=0.35),
}

O = V((0, 0, 0))


def prism(profile, x0, x1):
    """Sweeps a 2-D (y, z) polygon along x from x0 to x1."""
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


def lathe(profile, segments=28):
    """Revolves (radius, x) pairs around the x axis."""
    cage = Cage()
    rings = []
    for r, x in profile:
        base = len(cage.verts)
        if r <= 1e-6:
            cage.verts.append(V((x, 0, 0)))
            rings.append([base])
            continue
        for k in range(segments):
            t = 2 * math.pi * k / segments
            cage.verts.append(V((x, r * math.cos(t), r * math.sin(t))))
        rings.append(list(range(base, base + segments)))
    for a, b in zip(rings, rings[1:]):
        for k in range(segments):
            n = (k + 1) % segments
            if len(a) > 1 and len(b) > 1:
                cage.faces.append([a[k], a[n], b[n], b[k]])
            elif len(b) > 1:
                cage.faces.append([a[0], b[n], b[k]])
            elif len(a) > 1:
                cage.faces.append([a[k], a[n], b[0]])
    volume = 0.0
    for f in cage.faces:
        p = [cage.verts[i] for i in f]
        for i in range(1, len(p) - 1):
            volume += p[0].dot(p[i].cross(p[i + 1]))
    if volume < 0:
        cage.faces = [list(reversed(f)) for f in cage.faces]
    return cage


def arch_profile(z_start, z_end, y_bottom, y_top, axle_z, arch_r,
                 arch_steps=12):
    """A side panel (y, z) profile with a crisp semicircular wheel-arch cutout
    centred at (y=0, z=axle_z)."""
    pts = [(y_top, z_start), (y_bottom, z_start)]
    z_a = axle_z - arch_r
    z_b = axle_z + arch_r
    if z_start < z_a and z_end > z_b:
        for k in range(arch_steps + 1):
            ang = math.pi * (1.0 - k / arch_steps)
            z = axle_z + arch_r * math.cos(ang)
            y = max(y_bottom, arch_r * math.sin(ang))
            pts.append((y, z))
    pts.append((y_bottom, z_end))
    pts.append((y_top, z_end))
    return pts


def wheel_arch_flare(axle_z, arch_r, x_inner, x_outer, thickness=0.055,
                     steps=14):
    """A curved rubber wheel-arch flare wrapping over an axle."""
    outer_pts = []
    inner_pts = []
    for k in range(steps + 1):
        ang = math.radians(168 - 156 * k / steps)
        ca, sa = math.cos(ang), math.sin(ang)
        inner_pts.append((arch_r * sa, axle_z + arch_r * ca))
        outer_pts.append(((arch_r + thickness) * sa,
                          axle_z + (arch_r + thickness) * ca))
    return prism(outer_pts + list(reversed(inner_pts)), x_inner, x_outer)


def wheel_well_tub(axle_z, arch_r, x_inner, x_outer, steps=12):
    """An arched inner wheel-well liner behind the fender."""
    return wheel_arch_flare(axle_z, arch_r - 0.01, x_inner, x_outer,
                            thickness=0.03, steps=steps)


def extrude_xz(profile_xz, y0, y1):
    """Sweeps a 2-D (x, z) polygon vertically from y0 to y1."""
    cage = Cage()
    y0, y1 = min(y0, y1), max(y0, y1)
    area = sum(a[0] * b[1] - a[1] * b[0]
               for a, b in zip(profile_xz, profile_xz[1:] + profile_xz[:1]))
    if area < 0:
        profile_xz = list(reversed(profile_xz))
    n = len(profile_xz)
    for y in (y0, y1):
        cage.verts += [V((x, y, z)) for x, z in profile_xz]
    cage.faces.append(list(range(n)))
    cage.faces.append(list(reversed(range(n, 2 * n))))
    for i in range(n):
        j = (i + 1) % n
        cage.faces.append([i, n + i, n + j, j])
    return cage


def rounded_rect_xz(x_half, z0, z1, r_front=0.18, r_back=0.06, segs=4):
    """A 2-D (x, z) plan with rounded front corners and subtle rear corners."""
    pts = []
    corners = [
        (x_half - r_front, z1 - r_front, r_front, 0.0, math.pi / 2),
        (-x_half + r_front, z1 - r_front, r_front, math.pi / 2, math.pi),
        (-x_half + r_back, z0 + r_back, r_back, math.pi, 1.5 * math.pi),
        (x_half - r_back, z0 + r_back, r_back, 1.5 * math.pi, 2.0 * math.pi),
    ]
    for cx, cz, r, a0, a1 in corners:
        for k in range(segs + 1):
            a = a0 + (a1 - a0) * k / segs
            pts.append((cx + r * math.cos(a), cz + r * math.sin(a)))
    return pts


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    coll = bpy.data.collections.new("fire_truck")
    scene.collection.children.link(coll)
    m = {name: material(name, c, emit=name in LAMPS, **FINISH[name])
         for name, c in PALETTE.items()}
    for name in ("shutter", "aluminum", "steel", "dark_steel", "brass"):
        m[name]["moppe_surface"] = "metal"
    for name in ("tire", "rubber", "seat", "seat_accent"):
        m[name]["moppe_surface"] = "leather"
    for name in ("red", "red_dark"):
        m[name]["moppe_repaint"] = "body"
    m["rim"] = material("rim", PALETTE["red"], **FINISH["red"])
    for name in ("rim", "steel", "chrome", "dark_steel"):
        m[name]["moppe_repaint"] = "rim"

    wheels(coll, m)
    body(coll, m)
    for name in ("lockers", "lockers_far"):
        doors = assembly(name, coll, mesh=name)
        for s in (-1, 1):
            for bay in LOCKERS:
                locker(doors, m, s, *bay, far=name.endswith("_far"))
    seats(coll, m)
    steering(coll, m)
    glass(coll, m)
    water_cannon(coll, m)

    # Named gameplay & lighting attachment points.
    assembly("seat_driver", coll, V((SEAT_X, SEAT_Y, SEAT_Z)),
             point="seat_driver")
    assembly("seat_passenger", coll, V((-SEAT_X, SEAT_Y, SEAT_Z)),
             point="seat_passenger")
    for s, tag in ((1, "left"), (-1, "right")):
        assembly(f"pedal_{tag}", coll,
                 V((SEAT_X + 0.11 * s, 0.56, 2.34)), point=f"pedal_{tag}")
        assembly(f"footrest_{tag}", coll,
                 V((-SEAT_X + 0.11 * s, 0.56, 2.32)),
                 point=f"footrest_{tag}")
        assembly(f"headlight_{tag}", coll,
                 V((0.88 * s, 0.62, 2.98)), point=f"headlight_{tag}")
        assembly(f"taillight_{tag}", coll,
                 V((0.99 * s, 0.72, -3.20)), point=f"taillight_{tag}")
        assembly(f"beacon_{tag}", coll,
                 V((0.76 * s, ROOF_Y + 0.16, 1.98)), point=f"beacon_{tag}")
        assembly(f"rear_beacon_{tag}", coll,
                 V((0.94 * s, ROOF_Y + 0.24, -3.02)),
                 point=f"rear_beacon_{tag}")
    assembly("nozzle_tip", coll, NOZZLE_TIP, point="nozzle_tip")

    for name in ("lockers_far", "wheel_far"):
        for obj in bpy.data.objects[name].children:
            obj.hide_set(True)
            obj.hide_render = True

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


def build_wheel_mesh(asm, m, far=False):
    """Heavy 14.00R20 off-road forestry truck tyre on a deep-dish painted red
    steel rim, outer face toward -x (right-hand wheel)."""
    r = WHEEL_RADIUS
    hw = 0.175
    rim_r = 0.265

    # Smooth lathed tyre carcass with sidewall bulge and rim-guard bead.
    tyre_profile = [
        (rim_r - 0.01, -hw + 0.035),
        (rim_r + 0.02, -hw + 0.015),
        (0.36, -hw - 0.012),
        (0.44, -hw - 0.008),
        (0.478, -hw + 0.022),
        (0.492, -hw + 0.055),
        (0.494, 0.0),
        (0.492, hw - 0.055),
        (0.478, hw - 0.022),
        (0.44, hw + 0.008),
        (0.36, hw + 0.012),
        (rim_r + 0.02, hw - 0.015),
        (rim_r - 0.01, hw - 0.035),
    ]
    if far:
        # The lug tops merge into the rolling envelope at distance.
        part(asm, "tyre", lathe([(rim_r, -.14), (.40, -.19),
                                 (r, -.14), (r, .14), (.40, .19),
                                 (rim_r, .14)], 24), m["tire"], levels=0)
        part(asm, "rim", lathe([(0, .15), (.27, .15), (.27, -.16),
                                (.21, -.13), (0, -.08)], 20),
             m["rim"], levels=0)
        part(asm, "hub", lathe([(0, -.06), (.11, -.06), (.09, -.20),
                                (0, -.20)], 12), m["dark_steel"], levels=0)
        return
    part(asm, "tyre", lathe(tyre_profile, segments=32), m["tire"], levels=1)

    # 24 pairs of chunky chevron forestry off-road tread lugs.
    lugs = []
    n_lugs = 24
    for i in range(n_lugs):
        a = 2 * math.pi * i / n_lugs
        out = UP * math.cos(a) + FORWARD * math.sin(a)
        along = RIGHT.cross(out)
        # Left & right staggered shoulder chevron blocks.
        for side_s in (-1, 1):
            a_s = a + (0.5 * math.pi / n_lugs if side_s > 0 else 0.0)
            out_s = UP * math.cos(a_s) + FORWARD * math.sin(a_s)
            along_s = RIGHT.cross(out_s)
            skew = (RIGHT * 0.88 + along_s * (0.47 * side_s)).normalized()
            tang = out_s.cross(skew).normalized()
            lugs.append(slab(
                out_s * (r - 0.011) + RIGHT * (side_s * 0.092),
                (0.068, 0.018, 0.032),
                axes=(skew, out_s, tang)))
        # Center traction rib block.
        lugs.append(slab(
            out * (r - 0.011),
            (0.034, 0.017, 0.028),
            axes=(RIGHT, out, along)))
    part(asm, "tread_lugs", merge(*lugs), m["tire"], levels=0,
         bevel=0.006, smooth=False)

    # Deep-dish painted fire-red steel rim (outer face toward -x).
    rim_profile = [
        (0.0, hw - 0.03),
        (0.22, hw - 0.03),
        (rim_r, hw - 0.02),
        (rim_r + 0.012, hw - 0.04),
        (rim_r - 0.006, 0.04),
        (rim_r - 0.004, -hw + 0.03),
        (rim_r + 0.014, -hw + 0.015),
        (rim_r - 0.012, -hw + 0.012),
        (0.23, -hw + 0.045),
        (0.165, -hw + 0.095),
        (0.0, -hw + 0.095),
    ]
    part(asm, "rim", lathe(rim_profile, segments=28), m["rim"], levels=0)

    # Dark inner brake drum + ventilation ring on outer dish.
    drum_profile = [
        (0.0, hw - 0.01),
        (0.21, hw - 0.01),
        (0.21, 0.04),
        (0.0, 0.04),
    ]
    part(asm, "brake_drum", lathe(drum_profile, segments=18), m["dark_steel"],
         levels=0)

    # Heavy planetary hub reduction housing protruding at wheel centre (-x).
    hub_profile = [
        (0.0, -hw + 0.09),
        (0.115, -hw + 0.09),
        (0.105, -hw + 0.02),
        (0.090, -hw - 0.015),
        (0.072, -hw - 0.025),
        (0.0, -hw - 0.025),
    ]
    part(asm, "planetary_hub", lathe(hub_profile, segments=18),
         m["dark_steel"], levels=0)
    # Hub flange chrome bolt cap.
    cap_profile = [
        (0.0, -hw - 0.022),
        (0.056, -hw - 0.022),
        (0.052, -hw - 0.034),
        (0.0, -hw - 0.034),
    ]
    part(asm, "hub_cap", lathe(cap_profile, segments=12), m["steel"],
         levels=0)

    # 10 gleaming chrome lug nuts around the bolt circle.
    nuts = []
    for i in range(10):
        a = 2 * math.pi * i / 10
        out = UP * math.cos(a) + FORWARD * math.sin(a)
        nuts.append(loft([
            (out * 0.142 + RIGHT * (-hw + 0.092), 0.017, 0.017),
            (out * 0.142 + RIGHT * (-hw + 0.056), 0.015, 0.015),
        ], RIGHT.cross(out), sides=6))
    part(asm, "lug_nuts", merge(*nuts), m["chrome"], levels=0)


def wheels(coll, m):
    """The right front wheel exports; the other three preview in Blender."""
    first = assembly("wheel", coll, V((-TRACK, 0, AXLE)), mesh="wheel",
                     point="wheel_fr")
    build_wheel_mesh(first, m)
    for tag, x, z in (("fl", TRACK, AXLE), ("rr", -TRACK, -AXLE),
                      ("rl", TRACK, -AXLE)):
        other = assembly(f"wheel_{tag}", coll, V((x, 0, z)),
                         point=f"wheel_{tag}")
        if x > 0:
            other.rotation_euler = (0, 0, math.pi)
        for child in first.children:
            dup = child.copy()
            coll.objects.link(dup)
            dup.parent = other
    far = assembly("wheel_far", coll, V((-TRACK, 0, AXLE)), mesh="wheel_far")
    build_wheel_mesh(far, m, far=True)


def build_chassis(b, m):
    """Heavy ladder frame, axles, differentials, leaf springs, fuel tank, air
    tanks, and mudflaps."""
    # Twin C-channel longitudinal frame rails.
    for s in (-1, 1):
        part(b, f"rail{s}", slab(V((0.44 * s, 0.20, -0.06)),
                                 (0.065, 0.12, 3.00)),
             m["chassis"], levels=0, bevel=0.012)
    # Crossmembers.
    for z in (-2.95, -1.85, -0.55, 0.65, 1.85, 2.86):
        part(b, f"xmem{z:.2f}", slab(V((0, 0.20, z)), (0.44, 0.08, 0.07)),
             m["chassis"], levels=0, bevel=0.01)

    # Solid 4x4 axle housings, differentials, leaf springs & shock absorbers.
    for tag, az in (("front", AXLE), ("rear", -AXLE)):
        part(b, f"axle_{tag}", tube([V((-0.90, 0.0, az)), V((0.90, 0.0, az))],
                                    0.075, sides=10), m["chassis"], levels=0)
        part(b, f"diff_{tag}", blob(V((0.12 if az > 0 else -0.10, 0.0, az)),
                                    (0.17, 0.16, 0.16), 10, 6),
             m["chassis"], levels=0)
        for s in (-1, 1):
            # Multi-leaf parabolic spring pack.
            pts = [
                V((0.46 * s, 0.16, az - 0.56)),
                V((0.46 * s, 0.09, az - 0.28)),
                V((0.46 * s, 0.06, az)),
                V((0.46 * s, 0.09, az + 0.28)),
                V((0.46 * s, 0.16, az + 0.56)),
            ]
            part(b, f"spring_{tag}_{s}", tube(pts, 0.036, sides=6),
                 m["dark_steel"], levels=0)
            # Heavy shock absorber (high-vis yellow body + chrome rod).
            part(b, f"shock_{tag}_{s}",
                 tube([V((0.56 * s, 0.04, az - 0.14)),
                       V((0.52 * s, 0.34, az - 0.20))], 0.028, sides=8),
                 m["high_vis"], levels=0)

    # Central transfer case & front/rear driveshafts.
    part(b, "transfer_case", slab(V((0.0, 0.14, 0.05)), (0.24, 0.16, 0.26)),
         m["dark_steel"], levels=0, bevel=0.03)
    part(b, "shaft_f", tube([V((0.0, 0.12, 0.28)), V((0.12, 0.02, AXLE))],
                            0.042, sides=8), m["steel"], levels=0)
    part(b, "shaft_r", tube([V((0.0, 0.12, -0.18)), V((-0.10, 0.02, -AXLE))],
                            0.045, sides=8), m["steel"], levels=0)

    # Left-side cylindrical brushed-aluminum diesel tank + straps.
    part(b, "fuel_tank",
         loft([(V((0.76, 0.18, -0.34)), 0.19, 0.22),
               (V((0.76, 0.18, 0.44)), 0.19, 0.22)], UP, sides=14),
         m["aluminum"], levels=0)
    for sz in (-0.18, 0.28):
        part(b, f"fuel_strap_{sz:.2f}",
             loft([(V((0.76, 0.18, sz - 0.02)), 0.198, 0.228),
                   (V((0.76, 0.18, sz + 0.02)), 0.198, 0.228)], UP, sides=14),
             m["dark_steel"], levels=0)

    # Right-side twin air-brake tanks + battery box.
    for dy, dz in ((0.11, 0.04), (0.27, 0.04)):
        part(b, f"air_tank_{dy:.2f}",
             loft([(V((-0.76, dy, dz - 0.34)), 0.075, 0.075),
                   (V((-0.76, dy, dz + 0.34)), 0.075, 0.075)], UP, sides=12),
             m["chassis"], levels=0)

    # Rubber mudflaps behind all four wheels.
    for tag, az in (("f", AXLE), ("r", -AXLE)):
        for s in (-1, 1):
            part(b, f"mudflap_{tag}_{s}",
                 slab(V((TRACK * s, -0.12, az - 0.62)),
                      (0.19, 0.22, 0.012)),
                 m["rubber"], levels=0, bevel=0.004)


def build_cab(b, m):
    """Sculpted forward-control Scania/Volvo style cab with rounded front
    corners, raked panoramic windscreen, chrome grille, recessed projector
    headlights, wraparound steel bumper, tubular bullbar, boarding steps,
    mirrors, sun visor, exhaust stack, and detailed interior."""
    z_back = 0.74
    z_front = 2.94
    y_sill = 0.42
    y_belt = 1.38
    y_eave = 2.24
    y_crown = 2.38

    # Cab floor & interior footwell.
    part(b, "cab_floor", slab(V((0, 0.50, 1.84)), (1.04, 0.04, 1.02)),
         m["rubber"], levels=0, bevel=0.01)

    # Lower cab nose & front cowl (rounded plan corners!).
    nose_plan = rounded_rect_xz(W_CAB - 0.008, 2.50, z_front, r_front=0.22,
                                r_back=0.02, segs=4)
    nose = part(b, "cab_nose", extrude_xz(nose_plan, y_sill + .004,
                                          y_belt - .004),
                m["red"], levels=0, bevel=.028)
    nose.modifiers["bevel"].segments = 2
    nose.modifiers["bevel"].limit_method = 'ANGLE'

    # Cab side door/fender lower walls with real semicircular front wheel arch!
    cab_side = arch_profile(z_back, 2.54, y_sill, y_belt, AXLE, ARCH_R,
                            arch_steps=12)
    for s in (-1, 1):
        door = part(b, f"cab_side_{s}",
                    prism(cab_side, s * (W_CAB - .09), s * W_CAB),
                    m["red"], levels=0, bevel=.02)
        door.modifiers["bevel"].segments = 2
        door.modifiers["bevel"].limit_method = 'ANGLE'
        # Black molded wheel arch flare + inner wheel-well liner.
        part(b, f"cab_flare_{s}",
             wheel_arch_flare(AXLE, ARCH_R, s * (W_CAB - 0.03),
                              s * (W_CAB + 0.065), thickness=0.055),
             m["rubber"], levels=0, bevel=0.01, smooth=False)
        part(b, f"cab_well_{s}",
             wheel_well_tub(AXLE, ARCH_R, s * 0.64, s * (W_CAB - 0.02)),
             m["chassis"], levels=0, smooth=False)
        # Two-tier recessed perforated steel boarding steps behind front wheel.
        for sy, sz in ((0.06, 1.06), (0.30, 1.06)):
            part(b, f"step_{s}_{sy:.2f}",
                 slab(V((s * (W_CAB - 0.04), sy, sz)), (0.11, 0.022, 0.20)),
                 m["aluminum"], levels=0, bevel=0.005)
        part(b, f"step_frame_{s}",
             slab(V((s * (W_CAB - 0.08), 0.18, 1.06)), (0.04, 0.22, 0.22)),
             m["dark_steel"], levels=0, bevel=0.008)
        # Door panel crease & flush black handle + vertical boarding grab rail.
        part(b, f"door_handle_{s}",
             slab(V((s * (W_CAB + 0.015), 1.12, 1.16)), (0.018, 0.024, 0.09)),
             m["rubber"], levels=0, bevel=0.006)
        part(b, f"grab_rail_{s}",
             tube([V((s * (W_CAB + 0.025), 0.92, 0.94)),
                   V((s * (W_CAB + 0.045), 0.96, 0.94)),
                   V((s * (W_CAB + 0.045), 1.56, 0.94)),
                   V((s * (W_CAB + 0.025), 1.60, 0.94))], 0.016, sides=8),
             m["chrome"], levels=0)

    # Cab rear bulkhead wall (solid red behind seats, recessed windowless wall).
    part(b, "cab_bulkhead", slab(V((0, 1.38, z_back + 0.072)),
                                 (W_CAB - 0.02, 0.90, 0.058)),
         m["red"], levels=0, bevel=0.025)
    # Interior cab lining on bulkhead.
    part(b, "cab_bulkhead_in", slab(V((0, 1.44, z_back + 0.125)),
                                    (W_CAB - 0.10, 0.78, 0.015)),
         m["lining"], levels=0)

    # Raked front A-pillars and rear B-pillars framing the glass cleanly.
    a_dir = V((0, y_eave - y_belt, 2.74 - 2.91)).normalized()
    a_fwd = RIGHT.cross(a_dir).normalized()
    for s in (-1, 1):
        # Sloped A-pillar from belt (z=2.91) back to eave (z=2.74).
        part(b, f"pillar_a_{s}",
             slab(V((s * (W_CAB - 0.075), (y_belt + y_eave) / 2, 2.825)),
                  (0.065, 0.46, 0.075), axes=(RIGHT, a_dir, a_fwd)),
             m["red"], levels=0, bevel=0.02)
        # Black rubber windscreen side trim strip.
        part(b, f"ws_trim_{s}",
             slab(V((s * (W_CAB - 0.13), (y_belt + y_eave) / 2, 2.83)),
                  (0.022, 0.44, 0.04), axes=(RIGHT, a_dir, a_fwd)),
             m["rubber"], levels=0, bevel=0.006)
        # Wide B-pillar behind door window.
        part(b, f"pillar_b_{s}",
             slab(V((s * (W_CAB - 0.06), (y_belt + y_eave) / 2, 1.00)),
                  (0.065, 0.45, 0.24)),
             m["red"], levels=0, bevel=0.02)
        # Rubber sill & top seal for side window.
        part(b, f"win_sill_{s}",
             slab(V((s * (W_CAB - 0.03), y_belt + 0.015, 1.94)),
                  (0.04, 0.022, 0.74)),
             m["rubber"], levels=0, bevel=0.005)
        part(b, f"win_top_{s}",
             slab(V((s * (W_CAB - 0.05), y_eave - 0.015, 1.92)),
                  (0.04, 0.022, 0.72)),
             m["rubber"], levels=0, bevel=0.005)

    # Sculpted domed cab roof cap (rounded corners, gently arched crown).
    roof_lo = rounded_rect_xz(W_CAB - 0.03, z_back + 0.02, 2.79,
                              r_front=0.20, r_back=0.06, segs=4)
    part(b, "cab_roof_base", extrude_xz(roof_lo, y_eave - 0.02, y_eave + 0.09),
         m["red"], levels=0, bevel=0.03, smooth=False)
    roof_hi = rounded_rect_xz(W_CAB - 0.14, z_back + 0.10, 2.68,
                              r_front=0.22, r_back=0.08, segs=4)
    part(b, "cab_roof_crown", extrude_xz(roof_hi, y_eave + 0.06, y_crown),
         m["red"], levels=0, bevel=0.045, smooth=False)

    # Aerodynamic external sun visor brow over windscreen + 5 amber clearance
    # markers.
    visor_prof = [(y_eave + 0.02, 2.75), (y_eave + 0.05, 2.98),
                  (y_eave - 0.03, 3.01), (y_eave - 0.05, 2.98),
                  (y_eave - 0.02, 2.75)]
    part(b, "sun_visor", prism(visor_prof, -(W_CAB - 0.08), W_CAB - 0.08),
         m["red_dark"], levels=0, bevel=0.012, smooth=False)
    for mx in (-0.82, -0.42, 0.0, 0.42, 0.82):
        part(b, f"marker_{mx:.2f}",
             slab(V((mx, y_eave + 0.06, 2.86)), (0.045, 0.018, 0.022)),
             m["amber"], levels=0, bevel=0.005)

    # Windscreen lower rubber gasket & twin wiper arms/blades.
    part(b, "ws_bottom_seal",
         slab(V((0, y_belt + 0.01, 2.915)), (W_CAB - 0.14, 0.025, 0.03)),
         m["rubber"], levels=0, bevel=0.006)
    for wx in (-0.34, 0.34):
        part(b, f"wiper_arm_{wx:.2f}",
             tube([V((wx, y_belt + 0.03, 2.93)),
                   V((wx + 0.34, y_belt + 0.08, 2.92))], 0.011, sides=6),
             m["rubber"], levels=0)
        part(b, f"wiper_blade_{wx:.2f}",
             slab(V((wx + 0.34, y_belt + 0.085, 2.915)),
                  (0.24, 0.012, 0.01)),
             m["rubber"], levels=0)

    # Heavy wrap-around steel front bumper with integrated tow shackles, fog
    # lamps, and license plate.
    bumper_plan = rounded_rect_xz(W_CAB + 0.05, 2.66, 3.10, r_front=0.18,
                                  r_back=0.04, segs=4)
    part(b, "front_bumper", extrude_xz(bumper_plan, 0.08, 0.42),
         m["dark_steel"], levels=0, bevel=0.028, smooth=False)
    # Brushed steel bumper face insert + center step cutout.
    part(b, "bumper_face", slab(V((0, 0.26, 3.095)), (0.94, 0.11, 0.025)),
         m["aluminum"], levels=0, bevel=0.01)
    part(b, "bumper_step", slab(V((0, 0.22, 3.11)), (0.36, 0.055, 0.025)),
         m["chassis"], levels=0, bevel=0.006)
    # Front license plate (Nordic white + blue EU band).
    part(b, "plate_f", slab(V((0, 0.34, 3.118)), (0.26, 0.058, 0.008)),
         m["white"], levels=0, bevel=0.002)
    part(b, "plate_f_eu", slab(V((0.235, 0.34, 3.122)), (0.024, 0.056, 0.005)),
         m["plate_blue"], levels=0)
    # Red recovery tow hooks & recessed bumper fog lamps.
    for s in (-1, 1):
        part(b, f"tow_hook_{s}",
             torus(V((0.54 * s, 0.14, 3.12)), RIGHT, UP, 0.05, (0.016, 0.018),
                   12, 6), m["red"], levels=0)
        part(b, f"fog_bezel_{s}",
             slab(V((0.84 * s, 0.24, 3.10)), (0.11, 0.055, 0.022)),
             m["chassis"], levels=0, bevel=0.006)
        part(b, f"fog_lamp_{s}",
             slab(V((0.84 * s, 0.24, 3.118)), (0.085, 0.038, 0.01)),
             m["headlight"], levels=0, bevel=0.003)

    # Recessed trapezoidal Scania/Volvo style multi-bar radiator grille.
    part(b, "grille_back", slab(V((0, 0.90, 2.935)), (0.76, 0.36, 0.025)),
         m["chassis"], levels=0, bevel=0.012)
    part(b, "grille_frame", slab(V((0, 0.90, 2.948)), (0.80, 0.39, 0.016)),
         m["dark_steel"], levels=0, bevel=0.014)
    part(b, "grille_inner", slab(V((0, 0.90, 2.956)), (0.74, 0.34, 0.014)),
         m["chassis"], levels=0, bevel=0.006)
    for k, gy in enumerate((0.66, 0.80, 0.94, 1.08, 1.21)):
        half_w = 0.64 + 0.03 * k
        part(b, f"grille_slat_{k}",
             slab(V((0, gy, 2.968)), (half_w, 0.024, 0.018)),
             m["chrome"], levels=0, bevel=0.007)
    # Center chrome crest emblem.
    part(b, "badge",
         loft([(V((0, 1.15, 2.96)), 0.085, 0.085),
               (V((0, 1.15, 2.99)), 0.072, 0.072)], UP, sides=16),
         m["chrome"], levels=0)
    part(b, "badge_in",
         loft([(V((0, 1.15, 2.985)), 0.055, 0.055),
               (V((0, 1.15, 2.996)), 0.052, 0.052)], UP, sides=16),
         m["red"], levels=0)

    # Recessed projector headlights + wraparound amber corner turn signals.
    for s in (-1, 1):
        part(b, f"hl_housing_{s}",
             slab(V((0.88 * s, 0.62, 2.93)), (0.16, 0.11, 0.04)),
             m["dark_steel"], levels=0, bevel=0.012)
        part(b, f"hl_reflector_{s}",
             slab(V((0.85 * s, 0.62, 2.955)), (0.125, 0.082, 0.02)),
             m["chrome"], levels=0, bevel=0.006)
        part(b, f"hl_lens_{s}",
             slab(V((0.85 * s, 0.62, 2.972)), (0.115, 0.074, 0.012)),
             m["headlight"], levels=0, bevel=0.004)
        part(b, f"turn_f_{s}",
             slab(V((1.02 * s, 0.62, 2.92)), (0.055, 0.085, 0.065)),
             m["amber"], levels=0, bevel=0.01)

    # Polished tubular chrome forestry bullbar + auxiliary rally spotlights!
    bar_pts = [
        V((-1.06, 0.42, 2.96)),
        V((-1.08, 0.56, 3.14)),
        V((-0.92, 0.78, 3.17)),
        V((0.92, 0.78, 3.17)),
        V((1.08, 0.56, 3.14)),
        V((1.06, 0.42, 2.96)),
    ]
    part(b, "bullbar_upper", tube(bar_pts, 0.032, sides=10), m["chrome"],
         levels=0)
    part(b, "bullbar_lower",
         tube([V((-0.96, 0.48, 3.15)), V((0.96, 0.48, 3.15))], 0.028,
              sides=10), m["chrome"], levels=0)
    for s in (-1, 1):
        part(b, f"bullbar_post_{s}",
             tube([V((0.52 * s, 0.36, 3.12)), V((0.52 * s, 0.84, 3.16))],
                  0.032, sides=10), m["chrome"], levels=0)
        # Auxiliary round rally floodlights on the bullbar.
        sp = V((0.26 * s, 0.84, 3.16))
        part(b, f"spot_back_{s}",
             loft([(sp - FORWARD * 0.06, 0.055, 0.055),
                   (sp + FORWARD * 0.02, 0.088, 0.088)], UP, sides=16),
             m["chrome"], levels=0)
        part(b, f"spot_lens_{s}",
             loft([(sp + FORWARD * 0.02, 0.078, 0.078),
                   (sp + FORWARD * 0.035, 0.068, 0.068)], UP, sides=16),
             m["headlight"], levels=0)

    # Crisp reflective white Nordic waist band on cab nose & doors.
    band_plan = rounded_rect_xz(W_CAB + 0.012, 2.48, z_front + 0.012,
                                r_front=0.225, r_back=0.02, segs=4)
    part(b, "cab_band_front", extrude_xz(band_plan, 1.24, 1.36),
         m["white"], levels=0, bevel=0.008, smooth=False)
    for s in (-1, 1):
        part(b, f"cab_band_side_{s}",
             slab(V((s * (W_CAB + 0.008), 1.30, 1.62)),
                  (0.012, 0.06, 0.88)),
             m["white"], levels=0, bevel=0.004)

    # Dual-element heavy truck wing mirrors on tubular frames + kerb mirror.
    for s in (-1, 1):
        mx = s * (W_CAB + 0.22)
        part(b, f"mirror_arm_top_{s}",
             tube([V((s * (W_CAB - 0.04), 2.12, 2.52)),
                   V((mx, 2.08, 2.56)),
                   V((mx, 1.48, 2.56)),
                   V((s * (W_CAB - 0.02), 1.44, 2.52))], 0.016, sides=8),
             m["dark_steel"], levels=0)
        # Main vertical rectangular mirror housing + reflective glass.
        part(b, f"mirror_main_{s}",
             slab(V((mx, 1.84, 2.55)), (0.085, 0.19, 0.030)),
             m["rubber"], levels=0, bevel=0.012)
        part(b, f"mirror_glass_{s}",
             slab(V((mx, 1.84, 2.514)), (0.072, 0.165, 0.010)),
             m["mirror"], levels=0)
        # Lower convex spotter mirror.
        part(b, f"mirror_spot_{s}",
             slab(V((mx, 1.56, 2.55)), (0.075, 0.075, 0.028)),
             m["rubber"], levels=0, bevel=0.01)
    # Right-side kerb-view convex mirror above windshield corner.
    part(b, "kerb_arm",
         tube([V((-0.96, 2.28, 2.74)), V((-1.16, 2.22, 2.94))], 0.013,
              sides=6), m["dark_steel"], levels=0)
    part(b, "kerb_mirror", blob(V((-1.18, 2.20, 2.95)), (0.09, 0.055, 0.055),
                                10, 6), m["rubber"], levels=0)

    # Dashboard, instrument binnacle, gauges & center console inside cab.
    part(b, "dash_main", slab(V((0, 1.12, 2.60)), (1.02, 0.20, 0.24)),
         m["dash"], levels=0, bevel=0.03)
    part(b, "dash_hood", slab(V((SEAT_X, 1.32, 2.60)), (0.28, 0.08, 0.18)),
         m["dash"], levels=0, bevel=0.025)
    for gx in (-0.11, 0.0, 0.11):
        part(b, f"dash_gauge_{gx:.2f}",
             loft([(V((SEAT_X + gx, 1.29, 2.41)), 0.042, 0.042),
                   (V((SEAT_X + gx, 1.29, 2.40)), 0.038, 0.038)], UP,
                  sides=12), m["gauge_face"], levels=0)
    # Overhead radio / siren console inside cab roof.
    part(b, "overhead_radio", slab(V((0, 2.16, 2.48)), (0.42, 0.06, 0.12)),
         m["dash"], levels=0, bevel=0.012)

    # Vertical chrome exhaust stack (right side behind cab) with perforated
    # heat shield & curved turnout tip, plus left-side air snorkel!
    part(b, "exhaust_pipe",
         tube([V((-1.02, 0.36, 0.64)),
               V((-1.02, 2.46, 0.64)),
               V((-1.06, 2.62, 0.56))], 0.055, sides=12),
         m["chrome"], levels=0)
    part(b, "exhaust_shield",
         loft([(V((-1.02, 0.84, 0.64)), 0.078, 0.078),
               (V((-1.02, 2.12, 0.64)), 0.078, 0.078)], FORWARD, sides=14),
         m["aluminum"], levels=0)
    # Air intake snorkel on left behind cab.
    part(b, "snorkel_duct", slab(V((1.01, 1.48, 0.64)), (0.07, 0.72, 0.075)),
         m["rubber"], levels=0, bevel=0.02)
    part(b, "snorkel_head", slab(V((1.01, 2.24, 0.64)), (0.10, 0.09, 0.11)),
         m["rubber"], levels=0, bevel=0.02)


def locker(asm, m, s, tag, z, w, y, h, far):
    """A curtain of interlocking extrusions running behind two guides."""
    bottom = y - h
    name = f"{tag}_{s}_"

    def box(label, paint, offset, height, dz, half, bevel=.0):
        centre = V((s * (W_BODY + offset), bottom + height, z + dz))
        return part(asm, name + label, slab(centre, half), m[paint],
                    levels=0, bevel=0 if far else bevel, smooth=False)

    # Rubber returns behind the anodised guide lips. The curtain sits
    # 38 mm inside the enamel, with a dark reveal under the drip cap.
    box("back", "rubber", -.077, h, 0, (.01, h, w))
    for end in (-1, 1):
        box("channel", "dark_steel", -.032, h, end * (w - .032),
            (.036, h, .032), .005)
        box("guide", "aluminum", .004, h, end * (w - .028),
            (.009, h, .018), .004)
    box("hood", "aluminum", -.012, 2 * h - .022, 0, (.042, .022, w), .008)
    box("stop", "rubber", -.026, .021, 0, (.034, .021, w - .06), .006)

    # One connected skin, no floating lines. The shallow folds shade
    # by their normals. Extra columns catch AO just inside the channels.
    low, high = bottom + .176, y + h - .045
    count = round((high - low) / .086)
    pitch = (high - low) / count
    profile = [(low, 0)]
    if not far:
        for i in range(count):
            top = low + (i + 1) * pitch
            # Each return still covers a pixel at the four-pixel LOD cut.
            profile.extend(((top - .75 * pitch, .004),
                            (top - .25 * pitch, .005), (top, 0)))
    else:
        profile.append((high, 0))
    skin = Cage()
    edge = w - .063
    for height, crown in profile:
        for dz in (-edge, .06 - edge, edge - .06, edge):
            n = len(skin.verts)
            skin.verts.append(V((s * (W_BODY - .043 + crown), height,
                                 z + dz)))
            if n >= 4 and n % 4:
                face = [n - 5, n - 1, n, n - 4]
                skin.faces.append(face if s > 0 else face[::-1])
    part(asm, name + "curtain", skin, m["shutter"], levels=0, smooth=False)

    # A gloved hand fits behind the lift bar. The two cam catches bridge
    # the shadow pocket and keep the ends of the bar off the bottom rail.
    span = min(.31, w - .135)
    box("rail", "aluminum", -.041, .109, 0, (.016, .071, edge), .008)
    box("pocket", "dark_steel", -.023, .107, 0, (.009, .055, span), .008)
    for end in (-1, 1):
        box("catch", "steel", .004, .107, end * span,
            (.046, .061, .035), .009)
        if not far:
            box("release", "high_vis", .051, .107, end * span,
                (.006, .031, .019), .004)
    box("lift", "aluminum", .039, .114, 0, (.019, .021, span - .025), .009)


def build_superstructure(b, m):
    """Rear water tank & equipment superstructure with sculpted wheel arches,
    recessed roll-up aluminum shutters, Nordic safety band & rear chevrons,
    detailed rear pump panel, booster hose reel, and rear LED tail lights."""
    z_rear = -3.14
    z_front = 0.56
    y_bot = 0.36
    y_top = ROOF_Y

    # Main upper water-tank core (between wheel wells and above).
    part(b, "tank_core",
         slab(V((0, 1.44, (z_rear + z_front) / 2)),
              (W_BODY - 0.10, 0.94, (z_front - z_rear) / 2 - 0.03)),
         m["red"], levels=0, bevel=0.04)

    # Sculpted side skins with semicircular rear wheel arch cutouts!
    body_side = arch_profile(z_rear, z_front, y_bot, y_top, -AXLE, ARCH_R,
                             arch_steps=14)
    for s in (-1, 1):
        side = part(b, f"body_side_{s}",
                    prism(body_side, s * (W_BODY - .11), s * W_BODY),
                    m["red"], levels=0, bevel=.018)
        # Cut through the skin before rolling the edges into each opening.
        holes = merge(*(slab(V((s * W_BODY, y, z)), (.15, h, w))
                        for _, z, w, y, h in LOCKERS))
        punch = part(b, "punch", holes, m["red"], levels=0)
        cut = side.modifiers.new("openings", "BOOLEAN")
        cut.operation = 'DIFFERENCE'
        cut.object = punch
        side.modifiers.move(len(side.modifiers) - 1, 0)
        bpy.context.view_layer.objects.active = side
        bpy.ops.object.modifier_apply(modifier=cut.name)
        bpy.data.objects.remove(punch, do_unlink=True)
        side.modifiers["bevel"].segments = 2
        side.modifiers["bevel"].limit_method = 'ANGLE'
        # Molded black rubber rear wheel arch flare + inner wheel-well liner.
        part(b, f"rear_flare_{s}",
             wheel_arch_flare(-AXLE, ARCH_R, s * (W_BODY - 0.03),
                              s * (W_BODY + 0.065), thickness=0.055),
             m["rubber"], levels=0, bevel=0.01, smooth=False)
        part(b, f"rear_well_{s}",
             wheel_well_tub(-AXLE, ARCH_R, s * 0.62, s * (W_BODY - 0.02)),
             m["chassis"], levels=0, smooth=False)

        # Rounded upper cant rail with integrated LED scene floodlights!
        part(b, f"cant_rail_{s}",
             slab(V((s * (W_BODY - 0.05), y_top + 0.06,
                     (z_rear + z_front) / 2)),
                  (0.06, 0.09, (z_front - z_rear) / 2 - 0.02)),
             m["red"], levels=0, bevel=0.028)
        for sz in (-2.55, -0.45):
            part(b, f"scene_light_frame_{s}_{sz:.2f}",
                 slab(V((s * (W_BODY + 0.008), y_top - 0.02, sz)),
                      (0.016, 0.042, 0.16)),
                 m["dark_steel"], levels=0, bevel=0.005)
            part(b, f"scene_light_{s}_{sz:.2f}",
                 slab(V((s * (W_BODY + 0.018), y_top - 0.02, sz)),
                      (0.008, 0.028, 0.14)),
                 m["reverse"], levels=0)

        # Fold-down aluminum side step plates under the fore & aft lockers.
        for stag, sz, shz in (("fore", -0.20, 0.52), ("aft", -2.79, 0.22)):
            part(b, f"side_step_{stag}_{s}",
                 slab(V((s * (W_BODY + 0.02), 0.37, sz)),
                      (0.045, 0.028, shz)),
                 m["aluminum"], levels=0, bevel=0.008)

        # Reflective white side safety stripe on pillars between shutters.
        for btag, bz, bhz in (("front", 0.50, 0.07), ("mid1", -1.015, 0.18),
                              ("mid2", -2.485, 0.012)):
            part(b, f"side_band_{btag}_{s}",
                 slab(V((s * (W_BODY + 0.008), 1.30, bz)),
                      (0.010, 0.06, bhz)),
                 m["white"], levels=0, bevel=0.003)

        # Amber side-marker LEDs along lower skirt.
        for mz in (-2.95, -0.95, 0.35):
            part(b, f"side_marker_{s}_{mz:.2f}",
                 slab(V((s * (W_BODY + 0.014), 0.46, mz)),
                      (0.008, 0.022, 0.055)),
                 m["amber"], levels=0, bevel=0.003)

    # Rear fascia, high-visibility diagonal safety chevrons, and pump bay!
    # Rear upper header with high-vis yellow stripes.
    part(b, "rear_fascia", slab(V((0, 1.40, z_rear + 0.04)),
                                (W_BODY - 0.02, 1.00, 0.05)),
         m["red"], levels=0, bevel=0.025)

    # Diagonal high-visibility fluorescent yellow chevrons on rear corners &
    # top/bottom fascia borders!
    chevrons = []
    ang_c = math.radians(36)
    for s in (-1, 1):
        ax_u = (RIGHT * math.cos(ang_c) + UP * (s * math.sin(ang_c))).normalized()
        ax_v = FORWARD.cross(ax_u).normalized()
        for cy in (0.64, 0.92, 1.20, 1.48, 1.76, 2.04):
            chevrons.append(slab(
                V((s * 0.96, cy, z_rear - 0.012)),
                (0.14, 0.055, 0.008), axes=(ax_u, ax_v, FORWARD)))
    part(b, "rear_chevrons", merge(*chevrons), m["high_vis"], levels=0,
         bevel=0.003, smooth=False)
    # Top & bottom high-vis safety bars across rear.
    part(b, "rear_hivis_top", slab(V((0, 2.26, z_rear - 0.012)),
                                   (1.06, 0.075, 0.01)),
         m["high_vis"], levels=0, bevel=0.004)
    part(b, "rear_hivis_bot", slab(V((0, 0.50, z_rear - 0.012)),
                                   (0.76, 0.055, 0.01)),
         m["high_vis"], levels=0, bevel=0.004)

    # Recessed Rear Pump Bay (brushed aluminum compartment with gauges,
    # valves, brass Storz couplings, and red booster hose reel!).
    part(b, "pump_frame", slab(V((0, 1.42, z_rear - 0.004)),
                               (0.78, 0.62, 0.014)),
         m["dark_steel"], levels=0, bevel=0.006)
    part(b, "pump_panel", slab(V((0, 1.42, z_rear - 0.016)),
                               (0.73, 0.57, 0.012)),
         m["aluminum"], levels=0, bevel=0.004)
    # Upper dark gauge console strip + 4 round pressure gauges.
    part(b, "pump_gauge_bar", slab(V((0, 1.80, z_rear - 0.028)),
                                   (0.68, 0.11, 0.018)),
         m["dark_steel"], levels=0, bevel=0.006)
    for gx in (-0.48, -0.24, 0.0, 0.24):
        part(b, f"pg_bezel_{gx:.2f}",
             loft([(V((gx, 1.80, z_rear - 0.036)), 0.055, 0.055),
                   (V((gx, 1.80, z_rear - 0.052)), 0.050, 0.050)], UP,
                  sides=14), m["chrome"], levels=0)
        part(b, f"pg_face_{gx:.2f}",
             loft([(V((gx, 1.80, z_rear - 0.050)), 0.042, 0.042),
                   (V((gx, 1.80, z_rear - 0.056)), 0.040, 0.040)], UP,
                  sides=14), m["gauge_face"], levels=0)
    # 4 color-coded pump manifold valve levers.
    for vx, vmat in ((-0.52, "red"), (-0.34, "valve_blue"),
                     (-0.16, "high_vis"), (0.02, "red")):
        part(b, f"valve_stem_{vx:.2f}",
             tube([V((vx, 1.54, z_rear - 0.02)),
                   V((vx, 1.54, z_rear - 0.09))], 0.012, sides=6),
             m["chrome"], levels=0)
        part(b, f"valve_grip_{vx:.2f}",
             slab(V((vx, 1.54, z_rear - 0.095)), (0.045, 0.016, 0.014)),
             m[vmat], levels=0, bevel=0.004)
    # Three machined brass Storz hose couplings with knurled caps!
    for cx, cr in ((-0.44, 0.072), (-0.12, 0.088), (0.20, 0.072)):
        part(b, f"storz_pipe_{cx:.2f}",
             loft([(V((cx, 1.12, z_rear - 0.01)), cr * 0.85, cr * 0.85),
                   (V((cx, 1.12, z_rear - 0.11)), cr * 0.85, cr * 0.85)],
                  UP, sides=14), m["brass"], levels=0)
        part(b, f"storz_cap_{cx:.2f}",
             loft([(V((cx, 1.12, z_rear - 0.10)), cr * 1.12, cr * 1.12),
                   (V((cx, 1.12, z_rear - 0.14)), cr * 1.05, cr * 1.05)],
                  UP, sides=12), m["brass"], levels=0)
    # Mounted red high-pressure booster hose reel wound with black hose!
    reel_c = V((0.46, 1.44, z_rear - 0.09))
    for rx in (-0.11, 0.11):
        part(b, f"reel_flange_{rx:.2f}",
             loft([(reel_c + RIGHT * (rx - 0.012), 0.17, 0.17),
                   (reel_c + RIGHT * (rx + 0.012), 0.17, 0.17)], UP,
                  sides=18), m["red"], levels=0)
    part(b, "reel_hose",
         loft([(reel_c - RIGHT * 0.098, 0.145, 0.145),
               (reel_c + RIGHT * 0.098, 0.145, 0.145)], UP, sides=18),
         m["rubber"], levels=0)

    # Fold-down rear diamond-plate pump platform step & bumper + rear grab
    # handles.
    part(b, "rear_bumper", slab(V((0, 0.24, z_rear - 0.10)),
                                (W_BODY - 0.02, 0.10, 0.12)),
         m["dark_steel"], levels=0, bevel=0.02)
    part(b, "rear_step_plate", slab(V((0, 0.34, z_rear - 0.12)),
                                    (0.92, 0.022, 0.13)),
         m["aluminum"], levels=0, bevel=0.006)
    # Rear license plate.
    part(b, "plate_r", slab(V((0, 0.62, z_rear - 0.024)),
                            (0.26, 0.058, 0.008)),
         m["white"], levels=0, bevel=0.002)
    part(b, "plate_r_eu", slab(V((-0.233, 0.62, z_rear - 0.031)),
                               (0.023, 0.054, 0.005)),
         m["plate_blue"], levels=0)

    # Vertically stacked LED tail-light clusters + vertical rear grab rails.
    for s in (-1, 1):
        part(b, f"tl_housing_{s}",
             slab(V((0.99 * s, 0.72, z_rear - 0.020)), (0.085, 0.20, 0.024)),
             m["dark_steel"], levels=0, bevel=0.008)
        part(b, f"tl_red_{s}",
             slab(V((0.99 * s, 0.82, z_rear - 0.046)), (0.068, 0.068, 0.010)),
             m["tail_light"], levels=0, bevel=0.003)
        part(b, f"tl_amber_{s}",
             slab(V((0.99 * s, 0.71, z_rear - 0.046)), (0.068, 0.042, 0.010)),
             m["amber"], levels=0, bevel=0.003)
        part(b, f"tl_rev_{s}",
             slab(V((0.99 * s, 0.61, z_rear - 0.046)), (0.068, 0.042, 0.010)),
             m["reverse"], levels=0, bevel=0.003)
        # Rear corner stainless boarding grab rails.
        part(b, f"rear_grab_{s}",
             tube([V((1.10 * s, 0.88, z_rear - 0.02)),
                   V((1.10 * s, 0.92, z_rear - 0.08)),
                   V((1.10 * s, 1.64, z_rear - 0.08)),
                   V((1.10 * s, 1.68, z_rear - 0.02))], 0.016, sides=8),
             m["chrome"], levels=0)
        # Rear roof scene worklights.
        part(b, f"rear_scene_{s}",
             slab(V((0.68 * s, 2.38, z_rear - 0.02)), (0.12, 0.034, 0.025)),
             m["reverse"], levels=0, bevel=0.005)


def build_roof_gear(b, m):
    """Aluminum treadplate roof deck, 2-section extension ladder, corrugated
    hard-suction hoses with brass couplings, roof deck box, rear roof access
    ladder, low-profile cab LED lightbar, and rear corner beacons."""
    y_deck = ROOF_Y + 0.02

    # Recessed brushed-aluminum anti-slip roof deck.
    part(b, "roof_deck", slab(V((0, y_deck, -1.29)), (1.04, 0.025, 1.82)),
         m["aluminum"], levels=0, bevel=0.008)

    # Two-section aluminum extension ladder on right roof rack (-X side).
    for lx in (-0.92, -0.46):
        part(b, f"ladder_rail_{lx:.2f}",
             slab(V((lx, y_deck + 0.10, -1.26)), (0.024, 0.048, 1.78)),
             m["aluminum"], levels=0, bevel=0.006)
        # Second nested fly section slightly elevated.
        part(b, f"ladder_fly_{lx:.2f}",
             slab(V((lx * 0.96 - 0.02, y_deck + 0.16, -1.26)),
                  (0.018, 0.032, 1.56)),
             m["chrome"], levels=0, bevel=0.004)
    rungs = []
    for k in range(13):
        rz = -2.86 + k * 0.27
        rungs.append(tube([V((-0.92, y_deck + 0.10, rz)),
                           V((-0.46, y_deck + 0.10, rz))], 0.015, sides=6))
    part(b, "ladder_rungs", merge(*rungs), m["aluminum"], levels=0)
    # Ladder rack cradles.
    for cz in (-2.55, -1.25, 0.10):
        part(b, f"ladder_rack_{cz:.2f}",
             slab(V((-0.69, y_deck + 0.045, cz)), (0.28, 0.022, 0.04)),
             m["dark_steel"], levels=0, bevel=0.005)

    # Two corrugated hard-suction hoses with gleaming brass end couplings
    # along left roof rack (+X side).
    for hx in (0.64, 0.88):
        part(b, f"suction_hose_{hx:.2f}",
             loft([(V((hx, y_deck + 0.10, -2.86)), 0.072, 0.072),
                   (V((hx, y_deck + 0.10, 0.36)), 0.072, 0.072)], UP,
                  sides=12), m["rubber"], levels=0)
        for ez in (-2.90, 0.40):
            part(b, f"suction_cpl_{hx:.2f}_{ez:.2f}",
                 loft([(V((hx, y_deck + 0.10, ez - 0.05)), 0.084, 0.084),
                       (V((hx, y_deck + 0.10, ez + 0.05)), 0.084, 0.084)],
                      UP, sides=12), m["brass"], levels=0)
    for cz in (-2.40, -1.10, 0.05):
        part(b, f"hose_cradle_{cz:.2f}",
             slab(V((0.76, y_deck + 0.04, cz)), (0.24, 0.025, 0.04)),
             m["dark_steel"], levels=0, bevel=0.005)

    # Aluminum roof deck storage locker (aft of the water cannon).
    part(b, "deck_box", slab(V((0.08, y_deck + 0.14, -2.18)),
                             (0.36, 0.12, 0.68)),
         m["aluminum"], levels=0, bevel=0.016)
    part(b, "deck_box_lid", slab(V((0.08, y_deck + 0.27, -2.18)),
                                 (0.375, 0.018, 0.695)),
         m["chrome"], levels=0, bevel=0.006)

    # Rear roof access ladder on back-right corner (-X side).
    for lx in (-0.98, -0.68):
        part(b, f"rear_lad_rail_{lx:.2f}",
             tube([V((lx, 0.44, -3.22)),
                   V((lx, ROOF_Y + 0.12, -3.22)),
                   V((lx, ROOF_Y + 0.28, -3.14)),
                   V((lx, ROOF_Y + 0.24, -2.92))], 0.016, sides=8),
             m["aluminum"], levels=0)
    rrungs = []
    for k in range(7):
        ry = 0.64 + k * 0.29
        rrungs.append(tube([V((-0.98, ry, -3.22)), V((-0.68, ry, -3.22))],
                           0.013, sides=6))
    part(b, "rear_lad_rungs", merge(*rrungs), m["aluminum"], levels=0)

    # Aerodynamic low-profile LED Emergency Lightbar on cab roof.
    lb_y = ROOF_Y + 0.14
    lb_z = 1.98
    for s in (-1, 1):
        part(b, f"lb_foot_{s}",
             slab(V((0.68 * s, ROOF_Y + 0.03, lb_z)), (0.06, 0.07, 0.10)),
             m["dark_steel"], levels=0, bevel=0.01)
    # Brushed aluminum center bridge + glowing white front scene bar.
    part(b, "lb_bridge", slab(V((0.0, lb_y, lb_z)), (0.48, 0.048, 0.14)),
         m["aluminum"], levels=0, bevel=0.018)
    part(b, "lb_alley", slab(V((0.0, lb_y, lb_z + 0.145)),
                             (0.34, 0.028, 0.012)),
         m["reverse"], levels=0, bevel=0.004)
    # Glowing blue LED emitter cores inside the translucent domes (domes in
    # glass assembly!).
    for s in (-1, 1):
        part(b, f"lb_core_{s}",
             slab(V((0.72 * s, lb_y, lb_z)), (0.22, 0.036, 0.095)),
             m["blue_led"], levels=0, bevel=0.012)
        # Rear corner blue LED roof beacons on short stalks.
        part(b, f"rbeacon_stalk_{s}",
             loft([(V((0.94 * s, ROOF_Y + 0.06, -3.02)), 0.038, 0.038),
                   (V((0.94 * s, ROOF_Y + 0.18, -3.02)), 0.030, 0.030)],
                  FORWARD, sides=10), m["dark_steel"], levels=0)
        part(b, f"rbeacon_core_{s}",
             loft([(V((0.94 * s, ROOF_Y + 0.18, -3.02)), 0.044, 0.044),
                   (V((0.94 * s, ROOF_Y + 0.28, -3.02)), 0.038, 0.038)],
                  FORWARD, sides=12), m["blue_led"], levels=0)

    # Bolted deck pedestal riser for the roof water monitor.
    part(b, "cannon_flange",
         loft([(V((0, y_deck + 0.01, CANNON_BASE.z)), 0.21, 0.21),
               (V((0, y_deck + 0.05, CANNON_BASE.z)), 0.20, 0.20)],
              FORWARD, sides=16), m["dark_steel"], levels=0)
    part(b, "cannon_riser",
         loft([(V((0, y_deck + 0.04, CANNON_BASE.z)), 0.115, 0.115),
               (V((0, CANNON_BASE.y + 0.08, CANNON_BASE.z)), 0.11, 0.11)],
              FORWARD, sides=16), m["red"], levels=0)


def body(coll, m):
    b = assembly("body", coll, O, mesh="body")
    build_chassis(b, m)
    build_cab(b, m)
    build_superstructure(b, m)
    build_roof_gear(b, m)


def seats(coll, m):
    """Twin contoured high-back firefighter air-ride seats & cab gear/pump
    shifter levers."""
    s_asm = assembly("seats", coll, O, mesh="seats")
    back = (UP - FORWARD * 0.16).normalized()
    out = RIGHT.cross(back).normalized()
    for s in (-1, 1):
        x = SEAT_X * s
        # Air-ride bellows suspension pedestal.
        part(s_asm, f"pedestal_{s}",
             slab(V((x, 0.64, SEAT_Z)), (0.18, 0.14, 0.20)),
             m["rubber"], levels=0, bevel=0.02)
        # Contoured cushion + side bolsters.
        part(s_asm, f"cushion_{s}",
             slab(V((x, SEAT_Y - 0.05, SEAT_Z + 0.02)), (0.24, 0.07, 0.25)),
             m["seat"], bevel=0.035)
        part(s_asm, f"back_{s}",
             slab(V((x, SEAT_Y + 0.34, SEAT_Z - 0.24)), (0.23, 0.33, 0.065),
                  axes=(RIGHT, back, out)),
             m["seat"], bevel=0.035)
        # Red safety bolster accents on seat shoulders.
        for bs in (-1, 1):
            part(s_asm, f"bolster_{s}_{bs}",
                 slab(V((x + 0.20 * bs, SEAT_Y + 0.34, SEAT_Z - 0.21)),
                      (0.045, 0.26, 0.06), axes=(RIGHT, back, out)),
                 m["seat_accent"], bevel=0.02)
        part(s_asm, f"headrest_{s}",
             slab(V((x, SEAT_Y + 0.74, SEAT_Z - 0.30)), (0.13, 0.09, 0.05),
                  axes=(RIGHT, back, out)),
             m["seat"], bevel=0.03)
    # Center floor gear shifter + red PTO pump engagement lever.
    part(s_asm, "shifter_boot",
         loft([(V((0.12, 0.54, 2.08)), 0.08, 0.08),
               (V((0.12, 0.64, 2.06)), 0.035, 0.035)], FORWARD, sides=10),
         m["rubber"], levels=0)
    part(s_asm, "shifter_rod",
         tube([V((0.12, 0.62, 2.06)), V((0.14, 0.98, 2.02))], 0.014,
              sides=8), m["chrome"], levels=0)
    part(s_asm, "shifter_knob",
         blob(V((0.14, 1.01, 2.02)), (0.034, 0.038, 0.034), 10, 6),
         m["dark_steel"], levels=0)
    part(s_asm, "pto_lever",
         tube([V((-0.06, 0.62, 2.06)), V((-0.06, 0.88, 2.04))], 0.012,
              sides=6), m["chrome"], levels=0)
    part(s_asm, "pto_knob",
         blob(V((-0.06, 0.91, 2.04)), (0.028, 0.028, 0.028), 8, 5),
         m["red"], levels=0)


def steering(coll, m):
    """Heavy truck steering column and 3-spoke wheel."""
    col = assembly("column", coll, O, mesh="column")
    part(col, "shaft",
         tube([STEERING_HUB + COLUMN * 0.02, STEERING_HUB + COLUMN * 0.44],
              0.036, sides=10), m["dark_steel"], levels=0)

    w = assembly("steering_wheel", coll, STEERING_HUB, mesh="steering_wheel",
                 point="steering_hub")
    part(w, "rim",
         torus(O, COLUMN, RIGHT, STEERING_RADIUS, (0.021, 0.021), 24, 8),
         m["rubber"], levels=0)
    up_w = COLUMN.cross(RIGHT).normalized()
    spokes = [
        tube([COLUMN * 0.02, RIGHT * (STEERING_RADIUS - 0.015)], 0.015,
             sides=6),
        tube([COLUMN * 0.02, -RIGHT * (STEERING_RADIUS - 0.015)], 0.015,
             sides=6),
        tube([COLUMN * 0.02, -up_w * (STEERING_RADIUS - 0.015)], 0.018,
             sides=6),
    ]
    part(w, "spokes", merge(*spokes), m["dark_steel"], levels=0)
    part(w, "boss",
         loft([(COLUMN * 0.06, 0.068, 0.068),
               (COLUMN * -0.02, 0.078, 0.078)], RIGHT, sides=14),
         m["dash"], levels=0)

    assembly("steering_column", coll, STEERING_HUB + COLUMN,
             point="steering_column")
    assembly("grip_left", coll, STEERING_HUB + RIGHT * STEERING_RADIUS,
             point="grip_left")
    assembly("grip_right", coll, STEERING_HUB - RIGHT * STEERING_RADIUS,
             point="grip_right")


def glass(coll, m):
    """Raked panoramic windscreen, cab door windows, and translucent blue
    polycarbonate lightbar domes."""
    g = assembly("glass", coll, O, mesh="glass")
    y_belt = 1.38
    y_eave = 2.24
    a_dir = V((0, y_eave - y_belt, 2.74 - 2.91)).normalized()
    a_fwd = RIGHT.cross(a_dir).normalized()

    # Raked panoramic front windshield.
    part(g, "windshield",
         slab(V((0, (y_belt + y_eave) / 2, 2.835)),
              (W_CAB - 0.13, 0.42, 0.010), axes=(RIGHT, a_dir, a_fwd)),
         m["glass"], levels=0)
    # Cab side door windows (trapezoidal, hugging the raked A-pillar flush).
    side_glass = [(y_belt + 0.01, 1.23), (y_eave - 0.01, 1.23),
                  (y_eave - 0.01, 2.71), (y_belt + 0.01, 2.86)]
    for s in (-1, 1):
        part(g, f"side_window_{s}",
             prism(side_glass, s * (W_CAB - 0.052), s * (W_CAB - 0.038)),
             m["glass"], levels=0, smooth=False)
    # Translucent royal-blue LED lightbar domes & rear beacon domes.
    lb_y = ROOF_Y + 0.14
    lb_z = 1.98
    for s in (-1, 1):
        part(g, f"lb_dome_{s}",
             slab(V((0.72 * s, lb_y, lb_z)), (0.28, 0.060, 0.145)),
             m["blue_dome"], levels=0, bevel=0.024)
        part(g, f"rbeacon_dome_{s}",
             loft([(V((0.94 * s, ROOF_Y + 0.17, -3.02)), 0.068, 0.068),
                   (V((0.94 * s, ROOF_Y + 0.29, -3.02)), 0.060, 0.060),
                   (V((0.94 * s, ROOF_Y + 0.315, -3.02)), 0.036, 0.036)],
                  FORWARD, sides=14), m["blue_dome"], levels=0)


def water_cannon(coll, m):
    """Articulated roof-mounted high-pressure fire monitor:
      - cannon_turret (pivots around CANNON_BASE in yaw)
      - cannon_barrel (pivots around BARREL_PIVOT in pitch)"""
    turret = assembly("cannon_turret", coll, CANNON_BASE,
                      mesh="cannon_turret", point="cannon_base")
    dy_p = BARREL_PIVOT.y - CANNON_BASE.y
    # Swivel collar & bolted gearbox ring.
    part(turret, "swivel_ring",
         loft([(V((0, 0.04, 0)), 0.155, 0.155),
               (V((0, 0.13, 0)), 0.155, 0.155)], FORWARD, sides=16),
         m["chrome"], levels=0)
    # Cast-red twin-arm curved waterway yoke rising to barrel trunnions.
    for s in (-1, 1):
        part(turret, f"yoke_arm_{s}",
             tube([V((0.05 * s, 0.11, 0.0)),
                   V((0.15 * s, 0.17, 0.0)),
                   V((0.15 * s, dy_p, 0.0))], 0.048, sides=10),
             m["red"], levels=0)
        # Trunnion bearing caps.
        part(turret, f"trunnion_{s}",
             loft([(V((0.13 * s, dy_p, 0)), 0.065, 0.065),
                   (V((0.20 * s, dy_p, 0)), 0.060, 0.060)], UP, sides=12),
             m["chrome"], levels=0)
    # Side manual elevation handwheel + brass monitor pressure gauge.
    part(turret, "handwheel",
         torus(V((0.24, dy_p, -0.02)), RIGHT, UP, 0.085, (0.011, 0.011),
               16, 6), m["dark_steel"], levels=0)
    part(turret, "mon_gauge",
         loft([(V((-0.18, 0.20, 0.07)), 0.036, 0.036),
               (V((-0.18, 0.20, 0.10)), 0.034, 0.034)], UP, sides=12),
         m["brass"], levels=0)

    barrel = assembly("cannon_barrel", coll, BARREL_PIVOT,
                      mesh="cannon_barrel", point="barrel_pivot")
    # Curved rear breech elbow & trunnion hub.
    part(barrel, "breech",
         blob(V((0, 0, -0.08)), (0.10, 0.10, 0.12), 12, 8),
         m["red"], levels=0)
    # Tapered red high-pressure waterway barrel.
    part(barrel, "main_tube",
         loft([(V((0, 0, -0.08)), 0.090, 0.090),
               (V((0, 0, 0.42)), 0.068, 0.068),
               (V((0, 0, 0.68)), 0.052, 0.052)], UP, sides=16),
         m["red"], levels=0)
    # External stream-straightener stiffening fins along barrel.
    for a in (0.0, math.pi / 2, math.pi, 1.5 * math.pi):
        ca, sa = math.cos(a), math.sin(a)
        part(barrel, f"fin_{a:.1f}",
             slab(V((ca * 0.074, sa * 0.074, 0.28)), (0.012, 0.012, 0.22)),
             m["chrome"], levels=0)
    # Chrome collar + ribbed black rubber fog-pattern grip ring.
    part(barrel, "collar",
         loft([(V((0, 0, 0.64)), 0.062, 0.062),
               (V((0, 0, 0.72)), 0.064, 0.064)], UP, sides=16),
         m["chrome"], levels=0)
    part(barrel, "grip_ring",
         loft([(V((0, 0, 0.72)), 0.076, 0.076),
               (V((0, 0, 0.84)), 0.082, 0.082)], UP, sides=16),
         m["rubber"], levels=0)
    # Flared machined-brass master-stream nozzle tip!
    part(barrel, "brass_nozzle",
         loft([(V((0, 0, 0.83)), 0.068, 0.068),
               (V((0, 0, 0.96)), 0.086, 0.086)], UP, sides=16),
         m["brass"], levels=0)
    part(barrel, "nozzle_bore",
         loft([(V((0, 0, 0.94)), 0.048, 0.048),
               (V((0, 0, 0.965)), 0.052, 0.052)], UP, sides=14),
         m["chassis"], levels=0)


if __name__ == "__main__":
    build()
