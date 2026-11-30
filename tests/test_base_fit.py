"""The base mesh's bounded warp: band interpolation, the monotone height remap, symmetry and pose."""
import unittest

import numpy as np

from scripts import base_warp as bw

BODY, FACE = bw.body_params(), bw.face_params()
NEUTRAL = {**bw.defaults(BODY), **bw.defaults(FACE)}
GEOM = {'heights': np.array([bw.BAND_CM[name] for name in bw.BANDS]),
        'crotch_z': 90.0, 'arm_root_x': 20.0, 'armpit_z': 140.0,
        'axis_z': np.array([10., 50., 90.]), 'axis_x': np.array([6., 8., 10.]),
        'axis_y': np.zeros(3), 'arm_x': np.array([20., 60., 90.]), 'arm_y': np.zeros(3),
        'arm_z': np.full(3, 145.), 'shoulder': (18., 0., 145.), 'hip': (10., 90.), 'ankle': (6., 8.)}
ANCHORS = {'eye': np.array([[3.5, 10., 165.], [-3.5, 10., 165.]]),
           'mouth': np.array([[2.5, 9., 158.], [-2.5, 9., 158.]]),
           'jaw': np.array([[6., 5., 158.], [-6., 5., 158.]]),
           'cheek': np.array([[6.5, 7., 160.], [-6.5, 7., 160.]]),
           'nose': np.array([[0., 12., 161.]]), 'chin': np.array([[0., 9., 154.]]),
           'crown': np.array([[0., 0., 176.784]]), 'head': np.array([[0., 4., 165.]]),
           'vertex': np.array([[0., 4., 173.]])}
# A midline point, two mirrored body pairs, two mirrored hands and three mirrored facial pairs.
# The flank pair sits between two band nodes on purpose: on a node the neighbouring bands carry
# no influence at all, so a point there could not show that a band reaches its own neighbourhood.
CLOUD = np.array([[0., 5., 110.], [9., 2., 50.], [-9., 2., 50.], [14., 3., 107.], [-14., 3., 107.],
                  [70., 1.5, 143.], [-70., 1.5, 143.], [3.5, 11., 165.], [-3.5, 11., 165.],
                  [0., 12.5, 161.], [0., 9., 154.], [0., 1., 176.784],
                  [2.5, 9., 158.], [-2.5, 9., 158.]])


class BandTests(unittest.TestCase):
    def test_the_ramp_reproduces_each_band_value_and_holds_flat_past_the_ends(self):
        values = np.arange(len(bw.BANDS), dtype=float)
        exact = bw.ramp(GEOM['heights'], GEOM['heights'], values)
        np.testing.assert_allclose(exact, values)
        np.testing.assert_allclose(bw.ramp(np.array([-40., 400.]), GEOM['heights'], values),
                                   [values[0], values[-1]])

    def test_one_band_width_reaches_its_neighbours_and_no_further(self):
        waist = {**NEUTRAL, 'w/waist': .25}
        moved = bw.band_warp(CLOUD, GEOM, waist) - bw.band_warp(CLOUD, GEOM, NEUTRAL)
        self.assertGreater(moved[3, 0], .3)                           # the flank, hips to waist
        np.testing.assert_allclose(moved[1], 0., atol=1e-9)           # the calf, three bands away
        np.testing.assert_allclose(moved[11], 0., atol=1e-9)          # the crown

    def test_the_height_remap_stays_strictly_increasing_at_both_stretch_bounds(self):
        for extreme in ('lo', 'hi'):
            values = {**NEUTRAL, **{f'z/{n}': BODY[f'z/{n}'][extreme] * (-1) ** i
                                    for i, n in enumerate(bw.BANDS)}}
            mapped = bw.height_map(np.arange(0., 200., .25), GEOM, values)
            self.assertGreater(np.diff(mapped).min(), 0.0, extreme)

    def test_the_legs_scale_about_their_own_axis_rather_than_splaying_about_the_midline(self):
        narrow = bw.band_warp(CLOUD, GEOM, {**NEUTRAL, 'w/knee': -.2})
        # The calf pair sits 9 cm out with its own leg axis at 8 cm. Thinning the leg must take a
        # fifth of the 1 cm to that axis, not a fifth of the 9 cm to the midline, which would drag
        # the whole leg to about 7.2 cm and splay the stance instead.
        self.assertGreater(narrow[1, 0], 8.5)
        self.assertLess(narrow[1, 0], 9.0)
        self.assertAlmostEqual(narrow[2, 0], -narrow[1, 0], places=9)


# One excursion in every parameter family at once: bands, stretch, stance, girth, both poses and
# sided, midline, move and scale facial handles.
MIXED = {**NEUTRAL, 'w/hips': .18, 'd/waist': -.12, 'y/chest': 2.0, 'z/thigh': .2,
         'stance': 2.0, 'arm_thick': .15, 'arm_pitch': 52.0, 'arm_roll': -70.0, 'leg_adduct': 3.0,
         'eye_scale': .22, 'eye_sep': 1.1, 'mouth_width': .9, 'jaw_width': -.15,
         'nose_depth': 1.0, 'skull_taper': -.2}


class SymmetryTests(unittest.TestCase):
    def test_every_parameter_keeps_the_warp_mirror_symmetric(self):
        mirror = np.array([-1., 1., 1.])
        flipped = {name: centres * mirror for name, centres in ANCHORS.items()}
        warped = bw.apply(CLOUD, GEOM, ANCHORS, MIXED)
        np.testing.assert_allclose(bw.apply(CLOUD * mirror, GEOM, flipped, MIXED),
                                   warped * mirror, atol=1e-9)

    def test_a_sideways_handle_on_a_sided_anchor_moves_each_side_outward(self):
        wide = bw.face_warp(CLOUD, ANCHORS, {**NEUTRAL, 'mouth_width': 1.0}) - CLOUD
        # Each corner takes its own handle in full, less the 2.5% its 5 cm-away twin pulls back.
        self.assertAlmostEqual(wide[12, 0], 1.0, delta=.03)
        self.assertAlmostEqual(wide[13, 0], -wide[12, 0], places=9)
        np.testing.assert_allclose(wide[12, 1:], 0., atol=1e-9)

    def test_a_facial_handle_does_not_reach_the_far_side_of_the_head(self):
        moved = bw.face_warp(CLOUD, ANCHORS, {**NEUTRAL, 'nose_depth': 1.5}) - CLOUD
        self.assertGreater(moved[9, 1], 1.4)                          # the nose itself
        np.testing.assert_allclose(moved[11], 0., atol=5e-3)          # the crown, 16 cm away


class PoseTests(unittest.TestCase):
    def test_the_arm_roll_turns_the_palm_about_the_arms_own_axis_and_mirrors(self):
        # A point 2 cm below the arm axis is the palm side. A quarter turn must carry it to 2 cm
        # behind the axis without moving it along the arm, on both arms.
        palm = np.array([[70., 0., 143.], [-70., 0., 143.]])
        rolled = bw.arm_warp(palm, GEOM, {**NEUTRAL, 'arm_thick': 0., 'arm_roll': -90.}, np.zeros(3))
        np.testing.assert_allclose(rolled[:, 0], palm[:, 0])
        np.testing.assert_allclose(rolled[:, 1], [-2., -2.], atol=1e-9)
        np.testing.assert_allclose(rolled[:, 2], [145., 145.], atol=1e-9)

    def test_a_zero_weight_or_zero_angle_rotation_is_the_identity(self):
        np.testing.assert_allclose(bw.rotate(CLOUD, (18., 145.), 40., np.zeros(len(CLOUD))), CLOUD)
        np.testing.assert_allclose(bw.rotate(CLOUD, (18., 145.), 0., np.ones(len(CLOUD))), CLOUD)

    def test_negating_the_angle_restores_the_rest_pose_on_both_sides(self):
        weight = bw.arm_blend(CLOUD, GEOM)
        posed = bw.rotate(CLOUD, (18., 145.), 45., weight)
        np.testing.assert_allclose(bw.rotate(posed, (18., 145.), -45., weight), CLOUD, atol=1e-9)

    def test_the_pose_binds_its_weights_on_the_rest_mesh_not_the_warped_one(self):
        # A height remap that drops the arm below its own rest armpit gate must not switch the arm
        # off. Reading the weight off the warped point does exactly that, and silently: the fit
        # then sees no cost gradient in arm_pitch at all and leaves the arms wherever they started.
        squashed = {**NEUTRAL, **{f'z/{n}': -.2 for n in bw.BANDS}}
        dropped = bw.rest_shape(CLOUD, GEOM, squashed)[5, 2]
        self.assertLess(dropped, GEOM['armpit_z'] - 6.0)          # past the gate, so it must bind
        low = bw.apply(CLOUD, GEOM, ANCHORS, {**squashed, 'arm_pitch': 20.})
        high = bw.apply(CLOUD, GEOM, ANCHORS, {**squashed, 'arm_pitch': 70.})
        self.assertGreater(abs(low[5, 2] - high[5, 2]), 10.0)

    def test_arm_pitch_lowers_both_hands_and_leaves_the_torso_and_head_in_place(self):
        posed = bw.pose(CLOUD, CLOUD, GEOM, {**NEUTRAL, 'arm_pitch': 45., 'leg_adduct': 0.})
        for hand in (5, 6):
            self.assertLess(posed[hand, 2], 145.0 - 30.0)
            self.assertLess(abs(posed[hand, 0]), abs(CLOUD[hand, 0]))
        np.testing.assert_allclose(posed[[3, 4, 11]], CLOUD[[3, 4, 11]], atol=1e-9)

    def test_leg_adduct_draws_both_feet_inward_and_keeps_the_soles_level(self):
        posed = bw.pose(CLOUD, CLOUD, GEOM, {**NEUTRAL, 'arm_pitch': 0., 'leg_adduct': 4.})
        self.assertLess(posed[1, 0], CLOUD[1, 0])
        self.assertGreater(posed[2, 0], CLOUD[2, 0])
        flat = np.array([[6., -4., 0.], [6., 4., 0.]])
        sole = bw.pose(flat, flat, GEOM, {**NEUTRAL, 'arm_pitch': 0., 'leg_adduct': 4.})
        self.assertAlmostEqual(sole[0, 2], sole[1, 2], places=6)


class ParameterTests(unittest.TestCase):
    def test_the_ridge_rests_at_the_a_pose_default_and_pulls_away_from_the_source_t_pose(self):
        self.assertAlmostEqual(bw.ridge(BODY, bw.defaults(BODY), 40.), 0.0)
        self.assertGreater(bw.ridge(BODY, {**bw.defaults(BODY), 'arm_pitch': 0.}, 40.), 0.3)
        self.assertGreater(bw.ridge(BODY, {**bw.defaults(BODY), 'w/hips': .25}, 40.), 0.0)

    def test_every_bound_is_ordered_and_holds_its_own_default(self):
        for params in (BODY, FACE):
            for name, spec in params.items():
                self.assertLess(spec['lo'], spec['hi'], name)
                self.assertLessEqual(spec['lo'], bw.DEFAULTS.get(name, 0.0), name)
                self.assertLessEqual(bw.DEFAULTS.get(name, 0.0), spec['hi'], name)
        self.assertEqual(len(BODY), 4 * len(bw.BANDS) + 5)
        self.assertEqual(sorted(FACE), sorted(name for name, *_ in bw.FACE_HANDLES))

    def test_the_eyeballs_take_both_the_socket_handle_and_the_skull_band_scale(self):
        self.assertAlmostEqual(bw.eyeball_scale(GEOM, NEUTRAL, 165.0), 1.0)
        socket = bw.eyeball_scale(GEOM, {**NEUTRAL, 'eye_scale': .2}, 165.0)
        self.assertAlmostEqual(socket, 1.2)
        self.assertAlmostEqual(bw.eyeball_scale(GEOM, {**NEUTRAL, 'eye_scale': .2, 'w/chin': .1},
                                                154.24), 1.2 * 1.1)


if __name__ == '__main__':
    unittest.main()
