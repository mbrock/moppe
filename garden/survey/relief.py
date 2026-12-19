"""Local measured sections and low garden masonry on the survey grid.

X is east and Z is south. The centreline is a sequence of [x, z]
stations. Each carries the same signed offsets to the right (increasing
Z along an eastbound line) with absolute heights in the survey datum.
"""

import numpy as np

import pack


def smooth(t):
    x = np.clip(t, 0., 1.)
    return x*x*(3.-2.*x)


def coordinates(x, z, stations):
    """Project onto the closest segment, extending the two open ends."""
    points = np.asarray(stations, dtype=float)
    lengths = np.linalg.norm(np.diff(points, axis=0), axis=1)
    if len(points) < 2 or not (lengths > 0).all():
        raise ValueError('Section needs distinct stations')
    best = np.full(np.broadcast_shapes(x.shape, z.shape), np.inf)
    distance = np.zeros_like(best)
    across = np.zeros_like(best)
    run = np.r_[0., lengths.cumsum()]
    for i, (start, end) in enumerate(zip(points, points[1:])):
        dx, dz = (end-start)/lengths[i]
        u, v = x-start[0], z-start[1]
        along = u*dx+v*dz
        off = v*dx-u*dz
        t = np.clip(along, 0, lengths[i])
        norm = off**2 + (along-t)**2
        closer = norm < best
        if i == 0:
            t = np.minimum(t, along)
        if i == len(lengths)-1:
            t = np.maximum(t, along)
        distance[closer] = run[i]+t[closer]
        across[closer] = off[closer]
        best = np.minimum(norm, best)
    return run, distance, across


def sections(site, x, z):
    """Share the compact support of each section with its ground cover."""
    for band in site.config.get('sections', []):
        run, along, off = coordinates(x, z, band['line'])
        offsets = np.asarray(band['offsets'])
        values = np.asarray(band['levels']) - site.h
        if (len(offsets) < 2 or not np.isfinite(offsets).all()
                or np.any(np.diff(offsets) <= 0) or not np.isfinite(values).all()
                or values.shape != (len(run), len(offsets))):
            raise ValueError('Missing or unordered section samples')
        taper, feather = band['fade']
        if taper <= 0 or feather <= 0:
            raise ValueError('Sections must blend at their limits')
        weight = smooth(np.minimum(along, run[-1]-along)/taper)
        weight *= smooth(np.minimum(off-offsets[0], offsets[-1]-off)/feather)
        yield run, offsets, values, along, off, weight


def terrain(site, x, z, source):
    """Use a bounded strip, leaving unobserved areas and tile seams alone."""
    from scipy.interpolate import RegularGridInterpolator
    result = source.copy()
    for run, offsets, values, along, off, weight in sections(site, x, z):
        mask = weight > 0
        if np.any(mask[0]) or np.any(mask[-1]) or mask[:, [0, -1]].any():
            raise ValueError('A section crosses the fine terrain boundary')
        f = RegularGridInterpolator((run, offsets), values)
        aim = f((along[mask], off[mask]))
        result[mask] += weight[mask]*(aim-result[mask])
    return result


def spot_heights(site, grid):
    """Fit a small set of absolute levels to the *triangulated* surface.

    Interpolate changes from the current grade, so a single reading on a
    slope does not flatten it. Each basis function is zero beyond radius.
    For a reading between vertices, solve for its effect on the triangle
    the walker will stand on, not on an imaginary continuous surface.
    """
    spec = site.config['spots']
    if not isinstance(spec, dict):
        raise ValueError('Expected a spot height radius and points')
    points = np.asarray(spec.get('points'), dtype=float)
    if (points.ndim != 2 or points.shape[1] != 3 or
            not 1 <= len(points) <= 256 or not np.isfinite(points).all()):
        raise ValueError('Supply 1–256 finite [x, z, elevation] readings')
    radius = float(spec.get('radius', 0))
    if not np.isfinite(radius) or radius < 2*grid.spacing:
        raise ValueError('Spot height radius must span at least two cells')
    x, z, height = points.T
    a, b, c, d = grid.bounds()
    if min(x.min()-a, z.min()-b, c-x.max(), d-z.max()) < radius:
        raise ValueError('Keep spot height corrections inside the fine grid')

    def kernel(dx, dz):
        # Wendland C2, including a flat join to untouched terrain.
        r = np.minimum(1., np.hypot(dx, dz)/radius)
        return (1.-r)**4 * (1.+4.*r)

    def response(px, pz):
        return sum(w*kernel(a+i*grid.spacing-x, b+j*grid.spacing-z)
                   for i, j, w in grid.triangle(px, pz))

    matrix = np.array([response(px, pz) for px, pz in zip(x, z)])
    base = np.array([grid.level(px, pz) for px, pz in zip(x, z)])
    delta = height-site.h-base
    weights, _, rank, _ = np.linalg.lstsq(matrix, delta, rcond=1e-8)
    if rank != len(points):
        raise ValueError('Indistinguishable spot heights on this grid')

    change = np.zeros_like(grid.data, dtype=float)
    cols = a+np.arange(change.shape[1])*grid.spacing
    rows = b+np.arange(change.shape[0])*grid.spacing
    for px, pz, weight in zip(x, z, weights):
        i = slice(*cols.searchsorted([px-radius, px+radius]))
        j = slice(*rows.searchsorted([pz-radius, pz+radius]))
        change[j, i] += weight*kernel(cols[i]-px, rows[j, None]-pz)
    # Even sub-ulp rounding in the support test must not open a tile seam.
    change[[0, -1], :] = 0.
    change[:, [0, -1]] = 0.
    peak = np.max(np.abs(change))
    if 'max_change' in spec:
        limit = float(spec['max_change'])
        if not np.isfinite(limit) or limit <= 0 or peak > limit+1e-9:
            raise ValueError(f'Check spot height changes up to {peak:.3f} m')
    grid.data += change


def edge_rows(site, grid):
    """Return bevelled, worn courses with independent lengths and colours."""
    rng = np.random.default_rng(44)
    tiles, colours = [], []
    for row in site.config.get('edging', []):
        a, b = np.asarray(row['ends'])
        length = np.linalg.norm(b-a)
        if length <= 0 or min(row['unit'], row['depth'], row['rise']) <= 0:
            raise ValueError('Invalid edging dimensions')
        side = (b-a)/length
        down = np.array([-side[1], side[0]])
        n = max(1, round(length/row['unit']))
        brick = np.asarray(row['colours'])
        for i in range(n):
            gap = min(.012, .04*length/n)
            size = length/n-gap
            mid = a+(b-a)*((i+.5)/n)+down*rng.uniform(-.015, .015)
            angle = rng.uniform(-.052, .052)
            axis = side*np.cos(angle)+down*np.sin(angle)
            normal = np.array([-axis[1], axis[0]])
            depth = row['depth']*rng.uniform(.94, 1.05)
            chroma = brick[rng.integers(len(brick))]*rng.uniform(.91, 1.06)
            ht = row['rise']
            y = float(grid(*mid))+ht+rng.uniform(-.009, .009)
            # If the row follows a riser, anchor the top to its higher lip.
            if row.get('lip'):
                y = max(y, float(grid(*(mid-down*row['lip'])))+.028)
            bevel = min(.014, ht*.26, depth*.12, size*.12)
            def ring(inset, h):
                return np.array([[x, h, z] for x, z in
                                 (mid+axis*s*(size/2-inset) +
                                  normal*t*(depth/2-inset)
                                  for s, t in [(-1,-1), (-1,1),
                                               (1,1), (1,-1)])])
            def quad(v1, v2, v3, v4, gain):
                tiles.extend([[v1,v2,v3], [v1,v3,v4]])
                colours.extend([chroma*gain]*2)
            cap = ring(bevel, y)
            rim = ring(0, y-bevel)
            foot = ring(0, y-ht-.23)
            quad(*cap, 1.)
            for j in range(4):
                k = (j+1) % 4
                quad(cap[j], rim[j], rim[k], cap[k], .92)
                quad(rim[j], foot[j], foot[k], rim[k], .77)
    if tiles:
        pack.triangle_soup(site.out/'edging.mesh', np.asarray(tiles),
                           np.asarray(colours))


def bank_plants(site, grid):
    """Folded leaves in clumps, with a late flowering pass for sunchokes."""
    import shapely
    rng = np.random.default_rng(116)
    foliage, tints, flowers, petals = [], [], [], []
    up = np.array([0., 1., 0.])

    def radial(a):
        return np.array([np.cos(a), 0., np.sin(a)])

    for cx, cz, rx, rz, size, count, bloom in site.config.get('clumps', []):
        for k in range(count):
            angle = rng.uniform(0., 2*np.pi)
            x, z = (np.array([cx, cz]) + np.sqrt(rng.random()) *
                    np.array([rx*np.cos(angle), rz*np.sin(angle)]))
            if not shapely.contains_xy(site.lot, x, z):
                continue
            root = np.array([x, float(grid(x, z))-.018, z])
            height = size*rng.uniform(.49, 1.07)
            lean = radial(angle)*rng.uniform(.02, .22)
            stem = height*(up+lean)
            green = rng.uniform(.72, 1.20)*np.array([89., 128., 45.])
            for a in (angle, angle+np.pi/2):
                across = .007*radial(a)
                foliage.append([root-across, root+across, root+stem])
                tints.append(np.broadcast_to(green, (3, 3)))
            nodes = 11 if bloom else 7
            scale = min(height*.55, .28)
            for i in range(nodes):
                t = (i+1)/(nodes+1)
                a = angle+i*2.4
                length = scale*rng.uniform(.65, 1.36)*(1.03-.5*t)
                base = root+stem*t
                axis = radial(a)*length
                outer = base+axis+up*(t-.5)*length
                mid = (base+outer)/2 + up*.31*length
                cross = radial(a+np.pi/2)*length*.29
                for sign in (-1, 1):
                    edge = mid+sign*cross-up*.09*length
                    foliage.extend([[base, mid, edge], [mid, outer, edge]])
                    pigment = green*(.79+.41*t)
                    tints.extend([[pigment*.55, pigment, pigment*.82],
                                  [pigment, pigment*1.1, pigment*.82]])
            if not bloom or rng.random() > .83:
                continue
            centre = root+stem
            across = radial(angle+np.pi/2)
            along = up*.83-radial(angle)*.55
            for j in range(13):
                phase = j*2*np.pi/13
                d = np.cos(phase)*along+np.sin(phase)*across
                w = (.009*np.cos(phase)*across-.009*np.sin(phase)*along)
                end = centre+d*rng.uniform(.039, .057)
                flowers.append([centre-w, centre+w, end])
                petals.append([[128, 62, 16], [162, 85, 21], [255, 219, 37]])
    for stem, faces, colours in [('leaves', foliage, tints),
                                  ('flowers', flowers, petals)]:
        if faces:
            pack.triangle_soup(site.out/f'bank-{stem}.mesh',
                               np.asarray(faces), np.asarray(colours))
