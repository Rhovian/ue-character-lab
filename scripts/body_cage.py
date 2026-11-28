"""AME half cage, measured in centimetres in the body plates. Front is -Y."""
from math import cos, pi, sin
from statistics import mean

# Height, half breadth, anterior Y, posterior Y. Rows 136–146 bound the deltoid sockets.
TRUNK = [
    (95, 17.9, -14.1, 9.3), (99, 16.9, -15, 9.5), (104, 15.2, -15.4, 7.2),
    (110, 12.7, -15.2, 3.2), (116, 9.8, -14.7, 1.1), (120, 9.1, -14.6, 1.7),
    (124, 10, -14.3, 2.5), (127, 11.1, -14.7, 3.3), (129.3, 12.4, -18.6, 3.8),
    (132.5, 12.9, -19.8, 4.6), (136, 12.5, -18.8, 5.9), (141, 14.0, -14.6, 7.1),
    (146, 14.5, -8.6, 6.6), (147.2, 11.3, -7.2, 5.1), (148.7, 6.4, -6.5, 3.6),
    (150.2, 4.9, -6.3, 3), (153, 4.2, -6.2, 1.9), (153.85, 3.8, -11.35, 2.1), (155, 4.6, -12.8, 3),
    (157.5, 5.6, -13.9, 4.5), (161, 6.8, -14.9, 5.8), (165, 7.3, -14.9, 6.6),
    (169, 7.4, -14.5, 6.8), (172, 7, -13.7, 6.2), (174.6, 5.7, -11.9, 4.7),
    (176.2, 3.5, -8.9, 2.2), (176.784, 1.1, -4.8, -2.1),
]
# Height, medial X, lateral X, anterior Y, posterior Y. Foot rings turn outward toward the toes.
LEG = [
    (89, .15, 18.1, -14.7, 6.5), (85, .3, 18.2, -14.9, 6.1), (80, .8, 17.9, -14.7, 6.1),
    (74, 1.8, 17.1, -14, 5.7), (68, 2.8, 15.6, -12.7, 4.8), (61, 3.6, 13.9, -10.7, 3.5),
    (56, 3.7, 14, -9.5, 3.3), (53, 4, 13.8, -8.8, 3.7), (50, 4.3, 13.2, -7.9, 4.8),
    (47, 4.2, 13.3, -6.6, 6.5), (42, 3.8, 14.2, -5.9, 8.4), (37, 3.4, 14.1, -5.6, 9),
    (32, 4, 13, -5.4, 7.8), (26, 4.9, 11.3, -4.7, 6.2), (21, 4.9, 10.4, -4.5, 5.5),
    (16, 4.4, 10.1, -4.7, 5.4), (12, 3.85, 10.3, -5.6, 6.0), (10, 3.3, 10.6, -7.5, 6.1),
    (8, 3.4, 11.2, -10.7, 6.3), (6, 4.3, 12.3, -14.0, 6.7), (4, 5.7, 14, -17.9, 6.7),
    (2, 6.7, 15.1, -19.1, 6.1), (.65, 7.8, 13.6, -18.9, 5.3), (0, 8.7, 12.7, -17.5, 3.5),
]
# X, Z, Y, radius normal to the arm in frontal plane, sagittal radius. Last rings form the hand block.
ARM = [
    (15.1, 141.1, -.6, 3.8, 5.6), (16.8, 137.3, -1.1, 3.9, 5.1), (18.9, 133.6, -1.7, 3.8, 4.7),
    (21.8, 129.6, -2, 3.5, 4.1), (25.0, 126.4, -2.0, 2.8, 3.4), (26.8, 124.7, -2.2, 2.8, 3.3),
    (28.5, 123, -2.4, 3.5, 3.8), (31.0, 120.1, -2.9, 3.95, 4), (34.0, 116.6, -3.4, 3.65, 3.5),
    (37.9, 113.1, -4.1, 2.85, 2.8), (42.2, 109.1, -4.7, 2, 2.2), (44.7, 106.8, -5, 1.85, 2),
    (45.9, 105.6, -5.3, 1.9, 1.9), (47.6, 103, -5.7, 2.55, 1.65), (49.1, 100, -6.1, 3.05, 1.5),
    (51.8, 97.5, -6.6, 3.7, 1.25), (54.5, 95.2, -7, 4.1, .95), (56.3, 93.1, -7.1, 3.8, .65),
]


def cage():
    vertices, faces, arms = [], [], []

    def point(x, y, z):
        vertices.append((x, y, z))
        return len(vertices) - 1

    def stitch(a, b, closed=True, skip=(), arm=False):
        for i in range(len(a) if closed else len(a) - 1):
            if i not in skip:
                j = (i + 1) % len(a)
                if arm:
                    arms.append(len(faces))
                faces.append((a[i], a[j], b[j], b[i]))

    def cap(ring, half=False, arm=False):
        xyz = [vertices[k] for k in ring]
        x, y, z = map(mean, zip(*xyz))
        center = point(0 if half else x, y, z)
        for i in range(0, len(ring) - int(half), 2):
            if arm:
                arms.append(len(faces))
            faces.append((center, ring[i], ring[i + 1], ring[(i + 2) % len(ring)]))

    rings, previous = {}, []
    for z, breadth, front, back in TRUNK:
        ring = []
        for i in range(17):
            a = i * pi / 16
            y = (front + back - (back - front) * cos(a)) / 2
            # Paired bust and glute masses around a shallow central groove.
            if 127 <= z <= 138 and cos(a) > 0:
                y += (2.6 * cos(a)**24 - 3.3 * sin(2*a)**2 * cos(a)) * max(0, 1 - abs(z - 132.5) / 6)
            if z < 110 and cos(a) < 0:
                y += min(1, (110 - z) / 10) * (-3.3 * sin(2*a)**2 * cos(a) - 2.2 * cos(a)**20)
            jaw_rise = {153.85: .8, 155: .45}.get(z, 0) * (1 - cos(a))
            ring.append(point(breadth * sin(a), y, z + jaw_rise))
        if previous:
            stitch(previous, ring, False, range(5, 11) if z in (141, 146) else ())
        rings[z] = previous = ring
    cap(previous, half=True)
    pelvis = rings[95]
    start, end = [vertices[k][1] for k in (pelvis[-1], pelvis[0])]
    leg = pelvis + [point(0, start + (end - start) * i / 8, 95 - 5 * sin(pi * i / 8)) for i in range(1, 8)]
    for z, inner, outer, front, back in LEG:
        new = []
        for i in range(24):
            a = (i - 2) * pi / 12
            x = (outer + inner + (outer - inner) * sin(a)) / 2
            x += max(0, 8 - z) * .34 * cos(a)  # Out-turned toes, heels under ankles.
            new.append(point(x, (back + front - (back - front) * cos(a)) / 2, z))
        stitch(leg, new)
        leg = new
    cap(leg)
    arm = rings[136][5:12] + [rings[141][11]] + rings[146][5:12][::-1] + [rings[141][5]]
    for x, z, y, radius, depth in ARM:
        new = []
        for i in range(16):
            a = (i - 3) * pi / 8
            u = -radius * cos(a)
            new.append(point(x + .76 * u, y + depth * sin(a), z + .65 * u))
        thumb_base = z == 100
        stitch(arm, new, skip=(2, 3) if thumb_base else (), arm=True)
        if thumb_base:
            root = thumb = arm[2:5] + new[2:5][::-1]
            center = [mean(vertices[i][axis] for i in thumb) for axis in range(3)]
            for scale, dx, dz in ((.88, -1.0, -2.0), (.63, -1.1, -5.2)):
                tip = [point(*(c + scale * (v - c) + shift
                               for v, c, shift in zip(vertices[i], center, (dx, -.3, dz)))) for i in root]
                stitch(thumb, tip, arm=True)
                thumb = tip
            cap(tip, arm=True)
        arm = new
    cap(arm, arm=True)
    return [(x / 100, y / 100, z / 100) for x, y, z in vertices], faces, arms
