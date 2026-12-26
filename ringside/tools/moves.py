"""Every animation of the match: the two wrestlers' own, the ones they share, and the referee's.

The attacker starts at the origin facing +Z; in a hold the other stands in front of it and faces it. Times are sixtieths
of a second. A body lying on its back has pitch -90 and its feet point the way it faces; on its front, 90, its head."""
from anim import Track, pose
import numpy as np

SINGLE, PAIR = {}, {}


def single(name, keys, loop=False, ev=(), **k):
    SINGLE[name] = dict(track=Track(keys), loop=loop, ev=list(ev), **k)


def pair(name, a, v, ev=(), aend="up", vend="back", loop=False, lead="a", **k):
    """aend/vend: up, back (lying face up), front (face down), groggy"""
    PAIR[name] = dict(a=Track(a), v=Track(v), ev=list(ev), aend=aend, vend=vend, loop=loop, lead=lead, **k)


GL, GR = (52, 6, 10, 100), (40, 10, 12, 112)     # the guard
HANG = (6, 12, 10, 14)
LEG = (0, 4, 8, 8, 0)


def st(x=0, z=0, yaw=0, hip=236, w=25, d=20, lead=1, **k):
    """on both feet: the left one ahead when lead is 1"""
    s, c = np.sin(np.radians(yaw)), np.cos(np.radians(yaw))

    def foot(fx, fz):
        return (x + c * fx + s * fz, z - s * fx + c * fz)
    p = dict(x=x, z=z, yaw=yaw, hip=hip, fl=foot(w, d * lead), fr=foot(-w, -d * lead), sp=10, la=GL, ra=GR,
             ll=(20, 4, 10, 25, 0), rl=(10, 4, 14, 25, 0), hp=-4)
    p.update(k)
    return p


def back(x=0, z=0, yaw=0, **k):
    p = dict(x=x, z=z, yaw=yaw, pit=-90, la=(12, 48, 0, 22), ra=(18, 52, 0, 30), ll=(4, 10, 14, 6, -30),
             rl=(22, 9, 14, 40, -24), hp=-4)
    p.update(k)
    return p


def front(x=0, z=0, yaw=0, **k):
    p = dict(x=x, z=z, yaw=yaw, pit=90, la=(112, 48, 0, 72), ra=(60, 62, 0, 60), ll=(-2, 8, 12, 6, -40),
             rl=(2, 14, 14, 16, -40), hp=-6, hy=50)
    p.update(k)
    return p


# ---------------------------------------------------------------------------------------------------- on their own
def singles():
    # Buck: square, fists up, a slow bounce
    b0 = st(sp=14, la=(48, 6, 28, 104), ra=(38, 10, 34, 112), hip=230, d=24)
    single("idle_b", [(0, b0), (26, pose(b0, hip=226, sp=17, la=(44, 8, 26, 100), ra=(34, 12, 32, 108))), (52, b0)], True)
    # Silas: side on, open hands, weight rolling from foot to foot
    s0 = st(yaw=0, sp=6, sy=-16, hy=16, hip=233, la=(44, 14, 18, 70), ra=(24, 16, 26, 84), d=28)
    single("idle_s", [(0, s0), (22, pose(s0, hip=229, x=5, la=(52, 16, 14, 62), ra=(28, 14, 26, 92))),
                      (44, pose(s0, hip=233, x=0)), (66, pose(s0, hip=229, x=-5, la=(38, 12, 22, 78), ra=(20, 20, 24, 74))),
                      (88, s0)], True)

    def gait(n, hip, lean, th, kn, arm, el, bob):
        ks = []
        for i, t in enumerate((0, n, 2 * n, 3 * n, 4 * n)):
            f = i % 4
            sg = 1 if f in (0, 1) else -1
            if f in (0, 2):   # contact
                a = (th, 3, 6, 10, 8), (-th * .8, 3, 8, 24, -14)
            else:             # passing
                a = (4, 3, 6, 10, 0), (th * .6, 3, 8, kn, 4)
            ll, rl = a if sg > 0 else a[::-1]
            sw = arm if f == 0 else -arm if f == 2 else 0
            ks.append((t, dict(sp=lean, sy=-sw * .22, hp=-lean * .6, hy=sw * .18, la=(12 - sw, 9, 14, el),
                               ra=(12 + sw, 9, 14, el), ll=ll, rl=rl, lift=bob if f in (1, 3) else 0), "l"))
        return ks
    single("walk", gait(9, 0, 9, 24, 48, 24, 58, 0), True)
    single("run", gait(6, 0, 22, 46, 100, 58, 88, 9), True)
    single("back", [(36 - t, *r) for t, *r in reversed(gait(9, 0, 4, 18, 36, 14, 80, 0))], True)

    # --- blows. The hit event's time is when it lands.
    s = st()
    face = 418
    single("jab", [(0, s), (4, pose(s, sy=20, ra=(30, 20, 40, 130)), "o"),
                   (9, pose(s, sy=-34, sp=14, z=12, gr=("w", (-2, face, 118)), ra=(88, 0, 0, 14)), "i"),
                   (13, pose(s, sy=-34, sp=14, z=12, gr=("w", (-2, face, 116)), ra=(88, 0, 0, 14))), (24, s)],
           ev=[(9, "hit", 0)])
    single("hook", [(0, s), (11, pose(s, sy=52, sp=4, hip=226, ra=(60, 66, 10, 96), la=(60, 10, 30, 90)), "o"),
                    (18, pose(s, sy=-58, sp=16, z=18, hip=228, ra=(92, 14, 70, 48), la=(20, 20, 20, 90),
                              gr=("w", (10, face, 112))), "i"),
                    (24, pose(s, sy=-70, sp=20, z=18, ra=(88, -30, 60, 60))), (40, s)], ev=[(5, "whoosh", 0), (18, "hit", 1)])
    single("gutkick", [(0, s), (8, pose(s, rl=(70, 0, 0, 100, 0), fr=None, sp=4, hip=236), "o"),
                       (13, pose(s, rl=(84, 0, 0, 8, 10), fr=None, sp=-12, z=10, hip=236, la=(20, 40, 0, 60), ra=(10, 40, 0, 50)), "i"),
                       (18, pose(s, rl=(84, 0, 0, 10, 10), fr=None, sp=-12, z=10, hip=236)), (32, s)], ev=[(13, "hit", 2)])
    single("chop", [(0, s), (10, pose(s, sy=44, ra=(86, -44, 80, 100), sp=6), "o"),
                    (17, pose(s, sy=-40, z=16, ra=(84, 26, 0, 12), sp=12, gr=("w", (-4, 350, 116))), "i"),
                    (23, pose(s, sy=-50, z=16, ra=(80, 60, 0, 12))), (38, s)], ev=[(17, "hit", 1)])
    single("elbow", [(0, s), (10, pose(s, sy=50, ra=(82, 30, 90, 140), hip=228), "o"),
                     (17, pose(s, sy=-64, z=34, sp=10, ra=(88, 20, 90, 142), hip=232), "i"),
                     (22, pose(s, sy=-70, z=34, sp=12, ra=(88, 10, 90, 142))), (38, s)], ev=[(17, "hit", 1)])
    ru = dict(sp=20, hip=236, ll=(40, 3, 6, 20, 0), rl=(-30, 3, 6, 40, -10), la=(40, 9, 14, 88), ra=(-20, 9, 14, 88))
    single("lariat", [(0, ru), (6, pose(ru, ra=(80, 88, 0, 20), sp=12, sy=30, ll=(-20, 3, 6, 40, 0), rl=(40, 3, 6, 40, 0)), "o"),
                      (12, pose(ru, ra=(88, 50, 0, 10), sp=14, sy=-30, z=0), "i"),
                      (20, pose(ru, ra=(86, 0, 40, 40), sp=24, sy=-54, hip=226, ll=(30, 3, 6, 50, 0), rl=(-10, 3, 6, 40, 0))),
                      (36, st())], ev=[(3, "whoosh", 0), (11, "hit", 3)], slide=1)
    single("bigboot", [(0, ru), (7, pose(ru, rl=(80, 0, 0, 110, 0), ll=(0, 3, 6, 14, 0), sp=0), "o"),
                       (12, pose(ru, rl=(118, 0, 0, 10, 20), ll=(-12, 3, 6, 6, 0), sp=-18, pit=-14, la=(10, 60, 0, 40), ra=(10, 60, 0, 40)), "i"),
                       (20, pose(ru, rl=(112, 0, 0, 14, 20), ll=(-12, 3, 6, 6, 0), sp=-16, pit=-12)), (38, st())],
           ev=[(4, "whoosh", 0), (12, "hit", 3)], slide=1)
    # blows on a man who is down: he lies 40 ahead
    single("stomp", [(0, s), (9, pose(s, rl=(84, 4, 4, 96, 0), fr=None, sp=20, la=(30, 40, 0, 60), ra=(20, 40, 0, 60)), "o"),
                     (15, pose(s, fr=(-6, 46, 52), rl=(60, 0, 0, 60, 0), sp=30, z=8, hip=226), "i"),
                     (19, pose(s, fr=(-6, 46, 50), rl=(60, 0, 0, 60, 0), sp=30, z=8, hip=226)), (32, s)], ev=[(15, "ghit", 0)])
    single("fistdrop", [(0, s), (14, pose(s, hip=240, ra=(170, 10, 0, 40), sp=-8, z=10, la=(60, 20, 10, 60)), "o"),
                        (24, dict(z=6, lift=0, pit=30, sp=44, ra=(70, -10, 0, 10), la=(40, 30, 0, 40), ll=(70, 14, 6, 100, -30),
                                  rl=(20, 10, 6, 100, -40), gr=("w", (0, 50, 78))), "i"),
                        (34, dict(z=6, pit=30, sp=46, ra=(70, -10, 0, 10), la=(40, 30, 0, 40), ll=(70, 14, 6, 100, -30),
                                  rl=(20, 10, 6, 100, -40), gr=("w", (0, 52, 78)))), (56, s)], ev=[(24, "ghit", 1)])
    single("elbowdrop", [(0, s), (12, pose(s, hip=222, ra=(150, 20, 60, 120), sp=6), "o"),
                         (20, dict(z=20, lift=44, pit=-20, rol=30, ra=(120, 60, 60, 130), la=(30, 60, 0, 30), ll=(50, 6, 0, 20, 0), rl=(30, 6, 0, 40, 0)), "o"),
                         (29, dict(z=0, yaw=0, pit=-62, rol=74, sp=16, ra=(80, 58, 0, 120), la=(60, 40, 0, 40), ll=(60, 6, 0, 50, 0), rl=(20, 6, 0, 40, 0), lift=22), "i"),
                         (40, dict(z=0, yaw=0, pit=-60, rol=74, sp=16, ra=(80, 58, 0, 120), la=(60, 40, 0, 40), ll=(60, 6, 0, 60, 0), rl=(20, 6, 0, 50, 0), lift=20)),
                         (54, dict(z=-20, pit=20, sp=30, la=(40, 20, 0, 30), ra=(50, 10, 0, 30), ll=(80, 10, 6, 100, 0), rl=(10, 10, 6, 100, -40))),
                         (70, s)], ev=[(29, "ghit", 2)])
    # --- taking it
    single("hit_hi", [(0, s), (4, pose(s, sp=-20, hp=-34, hy=26, sy=22, z=-14, la=(10, 40, 0, 50), ra=(0, 40, 0, 50)), "o"),
                      (14, pose(s, sp=-10, hp=-12, hy=10, z=-20, hip=228)), (26, st(z=-16))])
    single("hit_lo", [(0, s), (4, pose(s, sp=48, hp=20, pit=14, z=-12, hip=222, la=(50, 0, 60, 90), ra=(50, 0, 60, 90)), "o"),
                      (20, pose(s, sp=54, hp=10, pit=18, z=-14, hip=216, la=(46, -4, 70, 96), ra=(46, -4, 70, 96))), (38, st(z=-10))])
    gr = st(sp=26, hp=30, hip=222, la=(8, 16, 10, 20), ra=(14, 14, 10, 26), w=32)
    single("groggy", [(0, gr), (24, pose(gr, x=9, sr=-10, hr=-14, hip=216, sp=32)), (48, pose(gr, x=0, sp=22, hp=16)),
                      (72, pose(gr, x=-9, sr=10, hr=14, hip=216, sp=30)), (96, gr)], True)
    single("fall_b", [(0, st()), (5, dict(z=-24, pit=-24, sp=-16, hp=-24, lift=8, la=(70, 40, 0, 30), ra=(80, 40, 0, 30), ll=(20, 6, 6, 20, 0), rl=(30, 6, 6, 30, 0)), "o"),
                      (17, back(z=-70, ll=(46, 10, 10, 30, 0), rl=(56, 10, 10, 40, 0), la=(30, 80, 0, 10), ra=(30, 80, 0, 10)), "i"),
                      (22, back(z=-76, lift=5, ll=(20, 10, 10, 20, -20), rl=(30, 10, 10, 40, -20)), "o"), (32, back(z=-80), "i")],
           ev=[(17, "thud", 1)])
    single("flip_b", [(0, st()), (6, dict(z=-20, pit=-60, lift=50, sp=-10, la=(80, 60, 0, 20), ra=(80, 60, 0, 20), ll=(50, 8, 6, 20, 0), rl=(60, 8, 6, 30, 0)), "o"),
                      (13, dict(z=-50, pit=-130, lift=58, sp=10, la=(60, 80, 0, 20), ra=(60, 80, 0, 20), ll=(60, 8, 6, 40, 0), rl=(70, 8, 6, 60, 0)), "l"),
                      (22, back(z=-84, pit=-100, hp=30, sp=20, ll=(70, 10, 10, 30, 0), rl=(80, 10, 10, 40, 0)), "i"),
                      (28, back(z=-92, lift=8), "o"), (38, back(z=-98), "i")], ev=[(22, "thud", 2)])
    single("fall_f", [(0, st()), (10, dict(z=20, pit=30, sp=20, lift=0, la=(70, 20, 0, 40), ra=(80, 20, 0, 40), ll=(20, 6, 6, 60, 0), rl=(10, 6, 6, 70, 0))),
                      (22, front(z=74, la=(130, 30, 0, 80), ra=(130, 30, 0, 80)), "i"), (32, front(z=78))], ev=[(22, "thud", 1)])
    b_, f_ = back(), front()
    single("lie_b", [(0, b_), (45, pose(b_, hp=6, sp=5, ra=(24, 46, 0, 40))), (90, b_)], True)
    single("lie_f", [(0, f_), (45, pose(f_, hp=-14, sp=-4)), (90, f_)], True)
    single("ghit_b", [(0, b_), (4, pose(b_, sp=34, hp=26, ll=(50, 8, 10, 60, 0), rl=(60, 8, 10, 70, 0), la=(60, 20, 30, 90), ra=(60, 20, 30, 90)), "o"), (22, b_)])
    single("ghit_f", [(0, f_), (4, pose(f_, sp=-22, hp=-26, ll=(-10, 8, 10, 50, 0), rl=(0, 8, 10, 60, 0)), "o"), (22, f_)])
    # --- getting up. Both end where the pelvis was.
    single("up_b", [(0, b_), (16, dict(pit=-34, sp=30, hp=10, la=(-30, 30, 0, 30), ra=(-20, 40, 0, 40), ll=(70, 10, 10, 80, 0), rl=(60, 12, 10, 60, 0))),
                    (32, dict(z=8, pit=20, rol=0, yaw=-30, sp=40, la=(60, 20, 0, 20), ra=(70, 10, 10, 40), ll=(96, 10, 8, 104, 0), rl=(16, 10, 8, 104, -40))),
                    (46, st(hip=196, sp=46, hp=0, la=(40, 6, 20, 40), gr=("s", "kneeL"))), (60, st())])
    single("up_f", [(0, f_), (14, dict(pit=70, sp=-20, la=(74, 16, 0, 60), ra=(74, 16, 0, 60), ll=(20, 8, 8, 40, -40), rl=(20, 8, 8, 40, -40))),
                    (28, dict(pit=54, sp=6, la=(74, 10, 0, 14), ra=(74, 10, 0, 14), ll=(58, 8, 8, 100, -40), rl=(58, 8, 8, 100, -40))),
                    (42, dict(z=0, pit=14, sp=40, la=(50, 10, 10, 30), ra=(40, 10, 10, 50), ll=(94, 10, 8, 100, 0), rl=(10, 10, 8, 100, -40))),
                    (54, st(hip=204, sp=40)), (66, st())])
    single("block", [(0, st()), (6, st(hip=220, sp=18, la=(92, -8, 60, 118), ra=(92, -8, 60, 118), hp=12), "o"),
                     (22, st(hip=220, sp=18, la=(92, -8, 60, 118), ra=(92, -8, 60, 118), hp=12)), (30, st())])
    single("duck", [(0, st()), (6, st(hip=160, sp=46, hp=-20, d=30, la=(50, 20, 10, 90), ra=(50, 20, 10, 90)), "o"),
                    (18, st(hip=160, sp=46, hp=-20, d=30, la=(50, 20, 10, 90), ra=(50, 20, 10, 90))), (28, st())])
    single("reach", [(0, st()), (8, st(hip=224, sp=22, z=10, la=(84, 14, 10, 50), ra=(84, 14, 10, 50)), "o"),
                     (16, st(hip=224, sp=26, z=16, la=(84, 0, 10, 30), ra=(84, 0, 10, 30))), (28, st())], ev=[(9, "grab", 0)])
    single("ropes", [(0, dict(sp=16, ll=(20, 3, 6, 20, 0), rl=(-20, 3, 6, 40, 0), la=(20, 30, 0, 60), ra=(20, 30, 0, 60))),
                     (7, dict(pit=-12, sp=-20, hp=16, la=(-30, 74, 0, 24), ra=(-30, 74, 0, 24), ll=(24, 6, 6, 30, 0), rl=(34, 6, 6, 40, 0)), "o"),
                     (16, dict(sp=22, ll=(46, 3, 6, 20, 0), rl=(-30, 3, 6, 50, 0), la=(30, 10, 14, 88), ra=(-20, 10, 14, 88)), "i")],
           ev=[(3, "rope", 0)])
    # --- taunts and wins
    t = st(w=30, d=0, sp=0, hip=242)
    # Buck beats his chest twice and roars with both fists low; then the hammer: a fist brought down into the palm
    single("taunt_b1", [(0, t), (12, pose(t, gr=("s", "chest", (0, 0, 14)), la=(20, 30, 0, 60), sp=-4), "i"),
                        (20, pose(t, ra=(50, 40, 40, 100), la=(20, 30, 0, 60))), (27, pose(t, gr=("s", "chest", (0, 0, 14)), la=(20, 30, 0, 60), sp=-4), "i"),
                        (42, pose(t, sp=16, hip=222, w=36, la=(20, 44, 30, 70), ra=(20, 44, 30, 70), hp=-24), "o"),
                        (50, pose(t, sp=18, hip=222, la=(26, 48, 30, 80), ra=(26, 48, 30, 80), hp=-30, hy=10)),
                        (58, pose(t, sp=16, hip=222, la=(20, 44, 30, 70), ra=(20, 44, 30, 70), hp=-26, hy=-10)),
                        (70, pose(t, sp=18, hip=222, la=(26, 48, 30, 80), ra=(26, 48, 30, 80), hp=-30)), (88, st())],
           ev=[(12, "slap", 0), (27, "slap", 0), (42, "pop", 1)])
    single("taunt_b2", [(0, t), (20, pose(t, la=(80, -6, 0, 60), ra=(172, 10, 0, 50), sp=-10, hp=-10, hip=240), "o"),
                        (40, pose(t, la=(80, -6, 0, 60), ra=(178, 6, 0, 40), sp=-12, hp=-12)),
                        (48, pose(t, la=(70, -10, 0, 70), gr=("s", "handL", (0, 12, 0)), ra=(70, 0, 20, 70), sp=22, hip=230), "i"),
                        (66, pose(t, la=(70, -10, 0, 70), gr=("s", "handL", (0, 12, 0)), ra=(70, 0, 20, 70), sp=22, hip=230)), (84, st())],
           ev=[(48, "slap", 1), (48, "pop", 1)])
    # Silas opens his arms to the crowd and turns slowly; then smooths his hair and points at the lights
    single("taunt_s1", [(0, t), (18, pose(t, la=(10, 96, 0, 10), ra=(10, 96, 0, 10), sp=-14, hp=-22), "o"),
                        (40, pose(t, yaw=-40, fl=None, fr=None, ll=LEG, rl=LEG, hip=None, la=(20, 100, 0, 16), ra=(20, 100, 0, 16), sp=-16, hp=-26)),
                        (66, pose(t, yaw=40, fl=None, fr=None, ll=LEG, rl=LEG, hip=None, la=(20, 100, 0, 16), ra=(20, 100, 0, 16), sp=-16, hp=-26)),
                        (90, st())], ev=[(18, "pop", 1)])
    single("taunt_s2", [(0, t), (16, pose(t, gr=("s", "head", (-22, 24, 0)), ra=(120, 40, 30, 120), sr=6, hr=10), "o"),
                        (32, pose(t, gr=("s", "nape", (-14, 16, -8)), ra=(140, 50, 30, 130), sr=6, hr=12, hp=-10)),
                        (48, pose(t, ra=(150, 26, 0, 6), la=(10, 30, 70, 90), sp=-6, hp=-20, sy=-10), "o"),
                        (74, pose(t, ra=(154, 26, 0, 4), la=(10, 30, 70, 90), sp=-6, hp=-22, sy=-10)), (90, st())], ev=[(48, "pop", 1)])
    single("win_b", [(0, t), (20, pose(t, la=(150, 30, 0, 50), ra=(150, 30, 0, 50), sp=-8, hp=-20), "o"),
                     (34, pose(t, la=(166, 22, 0, 20), ra=(166, 22, 0, 20), sp=-10, hp=-24, hip=246)),
                     (48, pose(t, la=(150, 30, 0, 50), ra=(150, 30, 0, 50), sp=-8, hp=-20)), (62, pose(t, la=(166, 22, 0, 20), ra=(166, 22, 0, 20), sp=-10, hp=-24, hip=246)),
                     (76, pose(t, la=(150, 30, 0, 50), ra=(150, 30, 0, 50), sp=-8, hp=-20))], hold=1)
    single("win_s", [(0, t), (24, pose(t, la=(10, 100, 0, 10), ra=(154, 20, 0, 6), sp=-12, hp=-24), "o"),
                     (50, pose(t, la=(16, 104, 0, 14), ra=(158, 24, 0, 4), sp=-14, hp=-28)), (76, pose(t, la=(10, 100, 0, 10), ra=(154, 20, 0, 6), sp=-12, hp=-24))], hold=1)
    # the showman's preparation for his elbow: over the fallen man, a long look round, and one arm swept across
    single("showtime", [(0, st()), (14, pose(t, sp=8, hp=16)), (34, pose(t, hy=44, sp=-2, hp=-6, la=(8, 30, 0, 20), ra=(8, 30, 0, 20))),
                        (54, pose(t, hy=-44, sp=-2, hp=-6, la=(8, 30, 0, 20), ra=(8, 30, 0, 20))),
                        (68, pose(t, ra=(96, -44, 40, 60), la=(96, 60, 0, 10), sp=4, sy=20), "o"),
                        (80, pose(t, ra=(94, 80, 0, 6), la=(96, -40, 40, 60), sp=4, sy=-30), "s"), (92, st())],
           ev=[(34, "pop", 0), (68, "pop", 1), (76, "whoosh", 0)])
    # --- the referee
    r = st(sp=34, hip=214, w=36, d=6, hp=-20, gl=("s", "kneeL", (0, 6, 0)), gr=("s", "kneeR", (0, 6, 0)), la=(50, 6, 10, 20), ra=(50, 6, 10, 20))
    single("ref_idle", [(0, r), (40, pose(r, hip=210, sp=36, x=3)), (80, r)], True)
    dn = dict(pit=66, sp=6, hp=-34, la=(84, 20, 10, 60), ra=(84, 12, 0, 30), ll=(20, 14, 10, 70, -40), rl=(30, 14, 10, 60, -40))
    single("ref_down", [(0, r), (14, dict(pit=34, sp=30, la=(80, 14, 0, 30), ra=(80, 14, 0, 30), ll=(80, 10, 8, 110, -30), rl=(40, 10, 8, 110, -40))), (24, dn)])
    single("ref_slap", [(0, dn), (12, pose(dn, ra=(160, 24, 0, 30), sp=-10), "o"), (20, pose(dn, ra=(158, 24, 0, 28), sp=-10)), (27, pose(dn, ra=(100, 14, 0, 16), sp=6, gr=None), "i"), (44, dn)],
           ev=[(27, "slap", 2)])
    single("ref_up", [(0, dn), (16, dict(pit=20, sp=30, la=(50, 14, 0, 30), ra=(50, 14, 0, 30), ll=(90, 10, 8, 100, 0), rl=(10, 10, 8, 100, -40))), (32, st())])
    u = st(w=26, d=6, sp=0, hip=242)
    single("ref_no", [(0, u), (12, pose(u, ra=(150, 10, 0, 30), la=(10, 12, 0, 10))), (24, pose(u, ra=(150, -20, 0, 30), la=(10, 12, 0, 10))),
                      (36, pose(u, ra=(150, 20, 0, 30), la=(10, 12, 0, 10))), (50, u)])
    single("ref_bell", [(0, u), (10, pose(u, la=(150, 30, 0, 20), ra=(150, 30, 0, 20))), (20, pose(u, la=(150, -16, 0, 30), ra=(150, -16, 0, 30))),
                        (30, pose(u, la=(150, 30, 0, 20), ra=(150, 30, 0, 20))), (40, pose(u, la=(150, -16, 0, 30), ra=(150, -16, 0, 30))), (56, u)])


# --------------------------------------------------------------------------------------------------- the holds
# the front face lock: V bent into A's left side
HA = st(sp=20, hip=226, gl=("o", "nape", (0, 8, 0)), gr=("o", "shoulderL", (0, 4, 0)), la=(70, 10, 60, 90), ra=(70, 0, 30, 60), d=26, hp=10)
HV = st(x=34, z=136, yaw=180, hip=212, pit=22, sp=34, hp=8, gl=("o", "waistR"), gr=("o", "waistL"), la=(80, 0, 0, 40), ra=(80, 0, 0, 40), d=24)
FREE = dict(gl=None, gr=None)
FEET = dict(fl=None, fr=None, hip=None)


def pairs():
    # the tie-up both start from, pushing to and fro
    ta = st(sp=26, hip=222, d=34, gl=("o", "nape", (-6, 4, 0)), gr=("o", "bicepL"), la=(90, 0, 20, 60), ra=(80, 10, 20, 60), hp=-6)
    tv = st(z=140, yaw=180, sp=26, hip=222, d=34, gl=("o", "nape", (6, 4, 0)), gr=("o", "bicepL"), la=(90, 0, 20, 60), ra=(80, 10, 20, 60), hp=-6)
    pair("tie", [(0, ta), (20, pose(ta, sp=32, hip=216, sy=8)), (40, pose(ta, sp=24, sy=-8)), (60, ta)],
         [(0, tv), (20, pose(tv, sp=22, sy=8)), (40, pose(tv, sp=34, hip=216, sy=-8)), (60, tv)], loop=True, vend="up")
    pair("hold", [(0, HA), (24, pose(HA, hip=222, sp=24)), (48, HA)], [(0, HV), (24, pose(HV, hip=207, sp=38)), (48, HV)], loop=True, vend="up")

    # ---- Buck Holloran, the brawler
    # short right hands to the head he is holding
    a, v = [(0, HA)], [(0, HV)]
    ev = []
    for i in range(3):
        t0 = 8 + i * 22
        a += [(t0 + 6, pose(HA, gr=None, ra=(20, 40, 40, 120), sy=34, sp=14), "o"),
              (t0 + 13, pose(HA, gr=("o", "face", (-4, 0, 0)), ra=(60, 0, 40, 70), sy=-12, sp=26), "i"), (t0 + 17, pose(HA, gr=("o", "face", (-4, 0, 0)), sy=-12, sp=26))]
        v += [(t0 + 13, HV), (t0 + 16, pose(HV, hp=-14, hip=218), "o"), (t0 + 21, HV)]
        ev += [(t0 + 13, "strike", 26)]
    a += [(92, pose(HA, **FREE, sy=40, ra=(60, 60, 20, 90))), (102, pose(st(z=14), sy=-50, ra=(90, 0, 40, 40)), "i"), (120, st(z=10))]
    v += [(94, pose(HV, **FREE)), (104, st(x=20, z=150, yaw=180, sp=-24, hp=-34, hip=230, la=(20, 50, 0, 40), ra=(20, 50, 0, 40)), "o"),
          (124, st(x=14, z=170, yaw=180, sp=26, hp=30, hip=222, la=HANG, ra=HANG))]
    ev += [(102, "strike", 40)]
    pair("fists", a, v, ev, vend="groggy", title="SHORT RIGHT HANDS")

    lift = dict(sp=-12, hip=234)
    # the vertical suplex, which both use
    pair("suplex", [(0, HA), (16, pose(HA, hip=196, sp=34, gr=("o", "waistL"))),
                    (42, st(sp=-6, hip=238, d=14, la=(120, 10, 40, 100), ra=(130, 0, 20, 60), gl=("o", "nape", (0, 0, 0)), gr=("o", "waistL"))),
                    (66, st(sp=-12, hip=238, d=14, la=(120, 10, 40, 100), ra=(130, 0, 20, 60), gl=("o", "nape", (0, 0, 0)), gr=("o", "waistL"))),
                    (88, back(z=-36, pit=-90, la=(150, 10, 20, 80), ra=(150, 10, 20, 60), ll=(30, 8, 8, 60, 0), rl=(40, 8, 8, 70, 0)), "i"),
                    (100, back(z=-36, la=(60, 40, 0, 40), ra=(60, 40, 0, 40), ll=(40, 8, 8, 70, 0), rl=(20, 8, 8, 50, 0)))],
         [(0, HV), (16, pose(HV, pit=36, sp=36, hip=204)),
          (30, dict(yaw=180, pit=110, sp=10, at=("nape", "shoulderL", (6, 14, 8)), ll=(20, 6, 6, 40, -20), rl=(30, 6, 6, 60, -20), gl=("o", "back"), la=(80, 10, 0, 40), ra=(60, 30, 0, 40)), "i"),
          (44, dict(yaw=180, pit=182, at=("nape", "shoulderL", (6, 16, 0)), ll=(0, 3, 4, 4, -30), rl=(4, 3, 4, 10, -30), la=(60, 30, 0, 40), ra=(60, 30, 0, 40)), "o"),
          (66, dict(yaw=180, pit=188, at=("nape", "shoulderL", (6, 16, 0)), ll=(0, 3, 4, 4, -30), rl=(4, 3, 4, 10, -30), la=(60, 30, 0, 40), ra=(60, 30, 0, 40))),
          (88, back(x=34, z=-248, yaw=180, la=(20, 80, 0, 10), ra=(20, 80, 0, 10), ll=(30, 6, 6, 10, 0), rl=(20, 6, 6, 10, 0)), "i"),
          (94, back(x=34, z=-250, yaw=180, lift=8, sp=10), "o"), (104, back(x=34, z=-252, yaw=180), "i")],
         [(88, "slam", 70)], aend="back", title="VERTICAL SUPLEX")

    # the body slam
    cr = dict(gl=("o", "trapR"), gr=("o", "seat"))
    pair("slam", [(0, HA), (16, st(z=30, hip=190, sp=40, gl=("o", "shoulderR"), gr=("o", "crotch"), la=(80, 0, 0, 40), ra=(70, 0, 0, 40))),
                  (38, st(z=30, hip=238, sp=-10, la=(70, 0, 30, 100), ra=(60, 0, 30, 90), **cr)),
                  (60, st(z=30, hip=238, sp=-14, la=(70, 0, 30, 100), ra=(60, 0, 30, 90), **cr)),
                  (76, st(z=30, hip=184, sp=52, d=34, la=(70, 10, 10, 30), ra=(60, 10, 10, 30)), "i"),
                  (88, st(z=30, hip=190, sp=46, d=34, la=(60, 10, 10, 30), ra=(50, 10, 10, 30))), (108, st(z=16))],
         [(0, HV), (16, pose(HV, x=10, z=120, sp=20, pit=10, **FREE)),
          (38, dict(yaw=100, pit=-84, at=("lowback", "chest", (-6, -10, 34)), sp=16, la=(60, 40, 0, 60), ra=(40, 40, 0, 40), ll=(40, 8, 6, 60, 0), rl=(60, 8, 6, 80, 0))),
          (60, dict(yaw=100, pit=-100, at=("lowback", "chest", (-6, 4, 34)), sp=16, la=(60, 40, 0, 60), ra=(40, 40, 0, 40), ll=(40, 8, 6, 60, 0), rl=(60, 8, 6, 80, 0))),
          (76, back(x=0, z=112, yaw=96, ll=(50, 8, 8, 20, 0), rl=(60, 8, 8, 30, 0), la=(20, 80, 0, 10), ra=(20, 80, 0, 10)), "i"),
          (82, back(x=0, z=114, yaw=96, lift=9, sp=8), "o"), (92, back(x=0, z=115, yaw=96), "i")],
         [(76, "slam", 60)], title="BODY SLAM")

    # the backbreaker: over the raised knee
    pair("breaker", [(0, HA), (16, st(z=30, hip=190, sp=40, gl=("o", "shoulderR"), gr=("o", "crotch"), la=(80, 0, 0, 40), ra=(70, 0, 0, 40))),
                     (38, st(z=30, hip=238, sp=-10, la=(70, 0, 30, 100), ra=(60, 0, 30, 90), **cr)),
                     (54, st(z=30, hip=242, sp=-14, la=(80, 0, 30, 100), ra=(70, 0, 30, 90), **cr)),
                     (68, dict(z=26, pit=0, sp=20, ll=(92, 4, 0, 92, 0), rl=(0, 6, 0, 92, -40), la=(60, 10, 10, 60), ra=(50, 10, 10, 50), **cr), "i"),
                     (92, dict(z=26, pit=0, sp=24, ll=(92, 4, 0, 92, 0), rl=(0, 6, 0, 92, -40), la=(60, 10, 10, 50), ra=(50, 10, 10, 50), gl=("o", "chin"), gr=("o", "thighL"))),
                     (112, dict(z=20, pit=0, sp=6, ll=(92, 4, 0, 92, 0), rl=(0, 6, 0, 92, -40), la=(60, 20, 10, 40), ra=(50, 20, 10, 40)), "o"), (134, st(z=0))],
         [(0, HV), (16, pose(HV, x=10, z=120, sp=20, pit=10, **FREE)),
          (38, dict(yaw=100, pit=-84, at=("lowback", "chest", (-6, -10, 34)), sp=16, la=(60, 40, 0, 60), ra=(40, 40, 0, 40), ll=(40, 8, 6, 60, 0), rl=(60, 8, 6, 80, 0))),
          (54, dict(yaw=95, pit=-90, at=("lowback", "chest", (-6, 16, 34)), sp=6, la=(60, 60, 0, 40), ra=(40, 60, 0, 40), ll=(30, 8, 6, 40, 0), rl=(40, 8, 6, 50, 0))),
          (68, dict(yaw=95, pit=-84, at=("lowback", "lapL", (-20, 16, 8)), sp=-34, hp=-20, la=(60, 80, 0, 20), ra=(60, 80, 0, 20), ll=(-24, 8, 6, 20, 0), rl=(-20, 8, 6, 30, 0)), "i"),
          (92, dict(yaw=95, pit=-84, at=("lowback", "lapL", (-20, 14, 8)), sp=-38, hp=-26, la=(60, 80, 0, 20), ra=(60, 80, 0, 20), ll=(-26, 8, 6, 30, 0), rl=(-24, 8, 6, 40, 0))),
          (112, back(x=0, z=134, yaw=95, rol=0, ll=(30, 8, 6, 30, 0), rl=(50, 8, 6, 50, 0))), (122, back(x=0, z=136, yaw=95))],
         [(68, "slam", 84), (112, "thud", 0)], title="HAMMER BACKBREAKER")

    # the piledriver
    pair("driver", [(0, HA), (18, st(z=26, w=36, d=0, hip=214, sp=50, la=(50, 14, 10, 40), ra=(50, 14, 10, 40), gl=("o", "waistR"), gr=("o", "waistL"))),
                    (46, st(z=26, w=36, d=0, hip=238, sp=-8, la=(60, 8, 40, 80), ra=(60, 8, 40, 80), gl=("o", "waistR", (0, 0, 14)), gr=("o", "waistL", (0, 0, 14)))),
                    (70, st(z=26, w=36, d=0, hip=244, sp=-10, la=(60, 8, 40, 80), ra=(60, 8, 40, 80), gl=("o", "waistR", (0, 0, 14)), gr=("o", "waistL", (0, 0, 14)))),
                    (82, dict(z=6, pit=-8, sp=6, lift=0, ll=(88, 22, 10, 12, 0), rl=(88, 22, 10, 12, 0), la=(60, 8, 40, 80), ra=(60, 8, 40, 80), gl=("o", "waistR", (0, 0, 14)), gr=("o", "waistL", (0, 0, 14))), "i"),
                    (100, dict(z=6, pit=-14, sp=4, lift=0, ll=(88, 26, 10, 14, 0), rl=(88, 26, 10, 14, 0), la=(50, 20, 10, 40), ra=(50, 20, 10, 40))),
                    (118, dict(z=-6, pit=20, sp=30, ll=(90, 10, 8, 100, 0), rl=(10, 10, 8, 100, -40), la=(50, 14, 0, 30), ra=(50, 14, 0, 30))), (138, st(z=-10))],
         [(0, HV), (18, st(x=0, z=150, yaw=180, hip=206, pit=40, sp=52, hp=20, la=(60, 20, 0, 20), ra=(60, 20, 0, 20))),
          (32, dict(yaw=180, pit=120, at=("neck", "crotch", (0, -14, 24)), sp=10, ll=(40, 6, 4, 60, 0), rl=(50, 6, 4, 70, 0), la=(60, 30, 0, 30), ra=(60, 30, 0, 30)), "i"),
          (48, dict(yaw=180, pit=180, at=("back", "belly", (0, -52, 4)), ll=(8, 6, 4, 20, -20), rl=(14, 6, 4, 30, -20), la=(160, 20, 0, 20), ra=(160, 20, 0, 20)), "o"),
          (70, dict(yaw=180, pit=180, at=("back", "belly", (0, -48, 4)), ll=(8, 6, 4, 20, -20), rl=(14, 6, 4, 30, -20), la=(160, 20, 0, 20), ra=(160, 20, 0, 20))),
          (82, dict(yaw=180, pit=180, x=0, z=56, lift=0, hp=16, ll=(10, 6, 4, 30, -20), rl=(20, 6, 4, 40, -20), la=(120, 60, 0, 20), ra=(120, 60, 0, 20)), "i"),
          (96, dict(yaw=180, pit=170, x=0, z=66, lift=0, hp=20, ll=(4, 8, 4, 30, -20), rl=(14, 8, 4, 50, -20), la=(120, 60, 0, 20), ra=(120, 60, 0, 20))),
          (116, front(x=0, z=190, yaw=180), "i"), (126, front(x=0, z=192, yaw=180))],
         [(82, "slam", 110), (116, "thud", 0)], vend="front", title="THE FOUNDATION PILEDRIVER")

    # the spinebuster: V at arm's length or running in; caught at the waist, turned and planted
    bust_a = [(0, st(hip=214, sp=30, la=(70, 24, 10, 40), ra=(70, 24, 10, 40))),
              (12, st(hip=204, sp=26, z=10, la=(70, 6, 40, 70), ra=(70, 6, 40, 70), gl=("o", "lowback", (20, -10, 0)), gr=("o", "lowback", (-20, -10, 0))), "o"),
              (32, st(hip=236, sp=-8, z=10, yaw=70, la=(70, 6, 40, 70), ra=(70, 6, 40, 70), gl=("o", "seat"), gr=("o", "lowback"))),
              (46, st(hip=230, sp=6, z=10, yaw=160, la=(70, 6, 40, 70), ra=(70, 6, 40, 70), gl=("o", "seat"), gr=("o", "lowback"))),
              (58, dict(yaw=180, z=-10, pit=30, sp=44, ll=(80, 14, 8, 100, -10), rl=(20, 14, 8, 110, -40), la=(60, 10, 20, 50), ra=(60, 10, 20, 50)), "i"),
              (78, dict(yaw=180, z=-10, pit=26, sp=30, hp=-30, ll=(80, 14, 8, 100, -10), rl=(20, 14, 8, 110, -40), la=(50, 30, 10, 50), ra=(50, 30, 10, 50))),
              (100, st(yaw=180, z=-6))]

    def bust_v(z0, running):
        run = dict(yaw=180, z=z0, sp=20, la=(40, 9, 14, 88), ra=(-20, 9, 14, 88), ll=(40, 3, 6, 20, 0), rl=(-30, 3, 6, 60, 0))
        return [(0, run if running else HV),
                (12, dict(yaw=180, pit=6, at=("belly", "chest", (0, 34, 4)), sp=30, la=(70, 30, 0, 40), ra=(70, 30, 0, 40), ll=(40, 16, 6, 60, 0), rl=(30, 16, 6, 70, 0)), "l"),
                (32, dict(yaw=250, pit=-14, at=("belly", "chest", (0, 50, 4)), sp=14, la=(80, 40, 0, 40), ra=(80, 40, 0, 40), ll=(60, 24, 6, 70, 0), rl=(60, 24, 6, 70, 0))),
                (46, dict(yaw=340, pit=-50, at=("belly", "chest", (0, 44, 8)), sp=0, la=(80, 60, 0, 30), ra=(80, 60, 0, 30), ll=(60, 28, 6, 60, 0), rl=(60, 28, 6, 60, 0))),
                (58, back(z=-86, yaw=360, ll=(60, 30, 6, 60, 0), rl=(60, 30, 6, 60, 0), la=(20, 80, 0, 10), ra=(20, 80, 0, 10)), "i"),
                (64, back(z=-88, yaw=360, lift=7, sp=12, ll=(40, 24, 6, 50, 0), rl=(40, 24, 6, 50, 0)), "o"), (76, back(z=-90, yaw=360), "i")]
    pair("bust", bust_a, bust_v(130, False), [(58, "slam", 80)], title="SPINEBUSTER")
    pair("bust_run", bust_a, bust_v(190, True), [(58, "slam", 90)], title="SPINEBUSTER")

    # the leaping press with punches, against a man on his feet or running in
    ride = dict(yaw=0, pit=14, sp=34, ll=(56, 26, 6, 118, -40), rl=(56, 26, 6, 118, -40), la=(50, 14, 10, 60), ra=(50, 14, 10, 60))
    a = [(0, st(hip=220, sp=24)), (12, dict(z=30, lift=60, sp=20, la=(90, 20, 0, 40), ra=(90, 20, 0, 40), ll=(60, 24, 6, 70, 0), rl=(60, 24, 6, 70, 0)), "o"),
         (30, pose(ride, at=("crotch", "belly", (0, 8, 0))), "i")]
    v = [(0, dict(yaw=180, z=150, sp=16, hip=234, la=GL, ra=GR, ll=(20, 4, 6, 20, 0), rl=(0, 4, 6, 20, 0))),
         (12, dict(yaw=180, z=130, pit=-10, sp=-10, lift=0, la=(60, 40, 0, 30), ra=(60, 40, 0, 30), ll=(10, 6, 6, 10, 0), rl=(10, 6, 6, 10, 0))),
         (30, back(z=170, yaw=180, la=(20, 80, 0, 10), ra=(20, 80, 0, 10)), "i"), (36, back(z=172, yaw=180, lift=4), "o")]
    cov = back(z=172, yaw=180, la=(110, 14, 40, 110), ra=(110, 14, 40, 110))
    v += [(44, cov)]
    ev = [(30, "slam", 34)]
    for i in range(4):
        t0, left = 42 + i * 13, i % 2
        up_, dn_ = (("la", "gl") if left else ("ra", "gr"))
        a += [(t0, pose(ride, at=("crotch", "belly", (0, 8, 0)), sy=(-30 if left else 30), sp=22, **{up_: (60, 50, 20, 130)}), "o"),
              (t0 + 7, pose(ride, at=("crotch", "belly", (0, 8, 0)), sy=(26 if left else -26), sp=46, **{dn_: ("o", "face", (0, 6, 0))}), "i")]
        v += [(t0 + 7, cov), (t0 + 10, pose(cov, hy=(-30 if left else 30)), "o")]
        ev += [(t0 + 7, "strike", 20)]
    a += [(108, dict(yaw=0, z=150, pit=10, sp=10, hip=150, ll=(50, 20, 8, 90, 0), rl=(20, 20, 8, 110, -30), la=(20, 50, 20, 80), ra=(20, 50, 20, 80), hp=-20)), (130, st(z=70))]
    v += [(112, back(z=172, yaw=180))]
    pair("press", a, v, ev, lead="v", title="RUNAWAY PRESS")

    # the finisher: a boot to the gut, a turn, and the jaw comes down on the shoulder as he sits
    sit = dict(yaw=180, z=52, pit=-6, sp=4, ll=(84, 14, 8, 20, 0), rl=(76, 14, 8, 40, 0), la=(30, 50, 0, 30), ra=(150, -10, 20, 80), gr=("o", "nape", (0, 6, 0)))
    pair("fin_b", [(0, st()), (8, st(rl=(70, 0, 0, 100, 0), fr=None, sp=4), "o"), (14, st(rl=(80, 0, 0, 14, 10), fr=None, sp=-12, z=8, la=(20, 40, 0, 60), ra=(10, 40, 0, 50)), "i"),
                   (22, st(sp=10, z=16)),
                   (36, st(yaw=178, z=50, hip=226, sp=6, ra=(150, -10, 20, 80), gr=("o", "nape", (0, 6, 0)), la=(30, 30, 0, 60))),
                   (44, st(yaw=180, z=50, hip=240, sp=-4, hp=-10, ra=(150, -10, 20, 80), gr=("o", "nape", (0, 6, 0)), la=(60, 40, 0, 60)), "o"),
                   (54, sit, "i"), (62, pose(sit, gr=None, ra=(90, 40, 0, 50))), (84, pose(sit, gr=None, ra=(60, 40, 0, 40), hp=-16)),
                   (106, dict(yaw=180, z=44, pit=20, sp=30, ll=(90, 10, 8, 100, 0), rl=(10, 10, 8, 100, -40), la=(50, 14, 0, 30), ra=(50, 14, 0, 30))), (126, st(yaw=180, z=30))],
         [(0, st(z=112, yaw=180, sp=20)), (14, st(z=112, yaw=180, sp=20)),
          (18, st(z=124, yaw=180, sp=54, pit=18, hp=10, hip=214, la=(46, -4, 70, 96), ra=(46, -4, 70, 96)), "o"),
          (36, dict(yaw=180, pit=16, sp=40, hp=-28, at=("chin", "trapR", (4, 6, -6)), fl=(-25, 176), fr=(25, 190), la=(50, 20, 0, 40), ra=(50, 20, 0, 40), ll=(30, 6, 6, 40, 0), rl=(30, 6, 6, 40, 0))),
          (44, dict(yaw=180, pit=16, sp=34, hp=-30, at=("chin", "trapR", (4, 6, -6)), fl=(-25, 176), fr=(25, 190), la=(60, 30, 0, 40), ra=(60, 30, 0, 40), ll=(30, 6, 6, 40, 0), rl=(30, 6, 6, 40, 0))),
          (54, dict(yaw=180, pit=24, sp=30, hp=-40, at=("chin", "trapR", (4, 8, -6)), la=(30, 60, 0, 30), ra=(30, 60, 0, 30), ll=(30, 10, 6, 110, -40), rl=(34, 10, 6, 116, -40)), "i"),
          (62, dict(yaw=180, z=170, pit=-6, sp=-24, hp=-40, hip=196, la=(50, 80, 0, 20), ra=(50, 80, 0, 20), fl=(-30, 186), fr=(30, 176), ll=(30, 6, 6, 60, 0), rl=(30, 6, 6, 60, 0)), "o"),
          (74, dict(yaw=180, z=200, pit=-16, sp=-26, hp=-30, lift=34, la=(80, 70, 0, 10), ra=(100, 70, 0, 10), ll=(20, 10, 6, 40, 0), rl=(40, 10, 6, 60, 0)), "o"),
          (90, back(z=268, yaw=180, la=(20, 90, 0, 6), ra=(20, 90, 0, 6), ll=(50, 10, 10, 20, 0), rl=(60, 10, 10, 30, 0)), "i"),
          (97, back(z=276, yaw=180, lift=12, ll=(30, 14, 10, 20, 0), rl=(36, 14, 10, 40, 0)), "o"), (108, back(z=280, yaw=180, la=(20, 90, 0, 6), ra=(20, 90, 0, 6)), "i")],
         [(14, "strike", 20), (54, "slam", 180), (90, "thud", 1)], title="THE DEMOLITION NOTICE")

    # ---- Silas Knox, the showman
    # the DDT
    pair("ddt", [(0, HA), (14, pose(HA, hip=232, sp=8)), (24, pose(HA, hip=214, sp=20, z=-8), "o"),
                 (40, back(z=-64, pit=-84, sp=10, la=(60, 0, 60, 100), ll=(40, 8, 8, 50, 0), rl=(20, 8, 8, 30, 0), gl=("o", "nape", (0, 8, 0))), "i"),
                 (60, back(z=-64, pit=-88, la=(40, 40, 10, 50), ra=(20, 60, 0, 20)))],
         [(0, HV), (14, pose(HV, hip=216, sp=28)), (24, pose(HV, z=128, hip=210, pit=30)),
          (40, dict(yaw=180, x=44, z=52, pit=122, sp=4, hp=10, lift=0, la=(40, 60, 0, 20), ra=(40, 60, 0, 20), ll=(20, 8, 6, 40, -20), rl=(30, 8, 6, 60, -20)), "i"),
          (48, dict(yaw=180, x=44, z=56, pit=134, sp=0, hp=16, lift=0, la=(40, 60, 0, 20), ra=(40, 60, 0, 20), ll=(20, 8, 6, 30, -20), rl=(30, 8, 6, 50, -20)), "o"),
          (68, front(x=44, z=92, yaw=180), "i"), (76, front(x=44, z=94, yaw=180))],
         [(40, "slam", 72), (68, "thud", 0)], aend="back", vend="front", title="CURTAIN DROP DDT")

    # the leg sweep: side by side, and both go back
    pair("sweep", [(0, HA), (22, st(x=-10, z=30, yaw=-90, sp=4, gl=("o", "trapL", (0, 6, 0)), la=(80, 80, 0, 10), ra=(20, 30, 0, 60))),
                   (34, st(x=-10, z=30, yaw=-90, sp=0, hip=230, gl=("o", "trapL", (0, 6, 0)), la=(80, 80, 0, 10), ra=(60, 60, 0, 30), ll=(40, 30, 0, 10, 0), fl=None), "o"),
                   (52, back(x=50, z=30, yaw=-90, gl=("o", "trapL", (0, 0, 0)), la=(80, 80, 0, 10), ra=(20, 80, 0, 10), ll=(50, -10, 0, 10, 0)), "i"),
                   (74, back(x=54, z=30, yaw=-90))],
         [(0, HV), (22, st(x=-10, z=128, yaw=-90, sp=14, hp=20, hip=230, la=HANG, ra=HANG)), (34, st(x=-10, z=128, yaw=-90, sp=6, hip=230, la=HANG, ra=HANG)),
          (52, back(x=60, z=130, yaw=-90, la=(20, 80, 0, 10), ra=(10, 80, 0, 10), ll=(40, 8, 8, 10, 0), rl=(60, 8, 8, 20, 0)), "i"),
          (58, back(x=63, z=130, yaw=-90, lift=7), "o"), (70, back(x=66, z=130, yaw=-90), "i")],
         [(52, "slam", 64)], aend="back", title="STAGE LEFT LEG SWEEP")

    # belly to belly
    hug = dict(gl=("o", "lowback", (10, 4, 0)), gr=("o", "lowback", (-10, 14, 0)), la=(70, 0, 50, 70), ra=(70, 0, 50, 70))
    pair("belly", [(0, HA), (18, st(z=56, hip=206, sp=20, **hug)), (32, st(z=56, hip=236, sp=-14, **hug), "i"),
                   (48, dict(z=40, pit=-50, sp=-24, lift=0, ll=(30, 8, 6, 60, 0), rl=(30, 8, 6, 60, 0), **hug)),
                   (62, back(z=0, la=(140, 20, 20, 40), ra=(140, 20, 20, 40), ll=(50, 8, 8, 80, 0), rl=(50, 8, 8, 80, 0)), "i"), (80, back(z=0))],
         [(0, HV), (18, st(z=128, yaw=180, hip=232, sp=4, la=(40, 60, 0, 30), ra=(40, 60, 0, 30))),
          (32, dict(yaw=180, pit=14, at=("belly", "belly", (0, 30, 10)), sp=6, la=(50, 70, 0, 30), ra=(50, 70, 0, 30), ll=(10, 8, 6, 30, 0), rl=(20, 8, 6, 40, 0)), "i"),
          (48, dict(yaw=180, pit=130, at=("belly", "chest", (0, 20, 10)), sp=10, la=(60, 80, 0, 20), ra=(60, 80, 0, 20), ll=(10, 14, 6, 30, 0), rl=(30, 14, 6, 50, 0)), "l"),
          (64, back(x=0, z=-190, yaw=180, la=(20, 86, 0, 10), ra=(20, 86, 0, 10), ll=(50, 14, 8, 20, 0), rl=(60, 14, 8, 30, 0)), "i"),
          (70, back(x=0, z=-196, yaw=180, lift=10), "o"), (82, back(x=0, z=-200, yaw=180), "i")],
         [(64, "slam", 82)], aend="back", title="SPOTLIGHT SUPLEX")

    # the shoulder drop: across the shoulders, and back
    pair("samoan", [(0, HA), (20, st(z=66, hip=168, sp=50, d=30, la=(80, 40, 0, 30), ra=(70, 0, 0, 40), gr=("o", "thighL"), gl=("o", "wristR"))),
                    (48, st(z=66, hip=236, sp=8, la=(100, 60, 0, 60), ra=(80, 60, 0, 60), gr=("o", "thighR"), gl=("o", "bicepR"))),
                    (74, st(z=66, hip=240, sp=2, la=(100, 60, 0, 60), ra=(80, 60, 0, 60), gr=("o", "thighR"), gl=("o", "bicepR"))),
                    (92, back(z=20, la=(110, 80, 0, 30), ra=(110, 80, 0, 30), ll=(40, 8, 8, 60, 0), rl=(50, 8, 8, 70, 0)), "i"), (112, back(z=18))],
         [(0, HV), (20, st(x=0, z=140, yaw=180, hip=226, sp=40, pit=10, la=(60, 40, 0, 20), ra=(60, 40, 0, 20))),
          (34, dict(yaw=130, pit=80, at=("belly", "nape", (0, 22, -6)), sp=20, la=(60, 30, 0, 20), ra=(60, 30, 0, 20), ll=(20, 6, 6, 30, 0), rl=(30, 6, 6, 40, 0)), "i"),
          (50, dict(yaw=94, pit=92, at=("belly", "nape", (0, 24, -8)), sp=26, hp=10, la=(70, 20, 0, 20), ra=(70, 20, 0, 20), ll=(26, 6, 6, 20, 0), rl=(34, 6, 6, 30, 0)), "o"),
          (74, dict(yaw=92, pit=92, at=("belly", "nape", (0, 24, -8)), sp=26, hp=10, la=(70, 20, 0, 20), ra=(70, 20, 0, 20), ll=(26, 6, 6, 20, 0), rl=(34, 6, 6, 30, 0))),
          (84, dict(yaw=92, pit=92, rol=-90, at=("belly", "nape", (0, 10, -30)), sp=14, la=(70, 40, 0, 20), ra=(70, 40, 0, 20), ll=(30, 6, 6, 30, 0), rl=(40, 6, 6, 40, 0)), "l"),
          (92, back(x=4, z=-168, yaw=-90, la=(20, 80, 0, 10), ra=(20, 80, 0, 10), ll=(40, 8, 8, 20, 0), rl=(50, 8, 8, 30, 0)), "l"),
          (98, back(x=4, z=-170, yaw=-90, lift=9), "o"), (110, back(x=4, z=-172, yaw=-90), "i")],
         [(92, "slam", 90)], aend="back", title="CENTRE STAGE DROP")

    # the finisher: one arm across the chest, up, and straight down on his back
    arm_ = dict(gr=("o", "trapL", (0, 6, 0)), ra=(90, 10, 30, 40), gl=("o", "seat"), la=(60, 0, 30, 60))
    pair("fin_s", [(0, HA), (20, st(x=14, z=74, yaw=36, hip=216, sp=10, **arm_)),
                   (40, st(x=14, z=74, yaw=36, hip=208, sp=14, **arm_)),
                   (56, st(x=14, z=74, yaw=30, hip=244, sp=-16, hp=-10, **arm_), "o"),
                   (68, st(x=14, z=74, yaw=30, hip=244, sp=-18, hp=-14, **arm_)),
                   (80, dict(x=-14, z=100, yaw=10, pit=64, sp=20, hp=-20, lift=0, gr=("o", "trapL", (0, 6, 0)), ra=(100, 10, 20, 30), la=(60, 30, 0, 40), ll=(30, 14, 8, 60, -40), rl=(6, 10, 8, 40, -40)), "i"),
                   (104, dict(x=-14, z=100, yaw=10, pit=58, sp=10, hp=-40, lift=0, gr=("o", "chest"), ra=(100, 10, 20, 30), la=(70, 30, 0, 40), ll=(40, 14, 8, 80, -40), rl=(20, 10, 8, 60, -40))),
                   (128, dict(x=-14, z=80, yaw=0, pit=16, sp=30, ll=(90, 10, 8, 100, 0), rl=(10, 10, 8, 100, -40), la=(50, 14, 0, 30), ra=(50, 14, 0, 30))), (148, st(x=-14, z=60))],
         [(0, HV), (20, st(x=-26, z=112, yaw=196, hip=236, sp=0, hp=-6, la=(20, 40, 0, 40), ra=(80, 30, 0, 30), gr=("o", "back"))),
          (40, st(x=-26, z=112, yaw=196, hip=230, sp=6, la=(20, 40, 0, 40), ra=(80, 30, 0, 30), gr=("o", "back"))),
          (56, dict(yaw=190, x=-26, z=124, hip=310, pit=-22, sp=-4, la=(40, 60, 0, 40), ra=(80, 40, 0, 30), ll=(30, 8, 6, 30, 0), rl=(44, 8, 6, 50, 0)), "o"),
          (68, dict(yaw=186, x=-26, z=132, hip=322, pit=-40, sp=0, la=(60, 70, 0, 30), ra=(80, 50, 0, 30), ll=(44, 8, 6, 30, 0), rl=(56, 8, 6, 50, 0))),
          (80, back(x=-26, z=150, yaw=180, la=(20, 90, 0, 6), ra=(20, 90, 0, 6), ll=(60, 10, 8, 14, 0), rl=(70, 10, 8, 24, 0)), "i"),
          (87, back(x=-26, z=153, yaw=180, lift=14, sp=14, ll=(40, 12, 8, 20, 0), rl=(46, 12, 8, 34, 0)), "o"), (99, back(x=-26, z=155, yaw=180, la=(20, 90, 0, 6), ra=(20, 90, 0, 6)), "i")],
         [(56, "whoosh", 0), (80, "slam", 180)], title="FINAL CURTAIN")

    # ---- for both
    # a man running in goes over the top
    pair("backdrop", [(0, st(hip=226)), (10, st(hip=176, sp=60, d=30, la=(60, 24, 0, 30), ra=(60, 24, 0, 30)), "o"),
                      (24, st(hip=242, sp=-16, la=(150, 30, 0, 20), ra=(150, 30, 0, 20)), "i"), (44, st(hip=238, sp=-4)), (60, st())],
         [(0, dict(yaw=180, z=190, sp=20, la=(40, 9, 14, 88), ra=(-20, 9, 14, 88), ll=(40, 3, 6, 20, 0), rl=(-30, 3, 6, 60, 0))),
          (10, dict(yaw=180, z=84, pit=30, sp=20, lift=30, la=(60, 40, 0, 40), ra=(60, 40, 0, 40), ll=(10, 6, 6, 30, 0), rl=(20, 6, 6, 40, 0)), "l"),
          (20, dict(yaw=180, z=0, pit=120, hip=390, la=(60, 80, 0, 20), ra=(60, 80, 0, 20), ll=(10, 14, 6, 20, 0), rl=(30, 14, 6, 40, 0)), "l"),
          (32, dict(yaw=180, z=-90, pit=210, hip=370, la=(60, 80, 0, 20), ra=(60, 80, 0, 20), ll=(30, 14, 6, 20, 0), rl=(50, 14, 6, 40, 0)), "l"),
          (46, back(z=-190, yaw=180, ll=(60, 12, 8, 14, 0), rl=(70, 12, 8, 24, 0), la=(20, 86, 0, 10), ra=(20, 86, 0, 10)), "i"),
          (53, back(z=-196, yaw=180, lift=12), "o"), (66, back(z=-200, yaw=180), "i")], [(46, "slam", 66)], title="BACK BODY DROP")

    # from behind: V stands with his back to A. The bridge throw
    wa = dict(gl=("o", "belly", (8, 0, 0)), gr=("o", "belly", (-8, 0, 0)), la=(70, 10, 50, 70), ra=(70, 10, 50, 70))
    pair("german", [(0, st(z=10, hip=214, sp=20, **wa)), (18, st(z=10, hip=200, sp=22, **wa)), (32, st(z=10, hip=238, sp=-16, **wa), "i"),
                    (48, dict(z=4, pit=-60, sp=-34, hp=-20, lift=0, ll=(20, 10, 6, 70, 0), rl=(20, 10, 6, 70, 0), **wa)),
                    (60, back(z=-20, pit=-96, sp=-20, la=(120, 20, 20, 40), ra=(120, 20, 20, 40), ll=(50, 10, 8, 90, 0), rl=(50, 10, 8, 90, 0)), "i"), (84, back(z=-20))],
         [(0, st(z=78, yaw=0, sp=8, hip=232)), (18, st(z=78, yaw=0, sp=16, hip=226, la=(40, 60, 0, 30), ra=(40, 60, 0, 30))),
          (32, dict(yaw=0, pit=-14, at=("lowback", "belly", (0, 20, 6)), sp=10, la=(60, 60, 0, 30), ra=(60, 60, 0, 30), ll=(40, 8, 6, 40, 0), rl=(50, 8, 6, 50, 0)), "i"),
          (46, dict(yaw=0, pit=-120, at=("lowback", "belly", (0, 24, 6)), sp=20, hp=20, la=(60, 80, 0, 20), ra=(60, 80, 0, 20), ll=(50, 10, 6, 30, 0), rl=(60, 10, 6, 40, 0)), "l"),
          (60, dict(yaw=0, z=-150, pit=-150, sp=30, hp=40, lift=0, la=(40, 80, 0, 20), ra=(40, 80, 0, 20), ll=(60, 10, 6, 30, 0), rl=(80, 10, 6, 40, 0)), "i"),
          (74, dict(yaw=0, z=-190, pit=-230, sp=20, hp=10, lift=0, la=(60, 60, 0, 40), ra=(60, 60, 0, 40), ll=(40, 10, 6, 60, 0), rl=(50, 10, 6, 70, 0)), "l"),
          (88, front(z=-250, yaw=180), "i")],
         [(60, "slam", 86), (88, "thud", 0)], aend="back", vend="front", title="BRIDGE SUPLEX")

    # the whip into the ropes
    pair("whip", [(0, HA), (14, st(sp=10, gl=("o", "wristR"), gr=("o", "wristR"), la=(80, 0, 0, 30), ra=(80, 0, 20, 40), hip=226)),
                  (28, st(sp=0, yaw=-50, hip=222, gl=("o", "wristR"), gr=("o", "wristR"), la=(80, 30, 0, 20), ra=(80, -30, 0, 30)), "i"),
                  (42, st(sp=20, yaw=20, hip=228, la=(90, 10, 0, 10), ra=(90, 40, 0, 10)), "o"), (56, st())],
         [(0, HV), (14, st(z=134, yaw=180, hip=230, sp=14, ra=(80, 10, 0, 10), la=HANG)),
          (28, st(x=-30, z=110, yaw=80, hip=228, sp=20, ra=(80, 60, 0, 10), la=HANG)),
          (42, dict(yaw=0, z=190, sp=22, la=(40, 9, 14, 88), ra=(-20, 9, 14, 88), ll=(40, 3, 6, 20, 0), rl=(-30, 3, 6, 60, 0)), "i")],
         [(30, "whoosh", 0)], vend="run", title=None)

    # breaking a hold: V shoves A off
    pair("shove", [(0, HA), (10, pose(HA, **FREE, hip=220)), (20, st(z=-40, sp=-16, hip=222, la=(60, 60, 0, 40), ra=(60, 60, 0, 40)), "o"), (40, st(z=-50))],
         [(0, HV), (8, pose(HV, hip=200, sp=40, **FREE)), (18, st(x=20, z=120, yaw=180, hip=232, sp=10, la=(90, 6, 10, 8), ra=(90, 6, 10, 8)), "i"), (40, st(x=10, z=120, yaw=180))],
         [(16, "strike", 0)], vend="up")

    # --- on the mat. V lies on his back with his feet toward A (he faces A when he stands): V's pelvis at z = 60
    vb = back(z=0, yaw=0)
    lay = dict(x=-2, z=-46, yaw=90, pit=86, sp=6, hp=-30, la=(120, 30, 0, 50), ra=(80, 40, 0, 60), ll=(4, 16, 8, 10, -40), rl=(20, 20, 8, 50, -40), lift=44)
    lay = pose(lay, x=-60)
    pair("pin", [(0, pose(lay, lift=60, pit=70)), (12, lay, "i"), (40, pose(lay, hp=-24, sp=9)), (68, lay)],
         [(0, vb), (12, pose(vb, ll=(20, 8, 8, 30, 0))), (68, pose(vb, ll=(20, 8, 8, 30, 0)))], vend="back", loop=True)
    pair("kickout", [(0, lay), (8, pose(lay, x=-84, lift=80, pit=60)), (26, dict(x=-150, z=-46, yaw=90, pit=40, sp=10, ll=(70, 12, 8, 100, -30), rl=(40, 12, 8, 100, -40), la=(70, 20, 0, 20), ra=(70, 20, 0, 20)), "o"),
                     (50, st(x=-150, z=-46, yaw=90))],
         [(0, vb), (8, dict(yaw=0, pit=-90, rol=30, sp=30, ll=(90, 8, 8, 60, 0), rl=(80, 8, 8, 40, 0), la=(90, 30, 0, 20), ra=(100, 10, 0, 10)), "o"),
          (30, back(ll=(40, 8, 8, 60, 0), rl=(20, 8, 8, 40, 0))), (50, vb)], [(6, "whoosh", 0)], vend="back")
    # the leg lock: V on his front, his legs folded under A's arm, A sitting back over them
    vf = front(z=0, yaw=180)
    lk = dict(yaw=0, z=52, hip=132, pit=-10, sp=-14, hp=-20, fl=(44, 20), fr=(-44, 20), ll=(70, 20, 10, 90, 0), rl=(70, 20, 10, 90, 0), gl=("o", "ankleR"), gr=("o", "ankleL"), la=(40, 10, 40, 80), ra=(40, 10, 40, 80))
    pair("leglock", [(0, st(z=60)), (20, st(z=60, hip=190, sp=50, gl=("o", "ankleR"), gr=("o", "ankleL"), la=(50, 10, 0, 30), ra=(50, 10, 0, 30), w=44, d=0)),
                     (44, lk), (74, pose(lk, sp=-22, hip=126)), (104, lk)],
         [(0, vf), (20, pose(vf, ll=(-4, 14, 0, 80, 0), rl=(-4, 14, 0, 80, 0))),
          (44, pose(vf, sp=-34, hp=-30, hy=0, la=(130, 20, 0, 60), ra=(130, 20, 0, 60), ll=(-30, 10, 0, 112, 0), rl=(-30, 10, 0, 112, 0))),
          (74, pose(vf, sp=-44, hp=-36, hy=20, la=(150, 20, 0, 40), ra=(110, 30, 0, 70), ll=(-34, 10, 0, 116, 0), rl=(-34, 10, 0, 116, 0))),
          (104, pose(vf, sp=-34, hp=-30, hy=0, la=(130, 20, 0, 60), ra=(130, 20, 0, 60), ll=(-30, 10, 0, 112, 0), rl=(-30, 10, 0, 112, 0)))],
         loopfrom=44, loop=True, vend="front", title="ENCORE LEG LOCK")
    # the chin lock: V sat up, A on a knee behind him
    vs = dict(yaw=0, z=0, pit=-10, sp=8, hp=-10, ll=(84, 10, 10, 14, 0), rl=(72, 14, 10, 40, 0), la=(60, 20, 10, 90), ra=(60, 20, 10, 90), gl=("o", "wristR"), gr=("o", "wristL"))
    ch = dict(yaw=0, z=-58, pit=6, sp=16, ll=(86, 18, 6, 96, 0), rl=(10, 12, 6, 100, -40), gl=("o", "chin", (-10, 2, 6)), gr=("o", "chin", (10, 6, 6)), la=(70, 0, 60, 80), ra=(70, 0, 60, 80))
    pair("chinlock", [(0, st(z=-90)), (22, pose(ch, gl=("o", "shoulderL"), gr=("o", "shoulderR"))), (44, ch), (74, pose(ch, sp=6, hp=-10)), (104, ch)],
         [(0, back(z=0)), (22, pose(vs, gl=None, gr=None)), (44, vs), (74, pose(vs, sp=-6, hp=-30)), (104, vs)],
         loopfrom=44, loop=True, vend="back", title="NIGHT SHIFT CHIN LOCK")


singles()
pairs()
