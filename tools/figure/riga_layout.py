"""Asset pivots in game metres. The heading is already in the mesh.

These are artist-space coordinates, +Z to the river or to the garden gate.
Previews may move whole collections, so origins are separate named points.
"""

from math import cos, sin

ORIGINS = {
    "f_sauna": (-1.49, 0, -2.03),
    "f_roof": (-1.49, 0, -2.03),
    "f_hot_room": (-1.49, 0, -2.03),
    "f_lounge": (-1.49, 0, -2.03),
    "f_brickwork": (-1.49, 0, -2.03),
    "f_yard": (-1.49, 0, -2.03),
    "f_pier": (6.139, -.50, 18.029),
    "f_canopy": (6.139, -.50, 18.029),
    "f_bus": (13.99, -.03, 1.34),
    "f_bus_art": (13.99, -.03, 1.34),
    "f_furnace": (7.558, 0, -10.686),
    "f_wall": (-1.5, 0, -2.1),
    "f_murals": (-1.5, 0, -2.1),
    "f_return": (23.5, 0, -2.1),
    "f_return_art": (23.5, 0, -2.1),
    "f_tail": (28.491, -.43, 6.14),
    "f_tail_art": (28.491, -.43, 6.14),
    "f_container": (-15.15, -.125, -5.12),
    "f_awning": (-15.15, -.125, -5.12),
    "f_garden": (-6.319, -.103, -5.096),
    "f_bar": (30.35, -.346, 5.71),
    "f_fire": (25.52, -.567, 8.2),
    "f_treehouse": (46.79, -.492, 9.54),
    "f_treehouse_roof": (46.79, -.492, 9.54),
    "f_pallets": (44, -.49, 10),
    "f_camp": (-24, -.039, -15),
    "f_hammock": (-3, -.23, 6.57),
    "f_swing": (9.72, -.27, 6.26),
    "f_picnic": (-3, .013, -12),
    "k_container": (-6.06, .176, -5.21),
    "k_toilet": (-6.94, .09, -2.91),
    "k_workbench": (-8.20, .429, -10.33),
    "k_playhouse": (-3.246, .633, -18.022),
    "k_platforms": (-3.246, .631, -18.022),
    "k_picnic": (-1.123, .172, -9.655),
    "k_tunnel": (7.094, 1.089, -29.046),
    "k_beds": (-2.067, -.231, 9.227),
    "k_second_bed": (-3.677, -.160, 11.708),
    "k_gate": (.184, -.66, 32.881),
    "k_fences": (0, 0, 0),
    "k_house": (-12.72, 0, -9.49),
    "k_hammock": (4.04, -.2, 4.65),
    "k_streetfront": (0, -.7, 51.61),
    "k_rear_beds": (6.925, .921, -27.434),
    "k_sand": (-2.13, .501, -15.16),
    "k_branches": (3.75, .3, -6.68),
    "k_bench": (-7.87, .547, -13.43),
    "k_sheds": (0, 0, 0),
}


STORE = -.066
TUNNEL = .049
PLAY = -.067


def offset(name, angle, dx, dy, dz):
    x, y, z = ORIGINS[name]
    return (x + dx*cos(angle) + dz*sin(angle), y + dy,
            z + dz*cos(angle) - dx*sin(angle))


# Hinges stay on the frames. The barrow parks wheel first in the shed.
ORIGINS.update({
    "k_left_door": offset("k_container", STORE, 2.999, 0, 1.135),
    "k_right_door": offset("k_container", STORE, 2.999, 0, -1.135),
    "k_barrow": offset("k_container", STORE, 1.27, .162, 0),
    "k_wheel": offset("k_container", STORE, .755, .357, 0),
    "k_tunnel_door": offset("k_tunnel", TUNNEL, -1.54, 0, -.50),
    "k_toilet_door": offset("k_toilet", STORE, .636, 0, .458),
    "k_slide": ORIGINS["k_platforms"],
    "k_container_roof": ORIGINS["k_container"],
    "k_tunnel_roof": ORIGINS["k_tunnel"],
    "k_toilet_roof": ORIGINS["k_toilet"],
})
