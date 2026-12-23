"""Soft jersey layers and the adjustable leather work belt."""

from math import cos, pi, sin, tau

from gardener_form import (SIDES, V, Y, Z, curve, gauss, mix_bones,
                           rings, section, smooth)


def shirt_weight(p):
    # The centre of the hem is shared between the two leg drivers.
    if p.y < .956:
        thigh = .92 * smooth(.955, .681, p.y)
        right = smooth(-.075, .075, p.x)
        return {"pelvis": 1-thigh, "thigh.R": thigh*right,
                "thigh.L": thigh*(1-right)}
    if p.y < 1.18:
        return mix_bones("pelvis", "spine", smooth(.956, 1.18, p.y))
    return mix_bones("spine", "chest", smooth(1.18, 1.365, p.y))


def shoulder_weight(p):
    blend = smooth(.133, .223, abs(p.x))
    sleeve = "upper_arm.L" if p.x < 0 else "upper_arm.R"
    return mix_bones("chest", sleeve, blend)


def yoke_weight(p):
    sleeve = 'upper_arm.L' if p.x < 0 else 'upper_arm.R'
    f = smooth(1.374, 1.44, p.y)*smooth(.133, .223, abs(p.x))
    return mix_bones('chest', sleeve, f)


def tee(s, *, polo=False, straight=False):
    # Measured longitudinal stations. Width, back, front, depth of scoop.
    stations = [
        (.681, .227, -.153, .146, 0),
        (.695, .226, -.153, .146, 0),
        (.730, .225, -.153, .148, 0),
        (.791, .221, -.153, .149, 0),
        (.855, .217, -.151, .146, 0),
        (.914, .208, -.144, .139, 0),
        (.962, .193, -.130, .127, 0),
        (1.016, .170, -.115, .119, 0),
        (1.054, .154, -.105, .112, 0),
        (1.081, .162, -.120, .118, 0),
        (1.112, .168, -.131, .121, 0),
        (1.143, .164, -.125, .119, 0),
        (1.189, .164, -.118, .129, 0),
        (1.236, .171, -.111, .155, 0),
        (1.280, .179, -.110, .166, 0),
        (1.305, .182, -.109, .161, 0),
        (1.337, .184, -.105, .148, 0),
        (1.374, .180, -.102, .129, 0),
        (1.408, .188, -.096, .117, .008),
        (1.444, .184, -.085, .104, .024),
        (1.467, .153, -.081, .098, .031),
        (1.482, .123, -.075, .094, .040),
        (1.493, .089, -.064, .092, .053),
        (1.495, .080, -.059, .086, .057)]

    def drape(row, a):
        y, width, back, front, scoop = row
        x, z = sin(a), cos(a)
        lower = smooth(1.065, .945, y)
        flare = smooth(.941, .66, y)
        pinch = gauss(y-1.052, .125)
        # Fold rays fan out from the binding at the waist. The longer
        # broad wrinkles track the side seams, with smaller diagonal
        # pressure folds under the pouch and by the hip.
        phase = a+.12*sin(5*y+a*2)+.36*(1-y)*x
        r = lower*(.0069*sin(8*phase+.3)
                   + .0038*cos(14*phase-8*y)+.0023*cos(18*a+2))
        r += lower*.004*max(0, sin(13*phase+2.4))**4
        r += .0057*sin(12*phase+9*y)*pinch
        r += .0031*cos(19*phase-8*y)*pinch
        r += .0047*gauss(y-.851, .125)*cos(88*y+6*a)*abs(x)**2
        r += .0044*gauss(y-1.117, .061)*sin(107*y+3*a)
        r += .0035*gauss(y-1.133, .092)*sin(62*y+6*a+cos(4*a))
        r += .0032*gauss(y-1.246, .086)*sin(69*y+11*a)*abs(x)**3
        r += .0022*gauss(y-1.373, .115)*sin(11*a+11*y)
        r += .0025*cos(17*a+2)*gauss(y-1.446, .058)
        r += .0039*cos(116*y+6*a)*gauss(y-.763-.024*sin(a*4), .044)
        r += .0017*sin(187*y+5*a)*gauss(y-.729, .046)
        r += .0029*cos(122*y+8*a)*gauss(y-.887-.03*x, .032)
        r += .0027*cos(28*phase+2*y)*gauss(y-.972, .116)
        # Keep the cloth clear of dynamically rotating thighs.
        r = max(r, -.011+.004*smooth(.963, .814, y))
        y += flare*(.012*sin(3*a+.9)+.006*sin(6*a-.3)+.003*cos(9*a))
        y -= .005*gauss(y-1.461, .055)*abs(x)**2
        y -= scoop*max(0, z)**1.65
        y -= .006*max(0, -z)**2*gauss(y-1.49, .03)
        width += r
        front += (.006-.012*gauss(x, .18))*gauss(y-1.283, .065)
        depth = (front-back)*.5+r
        # Belt pressure limits the folds through its full width.
        bind = 1.054+.010*x+.006*z
        tuck = 0 if straight else smooth(.038, .018, abs(y-bind))
        radius = width+(.159-width)*tuck
        out = z*depth+(front+back)*.5
        out += (.112*z+.004-out)*tuck
        return V((x*radius, y, out))

    if straight:
        stations = [(y, w+.027*gauss(y-1.09, .20)+.016*gauss(y-1.35, .1),
                     back-.017*gauss(y-1.26, .19),
                     front-.036*gauss(y-1.28, .075), scoop)
                    for y, w, back, front, scoop in stations]
    rows = curve(stations, 4)
    s.neckline = lambda a: drape(rows[-1], a)
    n = 72
    split = 68
    if polo:
        rows = rows[24:]
        split -= 24
    s.group = "dress"
    s.add("Jersey tunic", rings(rows[:split+1], n, drape),
          "jersey", shirt_weight)
    s.group = "collar"
    s.add("Yoke", rings(rows[split:], n, drape),
          "jersey", yoke_weight)
    for name, key, group, w, where, radius in [
            ("Hem binding", "jersey_edge", "dress", shirt_weight, 0, .002),
            ("Hem topstitch", "thread", "dress", shirt_weight, 4, .0009),
            ("Neckband", "jersey_edge", "collar", shoulder_weight, -1, .0045),
            ("Collar stitch", "thread", "collar", shoulder_weight, -3, .00078)
    ]:
        s.group = group
        path = [drape(rows[where], tau*i/n) for i in range(n)]
        s.wire(name, key, path, radius, w, 6, Y, True)
    for side, tag in SIDES:
        s.group = "dress"
        path = [drape(row, side*pi/2+.011*cos(8*row[0]))
                for row in rows[:split+1]]
        s.wire("Side seam", "jersey_dark", path, .0013, shirt_weight, 5)
        shoulder = [
            (1.303, .224, -.002, .056, .064),
            (1.319, .222, -.002, .055, .061),
            (1.353, .215, -.003, .057, .065),
            (1.395, .201, -.003, .062, .071),
            (1.424, .187, -.003, .059, .068),
            (1.446, .174, -.005, .051, .059),
            (1.461, .151, -.005, .044, .044),
            (1.469, .126, -.005, .019, .025)]
        sleeve = [(y, x*side, z, w, d) for y, x, z, w, d in curve(shoulder)]

        def cuff(p, a):
            height = smooth(1.399, 1.302, p.y)
            y = p.y
            p.y += height*(side*.014*sin(a)+.002*cos(3*a))
            p.y -= (1-height)*side*.010*sin(a)
            ripple = .0018*sin(98*y+2*a)*height
            ripple += .0028*gauss(y-1.341, .029)*sin(122*y+6*a)
            p.z += .002*sin(6*a+y*23)+ripple*cos(a)
            p.x += ripple*sin(a)
            return p

        s.group = "arms"
        cap = section(sleeve, 22, cuff, (False, True))
        s.add("Short sleeve", cap, "jersey", shoulder_weight)
        shoulder_seam = [drape(row, side*(1.16+.28*gauss(row[0]-1.46, .06)))
                         for row in rows[split+8:-2]]
        s.group = "collar"
        s.wire("Shoulder seam", "jersey_edge", shoulder_seam, .0011,
               yoke_weight, 6, Y)
        s.group = "arms"
        for i, r in [(0, .0021), (2, .0009)]:
            s.wire("Cuff seam", "jersey_edge" if i == 0 else "thread",
                   cap.verts[i*22:(i+1)*22], r, shoulder_weight, 5, Y, True)


def belt_weight(p):
    return mix_bones("pelvis", "spine", smooth(.956, 1.18, p.y))


def belt(s, *, tools=True):
    s.group = "belt"

    def strap(row, a):
        dy, r = row
        return V((sin(a)*(.164+r), 1.054+.010*sin(a)+.006*cos(a)+dy,
                  cos(a)*(.117+r)+.004))

    s.add("Hip strap", rings([(-.017, 0), (-.015, .0015),
                              (.015, .0015), (.017, 0)], 48, strap),
          "leather", belt_weight)
    for side, tag in SIDES:
        path = [strap((side*.016, 0), tau*i/48) for i in range(48)]
        s.wire("Strap binding", "leather_edge", path, .0015,
               belt_weight, 6, Y, True)
    a = -.944
    u = V((.164*cos(a), .010*cos(a), -.117*sin(a))).normalized()
    normal = u.cross(Y).normalized()
    p = strap((0, .004), a)
    for offset in (-.013, 0, .013):
        s.wire("Belt adjuster", "silver" if offset else "patina",
               [p+u*offset+Y*j for j in (-.018, .018)], .0027,
               belt_weight, 8)
    for j in (-.018, .018):
        s.wire("Adjuster bar", "silver", [p+u*i+Y*j for i in (-.013, .013)],
               .0028, belt_weight, 8, Y)
    s.box("Keeper", "leather_edge", p-u*.025+normal*.001,
          (.012, .038, .008), belt_weight, .0028, (u, Y, normal))

    # Soft bag with bias-cut leather front, drooping towards the right.
    pouch = [
        (.935, .021, .148, .049, .016),
        (.940, .019, .147, .065, .026),
        (.954, .018, .145, .078, .036),
        (.983, .017, .141, .091, .043),
        (1.014, .016, .139, .102, .045),
        (1.030, .015, .136, .106, .048),
        (1.044, .014, .132, .105, .046),
        (1.061, .013, .126, .101, .043),
        (1.077, .012, .118, .095, .035),
        (1.088, .011, .114, .082, .026),
        (1.093, .010, .110, .050, .010)]

    def folds(p, a):
        p.z -= 1.9*p.x**2
        p.y += .095*p.x + .011*sin(a)**2
        p.z += .0058*sin(6*a+26*p.y)*gauss(p.y-.963, .03)
        p.z += .0027*sin(19*a-p.y*68)*gauss(p.y-.966, .022)
        p.z += .0031*cos(105*p.y+5*a)*gauss(p.y-1.044, .048)
        p.z += .0033*cos(3*a+103*p.y)*gauss(p.y-1.062, .03)
        p.z += .0026*gauss(p.y-1.048, .012)*cos(8*a)
        return p

    bag = section(curve(pouch), 32, folds, exponent=.74)
    s.add("Kid leather pouch", bag, "leather", belt_weight)
    for j in (0, 5, 11, 16):
        path = bag.verts[j::32]
        s.wire("Panel join", "leather_edge", path, .0014,
               belt_weight, 5)
    seam = bag.verts[10*32+7:10*32+26]
    s.wire("Zip tape", "zip", seam, .005, belt_weight, 8, Y)
    for shift in (-.005, .005):
        s.wire("Zip welt", "leather_worn", [p+Y*shift+Z*.001 for p in seam],
               .0016, belt_weight, 6, Y)
    teeth = [p+Z*.0046 for p in seam]
    s.wire("Zip chain", "silver", teeth, .0009, belt_weight, 6, Y)
    p = teeth[2]
    s.box("Slider", "silver", p, (.009, .009, .008), belt_weight, .002)
    loop = [p+V((.004*cos(tau*i/12), .012*sin(tau*i/12)-.012, .006))
            for i in range(12)]
    s.wire("Zip pull", "silver", loop, .00145, belt_weight, 6, Z, True)
    if tools:
        sheath(s)


def sheath(s):
    # Tapered saddle-stitched case hangs from a ring in front of the hip.
    joint = V((-.164, 1.058, .047))
    down = V((-.04, -1, .38)).normalized()
    across = V((.836, 0, .549))
    outward = down.cross(across).normalized()
    across = outward.cross(down)
    support = [joint+Y*.006, joint-Y*.009, joint+down*.032+Z*.024]
    s.wire("Suspension tab", "saddle_edge", support, [(.012, .004)]*3,
           belt_weight, 8, across)
    ring = [joint+Y*(.013*cos(tau*i/16)-.016)+across*.011*sin(tau*i/16)
            +outward*.007 for i in range(16)]
    s.wire("Hanger", "patina", ring, .002, belt_weight, 6, outward, True)
    start = joint+V((-.003, -.030, .024))

    def weight(p):
        thigh = .78*smooth(.976, .825, p.y)
        return {"thigh.L": thigh, "pelvis": (1-thigh)*.88,
                "spine": (1-thigh)*.12}

    def profile(name, key, rows):
        path = [start+down*d for d, w, h in rows]
        s.wire(name, key, path, [(w, h) for d, w, h in rows],
               weight, 14, across)

    profile("Birch handle", "birch", [
        (-.007, .009, .007), (0, .012, .011), (.023, .013, .010),
        (.042, .010, .009), (.069, .010, .008)])
    profile("Ferrule", "brass", [
        (.035, .012, .011), (.041, .012, .011)])
    profile("Sheath", "saddle", [
        (.040, .015, .013), (.051, .017, .013), (.069, .016, .013),
        (.088, .014, .012), (.151, .010, .009),
        (.187, .006, .006), (.205, .002, .003)])
    for d, radius in [(.041, .0164), (.063, .017), (.068, .017),
                      (.079, .016)]:
        path = [start+down*d+across*(radius*cos(tau*i/16)) +
                outward*(.0135*sin(tau*i/16)) for i in range(16)]
        s.wire("Embossed leather", "saddle_edge", path,
               .0014, weight, 6, down, True)
    seam = [start+down*d-across*r+outward*.003
            for d, r in [(.002, .014), (.027, .016),
                         (.071, .017), (.16, .010), (.206, .002)]]
    s.wire("Sheath welt", "saddle_edge", seam, .0034, weight)
    for i in range(27):
        t = i/27
        p = start+down*(.003+.201*t)
        p -= across*(.0165-.014*smooth(.27, 1.05, t))
        p += outward*.0062
        s.wire("Waxed thread", "linen", [p, p+down*.0049], .00087,
               weight, 4)
    for d in (.009, .055):
        s.oval("Rivet", "brass", start+down*d+outward*.012,
               (.0028, .0028, .0028), weight, 8, 4)


def clothes(s):
    tee(s)
    belt(s)
