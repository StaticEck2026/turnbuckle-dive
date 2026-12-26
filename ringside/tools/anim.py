"""Keyframed animation for one body or for two that hold each other.

A key is a time (sixtieths of a second), a pose and an ease. Besides joint angles a pose can say what the body does to
the world, which is what keeps a throw together:
  hip      the pelvis's height; without it the body rests on the mat, `lift` above it
  fl, fr   where an ankle is planted: (x, z) or (x, z, height)
  gl, gr   what a hand holds: (whose, point[, offset]) with whose 'o' (the other body), 's' (its own) or 'w' (a place)
  at       which of its points is on which of the other's: (my point, the other's point, (x, y, z) in the other's facing)
Between two keys each of these is worked out for both and mixed."""
import numpy as np
from rig import Body, CH, CI, LA, RA, LL, RL, SOLE, ik_arm, ik_leg, rx, ry, rz

FPS = 60
STEP = 3  # sixtieths between baked samples


def pose(base=None, **k):
    p = dict(base or {})
    for n, v in k.items():
        p[n] = v
    return p


def channels(p):
    c = np.zeros(len(CH))
    for n, v in p.items():
        if n in ("la", "ra"):
            c[CI[n + "0"]:CI[n + "0"] + 4] = v
        elif n in ("ll", "rl"):
            c[CI[n + "0"]:CI[n + "0"] + 5] = v
        elif n in CI:
            c[CI[n]] = v
    return c


def ease(u, e):
    return {"s": u * u * (3 - 2 * u), "l": u, "i": u * u, "o": 1 - (1 - u) ** 2, "h": 0.0}[e]


def m2q(R):
    t = np.trace(R)
    if t > 0:
        s = np.sqrt(t + 1) * 2
        q = [s / 4, (R[2, 1] - R[1, 2]) / s, (R[0, 2] - R[2, 0]) / s, (R[1, 0] - R[0, 1]) / s]
    else:
        i = int(np.argmax(np.diag(R)))
        j, k = (i + 1) % 3, (i + 2) % 3
        s = np.sqrt(max(1 + R[i, i] - R[j, j] - R[k, k], 1e-12)) * 2
        q = [0, 0, 0, 0]
        q[0] = (R[k, j] - R[j, k]) / s
        q[1 + i] = s / 4
        q[1 + j] = (R[j, i] + R[i, j]) / s
        q[1 + k] = (R[k, i] + R[i, k]) / s
    q = np.array(q)
    return q / np.linalg.norm(q)


def q2m(q):
    w, x, y, z = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
                     [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
                     [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]])


def slerp(a, b, u):
    d = np.dot(a, b)
    if d < 0:
        b, d = -b, -d
    if d > .9995:
        q = a + (b - a) * u
    else:
        t = np.arccos(d)
        q = (np.sin((1 - u) * t) * a + np.sin(u * t) * b) / np.sin(t)
    return q / np.linalg.norm(q)


class Track:
    def __init__(self, keys):
        self.k = []
        for key in keys:
            t, p = key[0], key[1]
            c = channels(p)
            self.k.append((t, p, key[2] if len(key) > 2 else "s", c, m2q(ry(c[2]) @ rx(c[3]) @ rz(c[4]))))
        self.end = self.k[-1][0]

    def span(self, t):
        k = self.k
        if t <= k[0][0]:
            return k[0], k[0], 0.0
        for a, b in zip(k, k[1:]):
            if t < b[0]:
                return a, b, ease((t - a[0]) / (b[0] - a[0]), b[2])
        return k[-1], k[-1], 0.0


class Posed(Body):
    """a Body whose root rotation is a matrix of its own (a fall of 200 degrees has no good Euler path)"""

    def __init__(self, c, root):
        self.root = root
        super().__init__(c)

    def solve(self):
        super().solve()
        fix = self.root @ self.R[0].T
        self.R = [fix @ r for r in self.R]
        self.place()


def _put(body, key, other):
    """the root's place by one key"""
    p, c = key[1], key[3]
    if "at" in p and other is not None:
        mine, theirs = p["at"][0], p["at"][1]
        off = np.array(p["at"][2] if len(p["at"]) > 2 else (0, 0, 0), float)
        f = other.R[0] @ np.array([0, 0, 1.0])
        if abs(f[1]) > .8:   # lying or upside down: use the way its feet or head point
            f = other.R[0] @ np.array([0, -1.0 if f[1] > 0 else 1.0, 0])
        yaw = np.degrees(np.arctan2(f[0], f[2]))
        body.c[0] = body.c[1] = body.y = 0
        body.place()
        return other.point(theirs) + ry(yaw) @ off - body.point(mine)
    if p.get("hip") is not None:
        return np.array([c[0], p["hip"], c[1]])
    body.y = 0
    body.place()
    body.ground(p.get("lift", 0))
    return np.array([c[0], body.y, c[1]])


def _foot(p, side):
    f = p.get("f" + side)
    if f is None:
        return None
    return np.array([f[0], f[2] if len(f) > 2 else SOLE, f[1]], float)


def _pose(tr, t, other):
    a, b, u = tr.span(t)
    c = a[3] + (b[3] - a[3]) * u
    body = Posed(c, q2m(slerp(a[4], b[4], u)))
    pa = _put(body, a, other)
    pb = pa if a is b else _put(body, b, other)
    pos = pa + (pb - pa) * u
    body.c[0], body.y, body.c[1] = pos
    body.solve()
    for side, at in (("l", LL), ("r", RL)):
        fa, fb = _foot(a[1], side), _foot(b[1], side)
        if fa is None and fb is None:
            continue
        if fa is not None and fb is not None:
            tgt = fa + (fb - fa) * u
            d = np.hypot(fb[0] - fa[0], fb[2] - fa[2])
            if d > 6 and max(fa[1], fb[1]) <= SOLE + 1:
                tgt[1] += min(22, d * .35) * 4 * u * (1 - u)   # a step, not a slide
            w = 1.0
        else:
            tgt, w = (fa, 1 - u) if fb is None else (fb, u)
        s = ik_leg(body, side.upper(), tgt)
        body.c[at:at + 5] += (s - body.c[at:at + 5]) * w
    body.solve()
    return body, (a, b, u)


def _grip(body, sp, other):
    for side, at in (("l", LA), ("r", RA)):
        a, b, u = sp
        ga, gb = a[1].get("g" + side), b[1].get("g" + side)

        def where(g):
            who, pt = g[0], g[1]
            off = np.array(g[2] if len(g) > 2 else (0, 0, 0), float)
            if who == "w":
                return np.array(pt, float)
            return (other if who == "o" else body).point(pt) + off
        if ga is None and gb is None:
            continue
        if ga is not None and gb is not None:
            tgt, w = where(ga) * (1 - u) + where(gb) * u, 1.0
        else:
            tgt, w = (where(ga), 1 - u) if gb is None else (where(gb), u)
        s = ik_arm(body, side.upper(), tgt)
        body.c[at:at + 4] += (s - body.c[at:at + 4]) * w
    body.solve()


def frame(a, v, t, lead="a"):
    """both bodies at time t (v may be None)"""
    if v is None:
        A, sa = _pose(a, t, None)
        _grip(A, sa, None)
        return A, None
    if lead == "a":
        A, sa = _pose(a, t, None)
        V, sv = _pose(v, t, A)
    else:
        V, sv = _pose(v, t, None)
        A, sa = _pose(a, t, V)
    _grip(A, sa, V)
    _grip(V, sv, A)
    return A, V
