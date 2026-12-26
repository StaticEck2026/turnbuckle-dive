"""A quick picture of posed bodies, for authoring: textured triangles with a depth buffer, on the PC."""
import numpy as np
from PIL import Image, ImageDraw
from rig import Body, body_mesh, rx, ry, CH
import skins


class Actor:
    def __init__(self, mesh, tex):
        self.V = np.array([v[1:] for v in mesh.verts], float)
        self.bone = np.array([v[0] for v in mesh.verts])
        self.N = mesh.normals()
        self.q = mesh.quads
        self.tex = np.asarray(skins.small(tex), float)

    def world(self, body):
        R, P = np.array(body.R)[self.bone], np.array(body.P)[self.bone]
        return np.einsum("nij,nj->ni", R, self.V) + P, np.einsum("nij,nj->ni", R, self.N)


CAST = {}


def cast():
    if not CAST:
        CAST["buck"] = Actor(body_mesh(1.03, "mohawk"), skins.buck())
        CAST["silas"] = Actor(body_mesh(1.0, "slick"), skins.silas())
        CAST["ref"] = Actor(body_mesh(.86), skins.referee())
    return CAST


def render(pairs, w=200, h=200, yaw=90, pitch=10, dist=1150, at=(0, 190, 0), scale=300):
    """pairs: (actor's name, Body). yaw 0 looks along -Z, at the front of a body that faces +Z"""
    img = np.full((h, w, 3), (52, 54, 66), float)
    zb = np.full((h, w), 1e9)
    V = rx(pitch) @ ry(-yaw)
    at = np.array(at, float)
    light = np.array([.4, .8, .45]) / np.linalg.norm([.4, .8, .45])

    def proj(p):
        c = (V @ (p - at).T).T
        z = dist - c[:, 2]
        return np.stack([w / 2 + c[:, 0] * scale / z * w / 200, h / 2 - c[:, 1] * scale / z * w / 200, z], 1)
    # the mat, as a grid
    d = Image.fromarray(img.astype(np.uint8))
    dr = ImageDraw.Draw(d)
    for g in range(-300, 301, 100):
        for a, b in (((g, 0, -300), (g, 0, 300)), ((-300, 0, g), (300, 0, g))):
            s = proj(np.array([a, b], float))
            dr.line([tuple(s[0][:2]), tuple(s[1][:2])], fill=(92, 94, 108))
    img = np.asarray(d, float).copy()
    for name, body in pairs:
        A = cast()[name]
        W, N = A.world(body)
        s = proj(W)
        lit = np.clip(.45 + .75 * np.clip(N @ light, 0, 1) + .12 * np.clip(N @ np.array([-.6, .2, -.7]), 0, 1), 0, 1.35)
        for idx, uv in A.q:
            for tri in ((0, 1, 2), (1, 3, 2)):
                p = s[[idx[i] for i in tri]]
                area = (p[1, 0] - p[0, 0]) * (p[2, 1] - p[0, 1]) - (p[1, 1] - p[0, 1]) * (p[2, 0] - p[0, 0])
                if area <= 0.01:
                    continue
                x0, x1 = max(int(p[:, 0].min()), 0), min(int(p[:, 0].max()) + 1, w - 1)
                y0, y1 = max(int(p[:, 1].min()), 0), min(int(p[:, 1].max()) + 1, h - 1)
                if x0 > x1 or y0 > y1:
                    continue
                X, Y = np.meshgrid(np.arange(x0, x1 + 1) + .5, np.arange(y0, y1 + 1) + .5)
                b1 = ((X - p[0, 0]) * (p[2, 1] - p[0, 1]) - (Y - p[0, 1]) * (p[2, 0] - p[0, 0])) / area
                b2 = ((p[1, 0] - p[0, 0]) * (Y - p[0, 1]) - (p[1, 1] - p[0, 1]) * (X - p[0, 0])) / area
                b0 = 1 - b1 - b2
                m = (b0 >= 0) & (b1 >= 0) & (b2 >= 0)
                z = b0 * p[0, 2] + b1 * p[1, 2] + b2 * p[2, 2]
                m &= z < zb[y0:y1 + 1, x0:x1 + 1]
                if not m.any():
                    continue
                t = [uv[i] for i in tri]
                U = np.clip(b0 * t[0][0] + b1 * t[1][0] + b2 * t[2][0], 0, 127).astype(int)
                Vv = np.clip(b0 * t[0][1] + b1 * t[1][1] + b2 * t[2][1], 0, 255).astype(int)
                l = [lit[idx[i]] for i in tri]
                L = (b0 * l[0] + b1 * l[1] + b2 * l[2])[..., None]
                col = np.clip(A.tex[Vv, U] * L, 0, 255)
                img[y0:y1 + 1, x0:x1 + 1][m] = col[m]
                zb[y0:y1 + 1, x0:x1 + 1][m] = z[m]
    return Image.fromarray(img.astype(np.uint8))


def sheet(imgs, cols, path, labels=None):
    w, h = imgs[0].size
    rows = (len(imgs) + cols - 1) // cols
    out = Image.new("RGB", (w * cols, h * rows))
    for i, im in enumerate(imgs):
        out.paste(im, (i % cols * w, i // cols * h))
        if labels:
            ImageDraw.Draw(out).text((i % cols * w + 3, i // cols * h + 2), labels[i], fill=(255, 255, 160))
    out.save(path)
