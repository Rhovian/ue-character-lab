"""Silhouette endpoints and scale guarantees (no Blender/editor required)."""
import json
import unittest
from pathlib import Path

import numpy as np

from scripts.blender_reference import DEFAULT_HEIGHT_CM, detect_bounds, height_at
from scripts.reference_geometry import face_errors, fit_face, scalp_rows


class ReferenceTests(unittest.TestCase):
    def test_bounds_follow_figure_not_frame_or_corner_caption(self):
        image = np.full((100, 60, 3), .8)
        image[7:93, 22:38] = .2
        image[98:, :19] = 0
        image[0, 28] = 0  # Isolated noise is not the head.
        self.assertEqual(detect_bounds(image), (7, 92))
        image[7:11] = .8  # Moving the silhouette must change the detected top.
        self.assertEqual(detect_bounds(image), (11, 92))

    def test_blank_reference_rejected(self):
        with self.assertRaisesRegex(ValueError, 'silhouette'):
            detect_bounds(np.ones((100, 60, 3)))

    def test_scale_uses_silhouette_span_and_operator_height(self):
        height = DEFAULT_HEIGHT_CM / 100
        self.assertEqual(DEFAULT_HEIGHT_CM, 176.784)
        self.assertEqual(height_at(17, 17, 117, height), height)
        self.assertEqual(height_at(117, 17, 117, height), 0)
        self.assertAlmostEqual(height_at(67, 17, 117, height), height / 2)
        self.assertAlmostEqual(height_at(67, 17, 117, 2), 1)

    def test_scalp_transfer_uses_bald_anatomy_not_body_hair(self):
        manifest = json.loads((Path(__file__).resolve().parents[1] / 'references/manifest.json').read_text())
        scalps = scalp_rows(manifest)
        self.assertAlmostEqual(scalps['front'], 47.87603305785123)
        self.assertAlmostEqual(scalps['side'], 37.79889807162536)
        self.assertAlmostEqual(scalps['rear'], scalps['front'])
        manifest['head_details']['bald-head']['facial_xy']['scalp'][1] += 10
        self.assertGreater(scalp_rows(manifest)['front'], scalps['front'])

    def test_face_fit_preserves_shape_and_reports_unfitted_error(self):
        detail = {'eye': [20, 100], 'chin': [28, 300], 'nose': [10, 180], 'ear': [70, 150]}
        body = {'eye': [35, 5], 'chin': [34, 55], 'nose': [32, 26], 'ear': [48, 20]}
        scale, offset = fit_face(detail, body)
        self.assertEqual(scale, .25)
        np.testing.assert_equal(offset, [30, -20])
        errors = face_errors(detail, body, scale, offset, .01)
        self.assertEqual(errors['eye']['distance_cm'], 0)
        self.assertEqual(errors['chin']['dz_cm'], 0)
        self.assertEqual(errors['chin']['dx_cm'], 3)
        self.assertAlmostEqual(errors['nose']['distance_cm'], np.hypot(.5, 1))
        mirrored = face_errors(detail, body, scale, offset, .01, mirror=True)
        self.assertEqual(mirrored['chin']['dx_cm'], -3)
        self.assertEqual(mirrored['nose']['dz_cm'], errors['nose']['dz_cm'])

    def test_invalid_scale_rejected(self):
        for top, sole, height in [(10, 10, 1), (11, 10, 1), (0, 10, 0), (0, 10, -1)]:
            with self.subTest(top=top, sole=sole, height=height), self.assertRaises(ValueError):
                height_at(0, top, sole, height)


if __name__ == '__main__':
    unittest.main()
