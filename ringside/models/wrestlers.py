"""Three wrestlers built as the PlayStation's were: about 400 flat triangles each, one colour to a triangle, no
texture and no smoothing. The body is separate blocks, one or two to a bone, pushed into each other at the joints. Every
corner is placed by hand. A head is a few planes and has no features. blend.py puts them into Blender. Units, axes and
bones are tools/rig.py's: 1/256 m, Y up, facing +Z, left is +X, standing with the arms down."""
import sys
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))

CHEST, HEAD, SH, HIP = 26, 146, (62, 126, 0), (26, -8, 0)
# cross sections, going round from the front to the left: (across, forward); forward is scaled by front or back depth
TRUNK = ((0, .84), (.62, 1), (1, .05), (.6, -1), (0, -.8), (-.6, -1), (-1, .05), (-.62, 1))
SKULL = ((0, 1), (.82, .62), (1, -.45), (.45, -1), (-.45, -1), (-1, -.45), (-.82, .62))
LIMB = ((.25, 1), (1, .1), (.35, -1), (-.8, -.6), (-.8, .65))
BOX = ((.8, 1), (1, -1), (-1, -1), (-.8, 1))


class Mesh:
    def __init__(self):
        self.v, self.bone, self.q, self.col = [], [], [], []

    def vert(self, b, p):
        self.v.append(np.array(p, float))
        self.bone.append(b)
        return len(self.v) - 1

    def tri(self, a, b, c, col, out):
        p, q, r = (self.v[i] for i in (a, b, c))
        n = np.cross(q - p, r - p)
        if np.linalg.norm(n) < 1:
            return
        self.q.append((a, b, c) if n @ np.array(out, float) > 0 else (a, c, b))
        self.col.append(tuple(col))

    def block(self, bone, at, side, shape, rings, paint, top=True, end=True):
        """rings: (y, half width, front, back, x, z), down the block. paint(ring, face) gives the colour"""
        n, ids, mid = len(shape), [], []
        for y, w, f, b, x, z in rings:
            ids.append([self.vert(bone, (at[0] * side + side * (x + a * w), at[1] + y, at[2] + z + d * (f if d > 0 else b))) for a, d in shape])
            mid.append(np.mean([self.v[i] for i in ids[-1]], 0))
        for j in range(len(ids) - 1):
            for k in range(n):
                k2 = (k + 1) % n
                a, b, c, d = ids[j][k], ids[j + 1][k], ids[j + 1][k2], ids[j][k2]
                out = (self.v[a] + self.v[b] + self.v[c] + self.v[d]) / 4 - (mid[j] + mid[j + 1]) / 2
                col = paint(j, k)
                # fold each four corners along the edge that stands out, the same way on both sides
                if np.linalg.norm(self.v[a] - self.v[c]) <= np.linalg.norm(self.v[b] - self.v[d]) + .01 * (1 if k < n / 2 else -1):
                    self.tri(a, b, c, col, out), self.tri(a, c, d, col, out)
                else:
                    self.tri(a, b, d, col, out), self.tri(b, c, d, col, out)
        for on, r, y, j in ((top, ids[0], 1, 0), (end, ids[-1], -1, len(ids) - 2)):
            for k in range(1, n - 1) if on else ():
                self.tri(r[0], r[k], r[k + 1], paint(j, -1 if y > 0 else -2), (0, y, 0))

    def flat(self, bone, pts, col, out):
        """a plane shape on its own"""
        i = [self.vert(bone, p) for p in pts]
        for k in range(1, len(i) - 1):
            self.tri(i[0], i[k], i[k + 1], col, out)


def build(o):
    m, W, A, L = Mesh(), o["wide"], o["arm"], o["leg"]
    pt, belly = o["paint"], o.get("belly", 0)
    P = lambda n: (lambda j, k: pt(n, j, k))
    t = [(152, 22, 10, 18, 0, -4), (136, 50, 18, 22, 0, -2), (100, 58, 34, 25, 0, 0), (86, 50, 23 + belly * .6, 22, 0, 0), (34, 35 + belly * .5, 20 + belly, 18, 0, 0)]
    m.block("chest", (0, 0, 0), 1, TRUNK, [(y, w * W, f * W, b * W, x, z) for y, w, f, b, x, z in t], P("torso"), True, False)
    h = [(40, 33 + belly * .45, 19 + belly * .9, 17, 0, 0), (14, 40 + belly * .2, 21 + belly * .6, 22, 0, 0), (-32, 17, 10, 14, 0, -1)]
    m.block("pelvis", (0, 0, 0), 1, TRUNK, [(y, w * W, f * W, b * W, x, z) for y, w, f, b, x, z in h], P("hips"), False, True)
    m.block("head", (0, HEAD, 0), 1, BOX, [(24, 19 * W, 15 * W, 17 * W, 0, -5), (-14, 24 * W, 15 * W, 18 * W, 0, -5)], P("neck"), False, False)
    m.block("head", (0, HEAD, 0), 1, SKULL, o["skull"], P("head"))
    z = o["skull"][2][2] - 1
    if o.get("nose", True):   # a wedge, three planes
        c = pt("nose", 0, 0)
        a, l, r, b = (0, HEAD + 60, z - 1), (6, HEAD + 40, z - 4), (-6, HEAD + 40, z - 4), (0, HEAD + 41, z + 8)
        m.flat("head", (a, l, b), c, (1, 0, .5)), m.flat("head", (a, b, r), c, (-1, 0, .5)), m.flat("head", (l, r, b), c, (0, -1, 0))
    for s, S in ((1, "L"), (-1, "R")):
        k = lambda rows, q: [(y, w * q, f * q, b * q, x, z) for y, w, f, b, x, z in rows]
        m.block("uarm" + S, SH, s, LIMB, k([(17, 11, 10, 10, -3, 0), (-4, 26, 22, 22, 0, 0), (-42, 17, 20, 17, 0, 0), (-76, 11, 11, 11, 0, 0)], A), P("uarm"), True, False)
        m.block("farm" + S, SH, s, LIMB, k([(-68, 11, 11, 12, 0, 0), (-94, 16, 15, 15, 1, 0), (-141, 9.5, 10, 10, 0, 0)], A), P("farm"), True, False)
        m.block("farm" + S, SH, s, BOX, k([(-138, 7, 10, 10, 0, 0), (-160, 9.5, 15, 14, 0, 0), (-183, 7, 11, 11, -4, 0)], A), P("hand"), False, True)
        q = [np.array(SH) + np.array(p) for p in ((-2 * A, -146, 12 * A), (-9 * A, -164, 22 * A), (3 * A, -160, 21 * A), (-5 * A, -174, 15 * A))]
        q = [p * (s, 1, 1) for p in q]
        c = pt("hand", 1, 0)
        m.flat("farm" + S, (q[0], q[1], q[2]), c, (0, 1, 1)), m.flat("farm" + S, (q[1], q[3], q[2]), c, (0, -1, 1))
        m.block("thigh" + S, HIP, s, LIMB, k([(12, 21, 20, 22, 1, 0), (o.get("hem", -40), 25, 27, 24, 1, 0), (-112, 14, 17, 14, 0, 0)], L), P("thigh"), False, False)
        m.block("shin" + S, HIP, s, LIMB, k([(-96, 16.5, 20, 15, 0, 0), (-122, 17, 18, 17, 0, 0), (-150, 18, 15, 22, 0, -1), (-219, 11, 12, 12, 0, 0)], L), P("shin"), True, False)
        # the boot's foot: a wedge with a square toe and a flat sole
        g = lambda x, y, z: (s * (HIP[0] + x * L), HIP[1] - 218 + y, z * L)
        F = [m.vert("foot" + S, g(*p)) for p in ((-11, 6, 11), (11, 6, 11), (13, 4, -15), (-12, 4, -15), (-13, -24, 44), (17, -24, 42), (13, -24, -18), (-12, -24, -18), (-10, -11, 43), (13, -11, 41))]
        for f, j, d in (((0, 1, 9, 8), 0, (0, 1, .5)), ((8, 9, 5, 4), 1, (0, 0, 1)), ((1, 2, 6), 0, (s, 0, 0)), ((1, 6, 5, 9), 0, (s, 0, 0)), ((0, 3, 7), 0, (-s, 0, 0)), ((0, 7, 4, 8), 0, (-s, 0, 0)),
                        ((3, 2, 6, 7), 0, (0, 0, -1)), ((4, 5, 6, 7), 2, (0, -1, 0))):
            for i in range(1, len(f) - 1):
                m.tri(F[f[0]], F[f[i]], F[f[i + 1]], pt("foot", j, 0), d)
    if o.get("extra"):
        o["extra"](m, W)
    return m


# ------------------------------------------------------------------ the three
def moose():
    """Moose Garrity: a super heavyweight from the timber country"""
    skin, hair, red, black, boot, green = (216, 154, 118), (104, 58, 30), (178, 34, 30), (36, 32, 38), (150, 94, 46), (38, 92, 56)

    def paint(n, j, k):
        if n == "torso":
            return red if j == 3 or (j == 2 and k not in (0, 7)) or (j < 2 and k in (1, 6, 3, 4) and k in (1, 6)) else skin
        if n == "hips":
            return black if j == 0 else red
        if n == "head":
            return green if j <= 1 else hair if j >= 3 or k in (2, 3, 4) else skin
        return {"thigh": red if j == 0 else skin, "shin": black if j == 0 else boot, "foot": black if j == 2 else boot, "farm": skin, "neck": skin}.get(n, skin)

    def extra(m, W):   # the beard: a wedge off the jaw
        y = lambda v: HEAD + v
        a, b, c, d, e = (18, y(40), 20), (-18, y(40), 20), (0, y(33), 36), (0, y(-16), 32), (0, y(6), 6)
        m.flat("head", (a, c, d), hair, (1, 0, 1)), m.flat("head", (b, d, c), hair, (-1, 0, 1)), m.flat("head", (a, d, e), hair, (1, 0, -.5)), m.flat("head", (b, e, d), hair, (-1, 0, -.5)), m.flat("head", (a, b, c), hair, (0, 1, .3))
    return dict(name="moose", title="MOOSE GARRITY", wide=1.16, arm=1.2, leg=1.14, belly=17, paint=paint, extra=extra,
                skull=[(104, 11, 9, 12, 0, -4), (86, 30, 27, 31, 0, -3), (64, 31, 29, 32, 0, -3), (40, 28, 27, 26, 0, -3), (14, 19, 24, 12, 0, 0)])


def comet():
    """Kid Comet: a masked high flyer"""
    skin, blue, navy, gold, red, white = (200, 136, 96), (32, 100, 200), (22, 44, 112), (246, 200, 60), (212, 48, 38), (230, 232, 238)

    def paint(n, j, k):
        if n == "torso":
            return skin if j == 0 else navy if k in (1, 2, 5, 6) and j > 1 else blue
        if n == "hips":
            return red if j == 0 else blue
        if n == "head":
            return navy if k in (2, 3, 4) else blue
        return {"neck": skin, "uarm": navy if j == 0 else skin, "farm": red if j == 1 else gold, "hand": skin, "thigh": blue, "shin": gold if j == 0 else white, "foot": red}[n]

    def extra(m, W):
        y = lambda v: HEAD + v
        for s in (1, -1):
            m.flat("head", ((s * 3, y(49), 29), (s * 21, y(61), 20), (s * 19, y(47), 21)), gold, (s * .3, 0, 1))      # the mask's eyes
            r = [((0, y(72), 23), (0, y(94), 25)), ((0, y(88), 6), (0, y(116), 0)), ((0, y(82), -20), (0, y(106), -36)), ((0, y(60), -28), (0, y(66), -44))]
            for i, c in enumerate((gold, red, gold)):
                m.flat("head", (r[i][0], r[i + 1][0], r[i + 1][1], r[i][1]), c, (s, 0, 0))
        z = 35.5 * W
        m.flat("chest", ((26 * W, 118, 29 * W), (30 * W, 100, z), (6 * W, 100, z - 3)), red, (0, 0, 1))      # a comet: its head and its tail
        m.flat("chest", ((30 * W, 100, z), (6 * W, 100, z - 3), (-24 * W, 44, 24 * W)), gold, (0, 0, 1))
    return dict(name="comet", title="KID COMET", wide=.98, arm=1.0, leg=1.0, paint=paint, extra=extra, nose=False,
                skull=[(96, 10, 8, 12, 0, -4), (76, 28, 26, 29, 0, -3), (44, 27, 30, 27, 0, -3), (13, 17, 25, 11, 0, 0)])


def regent():
    """Adrian Vale, "The Regent": a proud technician"""
    skin, wine, gold, black, blond, tape = (224, 164, 126), (140, 24, 48), (226, 180, 74), (38, 32, 40), (206, 152, 68), (226, 222, 210)

    def paint(n, j, k):
        if n == "hips":
            return gold if j == 0 else wine
        if n == "head":
            return blond if j == 0 or k in (2, 3, 4) or (j == 1 and k in (1, 5)) else skin
        return {"farm": tape if j == 1 else wine, "shin": gold if j == 0 else black, "foot": wine if j < 2 else black, "thigh": wine if j == 0 else skin}.get(n, skin)

    def extra(m, W):   # tied hair
        m.block("head", (0, HEAD, 0), 1, BOX, [(66, 9, 7, 8, 0, -32), (34, 13, 8, 9, 0, -39), (-34, 3, 3, 3, 0, -36)], lambda j, k: blond, True, False)
    return dict(name="regent", title="ADRIAN VALE", wide=1.06, arm=1.12, leg=1.06, paint=paint, extra=extra, hem=-26,
                skull=[(97, 11, 9, 14, 0, -5), (76, 28, 26, 30, 0, -4), (46, 27, 28, 28, 0, -4), (12, 18, 26, 11, 0, 0)])


CAST = [moose, comet, regent]


def make(f):
    o = f()
    return o, build(o)
