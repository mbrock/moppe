"""Private-site-independent tests of the textured municipal tile reader."""
import io
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from zipfile import ZipFile

import numpy as np
from PIL import Image

from architecture import skyline_details
from frontage import road, wires
from photometry import Projection, arrays, planar_groups, raster, sheet
from photometry import tiles, wall_finish
from structures import street_surface


def wall():
    return np.array([[[0, 0, 0], [1, 0, 0], [0, 1, 0]],
                     [[1, 1, 0], [0, 1, 0], [1, 0, 0]]], 'f4')


def tile(path):
    # The green triangle is 70 cm in front of the red one. Both cover
    # the same texels. Resolve by distance to the modelled wall.
    data = b"""<mesh>
      <float_array id="g-position-array" count="18">
        510000 323000 10 510001 323000 10 510000 323000 11
        510000 322999.3 10 510001 322999.3 10 510000 322999.3 11
      </float_array>
      <float_array id="g-uv-array" count="6">0 0 1 0 0 1</float_array>
      <triangles material="mat-0" count="1">
        <input offset="0"/><input offset="1"/><p>0 0 1 1 2 2</p>
      </triangles>
      <triangles material="mat-1" count="1">
        <input offset="0"/><input offset="1"/><p>3 0 4 1 5 2</p>
      </triangles>
    </mesh>"""
    with ZipFile(path, 'w') as archive:
        archive.writestr('street.dae', data)
        for i, colour in enumerate([(213, 41, 27), (10, 175, 45)]):
            buf = io.BytesIO()
            Image.new('RGB', (12, 12), colour).save(buf, 'JPEG')
            archive.writestr(f'texture.{1001+i}.jpg', buf.getvalue())


class SurveyTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        tile(root/'wall.zip')
        self.site = SimpleNamespace(scratch=root, e=510000, n=323000, h=10,
                                    config={'building_photos': ['wall.zip']})
        self.bodies = {1: wall()}

    def test_projection(self):
        (src, cache), = tiles(self.site, self.bodies)
        with np.load(cache) as data:
            np.testing.assert_allclose(data['xyz'][0], wall()[0])
            self.assertAlmostEqual(data['xyz'][1, 0, 2], .7)
        planes = list(planar_groups(self.bodies))
        p, = planes
        size = sheet(planes, preferred=16, limit=64)
        self.assertTrue(((p.uv(size) > 0) & (p.uv(size) < 1)).all())
        image = Projection(size)
        image.tile(planes, src, cache)
        hit = np.isfinite(image.cost)
        # Half of the unit wall, allowing a pixel along the diagonal.
        self.assertAlmostEqual(hit.sum(), .5*p.scale**2, delta=p.scale)
        self.assertTrue((image.cost[hit] == 0).all())
        self.assertTrue((image.image[hit, 0] > 190).all())

    def test_origin_change(self):
        (_, cache), = tiles(self.site, self.bodies)
        self.site.e += .125
        list(tiles(self.site, self.bodies))
        with np.load(cache) as data:
            self.assertEqual(data['xyz'][0, 0, 0], -.125)
            key = str(data['key'])
        # Changing the neighbourhood also invalidates the crop.
        self.bodies[2] = wall() + [3, 0, 0]
        list(tiles(self.site, self.bodies))
        with np.load(cache) as data:
            self.assertNotEqual(key, str(data['key']))

    def test_malformed_stream(self):
        with self.assertRaises(ValueError):
            arrays(b'<float_array id="g-uv-array" count="5">'
                   b'1 2 3 4</float_array>', b'uv', 2, np.float32)

    def test_clipped_geometry(self):
        t = np.array([[[-4, -2], [6, 0], [3, 8]],
                      [[1, 1], [1, 1], [1, 1]],
                      [[8, 8], [9, 8], [8, 9]]], 'f4')
        y, x, ids, w = next(raster(t, 3, 3))
        self.assertEqual(len(y), 9)
        self.assertTrue((ids == 0).all())
        np.testing.assert_allclose(np.einsum('ij,ijk->ik', w, t[ids]),
                                   np.column_stack((x, y)), atol=1e-6)

    def test_missing_and_obscured_panels(self):
        p, = planar_groups(self.bodies)
        sheet([p], preferred=16, limit=64)
        raw = np.full((p.height, p.width, 3), [0, 140, 0], 'u1')
        cost = np.zeros(raw.shape[:2], 'f4')
        tint = [191, 170, 140]
        image = wall_finish(p, raw, cost, {'wall_tint': tint})
        self.assertTrue((image == tint).all())

    def test_extent(self):
        self.assertTrue(street_surface(self.site, wall()))
        self.assertFalse(street_surface(self.site, wall()+[132, 0, 4]))
        self.site.config.clear()
        self.assertFalse(street_surface(self.site, wall()))

    def test_pavement_and_cables(self):
        cfg = self.site.config
        cfg['street'] = [0, 0, 10]
        cfg['lamps'] = [[0., -1., 10., 20., None]]
        cfg['wires'] = [[[0., 18., -1.], [10., 18., -1.], .32]]
        solid = skyline_details(self.site)
        ends = np.vstack(solid.tri)
        self.assertAlmostEqual(ends[:, 1].min(), -.08)
        self.assertAlmostEqual(ends[:, 1].max(), 9.988, places=2)
        count = len(solid.tri)
        wires(solid, self.site)
        self.assertGreater(len(solid.tri), count)
        self.assertEqual(len(solid.tri), len(solid.uv))
        arc = np.vstack(solid.tri[count:])
        self.assertAlmostEqual(arc[:, 1].min(), 7.68, delta=.015)
        coords = np.arange(-3, 12, .05)
        mask = np.full((len(coords), len(coords)), 10, 'u1')
        image = np.full((*mask.shape, 3), 100., 'f4')
        cfg['markings'] = {'lines': [1.75, 4.9, 8.], 'bicycles': [[0, .9]]}
        road(image, mask, coords, coords, 20, cfg)
        self.assertGreater(image[95].mean(), 185)
        self.assertLess(image[120].mean(), 115)
        np.testing.assert_equal(image[:20], 100)


if __name__ == '__main__':
    unittest.main()
