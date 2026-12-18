"""Brushed-back hair, low side ponytail and hand-blocked felt hat."""

from math import cos, pi, sin, tau
from random import Random

from gardener_form import (V, Y, Z, curve, gauss, mix_bones,
                           rings, section, smooth)


def hat(s):
    s.group = "hat"

    def brim(row, a):
        r, lift = row
        x = (.081+.094*r)*sin(a)
        z = (.106+.086*r)*cos(a)+.002
        y = 1.711+.166*z-.036*x
        y += r*(.004*cos(2*a+.35)+.003*cos(3*a+1))
        y += r*r*(.004*sin(2*a-.82)+.006*sin(4*a+1.3))
        return V((x, y+lift, z))

    base = [(0., -.001), (.25, -.0017), (.63, -.0021),
            (.95, -.0023), (1., -.0015)]
    # Underside extends outwards, upper side returns to the crown.
    s.add("Underbrim", rings(base, 64, brim), "felt_shade", "head")
    top = [(1., .001), (.95, .0021), (.63, .0022), (.25, .002),
           (0., .002)]
    s.add("Broad brim", rings(top, 64, brim), "felt", "head")
    path = [brim((1, 0), i*tau/64) for i in range(64)]
    s.wire("Felt edge", "felt_light", path, .00235,
           "head", 8, Y, True)
    path = [brim((.955, .00225), i*tau/64) for i in range(64)]
    s.wire("Brim seam", "felt_shade", path, .00072, "head", 5, Y, True)
    crown = [(1.709, .092, .114), (1.715, .094, .115),
             (1.732, .093, .115), (1.763, .091, .111),
             (1.794, .086, .104), (1.812, .077, .096),
             (1.823, .063, .082), (1.829, .041, .061),
             (1.831, .017, .032), (1.830, .005, .012)]

    def block(row, a):
        y, w, d = row
        x = sin(a)*w
        z = cos(a)*d
        raised = smooth(1.71, 1.844, y)
        dent = .010*gauss(x, .033)*gauss(z, .078)
        y += (.17-.10*raised)*z-.036*x
        y -= dent*raised
        x += .002*sin(3*a)*raised
        return V((x-.005*raised, y, z-.010*raised))

    s.add("Blocked crown", rings(curve(crown), 42, block, (False, True)),
          "felt", "head")
    tape = [(1.714, .095, .116), (1.718, .0955, .1165),
            (1.726, .095, .1165), (1.729, .094, .116)]
    s.add("Petersham", rings(tape, 48, block), "ribbon", "head")
    for row in (tape[0], tape[-1]):
        loop = [block(row, i*tau/48) for i in range(48)]
        s.wire("Hatband cord", "felt_shade", loop, .0011,
               "head", 6, Y, True)


def scalp(s):
    """Continuous, combed scalp surface. The temple rails curve behind
    each ear before converging at the elastic on the left of the nape.
    """
    from shapes import Cage

    def rail(u):
        a = 1.073+u*(tau-2.146)
        x, z = sin(a), cos(a)
        edge = abs(2*u-1)
        high = 1.711+.166*.108*z-.036*.082*x
        wave = .00135*sin(91*u)+.00092*cos(123*u)
        root = V((-.083, 1.553, -.049))
        twist = pi*u
        rows = [(.079*x, high+.013, .102*z),
                ((.081+wave)*x, high+.000, (.105+wave)*z)]
        for t, y, h, w, behind in [
                (.18, 1.665, .011, .082, .108),
                (.43, 1.640, .026, .082, .108),
                (.67, 1.615, .024, .077, .105),
                (.88, 1.595, .016, .073, .099)]:
            v = a+t*sin(a)+.045*sin(3*t)*sin(2*a)
            x = sin(v)*(w+wave)-.003*t
            z = cos(v)*(behind+wave)-.003
            rows.append((x, y+h*edge**2, z))
        rows += [(.053*cos(twist)-.023, 1.575+.010*edge**2,
                  -.053-.039*sin(twist)),
                 (-.056+.022*cos(twist), 1.566+.008*edge,
                  -.056-.030*sin(twist)),
                 (-.074+.014*cos(twist), 1.554+.008*edge,
                  -.044-.021*sin(twist)),
                 tuple(root)]
        points = [V(v) for v in curve(rows, 3)[:-1]]
        # Expose both ear rims and the gold temples.
        for p in points:
            ear = smooth(1.676, 1.664, p.y)*smooth(-.026, -.009, p.z)
            p.x *= 1-.17*ear
        return points

    # Add a smooth shadow cap behind the hairline, fully inside the hat.
    rows = [(1.656, 0, -.048, .057, .055),
            (1.676, 0, -.035, .071, .069),
            (1.694, 0, -.025, .078, .077),
            (1.710, 0, -.018, .078, .084),
            (1.735, 0, -.013, .075, .087)]
    s.add("Underlayer", section(rows, 40), "hair_shade", "head")
    dome = Cage()
    n = 75
    rails = [rail(j/(n-1)) for j in range(n)]
    for j in range(len(rails[0])):
        for i in range(n):
            dome.verts.append(rails[i][j])
            if i and j:
                k = n*j+i
                dome.faces.append((k-n-1, k-1, k, k-n))
    obj = s.add("Swept crown", dome, "hair", "head")
    import hiker_uv
    hiker_uv._map(obj, [list(range(i, i+n))
                         for i in range(0, len(dome.verts), n)])
    for i in range(32):
        u = i/31
        strand = rail(u)
        shade = ("hair_chestnut", "hair", "hair_shade", "hair")[i % 4]
        radius = .00094+.0028*sin(i*1.6)**2
        w = [radius*(.21+.79*sin(pi*j/len(strand)))
             for j in range(len(strand))]
        s.wire("Swept lock", shade, strand, w, "head", 5)
    for side in (-1, 1):
        # Wisps at the temple frame the glasses without covering the ear.
        path = [(.068*side, 1.734, .057), (.075*side, 1.713, .046),
                (.078*side, 1.694, .034), (.078*side, 1.678, .019),
                (.076*side, 1.671, .006), (.068*side, 1.665, -.011),
                (.075*side, 1.649, -.021), (.072*side, 1.634, -.035)]
        s.wire("Temple lock", "hair", curve(path),
               [.002, .004, .005, .0065, .006, .005, .0045, .0056,
                .005, .0043, .0037, .003, .002, .0014, .00056],
               "head", 8)
        path = [(.076*side, 1.695, .032), (.075*side, 1.679, .026),
                (.074*side, 1.664, .021), (.075*side, 1.655, .017)]
        s.wire("Temple wisp", "hair_chestnut", curve(path),
               [.0013, .0018, .0019, .0015, .0012, .0008, .00013],
               "head", 6)


def hair(s):
    s.group = "hair"
    scalp(s)
    rng = Random(53)

    def follow(p):
        return mix_bones("chest", "head", smooth(1.46, 1.558, p.y))

    rows = [
        (-.065, 1.567, -.069, .019),
        (-.076, 1.558, -.054, .020),
        (-.089, 1.549, -.036, .015),
        (-.100, 1.539, -.017, .022),
        (-.114, 1.518, .010, .029),
        (-.123, 1.504, .043, .029),
        (-.125, 1.486, .067, .029),
        (-.127, 1.462, .089, .030),
        (-.133, 1.433, .104, .027),
        (-.131, 1.409, .117, .025),
        (-.128, 1.383, .133, .019),
        (-.117, 1.359, .145, .011),
        (-.118, 1.346, .153, .001)]
    path = curve(rows)
    centres = [V(p[:3]) for p in path]
    widths = [p[3] for p in path]
    s.wire("Ponytail", "hair", centres, widths, follow, 14)
    tie = [centres[4]+V((.012*cos(tau*i/18), .017*sin(tau*i/18),
                        .011*cos(tau*i/18))) for i in range(18)]
    s.wire("Elastic", "hair_band", tie, .0034, follow, 7, Z, True)

    for j in range(20):
        phase = j*tau/20
        length = rng.randrange(19, 26)
        offset = V((rng.uniform(-.027, .014), rng.uniform(-.011, .017),
                    rng.uniform(-.010, .012)))
        strand, widths, sun = [], [], []
        for i in range(length):
            p = centres[i]
            w = path[i][3]
            t = i/(length-1)
            phase_i = phase+.86*t+.49*sin(t*10+j)
            drift = smooth(.40, .80, t)
            a = cos(phase_i)
            b = sin(phase_i)
            normal = V((a, b*(1-drift), b*drift+.4*(1-drift)*a))
            direction = normal.normalized()
            d = w*(.88+.12*sin(14*t+j))
            q = p+direction*d+offset*smooth(.42, 1, t)
            width = (.0060+.0024*sin(phase*3))*smooth(1.025, .727, t)
            width *= .52+.48*smooth(.25, .48, t)
            strand.append(q)
            sun.append(q+direction*(.95*width))
            widths.append(width)
        key = ("hair_chestnut", "hair", "hair_shade", "hair")[j % 4]
        s.wire("Tress", key, strand, widths, follow, 7)
        if j % 2:
            key = "hair_sun" if j % 5 else "hair_amber"
            s.wire("Silk strand", key, sun[4:],
                   [min(.00091, w*.2) for w in widths[4:]], follow, 5)
    for i in range(17):
        x, y, z = (rng.uniform(-.020, .025), rng.uniform(-.009, .021),
                   rng.uniform(-.022, .017))
        strand = [(-.143, 1.468, .107),
                  (-.152+x, 1.417+y, .137+z),
                  (-.143+x, 1.383+y, .146+z),
                  (-.122+x, 1.352+y, .159+z),
                  (-.100+x, 1.331+y, .158+z)]
        s.wire("Loose ends", "hair_sun" if i % 2 else "hair_chestnut",
               curve(strand), [.0009]*6+[.0008, .0005, .00019], follow, 5)
