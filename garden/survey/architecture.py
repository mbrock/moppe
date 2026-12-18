"""Dress surveyed wall and roof triangles using annotated street elevations.

Windows and plaster details are a visual reconstruction only. The solar
and navigation meshes are written from unmodified geometry in structures.
"""
import math
import sys

import numpy as np
from PIL import Image

import pack
from source import Site
from structures import groups


def textures(site):
    n = 1024
    rng = np.random.default_rng(535)

    def noise(w, h):
        tile = Image.fromarray(rng.normal(size=(h, w)).astype('f4'))
        return np.asarray(tile.resize((n, n), Image.Resampling.BICUBIC))

    # Three scales of staining, fine aggregate and vertical rain trails.
    small = noise(n, n)
    weather = noise(10, 7)*6 + noise(44, 38)*5 + noise(270, 11)*3
    plaster = weather + small*9 + noise(384, 348)*8
    concrete = plaster + 13*noise(24, 21)
    chips = noise(120, 97)*.48 + noise(44, 37)*.56 + .4*small
    concrete -= np.clip((-chips-.51)*2, 0, 1)*39
    y, x = np.indices((n, n))
    seam = (x % 18)
    roof = weather + 8*small + 7*noise(8, 41)
    roof += np.where(seam == 0, -49, np.where(seam == 1, 25, 0))
    roof -= np.where(((y+6*(x//18)) % 58) < 1, 17, 0)
    course = y//4
    unit = (x+(course % 2)*5)
    brick = rng.normal(size=(n//4, n//10+2))[course, unit//10]*10
    brick = brick + weather*.85 + 6*small
    brick += np.where(((y % 4) == 0) | (unit % 10 == 0), 22, 0)
    # Atlas 0 plaster, 1 brick, 2 sheet metal, 3 aged render. A clear
    # patch outside the projection provides neutral texels for the trim.
    pixels = np.block([[plaster, brick], [roof, concrete]]) + 209
    pixels[:32, :32] = 255
    data = np.repeat(pixels[:, :, None], 3, axis=2)
    pack.texture(site.out / 'facade.rgb', np.clip(data, 0, 255).astype('u1'))


class Facade:
    def __init__(self):
        self.tri, self.rgb, self.uv = [], [], []

    def dress(self, number, t, cfg):
        first, last = np.reshape(cfg['face'], (2, 2))
        width = np.linalg.norm(last-first)
        side = (last-first)/width
        # The signed direction keeps all ornaments on the outside, even
        # on streets whose two sides have opposite orientations.
        outward = np.array([side[1], -side[0]])
        if cfg['type'] in ('workshop', 'brick'):
            outward = -outward
        self.origin = np.array([first[0], 0., first[1]])
        self.right = np.array([side[0], 0., side[1]])
        self.front = np.array([outward[0], 0., outward[1]])
        self.up = np.array([0., 1., 0.])
        self.rng = np.random.default_rng(number)
        self.width = width
        self.top = cfg['top']
        self.base = cfg['sill']
        workshop = cfg['type'] == 'workshop'
        brick = cfg['type'] == 'brick'

        # Continuous planar projection along the nearest ridge. V is
        # measured along the fall of the roof or down the wall.
        n = np.cross(t[:, 1]-t[:, 0], t[:, 2]-t[:, 0])
        n /= np.maximum(1e-10, np.linalg.norm(n, axis=1)[:, None])
        roof = n[:, 1] > .2
        coords = t-self.origin
        s, u, v = coords@self.right, coords@self.front, coords@self.up
        end = abs(n@self.right) > abs(n@self.front)
        x = np.where(end[:, None], u, s)
        y = np.where(roof[:, None], u, v)
        # Work in tile space with a gutter to keep mips from bleeding.
        scale = np.array([18., 18.]) if workshop else np.array([36., 27.])
        uv = np.stack((x, -y), -1)/scale + (.12, .88)
        uv -= (uv.min((0, 1)) + uv.max((0, 1)) - 1)*.5
        uv /= np.maximum(1., np.ptp(uv, (0, 1))/.88)
        uv += .5 - .5*(uv.min((0, 1)) + uv.max((0, 1)))
        tile = np.where(roof, 2, 3 if workshop else 1 if brick else 0)
        uv = .5*(uv+np.stack((tile % 2, tile//2), -1)[:, None])
        wall = {'brick': (225, 148, 103), 'workshop': (216, 203, 178),
                'flats': (224, 218, 198), 'medallion': (223, 201, 168)}
        roof_rgb = (166, 101, 82) if workshop else (157, 167, 174)
        colours = np.where(roof[:, None], roof_rgb, wall[cfg['type']])
        self.tri.extend(t)
        self.rgb.extend(colours)
        self.uv.extend(uv)
        if workshop:
            self.workshop(cfg)
        else:
            self.tenement(cfg)

    def slab(self, x, y, depth, width, height, thickness, color, angle=0):
        """Trim box anchored at the centre, sizes in metres."""
        p = self.origin + x*self.right + y*self.up + depth*self.front
        a = (math.cos(angle)*self.right + math.sin(angle)*self.up)*width*.5
        b = (math.cos(angle)*self.up - math.sin(angle)*self.right)*height*.5
        c = self.front*thickness*.5
        for sign in (-1, 1):
            for d, e, f in ((a, b, c), (b, c, a), (c, a, b)):
                o = p+sign*f
                if np.dot(np.cross(d, e), f)*sign < 0:
                    d, e = e, d
                self.tri.extend([[o-d-e, o+d-e, o+d+e],
                                 [o+d+e, o-d+e, o-d-e]])
                self.rgb.extend((color, color))
                self.uv.extend([[[.0078, .0078]]*3]*2)

    def workshop(self, cfg):
        # A rough repair in the old plaster. The worktop model already
        # includes the chalk sun and circles. Keep the patch behind them.
        x, y = cfg['sun']
        def patch(left, right, bottom, top, tint, shake):
            xs = np.linspace(left, right, int((right-left)*16)+2)
            high = top+self.rng.normal(scale=shake, size=len(xs))
            low = bottom+self.rng.normal(scale=shake, size=len(xs))
            def put(points):
                p = np.array(points)
                self.tri.append(self.origin + p[:, :1]*self.right +
                                p[:, 1:]*self.up + .012*self.front)
                self.rgb.append(tint)
                self.uv.append(p*(.044, -.044)+(.51, .971))
            for i, (a, b) in enumerate(zip(xs, xs[1:])):
                bl, tl = (a, low[i]), (a, high[i])
                br, tr = (b, low[i+1]), (b, high[i+1])
                put((bl, br, tr))
                put((bl, tr, tl))
        patch(x-1.21, x+3.99, y-1.48, y+.32, (166, 164, 157), .029)
        patch(x-2., x-1.38, y+.01, y+.35, (186, 178, 169), .016)
        self.slab(self.width*.5, self.top-.035, .064, self.width+.25,
                  .19, .16, (64, 59, 53))
        self.slab(self.width*.5, self.top+.074, .089, self.width+.38,
                  .059, .19, (142, 137, 132))
        self.slab(.45, 1.4, .115, .092, 3.04, .095, (72, 72, 65))

        # The little pink ladder and faint, uneven lines behind the pots.
        pink = (196, 133, 142)
        for side in (-1, 1):
            self.slab(x+.05+side*.063, y-.09, .018,
                      .012, .68, .005, pink, .079)
        for i in range(-2, 4):
            self.slab(x+.048-i*.007, y-.13+i*.091, .019,
                      .125, .011, .005, pink, self.rng.uniform(-.13, .13))
        for i in range(87):
            a = self.rng.uniform(-.47, 1.36)
            colour = self.rng.choice(((145, 159, 173), (126, 158, 162),
                                      (164, 150, 156), (154, 153, 170)))
            self.slab(x+a, y+self.rng.uniform(-.68, -.29), .018+i*.00001,
                      .008, self.rng.uniform(.09, .56), .004, colour,
                      self.rng.uniform(-.29, .29))

    def tenement(self, cfg):
        floors = cfg['floors']
        pitch = (self.top-self.base-.34)/floors
        pale = (222, 216, 199)
        cornice = (174, 166, 151)
        grey = (109, 110, 108)
        self.slab(self.width*.5, self.base+.32, .03, self.width, .69,
                  .1, grey)
        self.slab(self.width*.5, self.top-.05, .09, self.width+.24,
                  .25, .31, cornice)
        self.slab(self.width*.5, self.top-.03, .25, self.width+.24,
                  .095, .08, grey)
        for x in cfg.get('pipes', [.39, self.width-.39]):
            self.slab(x, (self.base+self.top)*.5, .15, .12,
                      self.top-self.base+.09, .12, (127, 125, 120))
        for i, x in enumerate(cfg['bays']):
            wid = (1.72 if cfg['type'] == 'flats' else
                   1.34 if i != len(cfg['bays'])-1 else 1.18)
            for floor in range(floors):
                y = self.base + (floor+.61)*pitch
                hi = min(1.87, pitch*.54)
                # Recessed windows, slightly varied curtains and glazing.
                frame = pale if self.rng.random() > .36 else (113, 95, 78)
                tint = self.rng.uniform(.66, 1.37)
                glass = np.array([76, 91, 102]) * tint
                self.slab(x, y, .031, wid+.23, hi+.25, .061, (139, 131, 117))
                self.slab(x, y, .073, wid+.1, hi+.1, .051, frame)
                self.slab(x, y, .103, wid-.075, hi-.075, .017, glass)
                self.slab(x-.13, y, .126, .058, hi-.05, .052, frame)
                self.slab(x, y+.41, .128, wid, .049, .045, frame)
                self.slab(x, y-hi*.5-.07, .14, wid+.32, .095, .29, pale)
                if self.rng.random() < .43:
                    self.slab(x+.25*wid, y-.16, .117, .4*wid,
                              hi*.57, .009, glass*1.65)
                if floor and i in cfg.get('ornament', []):
                    z = y-pitch*.5
                    self.slab(x, z, .043, wid+.1, 1.19, .08, (160, 91, 76))
                    self.slab(x, z, .103, .60, .60, .06, (197, 138, 109), .78)
                    self.slab(x, z, .147, .36, .36, .04, pale, .78)


def architecture(site):
    custom = site.config.get('facades', {})
    if not custom:
        for ext in ('mesh', 'rgb'):
            (site.out / ('facade.'+ext)).unlink(missing_ok=True)
        return
    mesh = Facade()
    seen = set()
    for i, t in groups(site.city_roofs()):
        if str(i) in custom:
            mesh.dress(i, t, custom[str(i)])
            seen.add(str(i))
    if seen != set(custom):
        raise ValueError(f'No city surface for {set(custom)-seen}')
    textures(site)
    pack.triangle_soup(site.out / 'facade.mesh', mesh.tri,
                       np.asarray(mesh.rgb), np.asarray(mesh.uv))


if __name__ == '__main__':
    architecture(Site(sys.argv[1]))
