"""bake.py OUTDIR: the models, animations, textures and sounds as C data for the PS1."""
import sys
from pathlib import Path
import numpy as np
from PIL import Image
import anim
import arena
import moves
import skins
import sound
from rig import B, body_mesh, OFFSET, PARENT
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "models"))
import wrestlers

OUT = Path(sys.argv[1])
OUT.mkdir(parents=True, exist_ok=True)
SCALE = 4
c, h, blobs = [], [], []


def blob(name, data):
    (OUT / (name + ".bin")).write_bytes(data)
    blobs.append(name)
    h.append("extern const unsigned char %s[];" % name)
    h.append("#define %s_SIZE %d" % (name.upper(), len(data)))


def rgb15(p):
    r, g, b = (int(v) * 31 // 255 for v in p)
    v = r | g << 5 | b << 10
    return v or 0x0421


def page8(im, key=None):
    """an image as 8-bit indices and 256 colours; the key colour becomes index 0, which is clear"""
    if key is None:
        q = im.quantize(256, method=Image.MEDIANCUT, dither=Image.Dither.NONE)
        idx = np.asarray(q, np.uint8)
        pal = np.array(q.getpalette() + [0] * 768)[:768].reshape(256, 3)
        clut = [rgb15(p) for p in pal]
    else:
        a = np.asarray(im)
        m = (a == key).all(2)
        b = a.copy()
        b[m] = (30, 26, 34)
        q = Image.fromarray(b).quantize(255, method=Image.MEDIANCUT, dither=Image.Dither.NONE)
        idx = np.where(m, 0, np.asarray(q, int) + 1).astype(np.uint8)
        pal = np.array(q.getpalette() + [0] * 768)[:765].reshape(255, 3)
        clut = [0] + [rgb15(p) for p in pal]
    return idx.tobytes(), np.array(clut, "<u2").tobytes()


# --- textures
for name, im, key in (("tex_buck", skins.small(skins.buck()), None), 
                      ("tex_ref", skins.small(skins.referee()), None), ("tex_mat", arena.mat(), None),
                      ("tex_crowd", arena.crowd(), (255, 0, 255)), ("tex_misc", arena.misc(), None)):
    t, p = page8(im, key)
    blob(name, t)
    blob(name + "_pal", p)
a, widths = arena.hud()
blob("tex_hud", (a[:, 0::2] | a[:, 1::2] << 4).astype(np.uint8).tobytes())


def ramp(outline, dark, light):
    return [0, rgb15(outline)] + [rgb15([d + (l - d) * i / 13 for d, l in zip(dark, light)]) for i in range(14)]


def glow(col):   # for additive drawing: the semi-transparency bit on every entry
    return [0] + [rgb15([v * i / 15 for v in col]) | 0x8000 for i in range(1, 16)]


pals = [ramp((8, 8, 14), (90, 96, 116), (255, 255, 255)), ramp((30, 6, 0), (150, 60, 10), (255, 226, 90)),
        ramp((6, 8, 26), (30, 60, 130), (150, 206, 255)), ramp((30, 0, 0), (120, 10, 10), (255, 110, 80)),
        glow((255, 246, 214)), glow((110, 110, 110)), glow((255, 220, 150)), glow((120, 150, 255))]
blob("pal_hud", np.array(pals, "<u2").tobytes())
h.append("extern const unsigned char font_w[%d];" % len(widths))
c.append("const unsigned char font_w[%d] = {%s};" % (len(widths), ",".join(map(str, widths))))

# --- models
h.append("extern const Model models[3];")
c.append("const Bone bones[13] = {%s};" % ",".join("{%d,{%s}}" % (max(PARENT[b], 0), ",".join(str(int(v * SCALE)) for v in OFFSET[b])) for b in range(13)))
h.append("extern const Bone bones[13];")
rows = []


def flat_model(name, m):
    """flat triangles, bone by bone; the corners they share are kept once"""
    vs, tris, first, tfirst = [], b"", [], []
    for b in range(13):
        first.append(len(vs))
        tfirst.append(len(tris) // 20)
        new = {}
        for (i, j, k), col, up in zip(m.q, m.col, m.up):
            if B[m.bone[i]] != b:
                continue
            assert m.bone[i] == m.bone[j] == m.bone[k]
            n = np.cross(m.v[j] - m.v[i], m.v[k] - m.v[i])
            n = n / np.linalg.norm(n)
            idx = []
            for x in (i, k, j):   # clockwise from outside
                p = tuple(int(round(v * SCALE)) for v in m.v[x] - ORG[b])
                if p not in new:
                    new[p] = len(vs)
                    vs.append(p)
                idx.append(new[p] * 4)
            tris += np.array(idx + [up], "<u2").tobytes() + np.array([int(round(v * 4095)) for v in n] + [0], "<i2").tobytes() + bytes(col) + b"\x20"
        while len(vs) % 3:
            vs.append(vs[-1])
    first.append(len(vs))
    tfirst.append(len(tris) // 20)
    assert len(vs) <= 520
    blob("vtx_" + name, np.array([v + (0,) for v in vs], "<i2").tobytes())
    blob("tri_" + name, tris)
    print("model", name, len(vs), "vertices", tfirst[-1], "flat triangles")
    return "{(const SVECTOR*)vtx_%s,0,0,(const Tri*)tri_%s,0,{%s},{%s}}" % (name, name, ",".join(map(str, first)), ",".join(map(str, tfirst)))


ORG = [np.zeros(3)]
for b in range(1, 13):
    ORG.append(ORG[PARENT[b]] + np.array(OFFSET[b], float))
for name, mesh in (("buck", body_mesh(1.03, "mohawk")), ("vale", wrestlers.regent), ("ref", body_mesh(.86))):
    if callable(mesh):
        rows.append(flat_model(name, wrestlers.make(mesh)[1]))
        continue
    N = mesh.normals()
    order, first, new = [], [], {}
    for b in range(13):
        first.append(len(order))
        for i, v in enumerate(mesh.verts):
            if v[0] == b:
                new[i] = len(order)
                order.append(i)
        while len(order) % 3:
            order.append(order[-1])
    first.append(len(order))
    vs = []
    for i in order:
        v = mesh.verts[i]
        vs += [int(round(x * SCALE)) for x in v[1:]] + [0] + [int(round(x * 4095)) for x in N[i]] + [0]
    # vertices and normals apart
    vs = np.array(vs, "<i2").reshape(-1, 8)
    blob("vtx_" + name, vs[:, :4].tobytes())
    blob("nrm_" + name, vs[:, 4:].tobytes())
    q = bytearray()
    for idx, uv in mesh.quads:
        q += np.array([new[i] * 4 for i in idx], "<u2").tobytes()
        q += bytes(int(min(max(round(x), 0), 255)) for p in uv for x in p)
    blob("quad_" + name, bytes(q))
    rows.append("{(const SVECTOR*)vtx_%s,(const SVECTOR*)nrm_%s,(const Quad*)quad_%s,0,%d,{%s},{0}}" % (name, name, name, len(mesh.quads), ",".join(map(str, first))))
    print("model", name, len(order), "vertices", len(mesh.quads), "quads")
c.append("const Model models[3] = {%s};" % ",\n ".join(rows))

# --- animations: a sample every STEP sixtieths: the place, then a quaternion for each bone in its parent
data, total = bytearray(), 0
KIND = {k: i for i, k in enumerate(("hit", "ghit", "strike", "slam", "thud", "slap", "whoosh", "rope", "pop", "grab"))}
for k, i in KIND.items():
    h.append("#define EV_%s %d" % (k.upper(), i))


def sample(body):
    out = [int(round(v * SCALE)) for v in body.P[0]]
    for b in range(13):
        R = body.R[b] if b == 0 else body.R[PARENT[b]].T @ body.R[b]
        q = anim.m2q(R)
        out += [int(round(v * 4096)) for v in q]
    return out


def facing(body):
    R = body.R[0]
    f, up = R[:, 2], R[:, 1]
    if f[1] > .7:
        f = -up
    elif f[1] < -.7:
        f = up
    return int(round(np.arctan2(f[0], f[2]) / (2 * np.pi) * 4096)) & 4095


def put(samples):
    at = len(data) // 2
    prev = None
    for s in samples:   # neighbours on the same side of the sphere
        if prev:
            for b in range(13):
                i = 3 + b * 4
                if sum(x * y for x, y in zip(s[i:i + 4], prev[i:i + 4])) < 0:
                    s[i:i + 4] = [-x for x in s[i:i + 4]]
        data.extend(np.array(s, "<i2").tobytes())
        prev = s
    return at


def track(bodies, end, loop, loopfrom):
    at = put([sample(b) for b in bodies])
    b0, b1 = bodies[0], bodies[-1]
    return "{%d,%d,%d,%d,{%d,%d},%d,{%d,%d},%d}" % (at, end, loop, loopfrom, *(int(v * SCALE) for v in (b0.P[0][0], b0.P[0][2])), facing(b0),
                                                    *(int(v * SCALE) for v in (b1.P[0][0], b1.P[0][2])), facing(b1))


def times(end):
    return [min(t, end) for t in range(0, end + anim.STEP, anim.STEP)] if end % anim.STEP else list(range(0, end + 1, anim.STEP))


evs = []


def events(l):
    at = len(evs)
    evs.extend("{%d,%d,%d}" % (t, KIND[k], a) for t, k, a in sorted(l))
    return at, len(l)


tr = []
for i, (n, d) in enumerate(moves.SINGLE.items()):
    end = d["track"].end
    assert end % 1 == 0
    bodies = [anim.frame(d["track"], None, t)[0] for t in times(end)]
    e, ne = events(d["ev"])
    h.append("#define A_%s %d" % (n.upper(), i))
    tr.append("{%s,%d,%d}" % (track(bodies, end, int(d["loop"]), 0), e, ne))
h.append("extern const Single singles[%d];" % len(tr))
c.append("const Single singles[%d] = {%s};" % (len(tr), ",\n ".join(tr)))
END = {"up": 0, "back": 1, "front": 2, "groggy": 3, "run": 4}
pr = []
for i, (n, d) in enumerate(moves.PAIR.items()):
    end = max(d["a"].end, d["v"].end)
    fr = [anim.frame(d["a"], d["v"], t, d["lead"]) for t in times(end)]
    P = np.array([b.P[0][[0, 2]] for f in fr for b in f]) * SCALE
    lo, hi = P.min(0), P.max(0)
    e, ne = events(d["ev"])
    h.append("#define P_%s %d" % (n.upper(), i))
    pr.append('{%s,%s,%d,%d,%d,%d,{%d,%d},{%d,%d},%s}' % (
        track([f[0] for f in fr], end, int(d["loop"]), d.get("loopfrom", 0)), track([f[1] for f in fr], end, int(d["loop"]), d.get("loopfrom", 0)),
        e, ne, END[d["aend"]], END[d["vend"]], *lo, *hi, '"%s"' % d["title"] if d.get("title") else "0"))
h.append("extern const PairDef pairs[%d];" % len(pr))
c.append("const PairDef pairs[%d] = {%s};" % (len(pr), ",\n ".join(pr)))
h.append("extern const Event events[%d];" % len(evs))
c.append("const Event events[%d] = {%s};" % (len(evs), ",".join(evs)))
blob("anim_data", bytes(data))
h.append("#define ANIM_STEP %d" % anim.STEP)
print("animations", len(tr), "alone", len(pr), "paired", len(data) // 1024, "KB")

# --- sounds
snd, at = bytearray(), []
for i, (n, f, loop) in enumerate(sound.SOUNDS):
    h.append("#define S_%s %d" % (n, i))
    at.append(len(snd))
    snd += sound.adpcm(f(), loop)
    snd += bytes(-len(snd) % 64)
blob("snd_data", bytes(snd))
h.append("extern const unsigned int snd_at[%d];" % len(at))
c.append("const unsigned int snd_at[%d] = {%s};" % (len(at), ",".join(map(str, at))))
print("sounds", len(snd) // 1024, "KB")

(OUT / "data.h").write_text("/* written by tools/bake.py */\n#pragma once\n#include \"types.h\"\n" + "\n".join(h) + "\n")
(OUT / "data.c").write_text("/* written by tools/bake.py */\n#include \"data.h\"\n" + "\n".join(c) + "\n")
(OUT / "blobs.S").write_text(".section .rodata\n" + "".join(".balign 4\n.globl %s\n%s:\n.incbin \"%s\"\n" % (b, b, (OUT / (b + ".bin")).resolve()) for b in blobs))
print("blobs", sum((OUT / (b + ".bin")).stat().st_size for b in blobs) // 1024, "KB")
