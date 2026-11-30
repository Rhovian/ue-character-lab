"""Joint mapping and the UE skin-weight cleanup."""
import unittest

import numpy as np

from scripts import rig_fit as rf


class MappingTests(unittest.TestCase):
    def test_similarity_recovers_a_known_scale_rotation_and_translation(self):
        angle = np.radians(37.0)
        rotation = np.array([[np.cos(angle), -np.sin(angle), 0.], [np.sin(angle), np.cos(angle), 0.],
                             [0., 0., 1.]])
        source = np.array([[1., 0., 0.], [0., 4., 1.], [-2., 1., 3.]])
        target = (1.6 * rotation @ source.T).T + np.array([5., -2., 7.])
        scale, found, shift = rf.similarity(source, target)
        self.assertAlmostEqual(scale, 1.6, places=6)
        np.testing.assert_allclose(found, rotation, atol=1e-6)
        np.testing.assert_allclose((scale * found @ source.T).T + shift, target, atol=1e-6)

    def test_similarity_never_returns_a_reflection(self):
        # Three mirrored points could be matched by a flip, which would turn the hand inside out.
        source = np.array([[1., 0., 0.], [0., 2., 0.], [0., 0., 3.]])
        _, rotation, _ = rf.similarity(source, source * [-1., 1., 1.])
        self.assertAlmostEqual(float(np.linalg.det(rotation)), 1.0, places=6)

    def test_remap_is_piecewise_linear_through_its_landmark_pairs(self):
        pairs = [(0., 0.), (86.2, 97.5), (180.1, 176.8)]
        np.testing.assert_allclose(rf.remap(np.array([0., 86.2, 180.1]), pairs), [0., 97.5, 176.8])
        self.assertAlmostEqual(float(rf.remap(np.array([43.1]), pairs)[0]), 48.75, places=6)
        # Quinn's crotch is 0.479 of his height and hers is 0.551 of hers, so the map is not a
        # single scale: a point halfway up him must not land halfway up her.
        self.assertGreater(float(rf.remap(np.array([90.05]), pairs)[0]), 90.05 * 176.8 / 180.1)

    def test_recentre_moves_a_joint_onto_the_depth_centre_of_its_own_slab(self):
        shell = np.array([[1., 4., 50.], [1., -2., 50.], [-1., 4., 50.], [-1., -2., 50.],
                          [0., 0., 90.]])
        moved = rf.recentre(np.array([0., 9., 50.]), shell, 0)
        self.assertAlmostEqual(moved[1], 1.0)
        self.assertAlmostEqual(moved[0], 0.0)      # a spine joint holds the symmetry plane
        self.assertAlmostEqual(moved[2], 50.0)     # and never changes height

    def test_recentre_leaves_a_joint_alone_when_the_slab_is_too_thin_to_trust(self):
        joint = np.array([0., 9., 50.])
        np.testing.assert_allclose(rf.recentre(joint, np.array([[0., 0., 50.]]), 0), joint)


WEIGHTS = {0: {'a': .4, 'b': .3, 'c': .2, 'd': .08, 'e': .02},
           1: {'ik_hand_l': .5, 'hand_l': .5}}


class AxisTests(unittest.TestCase):
    # A 6 cm length of 2 cm-radius limb running along x, centred on (y, z) = (3, 50).
    RING = np.array([[x, 3 + 2 * np.cos(t), 50 + 2 * np.sin(t)]
                     for x in np.arange(-3.0, 3.01, .5)
                     for t in np.linspace(0, 2 * np.pi, 16, endpoint=False)])

    def test_a_joint_beside_the_limb_is_pulled_onto_its_axis_by_iterating(self):
        # One pass only sees the near side of the surface ring and lands short of the axis, which
        # is why the caller iterates. Two are enough here; the caller runs three.
        start = np.array([0., 6.5, 53.])
        once = rf.axis_centre(self.RING, start, [1., 0., 0.], 4.5, 3.0)
        self.assertLess(np.linalg.norm(once[1:] - [3., 50.]), np.linalg.norm(start[1:] - [3., 50.]) / 2)
        moved = once
        for _ in range(2):
            moved = rf.axis_centre(self.RING, moved, [1., 0., 0.], 4.5, 3.0)
        np.testing.assert_allclose(moved[1:], [3., 50.], atol=.05)

    def test_recentring_never_slides_the_joint_along_the_limb(self):
        moved = rf.axis_centre(self.RING, np.array([1.5, 6.5, 53.]), [1., 0., 0.], 4.5, 3.0)
        self.assertAlmostEqual(moved[0], 1.5, places=6)

    def test_the_radius_keeps_a_finger_joint_off_the_neighbouring_finger(self):
        neighbour = self.RING + [0., 5., 0.]
        both = np.vstack([self.RING, neighbour])
        tight = rf.axis_centre(both, np.array([0., 3.4, 50.]), [1., 0., 0.], 2.6, 1.5)
        self.assertAlmostEqual(tight[1], 3.0, delta=.3)
        # With a radius wide enough to see both, the centre lands between them, which is the
        # failure this guards against.
        wide = rf.axis_centre(both, np.array([0., 3.4, 50.]), [1., 0., 0.], 9.0, 1.5)
        self.assertGreater(wide[1], 4.5)

    def test_too_few_surface_points_leaves_the_joint_untouched(self):
        joint = np.array([0., 6.5, 53.])
        np.testing.assert_allclose(rf.axis_centre(np.zeros((2, 3)), joint, [1., 0., 0.], 1., 1.), joint)


class FingerTests(unittest.TestCase):
    # Two parallel 0.5 cm-radius tubes 1.4 cm apart, ringed every 1 cm along x: two fingers.
    @staticmethod
    def tube(offset_y):
        return np.array([[x, offset_y + .5 * np.cos(t), .5 * np.sin(t)]
                         for x in np.arange(0.0, 6.01, 1.0)
                         for t in np.linspace(0, 2 * np.pi, 12, endpoint=False)])

    def test_each_point_is_assigned_to_the_finger_it_actually_belongs_to(self):
        first, second = self.tube(0.0), self.tube(1.4)
        chains = [[np.array([0., 0., 0.]), np.array([6., 0., 0.])],
                  [np.array([0., 1.4, 0.]), np.array([6., 1.4, 0.])]]
        owner, distance = rf.nearest_chain(np.vstack([first, second]), chains)
        self.assertTrue((owner[:len(first)] == 0).all())
        self.assertTrue((owner[len(first):] == 1).all())
        np.testing.assert_allclose(distance, .5, atol=1e-9)

    def test_clusters_split_on_gaps_and_report_each_run_s_mean(self):
        np.testing.assert_allclose(rf.clusters(np.array([1.0, 1.1, 5.0, 5.2, 5.1]), .3), [1.05, 5.1])
        self.assertEqual(rf.clusters(np.array([]), .3), [])

    def test_ring_offset_finds_the_nearest_crease_and_ignores_distant_ones(self):
        points = self.tube(0.0)
        # A joint 0.3 cm past the ring at x=3 must be told to slide back by 0.3.
        self.assertAlmostEqual(rf.ring_offset(points, np.array([3.3, 0., 0.]), [1., 0., 0.]), -.3, places=6)
        # With no ring inside reach the joint is left where it is.
        self.assertEqual(rf.ring_offset(points, np.array([3.5, 0., 0.]), [1., 0., 0.], reach=.2), 0.0)

    def test_centring_offset_measures_across_the_limb_only(self):
        points = self.tube(0.0)
        self.assertAlmostEqual(rf.centring_offset(points, np.array([3., 0., 0.]), [1., 0., 0.]), 0.0, places=6)
        self.assertAlmostEqual(rf.centring_offset(points, np.array([3., .4, 0.]), [1., 0., 0.]), .4, places=6)
        # Sliding along the limb does not count as being off centre.
        self.assertAlmostEqual(rf.centring_offset(points, np.array([3.2, 0., 0.]), [1., 0., 0.]), 0.0, places=6)

    def test_the_radius_stops_the_metric_reading_the_finger_next_door(self):
        both = np.vstack([self.tube(0.0), self.tube(1.4)])
        tight = rf.centring_offset(both, np.array([3., 0., 0.]), [1., 0., 0.], radius=.8)
        self.assertAlmostEqual(tight, 0.0, places=6)
        self.assertGreater(rf.centring_offset(both, np.array([3., 0., 0.]), [1., 0., 0.], radius=4.0), .5)


KNOTS = [0.0, 3.0, 5.5, 7.5]


class ChainWeightTests(unittest.TestCase):
    def test_arc_reports_distance_along_the_chain_and_to_it(self):
        chain = [np.array([0., 0., 0.]), np.array([3., 0., 0.]), np.array([3., 4., 0.])]
        arc, gap = rf.chain_arc(np.array([[1., .5, 0.], [3., 2., 1.]]), chain)
        np.testing.assert_allclose(arc, [1., 5.])
        np.testing.assert_allclose(gap, [.5, 1.])

    def test_a_point_inside_a_segment_belongs_wholly_to_that_segment_s_bone(self):
        weights = rf.chain_weights(np.array([1.5, 4.0, 6.5]), KNOTS, blend=.35)
        np.testing.assert_allclose(weights, np.eye(3), atol=1e-9)

    def test_a_joint_is_shared_half_and_half_and_nothing_else_reaches_it(self):
        weights = rf.chain_weights(np.array([3.0, 5.5]), KNOTS, blend=.35)
        np.testing.assert_allclose(weights[0], [.5, .5, 0.], atol=1e-9)
        np.testing.assert_allclose(weights[1], [0., .5, .5], atol=1e-9)

    def test_weights_sum_to_one_along_the_chain_and_to_zero_past_its_ends(self):
        blend = .35
        # Open interval: at exactly -blend the first ramp is still zero.
        inside = np.linspace(-blend, KNOTS[-1] + blend, 99)[1:-1]
        np.testing.assert_allclose(rf.chain_weights(inside, KNOTS, blend).sum(axis=1), 1.0)
        # Beyond the ends there is nothing to assign, and zero says so rather than quietly
        # handing the vertex to the nearest bone.
        outside = np.array([-1.0, KNOTS[-1] + 1.0])
        np.testing.assert_allclose(rf.chain_weights(outside, KNOTS, blend).sum(axis=1), 0.0)

    def test_a_narrow_blend_shares_less_of_each_segment_than_a_wide_one(self):
        # The share band is what linear blend skinning collapses, so its width is the whole
        # reason a flexed finger segment keeps or loses its thickness.
        arc = np.array([2.5])
        self.assertAlmostEqual(rf.chain_weights(arc, KNOTS, blend=.35)[0, 0], 1.0)
        self.assertLess(rf.chain_weights(arc, KNOTS, blend=1.2)[0, 0], 1.0)


class WeightTests(unittest.TestCase):
    def test_only_the_four_strongest_influences_survive_and_they_sum_to_one(self):
        out = rf.normalise_weights(WEIGHTS)
        self.assertEqual(sorted(out[0]), ['a', 'b', 'c', 'd'])
        self.assertAlmostEqual(sum(out[0].values()), 1.0)
        self.assertAlmostEqual(out[0]['a'] / out[0]['b'], 4 / 3)

    def test_a_mirrored_pair_is_capped_as_a_unit_so_a_midline_vertex_stays_symmetric(self):
        # A vertex on the symmetry plane is its own mirror, so it carries both thighs at equal
        # weight. Dropping one of them to fit the cap is what breaks symmetry at the crotch.
        midline = {0: {'pelvis': .30, 'spine_01': .28, 'thigh_l': .21, 'thigh_r': .21}}
        out = rf.normalise_weights({0: {**midline[0], 'spine_02': .26}})[0]
        self.assertEqual(out.get('thigh_l'), out.get('thigh_r'))
        self.assertLessEqual(len(out), rf.MAX_INFLUENCES)
        self.assertAlmostEqual(sum(out.values()), 1.0)

    def test_a_single_leftover_slot_is_still_filled_by_a_weaker_unpaired_bone(self):
        out = rf.normalise_weights({0: {'spine_01': .5, 'thigh_l': .2, 'thigh_r': .2,
                                        'pelvis': .09, 'spine_02': .01}})[0]
        self.assertEqual(sorted(out), ['pelvis', 'spine_01', 'thigh_l', 'thigh_r'])

    def test_ue_driven_bones_are_stripped_before_the_weights_are_renormalised(self):
        stripped = rf.strip_bones(WEIGHTS, rf.IK_BONES)
        self.assertEqual(stripped[1], {'hand_l': .5})
        self.assertAlmostEqual(rf.normalise_weights(stripped)[1]['hand_l'], 1.0)

    def test_symmetrise_averages_a_vertex_with_its_mirror_and_swaps_the_side_suffix(self):
        points = np.array([[2., 0., 100.], [-2., 0., 100.]])
        out = rf.symmetrise({0: {'upperarm_l': 1.0}, 1: {'upperarm_r': .6, 'spine_01': .4}}, points)
        self.assertAlmostEqual(out[0]['upperarm_l'], .8)
        self.assertAlmostEqual(out[0]['spine_01'], .2)
        self.assertAlmostEqual(out[1]['upperarm_r'], .8)
        self.assertAlmostEqual(out[1]['spine_01'], .2)

    def test_a_vertex_with_no_mirror_partner_keeps_its_own_weights(self):
        points = np.array([[2., 0., 100.], [9., 0., 100.]])
        out = rf.symmetrise({0: {'thumb_01_l': 1.0}, 1: {'thumb_01_r': 1.0}}, points)
        self.assertEqual(out[0], {'thumb_01_l': 1.0})

    def test_mirror_name_swaps_only_a_side_suffix(self):
        self.assertEqual(rf.mirror_name('upperarm_l'), 'upperarm_r')
        self.assertEqual(rf.mirror_name('index_03_r'), 'index_03_l')
        self.assertEqual(rf.mirror_name('spine_01'), 'spine_01')
        self.assertEqual(rf.mirror_name('pelvis'), 'pelvis')


class CapsuleTests(unittest.TestCase):
    """The guard that keeps the side ribcage off the arm bones."""

    SHOULDER, ELBOW = np.array([16., 0., 143.]), np.array([26., 0., 117.])

    def share(self, *points, radii=(6., 4.5), blend=4.):
        return rf.capsule_share(np.array(points, float), self.SHOULDER, self.ELBOW, radii, blend)

    def test_a_point_on_the_bone_line_belongs_wholly_to_the_limb(self):
        middle = (self.SHOULDER + self.ELBOW) / 2
        self.assertAlmostEqual(self.share(middle)[0], 1.0)

    def test_a_rib_ten_centimetres_medial_of_the_shoulder_belongs_to_the_torso(self):
        # The vertex the operator saw collapse: 11 cm in from the joint, level with the bust.
        self.assertAlmostEqual(self.share([5., 0., 137.])[0], 0.0)

    def test_the_fold_just_outside_the_armpit_is_shared_rather_than_cut(self):
        self.assertGreater(self.share([11.7, 1., 137.])[0], .2)

    def test_the_limbs_own_surface_keeps_everything_and_the_hand_over_is_outside_it(self):
        # A vertex on the arm itself must not be thinned: that tears the skin at the armpit,
        # where one vertex follows the arm and the next one over does not.
        axis = (self.ELBOW - self.SHOULDER) / np.linalg.norm(self.ELBOW - self.SHOULDER)
        side = np.cross(axis, [0., 1., 0.])
        middle, radius = (self.SHOULDER + self.ELBOW) / 2, (6. + 4.5) / 2
        self.assertAlmostEqual(self.share(middle + side * radius)[0], 1.0)
        self.assertAlmostEqual(self.share(middle + side * (radius + 2.))[0], 0.5)
        self.assertAlmostEqual(self.share(middle + side * (radius + 4.))[0], 0.0)

    def test_the_radius_tapers_from_the_shoulder_to_the_elbow(self):
        offset = np.array([0., 7., 0.])
        self.assertGreater(self.share(self.SHOULDER + offset)[0],
                           self.share(self.ELBOW + offset)[0])

    def test_the_shoulder_end_is_a_cap_so_the_deltoid_above_the_joint_stays_on_the_arm(self):
        self.assertAlmostEqual(self.share(self.SHOULDER + [0., 0., 6.])[0], 1.0)
        self.assertAlmostEqual(self.share(self.SHOULDER + [0., 0., 10.1])[0], 0.0)

    def test_the_radius_is_fitted_from_the_vertices_the_limb_owns(self):
        along = np.tile(np.linspace(0., 26., 40), 2)
        perp = np.concatenate([np.full(40, 1.0), 6. - along[:40] * (1.5 / 26.)])
        owned = np.concatenate([np.zeros(40, bool), np.ones(40, bool)])
        start, end = rf.limb_radius(along, perp, owned, 26.0)
        # A band's 90th percentile sits at its thick end, so the fit reads a tenth high.
        self.assertAlmostEqual(start, 6.0, delta=.2)
        self.assertAlmostEqual(end, 4.5, delta=.2)

    def test_too_few_owned_vertices_fall_back_to_one_radius_rather_than_a_wild_fit(self):
        along, perp = np.array([1., 2.]), np.array([3., 5.])
        start, end = rf.limb_radius(along, perp, np.ones(2, bool), 26.0)
        self.assertEqual(start, end)
        self.assertGreater(start, 4.0)


class PoseTests(unittest.TestCase):
    """Reading the in-game pose, and telling proportion apart from pose."""

    def entry(self, xyzw, translation):
        return {'component_rotation_xyzw': xyzw, 'component_translation': translation}

    def test_an_unrotated_ue_bone_comes_back_unrotated_in_blender(self):
        rotation, head = rf.ue_pose_target(self.entry([0., 0., 0., 1.], [3., 4., 100.]))
        np.testing.assert_allclose(rotation, np.eye(3), atol=1e-12)
        # UE's component space has her facing +Y and Blender's has her facing -Y.
        np.testing.assert_allclose(head, [3., -4., 100.])

    def test_the_two_reflections_leave_a_proper_rotation(self):
        turn = np.sin(np.pi / 8)
        rotation, _ = rf.ue_pose_target(self.entry([0., 0., turn, np.cos(np.pi / 8)], [0., 0., 0.]))
        self.assertAlmostEqual(float(np.linalg.det(rotation)), 1.0)
        np.testing.assert_allclose(rotation @ rotation.T, np.eye(3), atol=1e-12)

    def test_a_ue_yaw_arrives_as_the_same_turn_seen_from_blenders_side(self):
        # 90 degrees about up in UE takes her facing from +Y to -X. Blender's facing is -Y, and
        # the handedness flip reverses the sense of the turn, so it must land on the same -X.
        rotation, _ = rf.ue_pose_target(
            self.entry([0., 0., np.sin(np.pi / 4), np.cos(np.pi / 4)], [0., 0., 0.]))
        np.testing.assert_allclose(rotation @ [0., -1., 0.], [-1., 0., 0.], atol=1e-12)

    def test_a_moved_and_turned_body_is_recognised_as_the_same_body(self):
        rng = np.random.default_rng(4)
        rest = rng.normal(size=(40, 3)) * [10., 7., 20.]
        turn = np.array([[np.cos(.3), -np.sin(.3), 0.], [np.sin(.3), np.cos(.3), 0.], [0., 0., 1.]])
        posed = rest @ turn.T + [12., -3., 4.]
        _, gap = rf.aligned(rest, posed)
        self.assertLess(gap.max(), 1e-9)

    def test_a_squeezed_body_is_not_hidden_by_the_fit(self):
        rng = np.random.default_rng(5)
        rest = rng.normal(size=(40, 3)) * [10., 7., 20.]
        _, gap = rf.aligned(rest, rest * [.9, 1., 1.])
        self.assertGreater(gap.max(), 1.0)

    def test_a_mirrored_body_is_reported_as_a_misfit_rather_than_matched(self):
        rng = np.random.default_rng(6)
        rest = rng.normal(size=(40, 3)) * [10., 7., 20.]
        rotation, _, _ = rf.rigid_fit(rest, rest * [1., 1., -1.])
        self.assertAlmostEqual(float(np.linalg.det(rotation)), 1.0)

    def test_the_limb_may_be_held_back_from_reaching_past_its_own_joint(self):
        start, end = np.array([10., 0., 100.]), np.array([10., 0., 60.])
        above = np.array([[10., 0., 103.]])
        self.assertAlmostEqual(
            float(rf.capsule_share(above, start, end, (11., 6.), 4.)[0]), 1.0)
        self.assertAlmostEqual(
            float(rf.capsule_share(above, start, end, (11., 6.), 4., overhang=1.)[0]), .5)

    def test_capping_a_bone_hands_the_excess_to_the_bones_the_vertex_shares_with(self):
        weights, capped = rf.cap_influence({0: {'clavicle_l': .9, 'spine_05': .08, 'spine_04': .02}},
                                           'clavicle_l', .45, ('spine_05', 'spine_04'))
        self.assertEqual(capped, 1)
        self.assertAlmostEqual(weights[0]['clavicle_l'], .45)
        self.assertAlmostEqual(sum(weights[0].values()), 1.0)
        self.assertGreater(weights[0]['spine_05'], weights[0]['spine_04'])

    def test_a_vertex_under_the_ceiling_is_left_alone(self):
        weights, capped = rf.cap_influence({0: {'clavicle_l': .4, 'spine_05': .6}},
                                           'clavicle_l', .45, ('spine_05',))
        self.assertEqual(capped, 0)
        self.assertAlmostEqual(weights[0]['clavicle_l'], .4)

    def test_a_vertex_with_none_of_the_takers_splits_the_excess_between_them(self):
        weights, _ = rf.cap_influence({0: {'clavicle_l': 1.0}}, 'clavicle_l', .5,
                                      ('spine_05', 'spine_04'))
        self.assertAlmostEqual(weights[0]['spine_05'], .25)
        self.assertAlmostEqual(weights[0]['spine_04'], .25)


class ShoulderLineTests(unittest.TestCase):
    """The two numbers that tell a sloped shoulder from a shelf."""

    def cloud(self, heights):
        """A surface whose top sits at the given height at each of the slope's stations."""
        points = []
        for fraction, height in zip((-.6, -.3, 0., .3, .6), heights):
            for depth in (-2., 0., 2.):
                points.append([fraction * 13.0, depth, height])
                points.append([fraction * 13.0, depth, height - 3.0])
        return np.array(points)

    def test_the_slope_line_follows_the_top_of_the_surface(self):
        self.assertEqual(rf.shoulder_slope(self.cloud([6., 7., 6., 4., 1.])),
                         [6.0, 7.0, 6.0, 4.0, 1.0])

    def test_a_station_with_no_surface_reads_as_missing_rather_than_zero(self):
        cloud = self.cloud([6., 7., 6., 4., 1.])
        self.assertIsNone(rf.shoulder_slope(cloud[np.abs(cloud[:, 0] - 7.8) > .1])[-1])

    def test_the_deltoid_station_is_measured_from_the_clavicle_root_on_either_side(self):
        clavicle = np.array([1.16, -0.44, 142.32])
        surface = np.array([[22.0, -0.44, 146.1], [-22.0, -0.44, 144.6], [0.0, 0.0, 150.0]])
        self.assertAlmostEqual(rf.deltoid_top(surface, clavicle, 'l'), 3.78)
        self.assertAlmostEqual(rf.deltoid_top(surface, clavicle, 'r'), 2.28)

    def test_a_deltoid_that_has_dropped_out_of_the_band_is_not_reported_as_present(self):
        clavicle = np.array([1.16, -0.44, 142.32])
        self.assertIsNone(rf.deltoid_top(np.array([[22.0, -0.44, 120.0]]), clavicle, 'l'))


class BakeTests(unittest.TestCase):
    """The weights that carry her into the A-pose, which deform the mesh for good."""

    def test_a_rib_with_a_fraction_of_arm_weight_is_not_given_to_the_arm(self):
        # The lats held a fifth to a half of the arm; that fraction is what pinched them.
        np.testing.assert_allclose(rf.bake_share(np.array([.2, .35, .5]), np.zeros(3)),
                                   [0., 0., .375])

    def test_the_hand_is_kept_even_though_it_is_far_from_the_upper_arms_capsule(self):
        self.assertAlmostEqual(float(rf.bake_share(np.array([1.0]), np.zeros(1))[0]), 1.0)

    def test_the_capsule_can_claim_a_vertex_the_weights_are_unsure_about(self):
        self.assertAlmostEqual(float(rf.bake_share(np.array([.3]), np.array([.8]))[0]), .8)

    def test_a_pinned_vertex_is_held_entirely_by_a_bone_the_bake_never_turns(self):
        out = rf.pin_weights({0: {'upperarm_l': .4, 'spine_04': .6}}, np.array([0.0]),
                             ('upperarm_l',), 'spine_05')
        self.assertEqual(out[0], {'spine_05': 1.0})

    def test_an_arm_vertex_keeps_its_own_chain_renormalised(self):
        out = rf.pin_weights({0: {'lowerarm_l': .3, 'hand_l': .1, 'spine_04': .6}},
                             np.array([1.0]), ('lowerarm_l', 'hand_l'), 'spine_05')
        self.assertAlmostEqual(out[0]['lowerarm_l'], .75)
        self.assertAlmostEqual(out[0]['hand_l'], .25)
        self.assertNotIn('spine_05', out[0])

    def test_the_blend_band_splits_between_the_arm_and_the_pin(self):
        out = rf.pin_weights({0: {'upperarm_l': .8, 'clavicle_l': .2}}, np.array([.5]),
                             ('upperarm_l',), 'spine_05')
        self.assertAlmostEqual(out[0]['upperarm_l'], .5)
        self.assertAlmostEqual(out[0]['spine_05'], .5)

    def test_smoothing_spreads_a_step_without_leaving_the_ribs_holding_a_trace(self):
        neighbours = [[1], [0, 2], [1, 3], [2, 4], [3, 5], [4]]
        out = rf.smooth_field(np.array([0., 0., 0., 1., 1., 1.]), neighbours, rounds=2,
                              strength=.5, floor=.03)
        self.assertEqual(out[0], 0.0)
        self.assertGreater(out[2], 0.03)
        self.assertLess(out[2], out[3])

    def test_band_half_widths_read_each_side_of_a_slab(self):
        points = np.array([[8., 0., 120.], [-11., 0., 121.], [3., 0., 200.], [0., 0., 120.5],
                           [-2., 0., 121.5]])
        self.assertEqual(rf.band_half_widths(points, 119.0, 122.0), (8.0, 11.0))
        # A band too sparse to mean anything declines rather than reporting one stray vertex.
        self.assertEqual(rf.band_half_widths(points, 150.0, 160.0), (None, None))


class CorrectiveTests(unittest.TestCase):
    """The two pieces of maths the pose-driven shoulder shape is built from."""

    def test_the_profile_reads_the_widest_point_at_each_station(self):
        origin = np.array([1.0, 0.0, 142.0])
        points = np.array([[8., 0., 148.], [11., 0., 142.], [3., 0., 142.3], [-12., 0., 142.]])
        out = rf.station_profile(points, origin, [6.0, 0.0], 'l')
        np.testing.assert_allclose(out, [8.0, 11.0])

    def test_a_station_with_nothing_in_it_reads_as_missing_not_as_zero(self):
        origin = np.array([1.0, 0.0, 142.0])
        out = rf.station_profile(np.array([[8., 0., 148.]]), origin, [6.0, -20.0], 'l')
        self.assertTrue(np.isnan(out[1]))

    def test_the_far_side_is_read_as_its_own_positive_half_width(self):
        origin = np.array([-1.0, 0.0, 142.0])
        out = rf.station_profile(np.array([[-9.5, 0., 142.]]), origin, [0.0], 'r')
        np.testing.assert_allclose(out, [9.5])

    def test_depth_keeps_the_back_out_of_a_profile_taken_at_the_front(self):
        origin = np.array([0.0, 0.0, 142.0])
        points = np.array([[8., 0., 142.], [14., 20., 142.]])
        np.testing.assert_allclose(rf.station_profile(points, origin, [0.0], 'l', depth=9.0), [8.0])

    def test_a_shape_measured_in_a_pose_comes_back_to_the_bind_frame(self):
        turn = np.array([[0., -1., 0.], [1., 0., 0.], [0., 0., 1.]])     # 90 degrees about up
        bind = rf.inverse_skin(np.array([[0., 1., 0.]]), np.array([turn]))
        np.testing.assert_allclose(bind, [[1., 0., 0.]], atol=1e-12)

    def test_and_skinning_it_again_returns_what_was_asked_for(self):
        rng = np.random.default_rng(11)
        angles = rng.normal(size=4)
        matrices = np.array([[[np.cos(a), -np.sin(a), 0.], [np.sin(a), np.cos(a), 0.],
                              [0., 0., 1.]] for a in angles])
        wanted = rng.normal(size=(4, 3))
        bind = rf.inverse_skin(wanted, matrices)
        np.testing.assert_allclose(np.einsum('vij,vj->vi', matrices, bind), wanted, atol=1e-12)

    def test_an_unposed_vertex_keeps_its_delta_unchanged(self):
        delta = np.array([[0.3, -0.2, 0.1]])
        np.testing.assert_allclose(rf.inverse_skin(delta, np.array([np.eye(3)])), delta)


class ReshapeTests(unittest.TestCase):
    """The measured tables the shoulder reshape is driven by."""

    TABLE = ((8.0, 0.0), (12.0, .5), (20.0, 1.0), (32.0, 0.0))

    def test_a_stop_reads_back_exactly_what_was_measured(self):
        np.testing.assert_allclose(rf.profile_weights([8.0, 12.0, 20.0, 32.0], self.TABLE),
                                   [0.0, .5, 1.0, 0.0])

    def test_between_stops_it_interpolates(self):
        np.testing.assert_allclose(rf.profile_weights([10.0, 16.0], self.TABLE), [.25, .75])

    def test_outside_the_table_it_holds_the_end_rather_than_running_away(self):
        np.testing.assert_allclose(rf.profile_weights([0.0, 100.0], self.TABLE), [0.0, 0.0])

    def test_a_table_written_downwards_reads_the_same_as_one_written_upwards(self):
        descending = ((2.0, 0.0), (-2.0, .7), (-8.0, 1.0), (-20.0, 0.0))
        np.testing.assert_allclose(rf.profile_weights([-2.0, -8.0, 2.0], descending),
                                   [.7, 1.0, 0.0])

    def test_the_fill_falls_to_nothing_at_the_waist_end_of_its_band(self):
        descending = ((2.0, 0.0), (-2.0, .7), (-8.0, 1.0), (-14.0, .8), (-20.0, 0.0))
        self.assertAlmostEqual(float(rf.profile_weights([-20.0], descending)[0]), 0.0)
        self.assertAlmostEqual(float(rf.profile_weights([-26.0], descending)[0]), 0.0)


class SecondBaseTests(unittest.TestCase):
    """Landmarks on a base modelled in an A-pose, where the first one was a T-pose."""

    def cloud(self, drop):
        """A torso with one arm leaving it at ``drop`` centimetres of fall per centimetre out."""
        points = [[x, y, 140.0 + z] for x in np.arange(-12.0, 12.1, 2.0)
                  for y in (-8.0, 0.0, 8.0) for z in (-40.0, -20.0, 0.0)]
        for reach in np.arange(14.0, 60.1, 2.0):
            for angle in np.arange(0, 6.2, .7):
                points.append([reach, 3.0 * np.cos(angle),
                               140.0 - drop * (reach - 14.0) + 3.0 * np.sin(angle)])
        return np.array(points)

    def test_the_wrist_cut_still_lands_when_the_arm_hangs_below_the_armpit(self):
        # The first base was a T-pose, so the arm cross-sections were floored at the armpit to
        # keep the hip out of them. On an A-pose that floor is above the whole forearm.
        frame = rf.arm_frame(self.cloud(0.5), 14.0, 58.0, 1.0, 137.0)
        self.assertAlmostEqual(frame[1][0], 58.0)
        self.assertLess(frame[1][2], 120.0)
        self.assertTrue(np.isfinite(frame).all())

    def test_the_shoulder_anchor_still_ignores_everything_below_the_armpit(self):
        frame = rf.arm_frame(self.cloud(0.5), 14.0, 58.0, 1.0, 137.0)
        self.assertGreater(frame[0][2], 137.0)

    def test_a_t_pose_arm_reads_the_same_as_it_always_did(self):
        frame = rf.arm_frame(self.cloud(0.0), 14.0, 58.0, 1.0, 137.0)
        # The ring is sampled at a finite number of angles, so its centre is a hair off.
        self.assertAlmostEqual(frame[1][2], 140.0, delta=.05)


class ContinuityTests(unittest.TestCase):
    """The roughness measure that caught the hip spike."""

    def row(self, spacing=2.0, count=7):
        rest = np.array([[i * spacing, 0.0, 0.0] for i in range(count)])
        neighbours = [[i - 1, i + 1] for i in range(count)]
        neighbours[0], neighbours[-1] = [1], [count - 2]
        return rest, neighbours

    def test_a_body_that_moves_as_one_is_perfectly_smooth(self):
        rest, neighbours = self.row()
        motion = np.tile([3.0, -1.0, 2.0], (len(rest), 1))
        np.testing.assert_allclose(rf.roughness(motion, neighbours, rest), 0.0, atol=1e-12)

    def test_a_steady_bend_is_smooth_too(self):
        rest, neighbours = self.row()
        motion = np.stack([np.zeros(len(rest)), np.zeros(len(rest)),
                           np.arange(len(rest)) * .5], axis=1)
        # Interior vertices only: the two ends of a chain have a neighbour on one side, which
        # no vertex of a closed mesh does.
        self.assertLess(rf.roughness(motion, neighbours, rest)[1:-1].max(), 1e-9)

    def test_one_row_swinging_while_its_neighbours_stay_shows_up(self):
        rest, neighbours = self.row()
        motion = np.zeros((len(rest), 3))
        motion[3] = [0.0, 0.0, 2.0]
        out = rf.roughness(motion, neighbours, rest)
        self.assertAlmostEqual(out[3], 1.0)          # 2 cm over 2 cm of spacing
        self.assertGreater(out[3], out[2])

    def test_the_same_fault_on_a_coarser_mesh_reads_the_same(self):
        fine, fine_neighbours = self.row(spacing=1.0)
        coarse, coarse_neighbours = self.row(spacing=4.0)
        motion = np.zeros((7, 3))
        motion[3] = [0.0, 0.0, 1.0]
        scaled = motion * 4.0
        self.assertAlmostEqual(rf.roughness(motion, fine_neighbours, fine)[3],
                               rf.roughness(scaled, coarse_neighbours, coarse)[3])

    def test_without_the_rest_pose_it_reports_plain_centimetres(self):
        rest, neighbours = self.row()
        motion = np.zeros((len(rest), 3))
        motion[3] = [0.0, 0.0, 2.0]
        self.assertAlmostEqual(rf.roughness(motion, neighbours)[3], 2.0)


if __name__ == '__main__':
    unittest.main()


class ChainChildTests(unittest.TestCase):
    """The map that decides which limb each bone's axes follow."""

    def setUp(self):
        self.chain = rf.chain_children()

    def test_each_limb_segment_points_at_the_next_joint(self):
        self.assertEqual(self.chain['upperarm_l'], 'lowerarm_l')
        self.assertEqual(self.chain['lowerarm_r'], 'hand_r')
        self.assertEqual(self.chain['thigh_l'], 'calf_l')
        self.assertEqual(self.chain['calf_r'], 'foot_r')
        self.assertEqual(self.chain['foot_l'], 'ball_l')

    def test_a_twist_bone_follows_the_segment_it_shares(self):
        for name in ('upperarm_twist_01_l', 'upperarm_twist_02_l'):
            self.assertEqual(self.chain[name], 'lowerarm_l')
        for name in ('lowerarm_twist_01_r', 'lowerarm_twist_02_r'):
            self.assertEqual(self.chain[name], 'hand_r')
        self.assertEqual(self.chain['calf_twist_01_l'], 'foot_l')

    def test_the_hand_follows_the_middle_finger_and_the_fingers_follow_themselves(self):
        self.assertEqual(self.chain['hand_l'], 'middle_metacarpal_l')
        self.assertEqual(self.chain['index_metacarpal_l'], 'index_01_l')
        self.assertEqual(self.chain['pinky_02_r'], 'pinky_03_r')
        self.assertEqual(self.chain['thumb_01_l'], 'thumb_02_l')

    def test_the_spine_runs_up_to_the_head(self):
        self.assertEqual(self.chain['pelvis'], 'spine_01')
        self.assertEqual(self.chain['spine_05'], 'neck_01')
        self.assertEqual(self.chain['neck_02'], 'head')

    def test_tips_and_ik_bones_have_no_segment_of_their_own(self):
        for name in ('head', 'ball_l', 'index_03_l', 'thumb_03_r', *rf.IK_BONES):
            self.assertNotIn(name, self.chain)

    def test_no_bone_is_its_own_child_and_both_sides_are_covered(self):
        for name, child in self.chain.items():
            self.assertNotEqual(name, child)
            if name.endswith('_l'):
                self.assertIn(rf.mirror_name(name), self.chain)
