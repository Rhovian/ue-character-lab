"""AME craniofacial cage in cm. Z is height, front is -Y; the sagittal plane follows the accepted body."""
from itertools import pairwise
from math import atan2, cos, exp, pi, sin

import numpy as np

# Height at midface, breadth radius, anterior/posterior depth, mandibular rise toward the angle of the jaw.
SKULL = [(153.25,4.22,-6.35,2,0), (154.05,5.55,-11.95,3.6,3.75), (154.85,6.35,-12.35,4.4,4.3),
         (156.05,6.55,-12.25,4.9,3.5), (157.7,6.67,-13.1,5.4,2.15), (159.42,6.77,-12.86,5.9,1.15),
         (159.95,6.91,-13.08,6.2,.85), (161.55,7.12,-13.65,6.55,.5), (163.15,7.22,-13.35,6.85,.2),
         (165.1,7.40,-13.3,7.2,0), (167.2,7.58,-14.02,7.25,0),
         (171.55,7.25,-13.58,6.78,0), (173.7,6.54,-12.4,5.95,0), (175.45,4.92,-10.35,4.15,0),
         (176.64,2.1,-6.45,.42,0)]
EYE = np.array([3.22, -10.58, 165.33])
RADIUS = 2.06


def facial_depth(x, z):
    """Smooth underlying muzzle and malar surface; the local nose and lip loops carry the relief."""
    base = np.interp(z, [154,155.2,156.3,157.8,159.4,161.6,165,167.3,169.2],
                        [-11.65,-12.18,-11.95,-12.58,-12.52,-12.42,-12.25,-13.94,-14.18])
    # The old single broad cheek pad read flat; a high lateral zygoma over a lower, softer malar mass does not.
    zygoma = .80*exp(-((abs(x)-4.85)/1.55)**2-((z-163.90)/1.40)**2)
    malar = 1.05*exp(-((abs(x)-3.60)/2.10)**2-((z-161.00)/2.45)**2)
    # Measured on the build: depth fell 2.5 cm from x=2 to x=5 at cheek height, which is what read as flat.
    recess = (.095 - .034*exp(-((z-162.1)/2.70)**2))*x*x
    # The reference dorsum is about 1.0 cm across at eye level, half the width the old bridge gaussian gave it.
    bridge = 1.00*exp(-(x/.66)**2-((z-164.05)/2.50)**2)
    sidewall = .10*exp(-((abs(x)-1.50)/.66)**2-((z-164.30)/2.20)**2)
    # Supraorbital ridge. The ring loop's own shelf term is overwritten here wherever the facial blend reaches
    # full weight, so the brow that the front view actually sees has to be part of this surface.
    arch = 166.60 + .75*exp(-((abs(x)-3.40)/2.30)**2)
    brow = .62*exp(-((abs(x)-2.40)/3.10)**2-((z-arch)/1.00)**2)
    return base + recess - zygoma - malar - bridge + sidewall - brow


def head_cage():
    verts, faces, marks, zones = [], [], {}, {}

    def point(p):
        verts.append(np.asarray(p))
        return len(verts) - 1

    def bridge(a, b):
        faces.extend((a[i-1], a[i], b[i], b[i-1]) for i in range(len(a)))

    def cap(ring, position):
        mid = point(position)
        faces.extend((mid, ring[i], ring[i+1], ring[(i+2) % len(ring)]) for i in range(0, len(ring), 2))
        return mid

    columns = [*range(11), 13, 16, 19, *range(22,32)]
    rings = []
    for z, rx, front, back, rise in SKULL:
        row = []
        for i in range(32):
            a = i*pi/16
            if not rings and i in columns:
                a = columns.index(i)*2*pi/len(columns)
            c, s = cos(a), sin(a)
            cy = (front + back) / 2
            depth = front + (cy-front)*(1-c)**.98 if c > 0 else cy - (back-cy)*c
            # Brow shelves and malar pads flank the glabella and nasal bridge.
            depth -= max(c, 0) * exp(-((abs(s)-.58)/.32)**2) * (
                .35*exp(-((z-162.6)/1.55)**2) + .65*exp(-((z-167.3)/.9)**2))
            h = z + rise*(abs(s)**2.4 + .70*max(-c, 0)**2)
            if z == 163.15 and c > 0:
                h += 1.18*exp(-(rx*s/1.5)**2)
            if 154.8 < z < 169.2 and c > 0:
                weight = min(1,max(0,(c-.28)/.52))
                depth += weight*(facial_depth(rx*s,h)-depth)
            if c > 0:
                depth -= .58*exp(-((z-167.4)/3.0)**2-(rx*s/2.5)**2)
            row.append(point((rx*s, depth, h)))
        rings.append(row)
    marks['chin'] = rings[1][0]
    marks['scalp'] = cap([rings[-1][i] for i in columns], (0,-3.1,176.784))
    removed = set()

    def patch(i0, i1, j0, j1, side=1):
        # Map a rectangular opening in skull topology to concentric anatomical contours.
        removed.update((j, (side*i - (side < 0)) % 32) for i in range(i0,i1) for j in range(j0,j1))
        path = ([(i,j0) for i in range(i0,i1)] + [(i1,j) for j in range(j0,j1)]
                + [(i,j1) for i in range(i1,i0,-1)] + [(i0,j) for j in range(j1,j0,-1)])
        angles = [atan2((2*j-j1-j0)/(j1-j0), (2*i-i1-i0)/(i1-i0)) for i,j in path]
        return [rings[j][side*i % 32] for i,j in path], np.array(angles)

    for side, label in ((1,'R'),(-1,'L')):  # R/L are screen sides, looking at the front plate.
        ring, angles = patch(1,5,8,10,side)
        c, s = np.cos(angles), np.sin(angles)
        # fold sets a ring back or forward on the upper half only: orbital rim, palpebral sulcus, then lid roll.
        # The rings converge at the commissures, so the fold is tapered out there to avoid an overhanging wall.
        for width, upper, lower, ridge, fold in [(2.03,1.44,1.08,.57,0),(1.86,1.12,.75,.52,-.16),
                                                 (1.71,.88,.68,.34,.10)]:
            x = 3.54 + width*c
            # The upper margin peaks nasally and the lower trough sits temporally, giving an almond opening.
            z = 165.16 + .20*c + np.where(s>0, upper*(1-.13*c), lower*(1+.12*c))*s*(1-.28*c*c)
            sag = np.sqrt(np.maximum(.12, RADIUS**2 - (x-EYE[0])**2 - (z-EYE[2])**2))
            y = EYE[1] - sag - ridge - fold*np.clip(s,0,1)**1.1*np.clip(1-c*c,0,1) + .93*np.maximum(c,0)**4
            new = [point((side*u,v,w)) for u,v,w in zip(x,y,z)]
            if width == 1.71:
                zones.update((len(faces)+i, 'Lid') for i in range(len(s)) if s[i]+s[i-1] > 0)
            bridge(ring,new)
            ring = new
        marks['eye_inner_'+label], marks['eye_outer_'+label] = ring[c.argmin()], ring[c.argmax()]
        # Continue the palpebral margin behind the globe to seal the socket.
        dx, dz = x-EYE[0], z-EYE[2]
        angle = np.arctan2(dz,dx)
        start = np.arcsin(np.clip(np.hypot(dx,dz)/RADIUS,0,1))
        for t in (.16,.46,.78):
            phi = start + (pi-start)*t
            radial = angle + min(1,2*t)*np.arctan2(np.sin(angles-angle), np.cos(angles-angle))
            r = RADIUS + .60
            new = [point((side*(EYE[0]+r*sin(p)*cos(a)), EYE[1]+.47-r*cos(p), EYE[2]+r*sin(p)*sin(a)))
                   for a,p in zip(radial,phi)]
            bridge(ring,new)
            ring = new
        cap(ring,(side*EYE[0], EYE[1]+.47+r, EYE[2]))
        ring, angles = patch(6,10,6,10,side)
        for width, height, lateral in [(1.65,2.9,8.15),(1.45,2.78,9.25),(1.12,2.18,8.68),
                                       (.80,1.62,8.38),(.52,.97,7.69)]:
            new = []
            for a in angles:
                c,s = cos(a),sin(a)
                x = lateral - (.65 if s>0 else 2.08)*s*s + .87*c
                new.append(point((side*x, -2.06+width*c-.30*s, 163.94+height*s)))
            bridge(ring,new)
            ring = new
            if height == 2.78:
                marks['ear_top_'+label], marks['ear_bottom_'+label] = ring[np.argmax(np.sin(angles))],ring[2]
        cap(ring,(side*7.70,-2.7,163.8))

    ring, angles = patch(-3,3,3,5)
    # The reference lower vermilion is half again as tall as the upper; pout adds the lower lip's own fullness.
    for width, upper, lower, y, pout, pup, wrap in [(3.48,.80,1.44,-12.70,.10,.00,1.45),
                                                     (3.11,.62,1.10,-13.32,.24,.18,1.80),
                                                     (3.01,.29,.60,-13.66,.30,.38,2.10),
                                                     (2.98,.045,.040,-13.24,.14,.10,2.34)]:
        new = []
        for a in angles:
            c,s = cos(a),sin(a)
            bow = (.32*exp(-((abs(c)-.33)/.21)**2)-.22*exp(-(c/.17)**2))*max(s,0)
            z = 158.22 + .12*c*c - .09*exp(-(c/.30)**2) + s*(upper if s>0 else lower) + bow
            roll = (pout*max(-s,0)**1.3 + pup*max(s,0)**1.3)*(1-.55*c*c)
            new.append(point((width*c, y+wrap*c*c - roll, z)))
        if width <= 3.01:
            zones.update((len(faces)+i, 'Lips') for i in range(len(ring)))
        bridge(ring,new)
        ring = new
    marks['mouth_R'], marks['mouth_L'] = ring[np.argmax(np.cos(angles))],ring[np.argmin(np.cos(angles))]
    # A narrow strip closes the lip seam and keeps long diagonals out of the corners.
    seam = [ring[-1]] + [point((2.98*u/3,-13.12+2.12*(u/3)**2,158.20+.12*(u/3)**2)) for u in range(-2,3)] + [ring[7]]
    for i in range(6):
        zones.update((len(faces)+k, 'Lip seam') for k in range(2))
        faces.extend([(ring[i],ring[i+1],seam[i+1],seam[i]), (seam[i],seam[i+1],ring[13-i],ring[14-i])])
    ring, _ = patch(-3,3,5,8)
    # Sampling across the alae, nostril hollows and columella gives the underside a distinct turn.
    nose = []
    # Alar width drops from 3.56 cm across to 2.92 to match the reference wings; tip and root heights are kept.
    for widths, depths, heights in [
        ((0,.61,1.16,1.61), (-13.31,-13.00,-13.56,-12.45), (159.35,159.63,159.62,159.9)),
        ((0,.57,1.13,1.45), (-14.58,-13.81,-14.35,-12.78), (159.62,159.80,159.88,160.01)),
        ((0,.54,1.08,1.46), (-15.40,-14.99,-14.39,-12.87), (160.12,160.14,160.12,160.35)),
        ((0,.45,.88,1.38), (-13.87,-13.59,-13.00,-12.43), (163.32,162.93,162.19,161.68))]:
        nose.append([point((np.sign(i)*widths[abs(i)], depths[abs(i)], heights[abs(i)])) for i in range(-3,4)])
    border = nose[0][:-1]+[r[-1] for r in nose[:-1]]+nose[-1][:0:-1]+[r[0] for r in nose[:0:-1]]
    bridge(ring,border)
    for j,(row,upper) in enumerate(pairwise(nose)):
        if j == 2:
            outline = row + upper[::-1]
            bulb = []
            for t in (.19,.52):
                coords = (1-t)*np.array([verts[k] for k in row])+t*np.array([verts[k] for k in upper])
                coords[:,0] *= .90
                coords[:,1] -= .36*np.exp(-((abs(coords[:,0])-1.00)/.42)**2) * (1-t)
                bulb.append([point(v) for v in coords])
            row,upper = bulb
            bridge(outline,row+upper[::-1])
        for i in range(6):
            quad = [row[i],row[i+1],upper[i+1],upper[i]]
            if j == 0 and i in (1,4):
                centre = np.mean([verts[k] for k in quad],axis=0)
                recess = [point(centre+.78*(verts[k]-centre)+(0,.17,.10)) for k in quad]
                bridge(quad,recess)
                zones[len(faces)] = 'Nostril'
                quad = recess
            faces.append(quad)
    marks['nose'] = nose[2][3]
    for j in range(len(rings)-1):
        for n,i in enumerate(columns):
            if (j,i) not in removed:
                k = columns[(n+1) % len(columns)]
                faces.append((rings[j][i],rings[j][k],rings[j+1][k],rings[j+1][i]))
    return np.array(verts)/100, faces, marks, zones


def bell(value, centre, width):
    return np.exp(-((value - centre) / width) ** 2)


def relief(x, y, z):
    """Anterior relief carried on the subdivided surface: brow, lid sulcus, philtrum, chin and nasolabial turn."""
    face = np.clip((-y-3.5)/2.5, 0, 1)  # Excludes the cranial vault, the ears and the nape at the same heights.
    arch = 166.60 + .75*bell(abs(x), 3.40, 2.30)  # Sharpens the supraorbital arch that facial_depth lays down.
    forward = .42*bell(abs(x), 3.10, 2.50)*bell(z, arch, .62)
    # Palpebral sulcus just above the lash line, with the lid rolling out over the globe below it.
    forward += .15*bell(abs(x), 3.30, 1.90)*bell(z, 166.05, .40) - .30*bell(abs(x), 3.25, 1.80)*bell(z, 166.45, .42)
    forward += .13*bell(abs(x), 2.60, 1.00)*bell(z, 159.60, .66)
    forward -= .16*bell(abs(x), 3.40, 1.70)*bell(z, 164.00, .58) + .13*bell(abs(x), 5.45, .95)*bell(z, 165.30, 1.00)
    # Philtral columns run from the nasal base onto the bow peaks; the groove between them is shallow.
    forward += .07*bell(abs(x), .49, .30)*bell(z, 159.00, .42) - .08*bell(x, 0, .34)*bell(z, 159.05, .46)
    # Mental pad that keeps the chin from reading as a point, over a sulcus clear of the lower vermilion at 157.0.
    forward += .34*bell(x, 0, 2.30)*bell(z, 155.00, 1.05) - .28*bell(x, 0, 2.00)*bell(z, 156.50, .52)
    # No nasolabial crease: the reference face has none, and a drawn-in fold read as a marionette line.
    return face*forward


def finish_contours(points):
    """Shape the anterior chin, mandibular angle and alar bulbs on the smoothed surface (cm)."""
    x, y, z = points.T
    blend = np.clip((z-153.30)/.64,0,1) * np.clip((162-z)/3,0,1)
    # A gentler mandibular sweep; the old table stepped 1.25 cm over 2 cm of depth and cut a shelf in the jaw.
    z += blend*np.interp(y, [-15,-11.4,-10.4,-8,-6,-4,-2,0,4,8], [0,0,-.52,-1.00,-.64,.32,1.14,1.28,.58,0])
    # Limit narrowing at mouth level to the mandibular border; preserve commissure placement.
    scale = np.interp(z, [153.3,154.35,155.1,156,157,158.3,160.2,161.3], [1,.54,.68,.76,.84,.92,.95,1])
    x *= 1+(scale-1)*blend*np.maximum(np.clip((157.4-z)/.65,0,1), np.clip((abs(x)-3.3)/2.4,0,1)**2)
    x -= np.sign(x)*.57*np.clip((abs(x)-7.4)/1.5,0,1)**2*np.exp(-((z-163.3)/1.7)**2)
    chin = np.clip((-y-5.5)/1.8,0,1)*np.clip((4.8-abs(x))/1.4,0,1)*np.clip((z-153.3)/.48,0,1)
    z += chin*np.logaddexp(0,9*(154.12+.125*x*x-z))/9
    anterior = np.clip((-y-10.0)/1.8,0,1)
    # Paired alae flank a round tip and a short columella.
    y -= anterior*(.58*np.exp(-((abs(x)-1.02)/.44)**2-((z-160.18)/.49)**2)
                   + .36*np.exp(-(x/.62)**2-((z-160.12)/.54)**2)
                   - .18*np.exp(-((abs(x)-.66)/.26)**2-((z-159.81)/.26)**2))
    y -= relief(x, y, z)
    return points
