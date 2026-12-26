"""The sounds, made from noise and sines, as the PS1's ADPCM at 22050 Hz."""
import numpy as np

SR = 22050
rng = np.random.default_rng(3)


def t_(s):
    return np.arange(int(SR * s)) / SR


def band(x, lo, hi):
    F = np.fft.rfft(x)
    f = np.fft.rfftfreq(len(x), 1 / SR)
    g = 1 / (1 + (f / hi) ** 6) * (1 - 1 / (1 + (f / max(lo, 1)) ** 4))
    return np.fft.irfft(F * g, len(x))


def noise(n):
    return rng.normal(0, 1, n)


def norm(x, peak=.9):
    return x / np.abs(x).max() * peak


def smack():
    t = t_(.22)
    return norm(band(noise(len(t)), 500, 5200) * np.exp(-t * 46) + .8 * np.sin(2 * np.pi * (150 * t - 120 * t * t)) * np.exp(-t * 26))


def thud():
    t = t_(.62)
    x = np.sin(2 * np.pi * (70 * t + 34 * (1 - np.exp(-t * 26)) / 26)) * np.exp(-t * 8)
    x += .55 * band(noise(len(t)), 60, 900) * np.exp(-t * 15)
    x += .5 * band(noise(len(t)), 700, 5000) * np.exp(-t * 40)
    for d, a in ((.05, .4), (.1, .25)):   # the boards settle
        k = int(d * SR)
        x[k:] += a * band(noise(len(t) - k), 90, 700) * np.exp(-t[:len(t) - k] * 26)
    return norm(np.tanh(x * 1.6))


def stomp():
    t = t_(.3)
    return norm(np.sin(2 * np.pi * 92 * t) * np.exp(-t * 17) + .6 * band(noise(len(t)), 200, 2400) * np.exp(-t * 32))


def whoosh():
    t = t_(.3)
    x = band(noise(len(t)), 500, 2600)
    return norm(x * np.sin(np.pi * np.clip(t / .3, 0, 1)) ** 2, .6)


def rope():
    t = t_(.5)
    x = sum(a * np.sin(2 * np.pi * f * t * (1 + .02 * np.exp(-t * 9))) for f, a in ((74, 1), (149, .6), (226, .4), (391, .2)))
    return norm(x * np.exp(-t * 7) + .3 * band(noise(len(t)), 300, 2000) * np.exp(-t * 30), .8)


def bell():
    t = t_(1.3)
    x = sum(a * np.sin(2 * np.pi * f * t) * np.exp(-t * d) for f, a, d in
            ((1040, 1, 2.6), (2210, .7, 3.6), (2790, .5, 4.5), (4130, .35, 7), (523, .4, 2.4), (5480, .2, 10)))
    x[:200] += noise(200) * .5
    return norm(x, .85)


def voices(sec, n, lo, hi, vowel, env):
    """a crowd: many people holding a vowel, none of them in tune"""
    t = t_(sec)
    x = np.zeros(len(t))
    for _ in range(n):
        f0 = rng.uniform(lo, hi)
        ph = np.cumsum(f0 * (1 + .02 * np.sin(2 * np.pi * rng.uniform(4, 7) * t + rng.uniform(0, 6)) + .05 * np.sin(2 * np.pi * rng.uniform(.3, .9) * t + rng.uniform(0, 6)))) / SR
        x += (2 * ((ph + rng.random()) % 1) - 1) * rng.uniform(.4, 1) * env(t, rng)
    F = np.fft.rfft(x)
    f = np.fft.rfftfreq(len(x), 1 / SR)
    g = sum(a / (1 + ((f - c) / w) ** 2) for c, w, a in vowel)
    return np.fft.irfft(F * g, len(x))


AH = ((760, 160, 1), (1250, 220, .7), (2700, 500, .25))
OO = ((380, 110, 1), (880, 160, .55), (2400, 400, .1))


def pop():
    def env(t, r):
        a = r.uniform(0, .25)
        return np.clip((t - a) / .15, 0, 1) * np.exp(-np.clip(t - r.uniform(.6, 1.3), 0, 9) * r.uniform(1.5, 3))
    x = norm(voices(2.4, 60, 140, 420, AH, env))
    t = t_(2.4)
    x += .35 * norm(band(noise(len(t)), 900, 6000)) * np.clip(t / .2, 0, 1) * np.exp(-np.clip(t - .7, 0, 9) * 2)
    return norm(x)


def ooh():
    def env(t, r):
        a = r.uniform(0, .1)
        return np.clip((t - a) / .1, 0, 1) * np.exp(-np.clip(t - .3, 0, 9) * r.uniform(3, 5))
    return norm(voices(1.3, 46, 110, 300, OO, env))


def murmur():
    n = 28 * int(SR * 3.0 / 28)
    x = norm(voices(3.2, 40, 100, 330, AH, lambda t, r: .3 + .7 * np.clip(np.sin(2 * np.pi * r.uniform(.4, 1.6) * t + r.uniform(0, 6)), 0, 1)))
    x += .5 * norm(band(noise(len(x)), 300, 3000))
    k = len(x) - n
    y = x[:n].copy()
    w = np.linspace(0, 1, k)
    y[:k] = y[:k] * w + x[n:n + k] * (1 - w)   # the end runs into the start
    return norm(y, .7)


SOUNDS = [("SMACK", smack, 0), ("THUD", thud, 0), ("STOMP", stomp, 0), ("WHOOSH", whoosh, 0), ("ROPE", rope, 0), ("BELL", bell, 0),
          ("POP", pop, 0), ("OOH", ooh, 0), ("CROWD", murmur, 1)]
COEF = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))


def adpcm(x, loop):
    s = np.clip(np.round(x * 32000), -32768, 32767).astype(int)
    s = np.concatenate([s, np.zeros(-len(s) % 28, int)])
    out = bytearray(16) if not loop else bytearray()
    p1 = p2 = 0
    n = len(s) // 28
    for b in range(n):
        blk = [int(v) for v in s[b * 28:b * 28 + 28]]
        best = None
        for fi, (c1, c2) in enumerate(COEF):
            # the residue's size chooses the shift, by the unquantised predictor
            a1, a2, m = p1, p2, 0
            for v in blk:
                m = max(m, abs(v - ((a1 * c1 + a2 * c2 + 32) >> 6)))
                a2, a1 = a1, v
            sh = 12
            while sh > 0 and (7 << (12 - sh)) < m:
                sh -= 1
            for sft in {sh, min(sh + 1, 12)}:
                a1, a2, err, q = p1, p2, 0, []
                for v in blk:
                    pr = (a1 * c1 + a2 * c2 + 32) >> 6
                    k = max(-8, min(7, (v - pr + ((1 << (12 - sft)) >> 1)) >> (12 - sft)))
                    r = max(-32768, min(32767, pr + (k << (12 - sft))))
                    err += (v - r) ** 2
                    q.append(k & 15)
                    a2, a1 = a1, r
                if best is None or err < best[0]:
                    best = (err, fi, sft, q, a1, a2)
        _, fi, sft, q, p1, p2 = best
        flag = (4 if b == 0 else 0) | 2 | (1 if b == n - 1 else 0) if loop else (1 if b == n - 1 else 0)
        out += bytes([fi << 4 | sft, flag]) + bytes(q[i] | q[i + 1] << 4 for i in range(0, 28, 2))
    if not loop:
        out += bytes([0, 7]) + bytes(14)
    return bytes(out)
