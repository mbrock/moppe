"""Original paint for the riverbank kit.

Cut stencils into the faces themselves. This lets the material underneath
show through the chips, even in a renderer without a decal pass. The three
resolutions come from the same shapes. No image data is required.
"""

from math import cos, pi, sin
from random import Random

import numpy as np


INKS = {
    "ink": "242031", "night": "363049", "umber": "502f3f",
    "chalk": "f4e3bf", "salt": "efebd8", "ash": "917e7d",
    "peach": "f9af7a", "mango": "ffbc36", "tomato": "e5503f",
    "hot": "ee5686", "rose": "963562", "mint": "86d7b1",
    "sea": "248d89", "lagoon": "27485f", "sky": "55c2db",
    "royal": "41599e", "violet": "8053ac", "mauve": "be93cd",
    "sun": "f8db58", "leaf": "a8c94d", "moss": "607c4a",
    "iron": "45444c", "cone": "60565b", "dust": "8b746e",
    "chrome": "acaba6", "indigo": "373956",
}


class Stencil:
    """0..100 from lower left. One colour per cell, zero for bare wall."""

    def __init__(self, width, height):
        self.pixels = np.zeros((height, width), dtype=np.uint8)
        self.x, self.y = np.meshgrid(
            (np.arange(width) + .5) * 100 / width,
            (np.arange(height) + .5) * 100 / height)
        self.paints = [None, *INKS]

    def put(self, colour, mask):
        self.pixels[mask] = self.paints.index(colour)

    def disc(self, colour, x, y, rx, ry=None):
        self.put(colour, ((self.x - x) / rx)**2
                 + ((self.y - y) / (ry or rx))**2 <= 1)

    def polygon(self, colour, *points):
        inside = np.zeros_like(self.pixels, dtype=bool)
        x0, y0 = points[-1]
        for x1, y1 in points:
            if y1 != y0:
                cut = x0 + (x1 - x0) * (self.y - y0) / (y1 - y0)
                inside ^= ((y1 > self.y) != (y0 > self.y)) & (self.x < cut)
            x0, y0 = x1, y1
        self.put(colour, inside)

    def line(self, colour, r, *points):
        for (x, y), (a, b) in zip(points, points[1:]):
            dx, dy = a - x, b - y
            dot = (self.x - x) * dx + (self.y - y) * dy
            t = np.clip(dot / max(.001, dx * dx + dy * dy), 0, 1)
            self.put(colour, (self.x - x - t * dx)**2
                     + (self.y - y - t * dy)**2 <= r * r)

    def rectangles(self, limit):
        """Merge identical neighbours, bounding the span on bowed panels."""
        h, w = self.pixels.shape
        active = {}
        for j in range(h + 1):
            spans = {}
            i = 0
            while j < h and i < w:
                c = self.pixels[j, i]
                x = i + 1
                while x < min(w, i + limit) and self.pixels[j, x] == c:
                    x += 1
                if c:
                    tag = (i, x, c)
                    spans[tag] = active.pop(tag, j)
                i = x
            for (i, x, c), y in active.items():
                yield i/w, x/w, y/h, j/h, self.paints[c]
            active = spans

    def apply(self, target, point, limit=999):
        verts, faces, colours = [], [], []
        ids = {}

        def corner(u, v):
            if (u, v) not in ids:
                ids[u, v] = len(verts)
                verts.append(point(u, v))
            return ids[u, v]

        for l, r, b, t, ink in self.rectangles(limit):
            faces.append((corner(l, b), corner(r, b),
                          corner(r, t), corner(l, t)))
            colours.append("paint_" + ink)
        target.append(verts, faces, colours)


def flash(p, x, y, radius, colour):
    points = []
    for i in range(8):
        a = i * pi/4
        r = radius * (.26 if i % 2 else 1)
        points.append((x + cos(a)*r, y + sin(a)*r))
    p.polygon(colour, *points)


def eye(p, x, y, r, iris):
    for radius, colour in [(1.15, "ink"), (1, "salt"),
                           (.66, iris), (.39, "ink")]:
        p.disc(colour, x, y, r * radius)
    p.disc("salt", x + .24*r, y + .32*r, .135*r)


def river_wall(n, index):
    # A rotating set of crews, so two adjacent bays rarely share paint.
    p = Stencil(n, n)
    rnd = Random(260 + index)
    bg, trim, fill, accent = (
        ("violet", "mauve", "mint", "hot"),
        ("lagoon", "sky", "mango", "tomato"),
        ("rose", "hot", "sky", "sun"),
        ("royal", "sky", "chalk", "hot"),
        ("sea", "mint", "hot", "mango"),
        ("indigo", "violet", "leaf", "peach"),
        ("umber", "tomato", "mango", "mint"),
    )[index % 7]

    # Rolling paint, masonry showing between strokes and below the drips.
    for i in range(8):
        p.line(bg, 10, (5, 15 + i*11), (95, 8 + i*11))
    for _ in range(12):
        x = rnd.uniform(-4, 104)
        p.line(trim, rnd.uniform(.8, 2.5), (x, rnd.uniform(4, 47)),
               (x, rnd.uniform(45, 98)))
    for i in range(13):
        x, y = rnd.uniform(0, 100), rnd.uniform(4, 95)
        p.disc(trim, x, y, rnd.uniform(3, 10))
    if n > 20:
        for i in range(18):
            x = rnd.uniform(5, 95)
            p.line(None, rnd.uniform(.65, 1.7), (x, 0),
                   (x, rnd.uniform(2, 18)))

    motif = index % 6
    if motif == 0:
        # A tin fish with a punk comb and split tail.
        p.polygon("ink", (10, 52), (24, 77), (34, 68), (33, 89), (44, 75),
                  (55, 96), (61, 71), (80, 52), (95, 76), (90, 43),
                  (98, 21), (75, 35), (62, 22), (25, 22))
        p.polygon(accent, (24, 55), (27, 71), (38, 63), (37, 79), (45, 68),
                  (54, 87), (57, 67), (73, 52))
        p.disc("ink", 44, 46, 37, 27)
        p.disc(fill, 44, 46, 33, 23)
        p.polygon(trim, (77, 45), (91, 64), (86, 43), (92, 29))
        eye(p, 32, 52, 13, accent)
        p.line("ink", 2, (11, 42), (22, 38), (31, 39))
        for x in [50, 59, 68]:
            p.line("ink", 1.5, (x, 55), (x+4, 44), (x-1, 36))
    elif motif == 1:
        # Three loose intersecting strokes, offset shadow and highlight.
        strokes = [
            [(14, 26), (25, 75), (43, 82), (38, 61), (20, 52)],
            [(37, 22), (53, 65), (65, 76), (49, 37), (61, 46)],
            [(67, 24), (79, 74), (89, 58), (61, 59)],
        ]
        for r, c, offset in [(10, "ink", -5), (10, "chalk", 0),
                             (8.5, "ink", 0), (5.5, fill, 0),
                             (1.3, "salt", 3)]:
            for stroke in strokes:
                p.line(c, r, *((x, y + offset) for x, y in stroke))
        p.line("ink", 4, (17, 13), (73, 19), (88, 31))
        p.line(accent, 2, (17, 14), (73, 20), (88, 32))
    elif motif == 2:
        # Machine face with headphones and a crooked crown.
        p.line("ink", 8, (11, 42), (20, 72), (46, 84), (77, 79), (89, 42))
        p.line(accent, 3, (11, 42), (20, 72), (46, 84), (77, 79), (89, 42))
        for x in [15, 85]:
            p.disc("ink", x, 45, 11, 19)
            p.disc(accent, x, 45, 7, 14)
        p.disc("ink", 50, 49, 35, 38)
        p.disc(fill, 50, 49, 31, 33)
        eye(p, 35, 54, 12, trim)
        eye(p, 62, 55, 10, accent)
        p.line("ink", 6, (36, 34), (48, 29), (65, 34))
        for x in [37, 45, 53, 61]:
            p.line("chalk", 1.8, (x, 29), (x, 34))
        p.polygon("ink", (36, 77), (32, 97), (48, 87), (55, 99),
                  (63, 84), (77, 90), (68, 71))
        p.polygon("sun", (40, 79), (38, 91), (49, 82), (55, 93),
                  (62, 79), (71, 85), (66, 75))
    elif motif == 3:
        # Sun, swell and a lightning bolt.
        p.disc("ink", 60, 63, 31)
        p.disc(accent, 60, 63, 28)
        for i in range(3):
            y = 11 + i * 11
            wave = [(0, y), (19, y+9), (34, y-1), (58, y+12),
                    (78, y), (101, y+13)]
            p.line("ink", 6, *wave)
            p.line(fill, 3, *wave)
        p.polygon("ink", (16, 95), (69, 92), (51, 65), (72, 67),
                  (25, 12), (35, 53), (15, 51))
        p.polygon("sun", (20, 91), (62, 89), (45, 61), (65, 63),
                  (32, 26), (40, 57), (19, 55))
    elif motif == 4:
        # Smoky hand holding a long match.
        p.line("ink", 6, (61, 28), (78, 77))
        p.line("chalk", 3, (61, 28), (78, 77))
        p.disc("ink", 77, 78, 13, 16)
        p.disc(accent, 77, 78, 10, 13)
        p.polygon("sun", (71, 76), (77, 92), (82, 74))
        p.disc("ink", 43, 40, 29, 26)
        p.disc(fill, 43, 40, 25, 22)
        for i in range(4):
            x = 20 + i*12
            y = [55, 69, 64, 59][i]
            p.line("ink", 8, (x+7, 43), (x, y))
            p.line(fill, 4.5, (x+7, 43), (x, y))
        p.line("ink", 8, (54, 26), (72, 43), (38, 43))
        p.line(fill, 5, (54, 26), (72, 43), (38, 43))
    else:
        # Hooked waves and a 45 rpm record.
        p.disc("ink", 48, 54, 37)
        for r in [31, 26, 21]:
            p.disc("night", 48, 54, r)
            p.disc("ink", 48, 54, r-2)
        p.disc(fill, 48, 54, 14)
        p.disc("salt", 48, 54, 4)
        p.line("chalk", 2, (25, 59), (31, 70), (40, 76))
        for r, c in [(6, "ink"), (3, accent)]:
            p.line(c, r, (14, 24), (30, 14), (67, 23), (89, 48), (86, 77))
        p.polygon("salt", (65, 14), (74, 26), (88, 26), (74, 14))
    for i in range(3):
        flash(p, rnd.choice([12, 87]), rnd.uniform(21, 92),
              rnd.uniform(5, 13), "salt")
    if n > 30:
        for i in range(40):
            x, y = rnd.uniform(1, 99), rnd.uniform(0, 100)
            p.disc(None if i % 2 else trim, x, y, rnd.uniform(.55, 1.48))
    return p


def eye_panel(n, side):
    p = Stencil(n, n)
    for i in range(8):
        p.line("night", 8, (4, 16+i*10), (99, 5+i*10))
    for i in range(12):
        x = i*9
        p.line("violet" if i % 2 else "rose", 3, (x, 82), (x-17, 5))
    p.polygon("ink", (0, 44), (21, 69), (47, 74), (78, 65), (99, 42),
              (57, 26), (23, 31))
    p.polygon("chalk", (5, 44), (27, 66), (49, 70), (74, 63), (91, 44),
              (57, 29), (24, 34))
    eye(p, 50 - 8*side, 50, 18, "mint")
    p.line("ink", 5, (17, 84+7*side), (51, 84), (83, 84-7*side))
    p.line("hot", 2.5, (18, 85+7*side), (52, 85), (84, 85-7*side))
    for i in range(5):
        x = 25+i*12
        p.line("sky", 1.7, (x, 29), (x-i, 23-3*(i % 3)))
    return p


def fascia(n):
    p = Stencil(2*n, n)
    p.put("sea", p.x > 0)
    p.put("lagoon", p.y < 17)
    p.put("mint", p.y > 82)
    # Pinstripes and swept enamel wings.
    for offset, colour in [(2, "ink"), (0, "chalk")]:
        p.polygon(colour, (0, 74-offset), (50, 32-offset),
                  (100, 74-offset), (100, 84-offset),
                  (50, 43-offset), (0, 84-offset))
    p.put("iron", (abs(p.x-50) < 21) & (p.y > 8) & (p.y < 85))
    for y in range(14, 80, 9):
        p.line("chrome", 1.6, (32, y), (68, y))
    for x in [33, 50, 67]:
        p.line("ink", 1, (x, 10), (x, 84))
    for c, r in [("ink", 12), ("chalk", 10), ("tomato", 8)]:
        p.disc(c, 50, 65, r/2, r)
    flash(p, 50, 65, 6, "salt")
    return p


def marquee(n):
    glyphs = {
        "P": [30, 17, 17, 30, 16, 16, 16],
        "I": [31, 4, 4, 4, 4, 4, 31],
        "R": [30, 17, 17, 30, 20, 18, 17],
        "T": [31, 4, 4, 4, 4, 4, 4],
        "S": [15, 16, 16, 14, 1, 1, 30],
    }
    p = Stencil(35, 11)
    p.put("ink", p.x >= 0)
    p.pixels[0, :] = p.pixels[-1, :] = p.paints.index("chrome")
    for j, letter in enumerate("PIRTS"):
        for i, row in enumerate(glyphs[letter]):
            for k in range(5):
                if row & (16 >> k):
                    p.pixels[8-i, 3+j*6+k] = p.paints.index("mango")
    return p


def speaker(target, point, n, tweeter):
    """Use shallow cones with a raised rubber surround, facing the mixer."""
    a, b, d = (point(u, v) for u, v in [(0, 0), (1, 0), (0, 1)])
    normal = np.cross(np.subtract(b, a), np.subtract(d, a))
    normal /= np.linalg.norm(normal)

    def at(u, v, h):
        return tuple(np.asarray(point(u, v)) + h*normal)

    target.solid([a, b, point(1, 1), d], [(0, 1, 2, 3)], "paint_ink")
    profile = [(.45, .001, "iron"), (.42, .004, "dust"),
               (.39, .009, "ink"), (.33, .009, "cone"),
               (.18, .002, "iron"), (.14, .006, "ink"),
               (.11, .008, "dust")]
    for centre in ([.29, .74] if tweeter else [.5]):
        vertices, faces, paints = [], [], []
        for j, (r, h, key) in enumerate(profile):
            for i in range(n):
                theta = 2*pi*i/n
                u = .5 + r*cos(theta)
                v = centre + r*sin(theta)*(.48 if tweeter else 1)
                vertices.append(at(u, v, h))
                if j:
                    q = (j-1)*n
                    x, y = q+i, q+(i+1) % n
                    faces.append((x, y, y+n, x+n))
                    paints.append("paint_" + key)
        faces.append(tuple(range(len(vertices)-n, len(vertices))))
        paints.append("paint_cone")
        target.append(vertices, faces, paints)
    if n > 16:
        for x in (.08, .92):
            for y in (.08, .92):
                target.solid([at(x+.018*cos(i*pi/3), y+.018*sin(i*pi/3), .002)
                              for i in range(6)],
                             [tuple(range(6))], "paint_chrome")
