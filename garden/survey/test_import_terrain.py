"""Small registered rasters exercise the complete import without private data."""
import json
from pathlib import Path
import struct
import tempfile
import unittest

from affine import Affine
import numpy as np
from pyproj import Transformer
import rasterio

from import_terrain import compile_project
from heightfield import Grid
from raster import Frame


class Registration(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)
        self.out = self.root/'Garden'
        self.survey = self.out/'site/surveys/before'
        self.recipe = self.root/'study.json'
        self.spec = dict(
            name='Åsen', id='independent', revision='before',
            epsg=3006, origin=[500000, 6600000, 40], vertical='RH 2000',
            terrain='hill.tif', clock='Stockholm', credit='Test field team',
            note='Before grading', arrival=[45, -8, 10],
            boundary=[[499995, 6600005], [500005, 6600005],
                      [500004, 6599998], [500000, 6599995],
                      [499995, 6599995], [499995, 6600005]],
            gate=[499997, 6599995], start=[499997, 6599997],
            grids=[dict(name='garden', bounds=[-8, -8, 8, 8], spacing=.5),
                   dict(name='field', bounds=[-16, -16, 16, 16], spacing=2)])
        x, z = np.meshgrid(np.arange(-16, 17), np.arange(-16, 17))
        self.hill = np.int16(100 + 2*x + 4*z)
        self.transform = Affine(1, 0, 499983.5, 0, -1, 6600016.5)
        self.write(self.hill, scale=.05, offset=35.)
        self.frame = Frame.from_spec(self.spec)

    def write(self, pixels, name='hill.tif', projection=5845,
              transform=None, scale=1., offset=0., unit=None):
        data = np.asarray(pixels)
        if data.ndim == 2:
            data = data[np.newaxis]
        n, h, w = data.shape
        path = self.root/name
        with rasterio.open(path, 'w', driver='GTiff', count=n, width=w, height=h,
                           dtype=data.dtype, crs=projection,
                           transform=transform or self.transform,
                           nodata=-999 if data.dtype == np.int16 else None) as dst:
            dst.scales = [scale]*n
            dst.offsets = [offset]*n
            if unit:
                dst.set_band_unit(1, unit)
            dst.write(data)
        return path

    def build(self, revision_only=False, **hooks):
        self.recipe.write_text(json.dumps(self.spec), encoding='utf-8')
        return compile_project(self.recipe, self.out, revision_only=revision_only,
                               **hooks)

    def test_xy_sign_pixel_centres_scale_and_last_sample(self):
        x = np.array([[-16., -.5, 2.75], [0., 8., 16.]])
        z = np.array([[-16.], [16.]])
        got = self.frame.heights(self.root/'hill.tif', x, z)
        np.testing.assert_allclose(got, .1*x + .2*z, atol=1e-10)
        value = self.frame.heights(self.root/'hill.tif', -1., 0.)
        self.assertAlmostEqual(value, -.1)
        with self.assertRaisesRegex(ValueError, 'beyond'):
            self.frame.heights(self.root/'hill.tif', 16.001, 0.)

    def test_credit_travels_with_derived_data(self):
        self.spec['attribution'] = ['Field study © 2026', 'Resampled to 0.5 m']
        self.build()
        self.assertEqual((self.survey/'sources.txt').read_text(encoding='utf-8'),
                         'Field study © 2026\n\nResampled to 0.5 m\n')

    def test_spots_pin_both_triangle_halves_without_changing_other_ground(self):
        self.build()
        original = (self.survey/'garden.height').read_bytes()
        # Overlapping corrections, an exact grid vertex, and the diagonal.
        points = [[-1.42, -.85, 39.91], [.9, .8, 40.12],
                  [1.5, 0., 40.23], [-.3, .3, 39.96]]
        self.spec.update(revision='after', spots=dict(
            radius=2., max_change=.7, points=points))
        after = self.build(True)
        self.assertEqual(original, (self.survey/'garden.height').read_bytes())
        self.assertEqual((self.survey/'field.height').read_bytes(),
                         (after/'field.height').read_bytes())
        self.assertIn('survey before\n', (self.out/'site/plot.txt').read_text())
        raw = (after/'garden.height').read_bytes()
        self.assertEqual(raw[:20], original[:20])
        values = np.frombuffer(raw, '<f4', offset=20).reshape(33, 33)
        old = np.frombuffer(original, '<f4', offset=20).reshape(33, 33)
        grid = Grid(values, -8., -8., .5)
        x, z = grid.mesh()
        fixed = np.ones_like(values, dtype=bool)
        for px, pz, elevation in points:
            fixed &= np.hypot(x-px, z-pz) >= 2.
            self.assertAlmostEqual(grid.level(px, pz)+40., elevation, places=6)
        np.testing.assert_array_equal(values[fixed], old[fixed])
        # A bilinear read at this point would miss the intended height.
        self.assertGreater(abs(grid(.9, .8)-.12), .001)

    def test_spots_follow_grading_and_are_visible_to_the_builder(self):
        self.spec.update(spots=dict(radius=1., points=[[2., 2., 41.]]))

        def verify(study, grids):
            garden = grids['garden']
            self.assertAlmostEqual(garden.level(2., 2.)+study.h, 41.)
            self.assertAlmostEqual(garden.level(-2., -2.), -.6+.15)

        self.build(grading=lambda s, x, z, h: h+.15, build=verify)

    def test_bad_spot_measurements_do_not_install_a_revision(self):
        self.build()
        self.spec.update(revision='after')
        good = dict(radius=2., points=[[0., 0., 40.]])
        for bad in [None, {}, dict(good, points=[]), dict(good, radius=.99),
                    dict(good, points=[[0., 0., np.inf]]),
                    dict(good, points=[[6.1, 0., 40.]]),
                    dict(good, points=[[0., 0., 40.], [0., 0., 41.]]),
                    dict(good, points=[[0., 0., 400.]], max_change=2.),
                    dict(good, points=good['points']*257)]:
            self.spec['spots'] = bad
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                self.build(True)
        self.assertEqual(list(self.survey.parent.iterdir()), [self.survey])

    def test_rotated_affine(self):
        transform = Affine(.8, -.6, 499996.7, -.6, -.8, 6600023.1)
        path = self.write(self.hill, transform=transform)
        e, n = rasterio.transform.xy(transform, 12, 19)
        dx, dz = self.frame.local((e, n))
        self.assertAlmostEqual(self.frame.heights(path, dx, dz),
                               self.hill[12, 19]-40.)

    def test_different_grid_and_compound_source(self):
        e, n = Transformer.from_crs(3006, 3011, always_xy=True).transform(
            500000, 6600000)
        frame = Frame.from_spec(dict(epsg=3011, origin=[e, n, 35]))
        path = self.root/'hill.tif'
        self.assertAlmostEqual(frame.heights(path, 0., 0.), 5.)
        lat, lon, north = frame.location()
        self.assertAlmostEqual(lon, 15., places=6)
        self.assertAlmostEqual(lat, self.frame.location()[0], places=7)
        self.assertTrue(-3 < north < -2)
        self.assertEqual(Frame.from_spec(dict(self.spec, epsg=5845)).crs.to_epsg(),
                         3006)

    def test_avoid_resampling_holes(self):
        self.hill[16, 17] = -999
        path = self.write(self.hill)
        x = np.array([0., 2.])
        np.testing.assert_array_equal(self.frame.heights(path, x, 0), [60., 64.])
        for x in [.01, .5, 1., 1.99]:
            with self.subTest(x=x), self.assertRaisesRegex(ValueError, 'Missing'):
                self.frame.heights(path, x, 0)
        with self.assertRaises(ValueError):
            self.build()
        self.assertFalse(self.out.exists())

    def test_explicit_units_and_reference_required(self):
        for crs in [4326, 2263]:
            with self.subTest(crs=crs), self.assertRaises(ValueError):
                Frame.from_spec(dict(self.spec, epsg=crs))
        for params in [dict(projection=None), dict(unit='feet')]:
            path = self.write(self.hill, **params)
            with self.subTest(params=params), self.assertRaises(ValueError):
                self.frame.heights(path, 0, 0)

    def test_project_and_geo_registration(self):
        self.assertEqual(self.build(), self.out)
        rows = (self.out/'site/plot.txt').read_text(encoding='utf-8').splitlines()
        self.assertEqual(rows[:4], ['MOPPE_PLOT 2', 'id independent',
                                   'name Åsen', 'survey before'])
        self.assertTrue(rows[4].endswith(' stockholm'))
        self.assertIn('gate -3.000000000 5.000000000', rows)
        self.assertIn('arrival 45.0 -8.0 10.0', rows)
        self.assertEqual(sum(r.startswith('corner ') for r in rows), 5)
        manifest = (self.survey/'survey.txt').read_text(encoding='utf-8')
        self.assertIn('origin 500000.0 6600000.0 40.0\nepsg 3006', manifest)
        self.assertTrue(manifest.endswith('grid garden\ngrid field\n'))
        raw = (self.survey/'garden.height').read_bytes()
        header = struct.unpack('<IIfff', raw[:20])
        self.assertEqual(header, (33, 33, -8, -8, .5))
        z, x = np.mgrid[-8:8.1:.5, -8:8.1:.5]
        values = np.frombuffer(raw, '<f4', offset=20).reshape(33, 33)
        np.testing.assert_allclose(values, .1*x + .2*z, atol=2e-7)

    def test_photo_alignment_and_reprojection(self):
        z, x = np.mgrid[0:33, 0:33]
        self.write(np.uint8([2*x, 2*z, x+z]), 'map.tif', projection=3006)
        photo = dict(file='map.tif', pixels_per_metre=1)
        self.spec.update(aerial=photo)
        self.spec['grids'][0]['image'] = photo
        self.build()
        pixels = (self.survey/'aerial.rgb').read_bytes()
        self.assertEqual((self.survey/'garden.rgb').read_bytes(), pixels)
        self.assertEqual(struct.unpack('<II', pixels[:8]), (16, 16))
        self.assertEqual(pixels[8:11], bytes([17, 17, 17]))
        self.assertEqual(pixels[-3:], bytes([47, 47, 47]))

    def test_stage_new_grading_and_keep_the_original(self):
        self.build()
        design = self.out/'design.garden'
        design.write_text('leave me alone')
        before = {p: p.read_bytes() for p in self.out.rglob('*') if p.is_file()}
        self.spec.update(revision='after', sections=[
            dict(line=[[-3, 0], [3, 0]], offsets=[-2, 0, 2],
                 levels=[[41, 42, 43]]*2, fade=[1, 1])])
        new = self.build(True, grading=lambda study, x, z, y: y+.3)
        self.assertEqual(new, self.survey.with_name('after'))
        values = np.fromfile(new/'garden.height', '<f4', offset=20).reshape(33, 33)
        self.assertAlmostEqual(values[16, 16], 2.)
        self.assertAlmostEqual(values[16, 24], .7)
        self.assertAlmostEqual(values[0, 0], -2.4, places=6)
        for folder in (True, False):
            with self.assertRaises(FileExistsError):
                self.build(folder)
        self.assertEqual(before, {p: p.read_bytes() for p in before})

    def test_failed_build_is_never_listed(self):
        def stop(study, grids):
            self.assertEqual(list(grids), ['garden', 'field'])
            self.assertTrue((study.out/'field.height').exists())
            raise RuntimeError('interrupted')

        with self.assertRaisesRegex(RuntimeError, 'interrupted'):
            self.build(build=stop)
        self.assertFalse(self.out.exists())
        self.build()
        self.spec.update(revision='trial')
        with self.assertRaisesRegex(RuntimeError, 'interrupted'):
            self.build(True, build=stop)
        self.assertEqual(list(self.survey.parent.iterdir()), [self.survey])

    def test_reject_bad_names_geometry_and_alignment(self):
        for spec in [dict(revision='../up'), dict(revision=''), dict(clock=14.1),
                     dict(boundary=[]), dict(start=[500009, 6600000]),
                     dict(name='Row\nname'), dict(gate=[500008, 6600000]),
                     dict(arrival=[5, -2, 7]), dict(origin=[1, 2, np.inf])]:
            old = self.spec
            self.spec = dict(old, **spec)
            with self.subTest(spec=spec), self.assertRaises(ValueError):
                self.build()
            self.spec = old
        for changes in [dict(name='DrOne'), dict(name='FIELD'),
                        dict(bounds=[-7, -8, 8, 8]), dict(spacing=.3),
                        dict(spacing=0), dict(spacing=1e-6)]:
            first = self.spec['grids'][0]
            self.spec['grids'][0] = dict(first, **changes)
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                self.build()
            self.spec['grids'][0] = first
        self.assertFalse(self.out.exists())


if __name__ == '__main__':
    unittest.main()
