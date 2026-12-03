"""Builds models/harvester.blend: a realistic 6-wheel Scandinavian forestry
harvester (Ponsse Ergo / John Deere 1170G class).

    Blender -b --factory-startup --python tools/figure/harvester.py

Features:
  - Massive 0.62 m deep-lug front forestry tyres with traction chains on
    reinforced yellow steel rims + planetary hubs.
  - 4-wheel tandem rear bogie (`bogie_wheel` + `bogie_track`) with cast-steel
    balance beams and forged steel forestry bogie tracks flush to the ground.
  - Heavy articulated central waist joint with twin chrome steering rams,
    front hydraulic log-push dozer blade, side boarding ladder & handrails,
    and rear steel timber bunk cradle for carrying cut logs.
  - Forward-sloped panoramic Scandinavian forestry cab with FOPS roof guard
    cage, windshield branch-guard bars, wiper, side mirrors, 6 LED work
    floodlights, and twin amber rotating roof beacons.
  - Sculpted rear diesel hood with louvers, hydraulic/fuel tanks, chrome
    heat-shielded vertical exhaust stack, air pre-cleaner, and hazard bumper.
  - Heavy 3-part articulated forestry crane (`crane_boom`, `crane_stick`,
    `harvester_head`) with twin parallel lift cylinders, telescoping stick,
    hydraulic hose bundles, 4 delimbing grapple claws, spiked feed rollers,
    measuring wheel, and bottom chainsaw bar.

Model space is the game's frame -- x to the operator's left, y up, z forward
-- with origin midway between the axles at axle height (road at y = -0.62 m).
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, Cage, assembly,  # noqa
                    blender, loft, material, merge, part, slab, torus, tube)

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "harvester.blend")

# Key dimensions (metres); y = 0 is front axle height (road at y = -0.62 m).
WHEEL_RADIUS = 0.62
BOGIE_RADIUS = 0.45        # Rear tandem bogie tyre (+ 0.03 m steel track = 0.48)
BOGIE_DROP = -0.14         # -0.14 - 0.48 = -0.62 m (flush with road!)
BOGIE_HALF_SPAN = 0.56     # Tandem wheel offset +/- z around rear axle
TRACK = 1.06
AXLE = 1.72

Y_BELLY = 0.14
Y_DECK = 0.56
Y_HOOD_TOP = 1.56
Y_BELT = 1.24
Y_EAVE = 2.26
Y_ROOF = 2.38

Z_BLADE = 2.48
Z_DECK_FRONT = 2.08
Z_CAB_FRONT = 1.06
Z_CAB_HEADER = 1.22       # Forward-sloped panoramic windshield top!
Z_CAB_BACK = -0.34
Z_HOOD_FRONT = -0.48
Z_TAIL = -2.42

W_FRAME = 0.74
W_HOOD = 0.78
W_CAB = 0.74

# Seating & steering inside the high panoramic forestry cockpit.
SEAT_X = 0.0
SEAT_Y = 1.08
SEAT_Z = 0.34

STEERING_HUB = V((0.0, 1.46, 0.80))
COLUMN = V((0.0, -0.80, 0.60)).normalized()
STEERING_RADIUS = 0.17

# Articulated hydraulic forestry crane pivots (model space).
CRANE_BASE = V((0.0, 0.94, 1.62))
CRANE_ELBOW = V((0.0, 2.74, 3.06))
CRANE_TIP = V((0.0, 1.88, 4.86))
CRANE_ELBOW_REL = CRANE_ELBOW - CRANE_BASE
CRANE_TIP_REL = CRANE_TIP - CRANE_ELBOW

PALETTE = {
    "yellow":      (0.95, 0.72, 0.07),  # Iconic Nordic forestry yellow
    "yellow_dark": (0.76, 0.54, 0.05),  # Secondary boom / blade / trim yellow
    "orange":      (0.92, 0.31, 0.06),  # High-vis delimbing claws & stripes
    "charcoal":    (0.14, 0.15, 0.17),  # Heavy forestry steel & cab cage
    "chassis":     (0.09, 0.10, 0.12),  # Articulated belly frame & bogie beam
    "dark_steel":  (0.24, 0.26, 0.29),  # Forged bogie tracks, axles, rollers
    "steel":       (0.58, 0.61, 0.65),  # Traction chains, pins, heat shield
    "chrome":      (0.88, 0.90, 0.94),  # Hydraulic piston rods & mirrors
    "tire":        (0.06, 0.06, 0.07),  # Deep-lug mud forestry rubber
    "rubber":      (0.09, 0.09, 0.10),  # Hydraulic hoses, seals, steering rim
    "seat":        (0.18, 0.17, 0.19),  # Operator suspension seat
    "dash":        (0.13, 0.14, 0.16),  # Instrument console & monitor
    "glass":       (0.32, 0.44, 0.48),  # Panoramic forestry safety glass
    "headlight":   (1.00, 0.97, 0.85),  # Bright warm LED work floodlights
    "amber":       (1.00, 0.62, 0.05),  # Twin rotating roof beacons
    "tail_light":  (0.94, 0.10, 0.07),  # Rear LED brake/tail bars
    "saw_steel":   (0.78, 0.80, 0.84),  # Chainsaw guide bar steel
}

LAMPS = {"headlight", "amber", "tail_light"}

FINISH = {
    "yellow": dict(metallic=0.16, roughness=0.26, coat=0.75, coat_roughness=0.05),
    "yellow_dark": dict(metallic=0.16, roughness=0.32, coat=0.55),
    "orange": dict(metallic=0.10, roughness=0.32, coat=0.55),
    "charcoal": dict(metallic=0.35, roughness=0.54),
    "chassis": dict(metallic=0.32, roughness=0.68),
    "dark_steel": dict(metallic=0.56, roughness=0.44),
    "steel": dict(metallic=0.82, roughness=0.28),
    "chrome": dict(metallic=1.0, roughness=0.08),
    "tire": dict(roughness=0.92),
    "rubber": dict(roughness=0.88),
    "seat": dict(roughness=0.70, sheen=0.30),
    "dash": dict(roughness=0.55),
    "glass": dict(roughness=0.02, transmission=1.0, ior=1.52,
                  tint=(0.82, 0.90, 0.92)),
    "saw_steel": dict(metallic=0.92, roughness=0.20),
}

O = V((0, 0, 0))


def make_materials():
    return {name: material(name, col, emit=name in LAMPS, **FINISH.get(name, {}))
            for name, col in PALETTE.items()}


def prism_x(yz_pts, x0, x1):
    """Extrudes a 2D (y, z) polygon cleanly between x0 and x1."""
    cage = Cage()
    n = len(yz_pts)
    for y, z in yz_pts:
        cage.verts.append(V((x0, y, z)))
    for y, z in yz_pts:
        cage.verts.append(V((x1, y, z)))
    cage.faces.append(list(range(n)))
    cage.faces.append(list(reversed(range(n, 2 * n))))
    for i in range(n):
        j = (i + 1) % n
        cage.faces.append([i, j, n + j, n + i])
    cy = sum(p[0] for p in yz_pts) / n
    cz = sum(p[1] for p in yz_pts) / n
    cage.orient(lambda _: V((0.5 * (x0 + x1), cy, cz)))
    return cage


def quad_pane(pts):
    """Double-sided safety glass pane."""
    cage = Cage()
    for p in pts:
        cage.verts.append(V(p))
    cage.faces.append([0, 1, 2, 3])
    cage.faces.append([3, 2, 1, 0])
    return cage


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    m = make_materials()
    coll = bpy.data.collections.new("harvester")
    bpy.context.scene.collection.children.link(coll)

    body(coll, m)
    crane_boom(coll, m)
    crane_stick(coll, m)
    harvester_head(coll, m)
    wheel(coll, m)
    bogie_wheel(coll, m)
    bogie_track(coll, m)
    seats(coll, m)
    steering(coll, m)
    glass(coll, m)

    # Wheel & rear-bogie hub positions.
    for tag, sx, sz in (
        ("fl", 1, 1),
        ("fr", -1, 1),
        ("rl", 1, -1),
        ("rr", -1, -1),
    ):
        assembly(f"wheel_{tag}", coll, V((sx * TRACK, 0.0, sz * AXLE)),
                 point=f"wheel_{tag}")

    # Seating & pedal reference points.
    assembly("seat_driver", coll, V((SEAT_X, SEAT_Y, SEAT_Z)),
             point="seat_driver")
    assembly("seat_passenger", coll, V((SEAT_X, SEAT_Y, SEAT_Z)),
             point="seat_passenger")
    assembly("pedal_left", coll, V((0.14, 0.84, 0.94)), point="pedal_left")
    assembly("pedal_right", coll, V((-0.14, 0.84, 0.94)), point="pedal_right")
    assembly("footrest_left", coll, V((0.16, 0.82, 0.92)),
             point="footrest_left")
    assembly("footrest_right", coll, V((-0.16, 0.82, 0.92)),
             point="footrest_right")

    # Crane kinematics reference points, twin beacons & roof work lights.
    assembly("crane_elbow", coll, CRANE_ELBOW, point="crane_elbow")
    assembly("crane_tip", coll, CRANE_TIP, point="crane_tip")
    assembly("beacon", coll, V((0.44, Y_ROOF + 0.22, -0.08)), point="beacon")
    assembly("beacon_r", coll, V((-0.44, Y_ROOF + 0.22, -0.08)),
             point="beacon_r")
    for side, s in (("l", 1), ("r", -1)):
        assembly(f"work_light_{side}", coll,
                 V((0.46 * s, Y_ROOF - 0.02, Z_CAB_HEADER + 0.08)),
                 point=f"work_light_{side}")
    # Rear timber bunk center point (where loaded cut logs stack!).
    assembly("log_bunk", coll, V((0.0, Y_HOOD_TOP + 0.14, -1.48)),
             point="log_bunk")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT)
    print(f"wrote {OUT}")


def body(coll, m):
    """Articulated forestry chassis, hydraulic push blade, boarding ladder,
    sculpted diesel hood, timber bunk stakes, panoramic FOPS cab & lights."""
    b = assembly("body", coll, O, mesh="body")

    # 1. Articulated heavy steel front & rear frame sections, belly pan & axles.
    part(b, "belly_front",
         slab(V((0.0, 0.5 * (Y_BELLY + Y_DECK), 0.92)),
              (W_FRAME * 0.76, 0.5 * (Y_DECK - Y_BELLY), 1.14)),
         m["chassis"], levels=0, bevel=0.03)
    part(b, "belly_rear",
         slab(V((0.0, 0.5 * (Y_BELLY + Y_DECK), -1.36)),
              (W_FRAME * 0.72, 0.5 * (Y_DECK - Y_BELLY), 1.04)),
         m["chassis"], levels=0, bevel=0.03)

    # Front rigid planetary axle + rear bogie crossbeam axle.
    for z_ax, y_ax, tag in ((AXLE, 0.0, "f"), (-AXLE, BOGIE_DROP, "r")):
        part(b, f"axle_{tag}",
             loft([(V((-TRACK + 0.16, y_ax, z_ax)), 0.13, 0.13),
                   (V((TRACK - 0.16, y_ax, z_ax)), 0.13, 0.13)],
                  UP, sides=12),
             m["chassis"], levels=0)
        part(b, f"diff_{tag}",
             slab(V((0.0, y_ax + 0.02, z_ax)), (0.28, 0.22, 0.26)),
             m["dark_steel"], levels=0, bevel=0.04)

    # Articulated center waist hinge plates, kingpin & twin chrome steer rams!
    part(b, "waist_pin",
         loft([(V((0.0, Y_BELLY + 0.02, -0.34)), 0.24, 0.24),
               (V((0.0, Y_DECK + 0.06, -0.34)), 0.24, 0.24)],
              RIGHT, sides=14),
         m["dark_steel"], levels=0)
    for y_plate in (Y_BELLY + 0.06, Y_DECK - 0.04):
        part(b, f"waist_plate_{y_plate:.2f}",
             slab(V((0.0, y_plate, -0.34)), (0.42, 0.04, 0.36)),
             m["charcoal"], levels=0, bevel=0.01)
    for s in (-1, 1):
        p0 = V((0.46 * s, Y_BELLY + 0.18, 0.24))
        p1 = V((0.48 * s, Y_BELLY + 0.18, -0.90))
        pm = p0.lerp(p1, 0.55)
        part(b, f"steer_cyl_{s}", tube([p0, pm], 0.056, sides=8),
             m["charcoal"], levels=0)
        part(b, f"steer_rod_{s}", tube([pm, p1], 0.036, sides=8),
             m["chrome"], levels=0)
    # Flexible hydraulic hose bridge curving across the waist joint.
    for x_h in (-0.12, 0.0, 0.12):
        part(b, f"waist_hose_{x_h:.2f}",
             tube([V((x_h, Y_DECK + 0.08, 0.06)),
                   V((x_h, Y_DECK + 0.22, -0.34)),
                   V((x_h, Y_DECK + 0.08, -0.74))], 0.024, sides=6),
             m["rubber"], levels=0)

    # 2. Heavy serrated front log-push dozer blade & twin hydraulic tilt rams!
    part(b, "push_blade",
         prism_x([
             (0.06, Z_BLADE),
             (0.02, Z_BLADE - 0.16),
             (0.58, Z_BLADE - 0.26),
             (0.78, Z_BLADE - 0.12),
             (0.74, Z_BLADE + 0.04),
             (0.28, Z_BLADE + 0.08),
         ], -1.16, 1.16),
         m["yellow_dark"], levels=0, smooth=False)
    part(b, "blade_edge",
         slab(V((0.0, 0.04, Z_BLADE + 0.02)), (1.17, 0.055, 0.065)),
         m["dark_steel"], levels=0)
    # Top log-retention teeth along top edge of push blade.
    for x_t in (-0.85, -0.42, 0.0, 0.42, 0.85):
        part(b, f"blade_tooth_{x_t:.2f}",
             slab(V((x_t, 0.80, Z_BLADE - 0.06)), (0.06, 0.05, 0.05)),
             m["dark_steel"], levels=0)
    for s in (-1, 1):
        part(b, f"blade_arm_{s}",
             slab(V((0.56 * s, 0.30, 2.02)), (0.09, 0.11, 0.44)),
             m["charcoal"], levels=0, bevel=0.015)
        b0 = V((0.52 * s, 0.72, 1.88))
        b1 = V((0.56 * s, 0.56, Z_BLADE - 0.18))
        bm = b0.lerp(b1, 0.55)
        part(b, f"blade_cyl_{s}", tube([b0, bm], 0.045, sides=8),
             m["charcoal"], levels=0)
        part(b, f"blade_rod_{s}", tube([bm, b1], 0.028, sides=8),
             m["chrome"], levels=0)

    # 3. Forward crane deck, slewing ring pedestal & recessed twin road lamps.
    part(b, "front_deck",
         slab(V((0.0, Y_DECK + 0.14, 1.56)), (W_FRAME + 0.08, 0.16, 0.62)),
         m["charcoal"], levels=0, bevel=0.025)
    part(b, "slew_ring",
         loft([(V((0.0, Y_DECK + 0.26, CRANE_BASE.z)), 0.40, 0.40),
               (V((0.0, Y_DECK + 0.38, CRANE_BASE.z)), 0.38, 0.38)],
              RIGHT, sides=18),
         m["charcoal"], levels=0)
    part(b, "crane_pedestal",
         loft([(V((0.0, Y_DECK + 0.36, CRANE_BASE.z)), 0.32, 0.32),
               (V((0.0, CRANE_BASE.y + 0.04, CRANE_BASE.z)), 0.28, 0.28)],
              RIGHT, sides=16),
         m["dark_steel"], levels=0)
    for s in (-1, 1):
        part(b, f"headlight_box_{s}",
             slab(V((0.56 * s, Y_DECK + 0.16, Z_DECK_FRONT + 0.04)),
                  (0.11, 0.08, 0.05)),
             m["charcoal"], levels=0)
        part(b, f"headlight_{s}",
             slab(V((0.56 * s, Y_DECK + 0.16, Z_DECK_FRONT + 0.092)),
                  (0.085, 0.055, 0.014)),
             m["headlight"], levels=0)

    # 4. Sculpted Rear Diesel Engine Hood, Hydraulic/Fuel Tanks & Exhaust Stack!
    part(b, "engine_hood",
         prism_x([
             (Y_DECK, Z_HOOD_FRONT),
             (Y_HOOD_TOP + 0.02, Z_HOOD_FRONT + 0.04),
             (Y_HOOD_TOP, -1.86),
             (Y_DECK + 0.56, Z_TAIL + 0.08),
             (Y_DECK + 0.08, Z_TAIL),
             (Y_DECK, Z_TAIL + 0.14),
         ], -W_HOOD, W_HOOD),
         m["yellow"], levels=0, smooth=False)

    # Slatted top radiator grille & recessed cooling louvers.
    part(b, "top_grille",
         slab(V((0.0, Y_HOOD_TOP + 0.025, -1.20)), (0.58, 0.022, 0.58)),
         m["charcoal"], levels=0, bevel=0.01)
    for z_slat in (-1.65, -1.45, -1.25, -1.05, -0.85):
        part(b, f"top_slat_{z_slat:.2f}",
             slab(V((0.0, Y_HOOD_TOP + 0.044, z_slat)), (0.54, 0.012, 0.032)),
             m["dark_steel"], levels=0)

    for s in (-1, 1):
        # Side dark charcoal vent panel with horizontal cooling louvers.
        part(b, f"side_vent_{s}",
             slab(V(((W_HOOD + 0.008) * s, 1.16, -1.32)), (0.018, 0.24, 0.64)),
             m["charcoal"], levels=0, bevel=0.008)
        for y_l in (1.02, 1.12, 1.22, 1.32):
            part(b, f"louver_{s}_{y_l:.2f}",
                 slab(V(((W_HOOD + 0.024) * s, y_l, -1.32)),
                      (0.010, 0.016, 0.58)),
                 m["dark_steel"], levels=0)
        # Safety-orange forestry stripe along lower hood.
        part(b, f"stripe_{s}",
             slab(V(((W_HOOD + 0.012) * s, 0.80, -1.40)), (0.014, 0.065, 0.88)),
             m["orange"], levels=0)
        # Side hydraulic oil & diesel tanks mounted cleanly forward of rear bogie.
        part(b, f"side_tank_{s}",
             slab(V((0.76 * s, 0.72, -0.64)), (0.18, 0.20, 0.28)),
             m["charcoal"], levels=0, bevel=0.02)
        part(b, f"tank_cap_{s}",
             loft([(V((0.78 * s, 0.92, -0.60)), 0.045, 0.045),
                   (V((0.78 * s, 0.97, -0.60)), 0.045, 0.045)],
                  RIGHT, sides=10),
             m["steel"], levels=0)

    # Rear steel Timber Bunk Stanchion Stakes (for cradling cut timber logs!).
    for z_st in (-1.02, -1.94):
        # Cross bolster bar over rear hood top.
        part(b, f"bunk_bar_{z_st:.2f}",
             slab(V((0.0, Y_HOOD_TOP + 0.07, z_st)), (0.86, 0.045, 0.055)),
             m["charcoal"], levels=0, bevel=0.01)
        for s in (-1, 1):
            # Curved steel stanchion stake holding logs securely!
            part(b, f"bunk_stake_{z_st:.2f}_{s}",
                 tube([V((0.82 * s, Y_HOOD_TOP + 0.06, z_st)),
                       V((0.92 * s, Y_HOOD_TOP + 0.22, z_st)),
                       V((0.92 * s, Y_HOOD_TOP + 0.84, z_st))],
                      0.036, sides=8),
                 m["orange"], levels=0)

    # Rear counterweight bumper with hazard striping & LED tail/work lamps.
    part(b, "rear_bumper",
         slab(V((0.0, Y_DECK + 0.14, Z_TAIL - 0.04)),
              (W_HOOD + 0.06, 0.20, 0.12)),
         m["charcoal"], levels=0, bevel=0.025)
    for x_h in (-0.45, -0.15, 0.15, 0.45):
        part(b, f"hazard_{x_h:.2f}",
             slab(V((x_h, Y_DECK + 0.12, Z_TAIL - 0.164)),
                  (0.09, 0.065, 0.012)),
             m["yellow"], levels=0)
    for s in (-1, 1):
        part(b, f"taillight_{s}",
             slab(V((0.62 * s, Y_DECK + 0.26, Z_TAIL - 0.155)),
                  (0.10, 0.055, 0.025)),
             m["tail_light"], levels=0)
        part(b, f"rear_amber_{s}",
             slab(V((0.80 * s, Y_DECK + 0.26, Z_TAIL - 0.155)),
                  (0.05, 0.055, 0.025)),
             m["amber"], levels=0)

    # Tall vertical chrome-heat-shielded DPF exhaust stack + cyclone intake!
    part(b, "exhaust_muffler",
         loft([(V((-0.68, Y_HOOD_TOP - 0.12, -0.60)), 0.11, 0.11),
               (V((-0.68, Y_EAVE + 0.18, -0.60)), 0.11, 0.11)],
              RIGHT, sides=12),
         m["charcoal"], levels=0)
    part(b, "exhaust_shield",
         loft([(V((-0.68, Y_HOOD_TOP + 0.04, -0.60)), 0.126, 0.126),
               (V((-0.68, Y_EAVE + 0.06, -0.60)), 0.126, 0.126)],
              RIGHT, sides=12),
         m["steel"], levels=0)
    part(b, "exhaust_tip",
         tube([V((-0.68, Y_EAVE + 0.18, -0.60)),
               V((-0.68, Y_EAVE + 0.48, -0.60)),
               V((-0.78, Y_EAVE + 0.56, -0.72))], 0.055, sides=10),
         m["chrome"], levels=0)
    # Air pre-cleaner intake snorkel on left rear cab corner.
    part(b, "air_intake",
         tube([V((0.68, Y_HOOD_TOP - 0.06, -0.60)),
               V((0.68, Y_EAVE + 0.26, -0.60))], 0.062, sides=10),
         m["charcoal"], levels=0)
    part(b, "air_cyclone",
         loft([(V((0.68, Y_EAVE + 0.26, -0.60)), 0.11, 0.11),
               (V((0.68, Y_EAVE + 0.40, -0.60)), 0.11, 0.11)],
              RIGHT, sides=12),
         m["charcoal"], levels=0)

    # 5. Forward-sloped Panoramic Scandinavian Forestry Cab + FOPS Guard Cage!
    part(b, "cab_turntable",
         loft([(V((0.0, Y_DECK + 0.02, 0.30)), 0.64, 0.64),
               (V((0.0, Y_DECK + 0.20, 0.30)), 0.60, 0.60)],
              RIGHT, sides=18),
         m["dark_steel"], levels=0)
    part(b, "cab_tub",
         prism_x([
             (Y_DECK + 0.16, Z_CAB_BACK),
             (Y_BELT, Z_CAB_BACK),
             (Y_BELT, Z_CAB_FRONT),
             (Y_DECK + 0.24, Z_CAB_FRONT + 0.08),
             (Y_DECK + 0.16, Z_CAB_FRONT - 0.16),
         ], -W_CAB, W_CAB),
         m["yellow"], levels=0, smooth=False)
    part(b, "cab_dash",
         slab(V((0.0, Y_BELT - 0.04, 0.90)), (W_CAB - 0.08, 0.12, 0.16)),
         m["dash"], levels=0, bevel=0.02)
    # Cab interior armrest computer screen (timber measurement monitor!).
    part(b, "cab_monitor",
         slab(V((-0.44, Y_BELT + 0.24, 0.78)), (0.14, 0.10, 0.025)),
         m["dash"], levels=0)

    # Left-side steel boarding ladder & bright yellow entry handrails!
    for z_rail in (0.10, 0.56):
        part(b, f"ladder_rail_{z_rail:.2f}",
             tube([V((W_CAB + 0.12, 0.12, z_rail)),
                   V((W_CAB + 0.06, Y_BELT + 0.12, z_rail))], 0.022, sides=6),
             m["charcoal"], levels=0)
    for y_step in (0.24, 0.54, 0.84):
        part(b, f"ladder_step_{y_step:.2f}",
             slab(V((W_CAB + 0.10, y_step, 0.33)), (0.04, 0.018, 0.24)),
             m["steel"], levels=0)
    part(b, "grab_handle",
         tube([V((W_CAB + 0.05, Y_BELT + 0.04, 0.02)),
               V((W_CAB + 0.10, Y_BELT + 0.10, 0.02)),
               V((W_CAB + 0.10, Y_EAVE - 0.16, 0.02)),
               V((W_CAB + 0.05, Y_EAVE - 0.10, 0.02))], 0.018, sides=6),
         m["yellow"], levels=0)

    # Sculpted cab roof with overhanging sun visor & black FOPS guard cage!
    part(b, "cab_roof",
         prism_x([
             (Y_EAVE, Z_CAB_BACK - 0.06),
             (Y_ROOF, Z_CAB_BACK + 0.04),
             (Y_ROOF, Z_CAB_HEADER + 0.08),
             (Y_EAVE, Z_CAB_HEADER + 0.14),
         ], -(W_CAB + 0.04), W_CAB + 0.04),
         m["yellow"], levels=0, smooth=False)
    part(b, "roof_cap",
         slab(V((0.0, Y_ROOF + 0.02, 0.44)), (W_CAB - 0.06, 0.035, 0.68)),
         m["charcoal"], levels=0, bevel=0.015)

    # 4 corner cab pillars (forward-angled A-pillars for clear upward view!)
    for s in (-1, 1):
        # Forward-sloped A-pillar (classic Ponsse/Komatsu look!).
        part(b, f"pillar_f_{s}",
             tube([V(((W_CAB - 0.04) * s, Y_BELT, Z_CAB_FRONT - 0.02)),
                   V(((W_CAB - 0.04) * s, Y_EAVE + 0.02, Z_CAB_HEADER - 0.02))],
                  0.042, sides=8),
             m["charcoal"], levels=0)
        # Rear C-pillar.
        part(b, f"pillar_r_{s}",
             tube([V(((W_CAB - 0.04) * s, Y_BELT, Z_CAB_BACK + 0.04)),
                   V(((W_CAB - 0.04) * s, Y_EAVE + 0.02, Z_CAB_BACK + 0.04))],
                  0.048, sides=8),
             m["charcoal"], levels=0)
        # FOPS overhead heavy steel roof guard rail.
        part(b, f"fops_rail_{s}",
             tube([V(((W_CAB + 0.02) * s, Y_EAVE + 0.02, Z_CAB_BACK)),
                   V(((W_CAB + 0.02) * s, Y_ROOF + 0.10, Z_CAB_BACK + 0.06)),
                   V(((W_CAB + 0.02) * s, Y_ROOF + 0.10, Z_CAB_HEADER + 0.06)),
                   V(((W_CAB + 0.02) * s, Y_EAVE + 0.02, Z_CAB_HEADER + 0.12))],
                  0.032, sides=8),
             m["charcoal"], levels=0)
        # Heavy side rear-view mirrors on tubular arms!
        part(b, f"mirror_arm_{s}",
             tube([V(((W_CAB - 0.02) * s, Y_EAVE - 0.18, Z_CAB_HEADER - 0.06)),
                   V(((W_CAB + 0.24) * s, Y_EAVE - 0.16, Z_CAB_HEADER + 0.02))],
                  0.016, sides=6),
             m["charcoal"], levels=0)
        part(b, f"mirror_body_{s}",
             slab(V(((W_CAB + 0.25) * s, Y_EAVE - 0.28, Z_CAB_HEADER + 0.02)),
                  (0.085, 0.16, 0.032)),
             m["charcoal"], levels=0, bevel=0.012)
        part(b, f"mirror_glass_{s}",
             slab(V(((W_CAB + 0.25) * s, Y_EAVE - 0.28, Z_CAB_HEADER - 0.016)),
                  (0.072, 0.14, 0.010)),
             m["chrome"], levels=0)

    # Lower windshield steel branch-guard bars & windshield wiper!
    for y_g in (Y_BELT + 0.10, Y_BELT + 0.22):
        part(b, f"branch_guard_{y_g:.2f}",
             tube([V((-W_CAB + 0.06, y_g, Z_CAB_FRONT + 0.06)),
                   V((W_CAB - 0.06, y_g, Z_CAB_FRONT + 0.06))], 0.014, sides=6),
             m["charcoal"], levels=0)
    part(b, "wiper_arm",
         tube([V((0.0, Y_EAVE - 0.04, Z_CAB_HEADER + 0.03)),
               V((0.18, Y_BELT + 0.42, Z_CAB_FRONT + 0.10))], 0.012, sides=6),
         m["charcoal"], levels=0)

    # 6 LED Roof Work Floodlights (4 forward + 2 side) + Twin Amber Beacons!
    for x_l in (-0.52, -0.22, 0.22, 0.52):
        part(b, f"work_box_{x_l:.2f}",
             slab(V((x_l, Y_ROOF - 0.01, Z_CAB_HEADER + 0.08)),
                  (0.095, 0.055, 0.05)),
             m["charcoal"], levels=0, bevel=0.01)
        part(b, f"work_lamp_{x_l:.2f}",
             slab(V((x_l, Y_ROOF - 0.01, Z_CAB_HEADER + 0.132)),
                  (0.078, 0.038, 0.014)),
             m["headlight"], levels=0)
    for s in (-1, 1):
        part(b, f"side_work_lamp_{s}",
             slab(V(((W_CAB + 0.06) * s, Y_ROOF - 0.01, 0.44)),
                  (0.025, 0.045, 0.09)),
             m["headlight"], levels=0)
        # Twin amber rotating roof beacons!
        part(b, f"beacon_base_{s}",
             loft([(V((0.44 * s, Y_ROOF + 0.02, -0.08)), 0.075, 0.075),
                   (V((0.44 * s, Y_ROOF + 0.08, -0.08)), 0.068, 0.068)],
                  RIGHT, sides=12),
             m["charcoal"], levels=0)
        part(b, f"beacon_dome_{s}",
             loft([(V((0.44 * s, Y_ROOF + 0.08, -0.08)), 0.065, 0.065),
                   (V((0.44 * s, Y_ROOF + 0.24, -0.08)), 0.052, 0.052)],
                  RIGHT, sides=12),
             m["amber"], levels=0)
    # Cab roof whip radio antenna.
    part(b, "radio_antenna",
         tube([V((0.0, Y_ROOF + 0.04, -0.22)),
               V((0.0, Y_ROOF + 0.62, -0.34))], 0.009, sides=6),
         m["charcoal"], levels=0)


def crane_boom(coll, m):
    """Heavy parallel-action hydraulic lifting boom with twin lift rams."""
    cb = assembly("crane_boom", coll, CRANE_BASE,
                  mesh="crane_boom", point="crane_base")
    e = CRANE_ELBOW_REL
    # Slewing turret column & yoke ears.
    part(cb, "turret_yoke",
         slab(V((0.0, 0.16, 0.02)), (0.28, 0.24, 0.26)),
         m["dark_steel"], levels=0, bevel=0.025)

    # Sculpted curved box-section main boom (two angled segments + gusset).
    mid = V((0.0, e.y * 0.64 + 0.20, e.z * 0.48))
    b1 = (mid - V((0.0, 0.12, 0.04))).normalized()
    u1 = RIGHT.cross(b1).normalized()
    part(cb, "boom_lower",
         slab(0.5 * (V((0.0, 0.12, 0.04)) + mid),
              (0.15, 0.16, 0.5 * (mid - V((0.0, 0.12, 0.04))).length + 0.07),
              axes=(RIGHT, u1, b1)),
         m["yellow"], levels=0, bevel=0.022)
    b2 = (e - mid).normalized()
    u2 = RIGHT.cross(b2).normalized()
    part(cb, "boom_upper",
         slab(0.5 * (mid + e),
              (0.13, 0.13, 0.5 * (e - mid).length + 0.07),
              axes=(RIGHT, u2, b2)),
         m["yellow"], levels=0, bevel=0.022)

    # Twin parallel hydraulic lift cylinders flanking the main boom!
    for s in (-1, 1):
        c0 = V((0.20 * s, 0.02, 0.22))
        c1 = mid + V((0.18 * s, -0.14, 0.14))
        cm = c0.lerp(c1, 0.56)
        part(cb, f"lift_barrel_{s}", tube([c0, cm], 0.068, sides=10),
             m["charcoal"], levels=0)
        part(cb, f"lift_rod_{s}", tube([cm, c1], 0.042, sides=10),
             m["chrome"], levels=0)
        # Black hydraulic supply hoses clipped cleanly along the boom side!
        part(cb, f"boom_hose_{s}",
             tube([V((0.17 * s, 0.26, 0.06)),
                   mid + V((0.16 * s, 0.14, -0.02)),
                   e + V((0.15 * s, 0.10, -0.04))], 0.022, sides=6),
             m["rubber"], levels=0)

    # Heavy steel pivot pin & linkage ears at elbow.
    part(cb, "elbow_pin",
         loft([(e + V((-0.20, 0.0, 0.0)), 0.072, 0.072),
               (e + V((0.20, 0.0, 0.0)), 0.072, 0.072)],
              UP, sides=12),
         m["steel"], levels=0)


def crane_stick(coll, m):
    """Outer articulated telescoping jib stick in its own frame about ELBOW."""
    cs = assembly("crane_stick", coll, CRANE_ELBOW, mesh="crane_stick")
    tip = CRANE_TIP_REL
    axis = tip.normalized()
    up_s = RIGHT.cross(axis).normalized()
    # Outer yellow boom stick housing (first 65%) + dark steel inner telescope!
    mid_t = tip * 0.66
    part(cs, "stick_outer",
         slab(0.5 * mid_t,
              (0.105, 0.115, 0.5 * mid_t.length + 0.06),
              axes=(RIGHT, up_s, axis)),
         m["yellow_dark"], levels=0, bevel=0.018)
    part(cs, "stick_inner",
         slab(0.5 * (mid_t + tip),
              (0.075, 0.085, 0.5 * (tip - mid_t).length + 0.06),
              axes=(RIGHT, up_s, axis)),
         m["dark_steel"], levels=0, bevel=0.012)

    # Stick cylinder riding along the spine.
    p0 = V((0.0, 0.20, -0.06))
    p1 = tip * 0.52 + V((0.0, 0.18, 0.0))
    pm = p0.lerp(p1, 0.58)
    part(cs, "stick_barrel", tube([p0, pm], 0.058, sides=10),
         m["charcoal"], levels=0)
    part(cs, "stick_rod", tube([pm, p1], 0.036, sides=10),
         m["chrome"], levels=0)
    # Dual black hydraulic hose arch & rotator clevis at stick tip.
    for s in (-1, 1):
        part(cs, f"hose_loop_{s}",
             tube([V((0.12 * s, 0.08, 0.0)),
                   tip * 0.45 + V((0.14 * s, 0.15, 0.0)),
                   tip + V((0.09 * s, 0.06, 0.0))], 0.022, sides=6),
             m["rubber"], levels=0)
    part(cs, "tip_clevis",
         slab(tip + V((0.0, -0.05, 0.0)), (0.11, 0.11, 0.11)),
         m["dark_steel"], levels=0, bevel=0.015)


def harvester_head(coll, m):
    """Detailed Ponsse-H7-class cut-to-length forestry harvester head."""
    hh = assembly("harvester_head", coll, CRANE_TIP, mesh="harvester_head")

    # Heavy hydraulic rotator link & canister.
    part(hh, "rotator",
         loft([(V((0.0, -0.04, 0.0)), 0.115, 0.115),
               (V((0.0, -0.28, 0.0)), 0.125, 0.125)],
              RIGHT, sides=14),
         m["charcoal"], levels=0)
    # Main harvester head chassis body (yellow & safety orange armor!).
    part(hh, "head_body",
         slab(V((0.0, -0.66, -0.10)), (0.30, 0.38, 0.24)),
         m["yellow"], levels=0, bevel=0.032)
    part(hh, "head_armor",
         slab(V((0.0, -0.46, -0.22)), (0.32, 0.18, 0.08)),
         m["orange"], levels=0, bevel=0.02)
    # Measuring wheel tucked into the spine throat.
    part(hh, "measure_wheel",
         torus(V((0.0, -0.62, 0.12)), RIGHT, UP, 0.09, (0.025, 0.03), 12, 6),
         m["steel"], levels=0)

    # 4 curved orange delimbing knives / grapple claws + spiked feed rollers!
    for s in (-1, 1):
        for y_claw in (-0.38, -0.84):
            part(hh, f"claw_{s}_{y_claw:.2f}",
                 tube([V((0.25 * s, y_claw, -0.04)),
                       V((0.44 * s, y_claw, 0.18)),
                       V((0.28 * s, y_claw, 0.42)),
                       V((0.11 * s, y_claw, 0.46))], 0.046, sides=8),
                 m["orange"], levels=0)
        # Spiked steel vertical feed rollers flanking the grapple opening!
        part(hh, f"roller_{s}",
             loft([(V((0.28 * s, -0.82, 0.18)), 0.12, 0.12),
                   (V((0.28 * s, -0.44, 0.18)), 0.12, 0.12)],
                  RIGHT, sides=12),
             m["dark_steel"], levels=0)
        for y_sp in (-0.74, -0.62, -0.50):
            part(hh, f"roller_ring_{s}_{y_sp:.2f}",
                 torus(V((0.28 * s, y_sp, 0.18)), UP, FORWARD, 0.125,
                       (0.016, 0.016), 12, 6),
                 m["steel"], levels=0)

    # Bottom chainsaw box & protruding steel chainsaw bar!
    part(hh, "saw_box",
         slab(V((0.0, -1.06, -0.04)), (0.28, 0.10, 0.22)),
         m["charcoal"], levels=0, bevel=0.02)
    part(hh, "chainsaw_bar",
         slab(V((0.20, -1.08, 0.26)), (0.10, 0.018, 0.42)),
         m["saw_steel"], levels=0, bevel=0.005)


def make_tyre_wheel(w, m, r_out, r_rim, half_w, with_chains=False):
    """Builds a solid watertight chunky forestry tyre with deep lugs,
    reinforced yellow rim, planetary hub, and optional silver traction chains."""
    r_tube = 0.5 * (r_out - r_rim + 0.04)
    r_mid = r_out - r_tube
    part(w, "tyre",
         torus(O, RIGHT, UP, r_mid, (r_tube, half_w), 28, 14),
         m["tire"], levels=0)

    # 18 bold deep-lug forestry mud tread bars!
    lugs = []
    for i in range(18):
        ang = 2.0 * math.pi * i / 18.0
        ca, sa = math.cos(ang), math.sin(ang)
        rad = V((0.0, ca, sa))
        tan = V((0.0, -sa, ca))
        pos = rad * (r_out - 0.014)
        lugs.append(slab(pos, (half_w - 0.04, 0.030, 0.048),
                         axes=(RIGHT, rad, tan)))
    part(w, "tread_lugs", merge(*lugs), m["tire"], levels=0)

    # Optional silver forestry steel traction chains wrapped across the tread!
    if with_chains:
        chains = []
        for i in range(12):
            ang = 2.0 * math.pi * i / 12.0
            ca, sa = math.cos(ang), math.sin(ang)
            rad = V((0.0, ca, sa))
            tan = V((0.0, -sa, ca))
            pos = rad * (r_out + 0.006)
            chains.append(slab(pos, (half_w - 0.03, 0.012, 0.018),
                               axes=(RIGHT, rad, tan)))
        part(w, "traction_chains", merge(*chains), m["steel"], levels=0)
        part(w, "chain_ring",
             torus(V((-half_w + 0.02, 0.0, 0.0)), RIGHT, UP,
                   r_out - 0.10, (0.014, 0.014), 20, 6),
             m["steel"], levels=0)

    # Heavy reinforced yellow forestry steel rim, rim guard & planetary hub.
    part(w, "rim_barrel",
         loft([(V((-half_w + 0.05, 0, 0)), r_rim + 0.02, r_rim + 0.02),
               (V((half_w - 0.05, 0, 0)), r_rim + 0.02, r_rim + 0.02)],
              UP, sides=20),
         m["yellow"], levels=0)
    part(w, "rim_lip",
         torus(V((-half_w + 0.06, 0, 0)), RIGHT, UP, r_rim + 0.01,
               (0.026, 0.026), 20, 8),
         m["yellow_dark"], levels=0)
    part(w, "rim_disc",
         loft([(V((-0.14, 0, 0)), r_rim - 0.01, r_rim - 0.01),
               (V((0.08, 0, 0)), r_rim - 0.01, r_rim - 0.01)],
              UP, sides=18),
         m["yellow_dark"], levels=0)
    part(w, "hub_cap",
         loft([(V((-half_w + 0.03, 0, 0)), r_rim * 0.42, r_rim * 0.42),
               (V((0.10, 0, 0)), r_rim * 0.48, r_rim * 0.48)],
              UP, sides=14),
         m["dark_steel"], levels=0)
    bolts = []
    for i in range(10):
        ang = 2.0 * math.pi * i / 10.0
        bolts.append(slab(V((-half_w + 0.08,
                             r_rim * 0.62 * math.cos(ang),
                             r_rim * 0.62 * math.sin(ang))),
                          (0.028, 0.020, 0.020)))
    part(w, "lug_bolts", merge(*bolts), m["steel"], levels=0)


def wheel(coll, m):
    """Massive 0.62 m front deep-lug forestry tyre with traction chains."""
    w = assembly("wheel", coll, O, mesh="wheel")
    make_tyre_wheel(w, m, WHEEL_RADIUS, 0.34, 0.27, with_chains=True)


def bogie_wheel(coll, m):
    """0.45 m rear tandem bogie tyre (two per side inside the steel tracks)."""
    bw = assembly("bogie_wheel", coll, O, mesh="bogie_wheel")
    make_tyre_wheel(bw, m, BOGIE_RADIUS, 0.25, 0.25, with_chains=False)


def bogie_track(coll, m):
    """Heavy cast-steel tandem bogie balance beam + forged steel forestry
    bogie tracks wrapping around BOTH rear tandem tyres (right-side frame
    at the rear axle pivot; mirrored on left side!)."""
    bt = assembly("bogie_track", coll, O, mesh="bogie_track")
    y_c = BOGIE_DROP
    r_tr = BOGIE_RADIUS + 0.022
    half_w = 0.275
    span = BOGIE_HALF_SPAN

    # Heavy cast-steel tandem bogie balance housing on the inboard side.
    part(bt, "bogie_beam",
         slab(V((0.26, y_c, 0.0)), (0.12, 0.16, span + 0.14)),
         m["chassis"], levels=0, bevel=0.03)
    part(bt, "bogie_pivot",
         loft([(V((0.18, y_c, 0.0)), 0.16, 0.16),
               (V((0.40, y_c, 0.0)), 0.16, 0.16)], UP, sides=12),
         m["dark_steel"], levels=0)

    # Forged ribbed steel forestry bogie track grouser plates wrapping all the
    # way around the tandem wheel pair (top run, bottom ground run, front &
    # rear rounded ends)!
    plates = []
    # Top & bottom flat track runs.
    for z_p in (-0.42, -0.21, 0.0, 0.21, 0.42):
        plates.append(slab(V((0.0, y_c + r_tr, z_p)),
                           (half_w, 0.016, 0.068)))
        plates.append(slab(V((0.0, y_c - r_tr, z_p)),
                           (half_w, 0.016, 0.068)))
    # Curved end plates around front (+span) and rear (-span) bogie tyres.
    for end_s in (-1, 1):
        for k in range(7):
            ang = (-0.5 + k / 6.0) * math.pi  # -pi/2 (bottom) to +pi/2 (top)
            z_off = end_s * (span + r_tr * math.cos(ang))
            y_off = y_c + r_tr * math.sin(ang)
            rad = V((0.0, math.sin(ang), end_s * math.cos(ang)))
            tan = V((0.0, end_s * math.cos(ang), -math.sin(ang)))
            plates.append(slab(V((0.0, y_off, z_off)),
                               (half_w, 0.016, 0.068),
                               axes=(RIGHT, rad, tan)))
    part(bt, "track_plates", merge(*plates), m["dark_steel"], levels=0)

    # Steel side link chains joining the grouser plates on both edges!
    for sx in (-half_w + 0.02, half_w - 0.02):
        pts = []
        # Bottom run -> front arc -> top run -> rear arc -> close
        for k in range(8):
            a = -0.5 * math.pi + (k / 7.0) * math.pi
            pts.append(V((sx, y_c + (r_tr - 0.01) * math.sin(a),
                          span + (r_tr - 0.01) * math.cos(a))))
        for k in range(8):
            a = 0.5 * math.pi + (k / 7.0) * math.pi
            pts.append(V((sx, y_c + (r_tr - 0.01) * math.sin(a),
                          -span + (r_tr - 0.01) * math.cos(a))))
        pts.append(pts[0])
        part(bt, f"track_link_{sx:.2f}", tube(pts, 0.018, sides=6),
             m["steel"], levels=0)


def seats(coll, m):
    """High-back forestry operator suspension seat + twin joystick armrests."""
    s_asm = assembly("seats", coll, O, mesh="seats")
    part(s_asm, "seat_base",
         slab(V((SEAT_X, 0.5 * (Y_DECK + SEAT_Y), SEAT_Z)), (0.20, 0.22, 0.20)),
         m["charcoal"], levels=0)
    part(s_asm, "seat_cushion",
         slab(V((SEAT_X, SEAT_Y - 0.04, SEAT_Z + 0.04)), (0.26, 0.07, 0.24)),
         m["seat"], levels=0, bevel=0.025)
    part(s_asm, "seat_back",
         slab(V((SEAT_X, SEAT_Y + 0.32, SEAT_Z - 0.18)), (0.25, 0.34, 0.07)),
         m["seat"], levels=0, bevel=0.025)
    for s in (-1, 1):
        part(s_asm, f"armrest_{s}",
             slab(V((SEAT_X + 0.30 * s, SEAT_Y + 0.22, SEAT_Z + 0.08)),
                  (0.06, 0.045, 0.22)),
             m["charcoal"], levels=0, bevel=0.01)
        part(s_asm, f"joystick_{s}",
             tube([V((SEAT_X + 0.30 * s, SEAT_Y + 0.25, SEAT_Z + 0.24)),
                   V((SEAT_X + 0.30 * s, SEAT_Y + 0.39, SEAT_Z + 0.28))],
                  0.018, sides=8),
             m["dark_steel"], levels=0)


def steering(coll, m):
    """Compact steering column and wheel inside the forestry cockpit."""
    col = assembly("column", coll, O, mesh="column")
    part(col, "shaft",
         tube([STEERING_HUB + COLUMN * 0.06, STEERING_HUB + COLUMN * 0.42],
              0.036, sides=10),
         m["charcoal"], levels=0)

    w = assembly("steering_wheel", coll, STEERING_HUB,
                 mesh="steering_wheel", point="steering_hub")
    up_w = COLUMN.cross(RIGHT).normalized()
    ring_pts = []
    for i in range(20):
        a = 2.0 * math.pi * i / 20.0
        ring_pts.append(RIGHT * (STEERING_RADIUS * math.cos(a)) +
                        up_w * (STEERING_RADIUS * math.sin(a)))
    ring_pts.append(ring_pts[0])
    part(w, "rim", tube(ring_pts, 0.018, sides=8), m["rubber"], levels=0)
    spokes = [
        tube([O, RIGHT * (STEERING_RADIUS - 0.01)], 0.014, sides=6),
        tube([O, -RIGHT * (STEERING_RADIUS - 0.01)], 0.014, sides=6),
        tube([O, -up_w * (STEERING_RADIUS - 0.01)], 0.016, sides=6),
    ]
    part(w, "spokes", merge(*spokes), m["steel"], levels=0)
    part(w, "boss",
         loft([(COLUMN * 0.04, 0.052, 0.052),
               (COLUMN * -0.02, 0.058, 0.058)], RIGHT, sides=12),
         m["dash"], levels=0)

    assembly("steering_column", coll, STEERING_HUB + COLUMN,
             point="steering_column")
    assembly("grip_left", coll, STEERING_HUB + RIGHT * STEERING_RADIUS,
             point="grip_left")
    assembly("grip_right", coll, STEERING_HUB - RIGHT * STEERING_RADIUS,
             point="grip_right")


def glass(coll, m):
    """Panoramic 360-degree forward-sloped forestry cab safety glass."""
    g = assembly("glass", coll, O, mesh="glass")
    w_g = W_CAB - 0.045
    # Forward-sloped front windshield (tilted outward at top!).
    part(g, "front_glass",
         quad_pane([
             (w_g, Y_BELT + 0.01, Z_CAB_FRONT - 0.02),
             (-w_g, Y_BELT + 0.01, Z_CAB_FRONT - 0.02),
             (-w_g, Y_EAVE + 0.01, Z_CAB_HEADER - 0.02),
             (w_g, Y_EAVE + 0.01, Z_CAB_HEADER - 0.02),
         ]),
         m["glass"], levels=0, smooth=False)
    # Rear cab window.
    part(g, "rear_glass",
         quad_pane([
             (-w_g, Y_BELT + 0.01, Z_CAB_BACK + 0.04),
             (w_g, Y_BELT + 0.01, Z_CAB_BACK + 0.04),
             (w_g, Y_EAVE + 0.01, Z_CAB_BACK + 0.04),
             (-w_g, Y_EAVE + 0.01, Z_CAB_BACK + 0.04),
         ]),
         m["glass"], levels=0, smooth=False)
    # Left & right wide panoramic side windows.
    for s in (-1, 1):
        part(g, f"side_glass_{s}",
             quad_pane([
                 (w_g * s, Y_BELT + 0.01, Z_CAB_FRONT - 0.02),
                 (w_g * s, Y_BELT + 0.01, Z_CAB_BACK + 0.04),
                 (w_g * s, Y_EAVE + 0.01, Z_CAB_BACK + 0.04),
                 (w_g * s, Y_EAVE + 0.01, Z_CAB_HEADER - 0.02),
             ]),
             m["glass"], levels=0, smooth=False)


if __name__ == "__main__":
    build()
