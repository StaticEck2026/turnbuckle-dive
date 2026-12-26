"""The wrestlers' skeleton, its forward and inverse kinematics, and the body mesh.

Units here are 1/256 m; bake.py multiplies by 4 for the PS1 (1024 to the metre). Y is up, a body faces +Z, its left is +X.
Angles are degrees. Every bone's rest rotation is the identity, so a mesh is modelled standing with its arms down."""
import numpy as np

BONES = ["pelvis", "chest", "head", "uarmL", "farmL", "uarmR", "farmR",
         "thighL", "shinL", "footL", "thighR", "shinR", "footR"]
B = {n: i for i, n in enumerate(BONES)}
PARENT = [-1, 0, 1, 1, 3, 1, 5, 0, 7, 8, 0, 10, 11]
UARM, FARM, THIGH, SHIN, SOLE = 74, 66, 110, 108, 24
OFFSET = np.array([[0, 0, 0], [0, 26, 0], [0, 124, 0], [58, 100, 0], [0, -UARM, 0], [-58, 100, 0], [0, -UARM, 0],
                   [26, -8, 0], [0, -THIGH, 0], [0, -SHIN, 0], [-26, -8, 0], [0, -THIGH, 0], [0, -SHIN, 0]], float)
HIP = 8 + THIGH + SHIN + SOLE  # the pelvis's height with straight legs

# named points: (bone, offset)
POINTS = {
    "head": ("head", (0, 48, 0)), "chin": ("head", (0, 16, 22)), "neck": ("head", (0, 6, 0)),
    "nape": ("head", (0, 14, -18)), "crown": ("head", (0, 88, 0)), "face": ("head", (0, 44, 28)),
    "chest": ("chest", (0, 74, 36)), "back": ("chest", (0, 74, -34)), "belly": ("chest", (0, 14, 32)),
    "lowback": ("pelvis", (0, 14, -30)), "waistL": ("pelvis", (42, 16, 0)), "waistR": ("pelvis", (-42, 16, 0)),
    "pelvis": ("pelvis", (0, 0, 0)), "crotch": ("pelvis", (0, -30, 8)), "seat": ("pelvis", (0, -26, -30)),
    "shoulderL": ("chest", (58, 112, 0)), "shoulderR": ("chest", (-58, 112, 0)),
    "armpitL": ("chest", (50, 72, 6)), "armpitR": ("chest", (-50, 72, 6)),
    "ribL": ("chest", (54, 56, 10)), "ribR": ("chest", (-54, 56, 10)),
    "trapL": ("chest", (26, 122, 0)), "trapR": ("chest", (-26, 122, 0)),
    "bicepL": ("uarmL", (0, -40, 0)), "bicepR": ("uarmR", (0, -40, 0)),
    "elbowL": ("farmL", (0, 0, 0)), "elbowR": ("farmR", (0, 0, 0)),
    "wristL": ("farmL", (0, -FARM, 0)), "wristR": ("farmR", (0, -FARM, 0)),
    "handL": ("farmL", (0, -FARM - 16, 0)), "handR": ("farmR", (0, -FARM - 16, 0)),
    "thighL": ("thighL", (0, -55, 0)), "thighR": ("thighR", (0, -55, 0)),
    "hamL": ("thighL", (0, -80, -20)), "hamR": ("thighR", (0, -80, -20)),
    "lapL": ("thighL", (0, -60, 26)), "lapR": ("thighR", (0, -60, 26)),
    "kneeL": ("shinL", (0, 0, 16)), "kneeR": ("shinR", (0, 0, 16)),
    "ankleL": ("footL", (0, 0, 0)), "ankleR": ("footR", (0, 0, 0)),
}
# what rests on the mat: (bone, offset, radius)
CONTACT = [("head", (0, 48, -4), 25), ("chest", (30, 90, 0), 33), ("chest", (-30, 90, 0), 33), ("chest", (0, 40, 0), 29),
           ("pelvis", (16, 0, -4), 28), ("pelvis", (-16, 0, -4), 28),
           ("farmL", (0, 0, 0), 14), ("farmR", (0, 0, 0), 14), ("farmL", (0, -FARM - 18, 0), 12),
           ("farmR", (0, -FARM - 18, 0), 12), ("shinL", (0, 0, 0), 18), ("shinR", (0, 0, 0), 18),
           ("footL", (0, -SOLE, -14), 0), ("footL", (0, -SOLE, 40), 0), ("footL", (0, 6, 44), 0),
           ("footL", (0, 4, -18), 0), ("footR", (0, -SOLE, -14), 0), ("footR", (0, -SOLE, 40), 0),
           ("footR", (0, 6, 44), 0), ("footR", (0, 4, -18), 0)]


def rx(a):
    c, s = np.cos(np.radians(a)), np.sin(np.radians(a))
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])


def ry(a):
    c, s = np.cos(np.radians(a)), np.sin(np.radians(a))
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def rz(a):
    c, s = np.cos(np.radians(a)), np.sin(np.radians(a))
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


# channels: root x z yaw pitch roll, spine pitch yaw roll, head pitch yaw roll, arms (forward, side, twist in, elbow),
# legs (forward, side, twist out, knee, ankle)
CH = ["x", "z", "yaw", "pit", "rol", "sp", "sy", "sr", "hp", "hy", "hr"] + \
     ["la%d" % i for i in range(4)] + ["ra%d" % i for i in range(4)] + \
     ["ll%d" % i for i in range(5)] + ["rl%d" % i for i in range(5)]
CI = {n: i for i, n in enumerate(CH)}
LA, RA, LL, RL = CI["la0"], CI["ra0"], CI["ll0"], CI["rl0"]


def arm_rot(a, side):
    u = rx(-a[0]) @ rz(side * a[1]) @ ry(-side * a[2])
    return u, u @ rx(-a[3])


def leg_rot(a, side):
    t = rx(-a[0]) @ rz(side * a[1]) @ ry(side * a[2])
    s = t @ rx(a[3])
    return t, s, s @ rx(-a[4])


class Body:
    """A posed body: rotation R[bone] and position P[bone]."""

    def __init__(self, c, y=0.0):
        self.c = np.array(c, float)
        self.y = y
        self.solve()

    def solve(self):
        c = self.c
        R = [None] * 13
        R[0] = ry(c[2]) @ rx(c[3]) @ rz(c[4])
        R[1] = R[0] @ ry(c[6]) @ rx(c[5]) @ rz(c[7])
        R[2] = R[1] @ ry(c[9]) @ rx(c[8]) @ rz(c[10])
        for base, at, side in ((3, LA, 1), (5, RA, -1)):
            u, f = arm_rot(c[at:at + 4], side)
            R[base], R[base + 1] = R[1] @ u, R[1] @ f
        for base, at, side in ((7, LL, 1), (10, RL, -1)):
            t, s, f = leg_rot(c[at:at + 5], side)
            R[base], R[base + 1], R[base + 2] = R[0] @ t, R[0] @ s, R[0] @ f
        self.R = R
        self.place()

    def place(self):
        P = [None] * 13
        P[0] = np.array([self.c[0], self.y, self.c[1]])
        for b in range(1, 13):
            P[b] = P[PARENT[b]] + self.R[PARENT[b]] @ OFFSET[b]
        self.P = P

    def point(self, name):
        if isinstance(name, tuple):
            bone, off = name
        else:
            bone, off = POINTS[name]
        return self.P[B[bone]] + self.R[B[bone]] @ np.array(off, float)

    def low(self):
        return min(self.P[B[b]][1] + (self.R[B[b]] @ np.array(o, float))[1] - r for b, o, r in CONTACT)

    def ground(self, lift=0.0):
        self.y = self.y - self.low() + lift
        self.place()


def _dls(guess, lim, f, target, iters=14, keep=0.004):
    """damped least squares from a guess, which it stays near"""
    a = np.array(guess, float)
    g = a.copy()
    for _ in range(iters):
        p = f(a)
        e = target - p
        if np.dot(e, e) < 0.05:
            break
        J = np.zeros((3, len(a)))
        for i in range(len(a)):
            d = a.copy()
            d[i] += 0.5
            J[:, i] = (f(d) - p) / 0.5
        A = J.T @ J + 0.02 * np.eye(len(a))
        a = a + np.clip(np.linalg.solve(A, J.T @ e + keep * (g - a)), -25, 25)
        for i, (lo, hi) in enumerate(lim):
            a[i] = min(max(a[i], lo), hi)
    return a


ARM_LIM = [(-70, 200), (-60, 150), (-100, 120), (4, 145)]
LEG_LIM = [(-50, 130), (-25, 80), (0, 150)]


def ik_arm(body, side, target):
    """the arm's channels that bring the hand to a point"""
    at, base, s = (LA, 3, 1) if side == "L" else (RA, 5, -1)
    R1, sh = body.R[1], body.P[1] + body.R[1] @ OFFSET[base]
    hand = np.array([0, -FARM - 12, 0.0])
    elbow = np.array([0, -UARM, 0.0])

    def f(a):
        u, w = arm_rot(a, s)
        return sh + R1 @ (u @ elbow + w @ hand)
    return _dls(body.c[at:at + 4], ARM_LIM, f, target)


def ik_leg(body, side, target, foot_yaw=None):
    """the leg's channels that bring the ankle to a point with the sole level"""
    at, base, s = (LL, 7, 1) if side == "L" else (RL, 10, -1)
    R0, hip = body.R[0], body.P[0] + body.R[0] @ OFFSET[base]
    tw = body.c[at + 2]

    def f(a):
        t, w, _ = leg_rot((a[0], a[1], tw, a[2], 0), s)
        return hip + R0 @ (t @ np.array([0, -THIGH, 0.0]) + w @ np.array([0, -SHIN, 0.0]))
    g = body.c[at:at + 5]
    a = _dls((g[0], g[1], max(g[3], 12)), LEG_LIM, f, target)
    _, w, _ = leg_rot((a[0], a[1], tw, a[2], 0), s)
    S = R0 @ w
    # the ankle that levels the foot: the sole's forward direction to the horizontal
    fwd, up = S @ np.array([0, 0, 1.0]), S @ np.array([0, 1.0, 0])
    ank = np.degrees(np.arctan2(-fwd[1], up[1]))
    return np.array([a[0], a[1], tw, a[2], np.clip(ank, -50, 45)])


# ------------------------------------------------------------------------------------------------------------------
# The mesh: every part is a loft of rings around an axis; neighbouring rings may belong to two bones, which is what
# closes the elbows, knees, waist and neck (the PS1 transforms each vertex with its own bone and joins them on screen).

class Mesh:
    def __init__(self):
        self.verts = []   # (bone, x, y, z)
        self.quads = []   # ((i0, i1, i2, i3), ((u, v) * 4))

    def loft(self, rings, n, rect, axis="y", top_cap=True, end_cap=True, vs=None, power=1.0, span=1.0, phase=0.5):
        """rings: (bone, h, cx, cz, rx, rz). rect: the texture's (x, y, w, h). Column 0 is at the back."""
        x0, y0, w, h = rect
        # v runs along the bind pose
        H = []
        for r in rings:
            base = 0.0
            b = B[r[0]]
            while b > 0:
                base += OFFSET[b][1]
                b = PARENT[b]
            H.append(r[1] + (base if axis == "y" else 0))
        if vs is None:
            top, bot = H[0], H[-1]
            vs = [(top - a) / (top - bot) for a in H]
        ids = []
        for r in rings:
            row = []
            for k in range(n):
                a = 2 * np.pi * (k + phase - 0.5) / n + np.pi
                sx, cz = np.sin(a), np.cos(a)
                px = np.sign(sx) * abs(sx) ** power * r[4] + r[2]
                pz = np.sign(cz) * abs(cz) ** power * r[5] + r[3]
                row.append(len(self.verts))
                self.verts.append((B[r[0]], px, r[1], pz) if axis == "y" else (B[r[0]], -px, pz, r[1]))
            ids.append(row)

        def uv(k, v):
            return (x0 + 0.5 + (w - 1.0) * k / n, y0 + 0.5 + (h - 1.0) * v)
        for j in range(len(rings) - 1):
            for k in range(n):
                k2 = (k + 1) % n
                self.quads.append(((ids[j][k], ids[j][k2], ids[j + 1][k], ids[j + 1][k2]),
                                   (uv(k, vs[j]), uv(k + 1, vs[j]), uv(k, vs[j + 1]), uv(k + 1, vs[j + 1]))))
        for row, v, on, d in ((ids[0], vs[0], top_cap, 1), (ids[-1], vs[-1], end_cap, -1)):
            if not on:
                continue
            out = (0, d, 0) if axis == "y" else (0, 0, d)
            for k in range(1, n - 1, 2):   # a strip across the cap
                k2 = min(k + 2, n - 1)
                self.quad((row[0], row[k], row[k2], row[k + 1]), (uv(0, v), uv(k, v), uv(k2, v), uv(k + 1, v)), out)
        return ids

    def quad(self, idx, uvs, out):
        """a quad in strip order, turned to face the direction out"""
        V = [np.array(self.verts[i][1:], float) for i in idx]
        n = -np.cross(V[1] - V[0], V[2] - V[0]) - np.cross(V[2] - V[3], V[1] - V[3])
        if np.dot(n, np.array(out, float)) < 0:
            idx, uvs = (idx[1], idx[0], idx[3], idx[2]), (uvs[1], uvs[0], uvs[3], uvs[2])
        self.quads.append((tuple(idx), tuple(uvs)))

    def bind(self):
        """the vertices in the standing pose"""
        P = [np.zeros(3)] * 13
        for b in range(1, 13):
            P[b] = P[PARENT[b]] + OFFSET[b]
        return np.array([P[v[0]] + np.array(v[1:]) for v in self.verts])

    def normals(self):
        V = self.bind()
        N = np.zeros_like(V)
        for q, _ in self.quads:
            a, b, c, d = (V[i] for i in q)
            n = np.cross(b - a, c - a) + np.cross(d - b, c - b)
            for i in set(q):
                N[i] -= n
        # vertices of a fold share their place, not their index: join them
        L = np.linalg.norm(N, axis=1)
        L[L == 0] = 1
        return N / L[:, None]


# the texture's layout, 128 x 256
R_TORSO, R_HEAD, R_ARM, R_LEG, R_FOOT, R_HAIR = (0, 0, 128, 84), (0, 84, 64, 72), (64, 84, 64, 84), (0, 156, 64, 96), \
                                                (64, 168, 64, 40), (64, 208, 64, 44)


def body_mesh(bulk=1.0, hair=None, long_legs=False):
    m = Mesh()
    k = bulk
    m.loft([("chest", 123, 0, -2, 20, 17), ("chest", 113, 0, -3, 42 * k, 23), ("chest", 98, 0, -1, 58 * k, 32 * k),
            ("chest", 74, 0, 2, 58 * k, 37 * k), ("chest", 46, 0, 1, 50 * k, 33 * k), ("chest", 18, 0, 0, 44 * k, 29 * k),
            ("pelvis", 16, 0, 0, 43 * k, 29 * k), ("pelvis", -8, 0, -2, 46 * k, 33 * k), ("pelvis", -30, 0, -2, 32, 24)],
           10, R_TORSO, power=0.9, top_cap=False)
    m.loft([("head", 90, 0, -3, 10, 13), ("head", 80, 0, -3, 19, 22), ("head", 62, 0, -1, 24, 28),
            ("head", 44, 0, 1, 24, 28), ("head", 28, 0, 3, 22, 25), ("head", 13, 0, 7, 15, 18),
            ("head", 6, 0, -1, 18, 17), ("chest", 114, 0, -2, 21, 19)], 8, R_HEAD, end_cap=False)
    # the nose: a wedge on the face, textured from the face's own middle
    nb = len(m.verts)
    for p in ((-4, 50, 28), (4, 50, 28), (-6, 36, 27), (6, 36, 27), (0, 37, 36), (0, 49, 30)):
        m.verts.append((B["head"],) + p)
    u, v = R_HEAD[0] + 32, R_HEAD[1] + 37
    m.quad((nb + 5, nb + 0, nb + 4, nb + 2), ((u, v), (u - 2, v), (u, v + 9), (u - 3, v + 9)), (-1, 0, .5))
    m.quad((nb + 1, nb + 5, nb + 3, nb + 4), ((u + 2, v), (u, v), (u + 3, v + 9), (u, v + 9)), (1, 0, .5))
    m.quad((nb + 4, nb + 2, nb + 3, nb + 3), ((u, v + 9), (u - 3, v + 10), (u + 3, v + 10), (u + 3, v + 10)), (0, -1, .3))
    for s, up, fo in ((1, "uarmL", "farmL"), (-1, "uarmR", "farmR")):
        m.loft([(up, 17, -4 * s, 0, 12, 13), (up, 6, 0, 0, 22 * k, 23 * k), (up, -18, 2 * s, 0, 23 * k, 24 * k),
                (up, -42, 0, 1, 18 * k, 20 * k), (up, -64, 0, 0, 14 * k, 15 * k), (fo, -8, 0, 0, 15 * k, 15 * k),
                (fo, -24, 0, 0, 16 * k, 16 * k), (fo, -50, 0, 0, 11, 12), (fo, -66, 0, 0, 10, 11),
                (fo, -76, 0, 1, 11, 16), (fo, -92, 0, 1, 10, 15)], 6, R_ARM)
    for s, th, sh, ft in ((1, "thighL", "shinL", "footL"), (-1, "thighR", "shinR", "footR")):
        m.loft([(th, 14, 2 * s, -2, 22 * k, 28 * k), (th, -14, 2 * s, -1, 28 * k, 32 * k), (th, -52, 0, 0, 25 * k, 28 * k),
                (th, -94, 0, 1, 19 * k, 21 * k), (sh, -8, 0, 1, 18 * k, 20 * k), (sh, -34, 0, -4, 18 * k, 21 * k),
                (sh, -74, 0, -2, 13, 15), (sh, -102, 0, 0, 13, 14)], 6, R_LEG, top_cap=False, end_cap=False)
        m.loft([(ft, 46, 0, -17, 10, 7), (ft, 32, 0, -13, 15, 11), (ft, 4, 0, -5, 14, 19), (ft, -14, 0, -5, 12, 19),
                (ft, -20, 0, -8, 10, 14)], 6, R_FOOT, axis="z", power=0.7)
    if hair == "mohawk":
        for z0, y0_, z1, y1_ in ((30, 66, 24, 84), (24, 84, 6, 104), (6, 104, -16, 102), (-16, 102, -32, 82), (-32, 82, -34, 58)):
            i = len(m.verts)
            for x in (-6, 6):
                for (z, y, f) in ((z0, y0_, 0), (z1, y1_, 0)):
                    m.verts.append((B["head"], x, y, z))
                for (z, y, f) in ((z0, y0_, 1), (z1, y1_, 1)):
                    m.verts.append((B["head"], x, y * 0.72 + 12, z * 0.72))
            x0, y0 = R_HAIR[0] + 2, R_HAIR[1] + 2
            t = ((x0, y0), (x0 + 58, y0), (x0, y0 + 38), (x0 + 58, y0 + 38))
            m.quad((i + 0, i + 1, i + 2, i + 3), t, (-1, 0, 0))
            m.quad((i + 4, i + 5, i + 6, i + 7), t, (1, 0, 0))
            m.quad((i + 0, i + 1, i + 4, i + 5), t, (0, y0_ + y1_ - 130, z0 + z1))
    elif hair == "slick":
        m.loft([("head", 95, 0, -6, 12, 15), ("head", 84, 0, -4, 22, 26), ("head", 66, 0, -5, 27, 30),
                ("head", 40, 0, -14, 25, 21), ("head", 14, 0, -20, 19, 11)], 8, R_HAIR, end_cap=True)
    return m
