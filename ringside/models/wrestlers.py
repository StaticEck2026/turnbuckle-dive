"""Three wrestlers built as the PlayStation's were: under 700 flat triangles each, one colour to a triangle, no
texture and no smoothing. Muscles are triangles of a darker or lighter tone. The body is separate blocks, one or two to a bone, pushed into each other at the joints. Every
corner is placed by hand. A head is a few planes, with a dark brow and mouth and
no more. blend.py puts them into Blender. Units, axes and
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
        self.v, self.bone, self.q, self.col, self.up = [], [], [], [], []   # up: laid on another face, so drawn after it

    def vert(self, b, p):
        self.v.append(np.array(p, float))
        self.bone.append(b)
        return len(self.v) - 1

    def tri(self, a, b, c, col, out, up=0):
        p, q, r = (self.v[i] for i in (a, b, c))
        n = np.cross(q - p, r - p)
        if np.linalg.norm(n) < 1:
            return
        self.q.append((a, b, c) if n @ np.array(out, float) > 0 else (a, c, b))
        self.col.append(tuple(col))
        self.up.append(up)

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

    def flat(self, bone, pts, col, out, up=0):
        """a plane shape on its own"""
        i = [self.vert(bone, p) for p in pts]
        for k in range(1, len(i) - 1):
            self.tri(i[0], i[k], i[k + 1], col, out, up)


def build(o):
    m, W, A, L = Mesh(), o["wide"], o["arm"], o["leg"]
    pt, belly = o["paint"], o.get("belly", 0)
    P = lambda n: (lambda j, k: pt(n, j, k))
    t = [(158, 21, 12, 17, 0, -5), (143, 42, 15, 21, 0, -5), (131, 61, 20, 24, 0, -3), (112, 64, 34, 27, 0, 0), (93, 57, 35, 25, 0, 0), (85, 51, 23 + belly * .7, 22, 0, 0),
         (60, 42 + belly * .4, 21 + belly, 20, 0, 0), (34, 35 + belly * .5, 20 + belly, 18, 0, 0)]
    m.block("chest", (0, 0, 0), 1, TRUNK, [(y, w * W, f * W, b * W, x, z) for y, w, f, b, x, z in t], P("torso"), True, False)
    h = [(40, 33 + belly * .45, 19 + belly * .9, 17, 0, 0), (14, 40 + belly * .2, 21 + belly * .6, 22, 0, 0), (-32, 17, 10, 14, 0, -1)]
    m.block("pelvis", (0, 0, 0), 1, TRUNK, [(y, w * W, f * W, b * W, x, z) for y, w, f, b, x, z in h], P("hips"), False, True)
    m.block("head", (0, HEAD, 0), 1, BOX, [(24, 19 * W, 17 * W, 17 * W, 0, 0), (-14, 24 * W, 15 * W, 20 * W, 0, -3)], P("neck"), False, False)
    m.block("head", (0, HEAD, 0), 1, SKULL, o["skull"], P("head"))
    z = o["skull"][2][2] - 1
    if o.get("nose", True):   # a wedge, three planes
        c = pt("nose", 0, 0)
        a, l, r, b = (0, HEAD + 60, z - 1), (6, HEAD + 40, z - 4), (-6, HEAD + 40, z - 4), (0, HEAD + 41, z + 8)
        m.flat("head", (a, l, b), c, (1, 0, .5)), m.flat("head", (a, b, r), c, (-1, 0, .5)), m.flat("head", (l, r, b), c, (0, -1, 0))
    for s, S in ((1, "L"), (-1, "R")):
        k = lambda rows, q: [(y, w * q, f * q, b * q, x, z) for y, w, f, b, x, z in rows]
        m.block("uarm" + S, SH, s, LIMB, k([(17, 12, 11, 12, -3, 0), (4, 23, 21, 21, -1, 0), (-13, 25, 21, 21, 0, 0), (-29, 17, 16, 16, 0, 0), (-47, 18, 22, 18, 0, 0), (-76, 11, 11, 11, 0, 0)], A), P("uarm"), True, False)
        m.block("farm" + S, SH, s, LIMB, k([(-68, 12, 12, 13, 0, 0), (-92, 18, 16, 16, 1, 0), (-120, 12, 12, 12, 0, 0), (-142, 10, 10.5, 10.5, 0, 0)], A), P("farm"), True, False)
        m.block("farm" + S, SH, s, BOX, k([(-138, 7, 10, 10, 0, 0), (-160, 9.5, 15, 14, 0, 0), (-183, 7, 11, 11, -4, 0)], A), P("hand"), False, True)
        q = [np.array(SH) + np.array(p) for p in ((-2 * A, -146, 12 * A), (-9 * A, -164, 22 * A), (3 * A, -160, 21 * A), (-5 * A, -174, 15 * A))]
        q = [p * (s, 1, 1) for p in q]
        c = pt("hand", 1, 0)
        m.flat("farm" + S, (q[0], q[1], q[2]), c, (0, 1, 1)), m.flat("farm" + S, (q[1], q[3], q[2]), c, (0, -1, 1))
        m.block("thigh" + S, HIP, s, LIMB, k([(14, 22, 21, 23, 1, 0), (o.get("hem", -42), 28, 28, 27, 1, 0), (-72, 23, 26, 21, 0, 0), (-110, 15, 18, 15, 0, 0)], L), P("thigh"), False, False)
        m.block("shin" + S, HIP, s, LIMB, k([(-94, 18, 22, 16, 0, 0), (-123, 18, 21, 17, 0, 0), (-128, 16, 16, 16, 0, 0), (-150, 19, 16, 23, 0, -1), (-219, 12, 13, 13, 0, 0)], L), P("shin"), True, False)
        if o.get("lace"):   # laces: slivers down the front
            for y, z in ((-146, 17.5), (-163, 16.8), (-180, 16), (-197, 15.2)):
                m.flat("shin" + S, [(s * (HIP[0] + x * L), HIP[1] + v, z * L) for x, v in ((-6, y + 3), (9, y + 1), (9, y - 3), (-6, y - 1))], o["lace"], (0, 0, 1), 4)
        # the boot's foot: a wedge with a square toe and a flat sole
        g = lambda x, y, z: (s * (HIP[0] + x * L), HIP[1] - 218 + y, z * L)
        F = [m.vert("foot" + S, g(*p)) for p in ((-11, 6, 11), (11, 6, 11), (13, 4, -15), (-12, 4, -15), (-13, -24, 44), (17, -24, 42), (13, -24, -18), (-12, -24, -18), (-10, -11, 43), (13, -11, 41))]
        for f, j, d in (((0, 1, 9, 8), 0, (0, 1, .5)), ((8, 9, 5, 4), 1, (0, 0, 1)), ((1, 2, 6), 0, (s, 0, 0)), ((1, 6, 5, 9), 0, (s, 0, 0)), ((0, 3, 7), 0, (-s, 0, 0)), ((0, 7, 4, 8), 0, (-s, 0, 0)),
                        ((3, 2, 6, 7), 0, (0, 0, -1)), ((4, 5, 6, 7), 2, (0, -1, 0))):
            for i in range(1, len(f) - 1):
                m.tri(F[f[0]], F[f[i]], F[f[i + 1]], pt("foot", j, 0), d)
    marks(m, o, W)
    if o.get("extra"):
        o["extra"](m, W)
    return m


def tone(c, k):
    return tuple(int(min(max(v * k ** e, 0), 255)) for v, e in zip(c, (1, 1.15, 1.2)))


def flesh(n, j, k, skin):
    """which planes of a bare body are lit and which are in shade"""
    front, side, back = k in (0, 7), k in (1, 6), k in (3, 4)
    if n == "torso":
        t = {0: .95, 1: .9, 2: 1.0, 3: 1.08, 4: .66, 5: .98, 6: .92}[j] if front or side else {0: .92, 1: .95, 2: .9, 3: 1.0, 4: .84, 5: .92, 6: .86}[j]
        return tone(skin, t * (.88 if side and j > 4 else 1))
    if n == "uarm":
        return tone(skin, (1.0, 1.1, 1.0, .74, .98)[j] * (1.06 if j == 4 and k == 0 else 1))
    if n == "farm":
        return tone(skin, (.84, 1.02, .94)[j])
    if n == "thigh":
        return tone(skin, (1, 1.05, .9)[j])
    return tone(skin, {"neck": .8, "hand": .96}.get(n, 1))


def marks(m, o, W):
    """slivers of shade laid on the big planes: the breastbone, the stomach, the back, the brow and the mouth"""
    F = lambda b, p, c, z: m.flat(b, p, c, (0, 0, z), 5)
    c = o.get("bare")
    if c:
        d, y = tone(c, .62), [(131, 17), (112, 28.6), (93, 29.4), (85, 19.4), (60, 17.7), (36, 17)]
        z = lambda v: np.interp(v, [a for a, _ in y][::-1], [b for _, b in y][::-1]) * W + 1.2
        F("chest", ((0, 126, z(126) + 1.5), (3, 94, 29.4 * W + 3.5), (-3, 94, 29.4 * W + 3.5)), d, 1)
        F("chest", ((-2, 85, z(85)), (2, 85, z(85)), (1.2, 40, z(40)), (-1.2, 40, z(40))), d, 1)
        for v in (74, 60, 47):
            for s in (1, -1):
                F("chest", ((s * 1, v + 2, z(v + 2)), (s * 1, v - 1.4, z(v - 1.4)), (s * 19, v + 1.4, z(v + 1) + 2.6)), d, 1)
    if o.get("back"):
        d = tone(o["back"], .68)
        F("chest", ((-2.4, 138, -19 * W - 1.5), (2.4, 138, -19 * W - 1.5), (0, 86, -20.6 * W - 1.5)), d, -1)
        for s in (1, -1):
            F("chest", ((s * 8, 101, -23.4 * W), (s * 36, 112, -28.4 * W), (s * 34, 105, -28 * W)), d, -1)
    if o.get("nose", True):
        z, d = o["skull"][2][2] - 3, tone(o["face"], .34)
        for s in (1, -1):
            F("head", ((s * 4.5, HEAD + 55, z - 1), (s * 19, HEAD + 60, z - 7), (s * 17, HEAD + 53, z - 6)), d, 1)
        if not o.get("beard"):
            F("head", ((-8, HEAD + 29, z - .5), (8, HEAD + 29, z - .5), (0, HEAD + 25, z + 1.5)), tone(o["face"], .55), 1)


# ------------------------------------------------------------------ the three
def moose():
    """Moose Garrity: a super heavyweight from the timber country"""
    skin, hair, red, black, boot, green = (216, 154, 118), (104, 58, 30), (178, 34, 30), (36, 32, 38), (150, 94, 46), (38, 92, 56)

    def paint(n, j, k):
        if n == "torso":
            if j >= 5 or (j >= 3 and k in (1, 2, 5, 6)) or (j == 4) or (j < 3 and k in (1, 6)) or (j < 4 and k in (3, 4) and False):
                return tone(red, .7 if j == 4 and k in (0, 7) else .86 if k in (2, 5) else 1)
            return flesh(n, j, k, skin)
        if n == "hips":
            return black if j == 0 else red
        if n == "head":
            return green if j <= 1 else hair if j >= 3 or k in (2, 3, 4) else skin
        return {"thigh": red if j == 0 else flesh(n, j, k, skin), "shin": black if j == 0 else tone(boot, .75) if j == 1 else boot, "foot": black if j == 2 else tone(boot, .9), "farm": black if j == 2 else flesh(n, j, k, skin)}.get(n) or flesh(n, j, k, skin)

    def extra(m, W):   # the beard: a wedge off the jaw
        y = lambda v: HEAD + v
        a, b, c, d, e = (18, y(40), 20), (-18, y(40), 20), (0, y(33), 36), (0, y(-16), 32), (0, y(6), 6)
        m.flat("head", (a, c, d), hair, (1, 0, 1)), m.flat("head", (b, d, c), hair, (-1, 0, 1)), m.flat("head", (a, d, e), hair, (1, 0, -.5)), m.flat("head", (b, e, d), hair, (-1, 0, -.5)), m.flat("head", (a, b, c), hair, (0, 1, .3))
    return dict(name="moose", title="MOOSE GARRITY", wide=1.16, arm=1.2, leg=1.14, belly=17, face=skin, back=skin, beard=True, lace=(222, 196, 140), paint=paint, extra=extra, hem=-46,
                skull=[(104, 11, 9, 12, 0, -4), (86, 30, 27, 31, 0, -3), (64, 31, 29, 32, 0, -3), (40, 28, 27, 26, 0, -3), (14, 19, 24, 12, 0, 0)])


def comet():
    """Kid Comet: a masked high flyer"""
    skin, blue, navy, gold, red, white = (200, 136, 96), (32, 100, 200), (22, 44, 112), (246, 200, 60), (212, 48, 38), (230, 232, 238)

    def paint(n, j, k):
        if n == "torso":
            return flesh(n, j, k, skin) if j <= 1 else gold if j == 2 and k in (0, 7, 3, 4, 1, 6) else tone(navy if k in (1, 2, 5, 6) and j > 2 else blue, .66 if j == 4 and k in (0, 1, 6, 7) else 1.0 if j < 5 else .92)
        if n == "hips":
            return red if j == 0 else blue
        if n == "head":
            return navy if k in (2, 3, 4) else blue
        return {"uarm": navy if j <= 1 else gold if j == 2 else None, "farm": (gold, red, tone(red, .8))[min(j, 2)], "thigh": tone(blue, (1, 1.05, .88)[min(j, 2)]), "shin": gold if j == 0 else red if j == 1 or k in (2, 3) else white, "foot": red if j < 2 else navy}.get(n) or flesh(n, j, k, skin)

    def extra(m, W):
        y = lambda v: HEAD + v
        for s in (1, -1):
            m.flat("head", ((s * 3, y(49), 29), (s * 21, y(61), 20), (s * 19, y(47), 21)), gold, (s * .3, 0, 1), 5)      # the mask's eyes
            r = [((0, y(72), 23), (0, y(94), 25)), ((0, y(88), 6), (0, y(116), 0)), ((0, y(82), -20), (0, y(106), -36)), ((0, y(60), -28), (0, y(66), -44))]
            for i, c in enumerate((gold, red, gold)):
                m.flat("head", (r[i][0], r[i + 1][0], r[i + 1][1], r[i][1]), c, (s, 0, 0))
        z = lambda y: np.interp(y, (34, 60, 85, 93, 112), (17, 18.5, 20.5, 32.5, 32.5)) * W + 3
        for a, b, c in (((30, 116), (34, 97), (12, 100)), ((40, 106), (18, 92), (17, 112))):      # a comet: a star of two triangles
            m.flat("chest", [(x * W, y, z(y) + 2) for x, y in (a, b, c)], white, (0, 0, 1), 6)
        m.flat("chest", [(x * W, y, z(y)) for x, y in ((18, 108), (30, 96), (12, 88), (4, 92))], gold, (0, 0, 1), 5)
        m.flat("chest", [(x * W, y, z(y)) for x, y in ((14, 88), (2, 90), (-22, 42))], gold, (0, 0, 1))
    return dict(name="comet", title="KID COMET", wide=.98, arm=1.0, leg=1.0, paint=paint, extra=extra, nose=False, lace=red,
                skull=[(96, 10, 8, 12, 0, -4), (76, 28, 26, 29, 0, -3), (44, 27, 30, 27, 0, -3), (13, 17, 25, 11, 0, 0)])


def regent():
    """Adrian Vale, "The Regent": a proud technician"""
    skin, wine, gold, black, blond, tape = (224, 164, 126), (140, 24, 48), (226, 180, 74), (38, 32, 40), (206, 152, 68), (226, 222, 210)

    def paint(n, j, k):
        if n == "hips":
            return gold if j == 0 else wine
        if n == "head":
            return blond if j == 0 or k in (2, 3, 4) or (j == 1 and k in (1, 5)) else skin
        return {"farm": (wine, flesh(n, j, k, skin), tape)[min(j, 2)], "shin": wine if j == 0 else gold if j == 1 else tone(black, 1.3 if k in (0, 4) else 1), "foot": wine if j < 2 else black, "thigh": wine if j == 0 else None}.get(n) or flesh(n, j, k, skin)

    def extra(m, W):
        dark = tone(blond, .78)
        m.block("head", (0, HEAD, 0), 1, BOX, [(72, 22, 6, 7, 0, -29), (22, 26, 8, 9, 0, -31), (-22, 15, 5, 6, 0, -30)], lambda j, k: dark if j else blond, True, True)      # long at the back
        y = lambda v: HEAD + v       # swept up at the front
        a, b, c, d, e = (-24, y(74), 21), (24, y(74), 21), (0, y(76), 30), (-15, y(104), 16), (15, y(104), 16)
        for f, o_, q in (((a, c, d), (-.5, 0, 1), blond), ((c, e, d), (0, .3, 1), blond), ((c, b, e), (.5, 0, 1), blond), ((d, e, (0, y(94), -14)), (0, 1, 0), dark), ((a, d, (-24, y(76), -4)), (-1, .3, 0), dark), ((b, e, (24, y(76), -4)), (1, .3, 0), dark),
                         ((d, (-24, y(76), -4), (0, y(94), -14)), (-1, 1, 0), dark), ((e, (24, y(76), -4), (0, y(94), -14)), (1, 1, 0), dark)):
            m.flat("head", f, q, o_)
    return dict(name="regent", title="ADRIAN VALE", wide=1.06, arm=1.12, leg=1.06, paint=paint, extra=extra, hem=-26, bare=skin, back=skin, face=skin, lace=gold,
                skull=[(97, 11, 9, 14, 0, -5), (76, 28, 26, 30, 0, -4), (46, 27, 28, 28, 0, -4), (12, 18, 26, 11, 0, 0)])


CAST = [moose, comet, regent]


def make(f):
    o = f()
    return o, build(o)
