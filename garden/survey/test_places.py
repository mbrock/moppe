"""Private place data is optional. Exercise it with artificial local grids."""
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest

import numpy as np

from cover import foot_traffic
from places import places
from places.concrete import GREY, casting
from places.geometry import Yard, patch_normals
from source import Grid


class Ground(unittest.TestCase):
    def test_imported_awning_uses_one_atlas_and_one_shadow(self):
        yard = Yard(Grid(np.zeros((5, 5)), -2, -2, 1))
        post = yard.frame(0, 0)
        post.box((0, 1, 0), (.1, 2, .1), GREY)
        post.at(layer='roof').box((0, 2, 0), (1, .1, 2), GREY)
        post.at(layer='shade').box((0, 1, 0), (.11, 2, .11), GREY)
        with tempfile.TemporaryDirectory() as name:
            out = Path(name)
            with self.assertRaisesRegex(ValueError, 'shade'):
                yard.write(out)
            yard.write_street(out)
            self.assertTrue((out/'street.rgb').is_file())
            self.assertFalse((out/'places.rgb').exists())
            self.assertTrue((out/'places-roof.mesh').is_file())
            # Only the post proxy belongs in the fixed shadow mesh.
            # C++ indexes the overhang so the camera can lift it.
            shadow = np.fromfile(out/'roofs.bin', '<f4').reshape(-1, 3)
            np.testing.assert_allclose(shadow.max(axis=0), [.055, 2, .055])
            post.at(layer='typo').box((0, 1, 0), (1, 1, 1), GREY)
            with self.assertRaisesRegex(ValueError, 'typo'):
                yard.write_street(out)

    def test_triangle_supports_the_feet_of_a_fitting(self):
        yard = Yard(Grid(np.array([[0., 1.], [1., 0.]]), 0, 0, 1))
        self.assertAlmostEqual(yard.level(.5, .5), 1)
        self.assertAlmostEqual(yard.level(.125, .25), .375)
        self.assertAlmostEqual(yard.level(.875, .75), .375)
        self.assertEqual(yard.level(1, 1), 0)
        with self.assertRaises(ValueError):
            yard.level(2, 1)

    def test_traffic_is_rotated_local_and_does_not_erase_a_track(self):
        x = np.arange(-3, 4)[None, :]
        marks = np.zeros((7, 7))
        marks[3, 3] = 1
        foot_traffic(marks, x, x.T, np.zeros_like(marks),
                     [(0, 0, .4, 2, 90, .64)])
        self.assertEqual(marks[3, 3], 1)
        self.assertAlmostEqual(marks[3, 4], .64)
        self.assertEqual(marks[4, 3], 0)
        self.assertEqual(marks[3, 6], 0)

    def test_spray_depth_and_heading_follow_the_object(self):
        yard = Yard(Grid(np.ones((5, 5)), -2, -2, 1))
        f = yard.frame(0, 0, np.pi/2)
        f.obstacle((0, .25), 2, .5, .71, .66)
        np.testing.assert_allclose(
            yard.solids, [[-.25, -1, -.25, 1, .5, 1.66, 1.71]])
        with self.assertRaises(ValueError):
            f.obstacle((0, 0), 2, .5, 0, .66)


    def test_cored_panel_has_recesses_beyond_both_end_faces(self):
        yard = Yard(Grid(np.zeros((5, 5)), -2, -2, 1))
        f = yard.frame(0, 0)
        profile = [(-1, .2, .5), (1, .17, .47)]
        casting(f, .9, profile, GREY, cores=3)
        pts = np.concatenate([mesh[0] for mesh in yard.layers['body']])
        flat = pts.reshape(-1, 3)
        for side in (-1, 1):
            # The backs of the three bores sit 181 mm behind each end.
            back = flat[np.isclose(flat[:, 0], side*.819)]
            for z in (-.872/3, 0, .872/3):
                self.assertTrue(np.isclose(back[:, 2], z).any())
        with self.assertRaises(ValueError):
            casting(f, .9, profile[::-1], GREY)
        with self.assertRaises(ValueError):
            casting(f, .9, [(0, .4, .3), (2, 0, .2)], GREY)

    def test_smooth_seam_excludes_adjoining_board(self):
        # The two faces of a fold share vertices along X. A flat
        # board touching that seam keeps its own face normal.
        tri = np.array([[[0., 0, 0], [1, 0, 0], [0, 1, 0]],
                        [[1., 0, 0], [0, 0, 0], [0, 0, 1]],
                        [[0., 0, 0], [0, 1, 0], [1, 0, 0]]])
        n = patch_normals(tri, [slice(0, 2)])
        np.testing.assert_allclose(n[0, 0], [0, .5**.5, .5**.5])
        np.testing.assert_allclose(n[0, 0], n[1, 1])
        np.testing.assert_allclose(n[2, 0], [0, 0, -1])


class Bake(unittest.TestCase):
    def test_places_write_finite_separate_layers(self):
        with tempfile.TemporaryDirectory() as name:
            out = Path(name)
            s = SimpleNamespace(out=out, config={})
            places(s)
            self.assertFalse(any(out.iterdir()))
            with (out/'plot.height').open('wb') as f:
                np.array([65, 81], '<u4').tofile(f)
                np.array([-32, -40, 1], '<f4').tofile(f)
                np.zeros((81, 65), '<f4').tofile(f)
            s.config['places'] = ['terrace', 'playhouse', 'slabs', 'kitchen']
            places(s)
            for place in s.config['places']:
                self.assertIn(f'place {place}', (out/'places.txt').read_text())
            self.assertIn('place digger', (out/'places.txt').read_text())
            self.assertNotIn('digger', s.config['places'])
            self.assertIn('solid ', (out/'places.txt').read_text())
            with (out/'places.rgb').open('rb') as f:
                w, h = np.fromfile(f, '<u4', 2)
                self.assertEqual(len(f.read()), 3*w*h)
            for layer in ('', '-roof', '-cloth', '-roof-cloth', '-summer'):
                with (out/f'places{layer}.mesh').open('rb') as f:
                    nv, ni = np.fromfile(f, '<u4', 2)
                    data = np.fromfile(f, '<f4', 9*nv).reshape(nv, 9)
                    ix = np.fromfile(f, '<u4')
                self.assertEqual(len(ix), ni)
                self.assertLess(ix.max(), nv)
                self.assertTrue(np.isfinite(data[:, :8]).all())
                self.assertTrue((data[:, 6:8] >= 0).all())
                self.assertTrue((data[:, 6:8] <= 1).all())
                norms = np.linalg.norm(data[:, 3:6], axis=1)
                np.testing.assert_allclose(norms, 1, atol=1e-5)

    def test_duplicate_and_unknown_study_fail(self):
        with tempfile.TemporaryDirectory() as d:
            s = SimpleNamespace(out=Path(d), config={'places': ['gate']*2})
            with self.assertRaises(ValueError):
                places(s)
            s.config['places'] = ['unknown']
            with self.assertRaisesRegex(ValueError, 'Unknown survey place'):
                places(s)
