"""Three wrestlers for the PS1 made of nothing but polygons: no texture, one flat colour to each face, and every muscle,
seam, eye and star a facet of its own. blend.py puts them into Blender. Units, axes and bones are tools/rig.py's:
1/256 m, Y up, facing +Z, left is +X, standing with the arms down."""
import sys
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
from rig import B

# ------------------------------------------------------------------ solids
def ell(c, r, tilt=0.0):
    c, r = np.array(c, float), np.array(r, float)
    ca, sa = np.cos(np.radians(tilt)), np.sin(np.radians(tilt))

    def f(p):
        q = p - c
        if tilt:
            q = np.stack([q[..., 0] * ca + q[..., 1] * sa, -q[..., 0] * sa + q[..., 1] * ca, q[..., 2]], -1)
        k0 = np.linalg.norm(q / r, axis=-1)
        k1 = np.linalg.norm(q / (r * r), axis=-1)
        return k0 * (k0 - 1) / np.maximum(k1, 1e-6)
    return f


def cap(a, b, ra, rb):
    a, b = np.array(a, float), np.array(b, float)

    def f(p):
        t = np.clip(((p - a) @ (b - a)) / ((b - a) @ (b - a)), 0, 1)
        return np.linalg.norm(p - a - t[..., None] * (b - a), axis=-1) - (ra + (rb - ra) * t)
    return f


def smin(a, b, k):
    h = np.clip(.5 + .5 * (b - a) / k, 0, 1)
    return b + (a - b) * h - k * h * (1 - h)


class Solid:
    def __init__(self):
        self.parts, self.cuts, self.swell = [], [], []

    def add(self, k, *fs):
        self.parts += [(k, f) for f in fs]

    def two(self, k, c, r, tilt=0):   # a pair, left and right
        self.add(k, ell(c, r, tilt), ell((-c[0], c[1], c[2]), r, -tilt))

    def __call__(self, p):
        d = None
        for k, f in self.parts:
            v = f(p)
            d = v if d is None else smin(d, v, k)
        for k, f in self.cuts:
            d = -smin(-d, f(p), k)
        for lo, hi, t in self.swell:   # cloth and leather stand off the skin
            y = p[..., 1]
            d = d - t * np.clip((y - lo) / 1.2, 0, 1) * np.clip((hi - y) / 1.2, 0, 1)
        return d

    def grad(self, p, e=.6):
        g = np.stack([self(p + np.eye(3)[i] * e) - self(p - np.eye(3)[i] * e) for i in range(3)], -1)
        return g / np.maximum(np.linalg.norm(g, axis=-1, keepdims=True), 1e-6)


def hit(sd, o, d, far):
    """where the solid's outermost surface is on rays from o along d"""
    t = np.linspace(far, 0, 260)
    f = np.stack([sd(o + d * x) for x in t], -1)
    k = np.argmax(f <= 0, -1)
    k = np.where((f <= 0).any(-1), np.maximum(k, 1), len(t) - 1)
    i = np.arange(len(k))
    a, b = t[k - 1], t[k]
    fa, fb = f[i, k - 1], f[i, k]
    return a + (b - a) * np.clip(fa / np.where(fa - fb == 0, 1, fa - fb), 0, 1)



def torso(o):
    s, w = Solid(), o["wide"]
    s.add(1, ell((0, 98, -2), (50 * w, 54, 29 * w)))
    s.add(10, ell((0, 42, 0), (37 * w, 50, 24 * w)), ell((0, -2, -2), (45 * w, 32, 27 * w)))
    s.two(6, (45 * w, 90, -7), (17 * w, 40, 17 * w), -12)
    s.add(5, cap((8, 156, -8), (54, 128, -3), 13 * w, 13 * w), cap((-8, 156, -8), (-54, 128, -3), 13 * w, 13 * w))
    s.two(4, (18, 114, -22 * w), (22 * w, 32, 12), 18)
    s.two(2, (25 * w, 107, 22 * w), (26 * w, 18, 15 * w), -8)
    s.two(3, (20 * w, -8, -21 * w), (21 * w, 23, 17 * w))
    if o.get("belly"):
        s.add(10, ell((0, 34, 20), (48 * w, 44, 39 * w)))
    else:
        s.two(2, (10, 52, 20 * w), (11, 34, 9))
    s.add(5, cap((0, 128, -6), (0, 168, -3), 21 * w, 20 * w))
    return s


def arm(o):
    s, w = Solid(), o["arm"]
    s.add(1, cap((0, -4, 0), (0, -74, 0), 13 * w, 12 * w))
    s.add(2, ell((3, -8, 0), (22 * w, 25, 22 * w)))
    s.add(2, ell((-1, -43, 9 * w), (14 * w, 21, 14 * w)), ell((3, -38, -10 * w), (14 * w, 27, 13 * w)))
    s.add(3, cap((0, -74, 0), (0, -142, 0), 12 * w, 10 * w))
    s.add(3, ell((2, -94, 1), (16 * w, 25, 16 * w)))
    s.add(2, ell((0, -156, 1), (10 * w, 15, 15 * w)), ell((-3, -171, 0), (9.5 * w, 11, 14 * w)))
    return s


def leg(o):
    s, w = Solid(), o["leg"]
    s.add(1, cap((0, 8, -1), (0, -110, 0), 26 * w, 16 * w))
    s.add(2, ell((9, -46, 10), (17 * w, 42, 17 * w)), ell((-9, -58, 9), (15 * w, 36, 15 * w)), ell((0, -54, -13), (18 * w, 42, 15 * w)))
    s.add(2, ell((0, -110, 8), (13 * w, 13, 12 * w)))
    s.add(3, cap((0, -112, 0), (0, -218, 0), 15 * w, 13 * w))
    s.add(2, ell((0, -146, -8), (17 * w, 28, 14 * w)))
    return s


def foot(o):
    s = Solid()
    s.add(1, cap((0, 8, 0), (0, -8, -2), 16, 16))
    s.add(4, ell((0, -13, -8), (15, 14, 15)), cap((0, -10, 6), (0, -14, 34), 14, 13), ell((1, -14, 36), (17, 12, 16)))
    s.cuts.append((.5, lambda p: p[..., 1] + 24))
    return s


def head(o):
    s, j = Solid(), o.get("jaw", 1.0)
    s.add(1, ell((0, 60, -4), (24, 31, 28)))
    s.add(5, ell((0, 33, 6), (20 * j, 17, 19)))
    s.add(3, ell((0, 18, 17), (12 * j, 7, 8)), ell((14 * j, 25, 4), (7, 10, 10)), ell((-14 * j, 25, 4), (7, 10, 10)))
    s.add(2, cap((-15, 57, 20), (15, 57, 20), 4.5, 4.5))
    s.two(3, (15, 44, 17), (7.5, 5, 7))
    s.add(1, cap((0, 55, 24), (0, 41, 31), 2.6, 4.8))
    s.add(2, ell((0, 31, 22.5), (9.5, 4.5, 5)))
    s.add(5, cap((0, 22, -6), (0, -14, -6), 19 * o["neck"], 21 * o["neck"]))
    s.cuts.append((1, lambda p: np.minimum(ell((9.8, 50, 27), (6.4, 3.8, 5))(p), ell((-9.8, 50, 27), (6.4, 3.8, 5))(p))))
    if o.get("beard"):
        s.add(2, ell((0, 18, 18), (18, 15, 14)), ell((0, 2, 21), (13, 19, 9)), ell((14, 28, 8), (9, 14, 12)), ell((-14, 28, 8), (9, 14, 12)))
    if o.get("cap"):
        s.swell.append((63, 78, 3.4))
        s.add(2, ell((0, 74, -5), (26, 26, 30)))
    return s


# ------------------------------------------------------------------ polygons
class Mesh:
    def __init__(self):
        self.v, self.bone, self.q, self.col, self.part = [], [], [], [], []

    def vert(self, b, p):
        self.v.append(np.array(p, float))
        self.bone.append(b)
        return len(self.v) - 1

    def face(self, idx, col, out=None):
        """counter-clockwise from outside; out: turn it to face that way"""
        idx = list(idx)
        if out is not None:
            a, b, c = (self.v[i] for i in idx[:3])
            if np.dot(np.cross(b - a, c - a), np.array(out, float)) < 0:
                idx = idx[::-1]
        self.q.append(tuple(idx))
        self.col.append(tuple(col))


class Part:
    """rings of points cut from a solid and joined by quads; the painter gives each quad its colour"""

    def __init__(self, sd, at, side=1, scale=1.0):
        self.sd, self.at, self.side, self.k = sd, np.array(at, float), side, np.ones(3) * scale

    def cut(self, rings, ang, axis="y"):
        self.rings, self.ang, a = rings, ang, np.radians(np.array(ang, float))
        rows = []
        for _, y, cx, cz in rings:
            if axis == "y":
                o, d = np.tile([cx, y, cz], (len(a), 1)).astype(float), np.stack([np.sin(a), 0 * a, np.cos(a)], -1)
            else:
                o, d = np.tile([cx, cz, y], (len(a), 1)).astype(float), np.stack([np.sin(a), np.cos(a), 0 * a], -1)
            rows.append(o + d * hit(self.sd, o, d, 90)[:, None])
        self.P = np.array(rows)
        return self

    def mesh(self, m, name, paint, caps=(False, False), axis="y"):
        ids = [[m.vert(b, self.at + p * self.k * (self.side, 1, 1)) for p in row] for (b, *_), row in zip(self.rings, self.P)]
        n = len(ids[0])
        flip = (self.side < 0) != (axis == "z")
        for j in range(len(ids) - 1):
            for k in range(n):
                k2 = (k + 1) % n
                c = (self.P[j, k] + self.P[j, k2] + self.P[j + 1, k] + self.P[j + 1, k2]) / 4
                a0, a1 = self.ang[k], self.ang[k2]
                a = (a0 + (a1 if k2 else a1 + 360)) / 2
                f = [ids[j][k], ids[j + 1][k], ids[j + 1][k2], ids[j][k2]]
                f = f[::-1] if flip else f
                m.face(f if k < n // 2 else f[1:] + f[:1], paint(name, c, a, j, k))   # both halves folded alike
        for on, r, j in ((caps[0], 0, 0), (caps[1], len(ids) - 1, len(ids) - 2)):
            if on:
                row = ids[r]
                out = m.v[row[0]] * 0
                out[1 if axis == "y" else 2] = 1 if (r == 0) == (axis == "y") else -1
                for k in range(n // 2 - 1):
                    f = [row[k], row[k + 1], row[n - 2 - k], row[n - 1 - k]]
                    m.face(f, paint(name, self.P[r].mean(0), 0, j, -1), out)
        return ids

    def depth(self, x, y, z):
        t = np.linspace(95, 0, 500)
        return t[np.argmax(self.sd(np.stack([0 * t + x, 0 * t + y, z * t], -1)) <= 0)]

    def plane(self, pts, z=1):
        """the flat that lies on the surface under a shape, clear of every bump in it"""
        p = np.array(pts, float)
        c = p.mean(0)
        q = np.concatenate([c + (p - c) * f for f in (1, .66, .33)] + [(p + np.roll(p, 1, 0)) / 2, c[None]])
        d = np.array([self.depth(x, y, z) for x, y in q])
        A = np.c_[q, np.ones(len(q))]
        k = np.linalg.lstsq(A, d, rcond=None)[0]
        k[2] += max((d - A @ k).max(), 0)
        return k

    def patch(self, m, bone, pts, col, z=1, lift=.9, on=None):
        """a flat shape laid on the front or the back: pts are (x, y) in the part's frame"""
        k = self.plane(pts, z) if on is None else on
        i = [m.vert(bone, self.at + np.array([x, y, z * (k[0] * x + k[1] * y + k[2] + lift)]) * self.k * (self.side, 1, 1)) for x, y in pts]
        n = len(i)
        for k in range(0, n - 2, 2):   # quads off the first corner
            m.face([i[0], i[k + 1], i[k + 2]] + ([i[k + 3]] if k + 3 < n else []), col, (0, 0, z))


CHEST, HEAD_, SH = 26, 141, np.array([60, 126, 0.])
HIPL = np.array([26, -8, 0.])
TORSO_A = [-180, -154, -126, -92, -58, -30, 0, 30, 58, 92, 126, 154]
HEAD_A = [-180, -140, -104, -72, -44, -20, 0, 20, 44, 72, 104, 140]
LIMB_A = [-157, -112, -68, -23, 23, 68, 112, 157]


def build(o):
    m, w, pt = Mesh(), o["wide"], o["paint"]
    rows = [("chest", y, 0, z) for y, z in ((160, -5), (147, -6), (134, -5), (122, -2), (108, 0), (94, 0), (87, 0), (70, 0), (52, 0), (36, 0))]
    rows += [("pelvis", y, 0, z) for y, z in ((o.get("waist", 20), 0), (o.get("waist", 20) - 13, 0), (-12, -2), (-32, -2))]
    t = Part(torso(o), (0, 0, 0)).cut(rows, TORSO_A)
    t.P[6][5:8, 2] -= 0 if o.get("belly") else 2.5    # the step under the chest
    t.P[:, 6, 2] -= np.array([0, 0, 0, 3, 5, 4, 2, 3, 3, 3, 0, 0, 0, 0]) * (0 if o.get("belly") else 1)   # breastbone and the line below it
    t.P[-1] *= (.72, 1, .8)
    t.mesh(m, "torso", pt, (False, True))
    hd = Part(head(o), (0, HEAD_, 0), scale=(1.15, 1.03, 1.1))
    hr = o.get("head_rows", (90, 80, 68, 58, 50, 42, 35, 28, 18, 10, -8))
    hd.cut([("head", y, 0, -4 if y > 76 or y < 14 else 0) for y in hr[:-1]] + [("chest", hr[-1], 0, -6)], HEAD_A)
    hd.mesh(m, "head", pt, (True, False))
    face(m, hd, o)
    asd, lsd, fsd = arm(o), leg(o), foot(o)
    for a in o.get("arm_gear", ()):
        asd.swell.append(a)
    for a in o.get("leg_gear", ()):
        lsd.swell.append(a)
    for s, L in ((1, "L"), (-1, "R")):
        a = Part(asd, SH * (s, 1, 1), s).cut(
            [("uarm" + L, y, x, 0) for y, x in ((18, -2), (9, 0), (-9, 2), (-27, 2), (-44, 0), (-68, 0))] +
            [("farm" + L, y, 0, 0) for y in o.get("farm_rows", (-80, -94, -118, -140))] + [("farm" + L, y, x, 0) for y, x in ((-146, 0), (-156, 0), (-166, -1))], LIMB_A)
        a.P[0] = a.P[1] * (.55, 1, .55) + np.array([-4, 7, 0])
        a.mesh(m, "arm", pt, (True, True))
        i = [m.vert("farm" + L, SH * (s, 1, 1) + np.array(p, float) * (s * 1.1, 1, 1.1)) for p in ((4, -149, 11), (-5, -149, 13), (-5, -158, 21), (4, -158, 20), (-7, -171, 18), (0, -171, 17), (-3, -160, 11))]
        c = pt("arm", np.array([0, -165., 10]), 0, 11, 0)
        for f, d in (((0, 1, 2, 3), (0, 1, 1)), ((3, 2, 4, 5), (0, 0, 1)), ((0, 3, 5, 6), (s, 0, 0)), ((1, 2, 4, 6), (-s, 0, 0))):
            m.face([i[k] for k in f], c, d)
        for q, z in enumerate((10.5, 3.6, -3.4, -10)):   # four fingers, half closed
            e = (0, 2.5, 1.5, -2)[q]
            rows = [[(x + dx, y, z + dz) for dx, dz in ((g, 3.1), (-g, 3.1), (-g, -3.1), (g, -3.1))] for x, y, g in ((-1, -163, 4.6), (-3, -175 - e, 4), (-10, -183 - e, 3.2))]
            v = [[m.vert("farm" + L, SH * (s, 1, 1) + np.array(p, float) * (s * o["arm"], 1, o["arm"])) for p in row] for row in rows]
            for j in (0, 1):
                for k, d in enumerate(((0, 0, 1), (-s, 0 if j == 0 else 1, 0), (0, 0, -1), (s, -j, 0))):
                    k2 = (k + 1) % 4
                    m.face([v[j][k], v[j + 1][k], v[j + 1][k2], v[j][k2]], c, d)
            m.face(v[2], c, (-s, -1, 0))
        l = Part(lsd, HIPL * (s, 1, 1), s).cut(
            [("thigh" + L, y, x, 0) for y, x in ((8, 3), (-14, 2), o.get("hem", (-38, 0)), (-62, 0), (-93, 0))] +
            [("thigh" + L, -103, 0, 0)] + [("shin" + L, y, 0, 0) for y in (-122, -130, -147, -174, -212)], LIMB_A)
        l.P[0] = l.P[0] * (.7, 1, .8)
        l.mesh(m, "leg", pt)
        for y in o.get("laces", ()):   # crossed laces, each a strip
            for q in (1, -1):
                l.patch(m, "shin" + L, [(-7, y - q * 4 - 1.2), (-7, y - q * 4 + 1.2), (7, y + q * 4 + 1.2), (7, y + q * 4 - 1.2)], o["lace"], lift=1.0)
        f = Part(fsd, (HIPL + (0, -218, 0)) * (s, 1, 1), s).cut([("foot" + L, z, 0, cy) for z, cy in ((-22, -12), (-13, -6), (6, -6), (20, -10), (38, -15), (50, -17))],
                                                             [-150, -90, -50, -18, 18, 50, 90, 150], "z")
        f.P[1:3, [2, 3, 4, 5], 1] = 9
        f.mesh(m, "foot", pt, (True, True), "z")
    if o.get("extra"):
        o["extra"](m, t, hd)
    return m


def face(m, h, o):
    """eyes, brows and mouth: polygons on polygons"""
    for s in (1, -1):
        P = lambda *p: [(s * x, y) for x, y in p]
        white = P((4.5, 47.6), (6, 52.4), (14, 52.8), (15.8, 48.4))
        on = h.plane(white)
        if o.get("mask"):
            ring = P((2, 45), (3, 56), (18, 60), (19.5, 46))
            on = h.plane(ring)
            h.patch(m, "head", ring, o["trim"], lift=.2, on=on)
        h.patch(m, "head", white, (236, 232, 224), lift=.9, on=on)
        h.patch(m, "head", P((7.4, 47.9), (7.4, 52.4), (12, 52.6), (12, 48.1)), o["iris"], lift=1.5, on=on)
        h.patch(m, "head", P((3.5, 51.6), (4, 55.2), (17, 58.4), (17.5, 54.4)), o["brow"], lift=1.8, on=on if o.get("mask") else None)
    h.patch(m, "head", ((-8, 32), (8, 32), (6.5, 28.6), (-6.5, 28.6)), o.get("lip", (150, 78, 70)), lift=1.2)
    h.patch(m, "head", ((-8.4, 31.4), (0, 32.2), (8.4, 31.4), (0, 30.2)), (64, 26, 26), lift=1.8)


def shade(c, k):
    return tuple(int(min(max(v * k, 0), 255)) for v in c)


def star(cx, cy, r, inner=.42, rot=0.0):
    return [(cx + (r if i % 2 == 0 else r * inner) * np.sin(np.pi * i / 5 + rot), cy + (r if i % 2 == 0 else r * inner) * np.cos(np.pi * i / 5 + rot)) for i in range(10)]


def lay_star(m, part, bone, cx, cy, r, col, z=1, rot=0.0, lift=1.2):
    p = star(cx, cy, r, rot=rot)
    on = part.plane(star(cx, cy, r, rot=rot), z)
    for k in range(0, 10, 2):
        part.patch(m, bone, [(cx, cy), p[k - 1], p[k], p[k + 1]], col, z, lift, on)


# ------------------------------------------------------------------ the three
def moose():
    """Moose Garrity: a super heavyweight from the timber country"""
    skin, hair, red, black, gold, boot = (214, 152, 118), (104, 58, 28), (176, 34, 28), (34, 30, 34), (220, 178, 76), (158, 100, 48)

    def paint(n, p, a, j, k):
        side = abs(a)
        if n == "torso":
            if j == 10:
                return black
            wear = j >= 7 or (j >= 6 and side < 100) or (j == 5 and side > 40) or (j <= 6 and j >= 1 and 30 < side < 58) or (j <= 6 and j >= 1 and 126 < side < 154)
            if wear:
                return red if (j + k) % 2 else black
            return skin
        if n == "head":
            if j == 1 or j == 0:
                return (36, 88, 54)
            if j == 2:
                return gold
            if j >= 6 and side < 104 or (j >= 4 and 72 < side < 104):
                return hair if (j + k) % 2 else shade(hair, 1.16)
            return hair if side > 104 and j < 6 else skin
        if n == "arm":
            return black if j == 8 else (52, 62, 84) if j == 3 else skin
        if n == "leg":
            return (red if (j + k) % 2 else black) if j < 2 else skin if j < 4 else black if j == 5 else boot if j >= 6 else skin
        return shade(boot, .62) if j == -1 or p[1] < -20 else boot

    def extra(m, t, h):
        badge = [(0, 78), (12, 72), (15, 60), (10, 48), (0, 43), (-10, 48), (-15, 60), (-12, 72)]
        on = t.plane(badge)
        t.patch(m, "chest", badge, gold, lift=.6, on=on)
        for y, r in ((54, 9), (60, 7), (66, 4.5)):
            t.patch(m, "chest", [(-r, y - 2), (0, y + 8), (r, y - 2)], (24, 74, 44), lift=1.3 + (y - 54) * .05, on=on)
        t.patch(m, "chest", [(-2, 47), (-2, 52), (2, 52), (2, 47)], (90, 54, 28), lift=1.3, on=on)
        t.patch(m, "pelvis", [(-9, 8.5), (-9, 18.5), (9, 18.5), (9, 8.5)], gold, lift=1.6)
        t.patch(m, "pelvis", [(-5, 11), (-5, 16), (5, 16), (5, 11)], black, lift=2.4)
        h.patch(m, "head", [(-12, 33), (0, 37.5), (12, 33), (0, 33)], hair, lift=1.6)
    return dict(name="moose", title="MOOSE GARRITY", wide=1.24, arm=1.22, leg=1.2, neck=1.2, jaw=1.12, belly=True, beard=True, cap=True, laces=(-140, -153, -166, -179, -192, -205), lace=(232, 208, 150), iris=(56, 92, 58), brow=(74, 40, 20),
                arm_gear=((-141, -117, 1.8),), leg_gear=((-123, -102, 3), (-230, -129, 2.5)), hem=(-40, 0), head_rows=(98, 88, 77, 64, 56, 48, 40, 33, 22, 6, -14), paint=paint, extra=extra)


def comet():
    """Kid Comet: a masked high flyer"""
    skin, blue, navy, gold, red, white = (196, 132, 92), (28, 98, 196), (18, 40, 104), (248, 200, 56), (214, 48, 36), (232, 234, 240)

    def paint(n, p, a, j, k):
        side = abs(a)
        if n == "torso":
            if j <= 1:
                return skin
            if j == 2:
                return gold
            if j == 10:
                return red
            return blue if j > 10 else navy if 58 < side < 154 else blue
        if n == "head":
            if j == 9:
                return skin
            if j == 8:
                return gold
            return navy if side > 92 else blue
        if n == "arm":
            return navy if j < 2 else gold if j == 2 else skin if j < 6 else skin if j > 10 else gold if j == 6 else blue if j == 7 else red
        if n == "leg":
            if j >= 7:
                return red if j == 8 else white
            if j == 6:
                return gold
            fire = {3: 1 if k % 2 else 0, 4: 2 if k % 2 else 1, 5: 2}.get(j, 0)
            return (blue, gold, red)[fire] if j < 6 else white
        return navy if p[1] < -20 else red if p[2] > 12 else white

    def extra(m, t, h):
        for i, c in enumerate((gold, (240, 130, 40), red)):
            t.patch(m, "chest", [(8 + i * 3.4, 101 - i * 2.4), (-27 + i * 11, 62 - i * 6), (-16 + i * 11, 56 - i * 6), (11.4 + i * 3.4, 98.6 - i * 2.4)], c, lift=1.6)
        lay_star(m, t, "chest", 14, 104, 17, white, rot=.3, lift=2.2)
        lay_star(m, t, "chest", 14, 104, 11.5, red, rot=.3, lift=3.0)
        lay_star(m, t, "chest", 0, 100, 25, white, -1, .2, 1.8)
        lay_star(m, t, "chest", 0, 100, 17, red, -1, .2, 2.8)
        t.patch(m, "pelvis", [(-8, 8), (-10, 13.5), (-8, 19), (8, 19), (10, 13.5), (8, 8)], gold, lift=1.8)
        h.patch(m, "head", [(-10.5, 34.5), (10.5, 34.5), (8.6, 26), (-8.6, 26)], gold, lift=.7)
        lay_star(m, h, "head", 0, 70, 9.5, white, lift=1.2)
        pts = ((25, 72, 24, 84), (12, 88, 6, 108), (-8, 90, -20, 112), (-25, 76, -42, 94), (-31, 58, -46, 62))
        for s in (1, -1):   # the fin
            r = [(m.vert("head", h.at + np.array([s * 3, y0 - 4, z0]) * h.k), m.vert("head", h.at + np.array([0, y1, z1.__float__()]) * h.k)) for z0, y0, z1, y1 in pts]
            for i in range(4):
                m.face([r[i][0], r[i + 1][0], r[i + 1][1], r[i][1]], (gold, (240, 130, 40), red, (240, 130, 40))[i], (s, 0, 0))
    return dict(name="comet", title="KID COMET", wide=1.0, arm=1.02, leg=1.02, neck=.96, mask=True, trim=gold, iris=(60, 36, 24), brow=navy,
                arm_gear=((-160, -80, 1.6),), leg_gear=((-230, -129, 2.2),), paint=paint, extra=extra, farm_rows=(-80, -90, -112, -138))


def regent():
    """Adrian Vale, "The Regent": a proud technician"""
    skin, wine, gold, black, blond, tape = (222, 162, 124), (140, 22, 46), (232, 184, 72), (34, 28, 36), (214, 158, 70), (228, 224, 212)
    ink = (62, 66, 88)

    def paint(n, p, a, j, k):
        side = abs(a)
        if n == "torso":
            return gold if j == 9 else wine if j >= 10 else shade(skin, .82) if (j == 5 and side < 60) or (j in (6, 7, 8) and side < 32) else shade(skin, .92) if j in (6, 7, 8) and side < 100 else skin
        if n == "head":
            hair = j <= 1 or (side > 72 and j < 9) or (side > 44 and j <= 2)
            return (blond if (j + k) % 2 else shade(blond, .86)) if hair else skin
        if n == "arm":
            return ink if j == 3 else wine if j == 5 else gold if j == 6 else tape if j in (9, 10) else skin
        if n == "leg":
            if j == 4:
                return gold
            if j == 5:
                return black
            if j == 6:
                return gold
            if j >= 7:
                return black
            return (gold if j % 2 else black) if k == 5 else wine
        return tape if p[1] < -20 else wine if p[2] > 28 else black

    def crown(m, t, bone, x, y, r, lift):
        for i in (-1, 0, 1):
            t.patch(m, bone, [(x + (i - .5) * r * .62, y), (x + i * r * .72, y + r * (1.0 if i == 0 else .82)), (x + (i + .5) * r * .62, y)], gold, lift=lift)
        t.patch(m, bone, [(x - r * .93, y - r * .4), (x - r * .93, y + .3), (x + r * .93, y + .3), (x + r * .93, y - r * .4)], gold, lift=lift)

    def extra(m, t, h):
        crown(m, t, "pelvis", 0, 1, 13, 1.8)
        for s in (1, -1):   # six flats for the stomach
            for y0, y1, x in ((84, 72, 15), (69.5, 57.5, 14), (55, 40, 13)):
                t.patch(m, "chest", [(s * 1.6, y1), (s * 1.6, y0), (s * x, y0 - 1), (s * (x - 1.5), y1 + 1)], shade(skin, 1.05), lift=.8)
        for s in (1, -1):   # the ink on his back: wings of straight feathers
            for i in range(4):
                t.patch(m, "chest", [(s * 5, 112 - i * 10), (s * (38 - i * 7), 124 - i * 12), (s * (35 - i * 7), 116 - i * 12), (s * 5, 105 - i * 10)], ink, -1, 1.4)
        tail = Solid()
        tail.add(1, cap((0, 46, -30), (0, 4, -37), 13, 13), cap((0, 4, -37), (0, -40, -36), 12, 5))
        Part(tail, h.at, scale=h.k).cut([("head", y, 0, z) for y, z in ((50, -30), (32, -33), (24, -34), (2, -37), (-40, -36))], [-150, -90, -30, 30, 90, 150]).mesh(
            m, "tail", lambda n, p, a, j, k: wine if j == 1 else blond if (j + k) % 2 else shade(blond, .86), (False, True))
    return dict(name="regent", title="ADRIAN VALE", wide=1.08, arm=1.12, leg=1.07, neck=1.05, jaw=1.06, iris=(60, 116, 164), brow=(120, 78, 34), waist=22, laces=(-140, -153, -166, -179, -192, -205), lace=gold,
                arm_gear=((-90, -67, 2.2), (-159, -119, .8)), leg_gear=((-123, -102, 2.6), (-230, -129, 2.2)), farm_rows=(-81, -89, -106, -120), paint=paint, extra=extra)


CAST = [moose, comet, regent]


def make(f):
    o = f()
    return o, build(o)
