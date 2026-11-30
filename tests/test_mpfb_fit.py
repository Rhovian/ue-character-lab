"""Bounded MPFB parameters, the uncertainty-weighted objectives and the silhouette rasteriser."""
import unittest

import numpy as np

from scripts.mpfb_objective import (
    BODY_PARAMS,
    FACE_PARAMS,
    all_targets,
    at_bounds,
    band_sigma,
    body_cost,
    clip,
    default_values,
    duo,
    face_cost,
    macro,
    residuals,
    resolve,
    silhouette,
    solo,
)

PARAMS = dict([macro('weight', .2, .8), duo('hip-scale-horiz'), duo('leg-valgus', sided=True),
               duo('eye-trans', 'in/out', sided=True), solo('head-oval')])
REFERENCE = {'bands': {'front': {'waist': (16.0, .25)}},
             'landmarks': {'front': {'crotch': (90.0, .5)}, 'side': {'crotch': (89.0, 2.0)}}}
MEASURED = {'bands': {'front': {'waist': 16.5}}, 'landmarks': {'crotch': 91.0},
            'iou': {'front': .75, 'rear': .95}}


class ParameterTests(unittest.TestCase):
    def test_opposed_halves_split_on_the_sign_and_mirror_onto_both_sides(self):
        _, weights, _ = resolve(PARAMS, {**default_values(PARAMS), 'hip-scale-horiz': -.4,
                                         'leg-valgus': .6})
        self.assertEqual(weights['hip-scale-horiz-decr'], .4)
        self.assertEqual(weights['hip-scale-horiz-incr'], 0.)
        self.assertEqual(weights['l-leg-valgus-incr'], weights['r-leg-valgus-incr'], )
        self.assertEqual(weights['l-leg-valgus-incr'], .6)
        self.assertEqual(weights['l-leg-valgus-decr'], 0.)

    def test_a_shared_stem_keeps_one_parameter_per_opposed_pair(self):
        # 'eye-trans' moves up/down and in/out; both must survive as separately named parameters.
        self.assertIn('eye-trans-out', PARAMS)
        self.assertEqual(len(all_targets(PARAMS)), 11)  # 2 opposed + 2 sided pairs x 4 + 1 solo.
        for params in (BODY_PARAMS, FACE_PARAMS):
            self.assertNotIn('', params)
            self.assertTrue(all(spec['lo'] < spec['hi'] for spec in params.values()))

    def test_macros_poses_and_weights_are_separated_and_clipped_to_their_bounds(self):
        values = clip(PARAMS, {**default_values(PARAMS), 'weight': 1.4, 'head-oval': -.3})
        self.assertEqual(values['weight'], .8)
        self.assertEqual(values['head-oval'], 0.)
        macros, weights, poses = resolve(BODY_PARAMS, {**default_values(BODY_PARAMS), 'arm_pitch': 99})
        self.assertEqual(poses['arm_pitch'], BODY_PARAMS['arm_pitch']['hi'])
        self.assertEqual(macros['age'], .5)
        self.assertNotIn('arm_pitch', weights)

    def test_only_parameters_resting_on_a_bound_are_flagged(self):
        flagged = at_bounds(PARAMS, {'weight': .8, 'hip-scale-horiz': -1., 'leg-valgus': .5,
                                     'eye-trans-out': 0., 'head-oval': 0.})
        self.assertEqual(flagged, ['head-oval=+0.000@lo', 'hip-scale-horiz=-1.000@lo', 'weight=+0.800@hi'])


class ObjectiveTests(unittest.TestCase):
    def test_residuals_divide_each_miss_by_its_own_annotation_uncertainty(self):
        scored = residuals(MEASURED, REFERENCE)
        self.assertAlmostEqual(scored['front/waist'], 2.0)
        self.assertAlmostEqual(scored['front/crotch'], 2.0)
        self.assertAlmostEqual(scored['side/crotch'], 1.0)  # The looser side annotation pulls less.

    def test_body_cost_adds_the_silhouette_miss_of_every_view(self):
        self.assertAlmostEqual(body_cost(MEASURED, REFERENCE, iou_weight=100.), 9.0 + 25. + 5.)
        with_ridge = body_cost(MEASURED, REFERENCE, PARAMS, {**default_values(PARAMS),
                                                             'hip-scale-horiz': 1.}, iou_weight=100.)
        self.assertAlmostEqual(with_ridge - 39.0, 40. * .25)

    def test_face_cost_scales_each_plate_landmark_by_that_plate_uncertainty(self):
        measured = {'plates': {'bald-head': {'nose': (.3, -.4)}}, 'iou': {'bald-head': .9}}
        reference = {'plates': {'bald-head': {'nose': (.1, .2)}}}
        self.assertAlmostEqual(face_cost(measured, reference, iou_weight=10.), 9. + 4. + 1.)

    def test_band_sigma_follows_the_plate_scale_and_halves_for_paired_legs(self):
        self.assertAlmostEqual(band_sigma(.1, 1) / band_sigma(.1, 2), 2.0)
        self.assertAlmostEqual(band_sigma(.2, 1), 2 * band_sigma(.1, 1))


class SilhouetteTests(unittest.TestCase):
    CUBE = np.array([[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0],
                     [0, 0, 1], [1, 0, 1], [1, 1, 1], [0, 1, 1]], float) * 4 + 2
    TRIS = np.array([t for a, b, c, d in ((0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4),
                                          (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7))
                     for t in ((a, b, c), (a, c, d))])

    def test_a_flat_polygon_fills_the_pixels_its_edges_enclose(self):
        corners = np.array([4., 8., 8., 4.]), np.array([4., 4., 8., 8.])
        filled = silhouette(*corners, np.array([[0, 1, 2], [0, 2, 3]]), (12, 12))
        self.assertEqual(filled.sum(), 16)
        self.assertTrue(filled[4:8, 4:8].all())

    def test_a_closed_solid_fills_its_outline_rather_than_cancelling_to_nothing(self):
        # Back faces wind against front faces, so only the camera-facing half may be rasterised.
        filled = silhouette(self.CUBE[:, 0], self.CUBE[:, 2], self.TRIS, (10, 10))
        self.assertEqual(filled.sum(), 16)
        self.assertTrue(filled[2:6, 2:6].all())

    def test_the_outline_is_the_same_whichever_way_the_projection_is_mirrored(self):
        mirrored = silhouette(10 - self.CUBE[:, 0], self.CUBE[:, 2], self.TRIS, (10, 10))
        np.testing.assert_array_equal(mirrored, silhouette(self.CUBE[:, 0], self.CUBE[:, 2],
                                                           self.TRIS, (10, 10))[:, ::-1])


if __name__ == '__main__':
    unittest.main()
