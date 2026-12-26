"""The arena's textures and the HUD's, all drawn here."""
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"


def font(n):
    return ImageFont.truetype(FONT, n)


def grain(im, amount, seed):
    a = np.asarray(im, float)
    a = a + np.random.default_rng(seed).normal(0, amount, a.shape[:2] + (1,))
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))


def centred(d, xy, text, f, fill, stroke=0, sfill=None):
    d.text(xy, text, font=f, fill=fill, anchor="mm", stroke_width=stroke, stroke_fill=sfill)


def mat():
    """the ring's canvas, 256 x 256 for the whole of it"""
    S = 3
    im = Image.new("RGB", (256 * S, 256 * S), (150, 158, 176))
    d = ImageDraw.Draw(im)
    c = 128 * S
    d.rectangle((6 * S, 6 * S, 250 * S, 250 * S), outline=(48, 74, 150), width=5 * S)
    for r, col in ((74, (40, 58, 122)), (70, (206, 60, 44)), (62, (40, 58, 122)), (59, (176, 184, 200))):
        d.ellipse((c - r * S, c - r * S, c + r * S, c + r * S), fill=col)
    for k in range(5):   # a star
        a = -np.pi / 2 + k * 2 * np.pi / 5
        p = [(c + 56 * S * np.cos(a), c + 56 * S * np.sin(a))]
        for s in (-1, 1):
            p.insert(0 if s < 0 else 2, (c + 22 * S * np.cos(a + s * np.pi / 5), c + 22 * S * np.sin(a + s * np.pi / 5)))
        d.polygon(p + [(c, c)], fill=(214, 172, 62))
    d.rectangle((c - 88 * S, c - 16 * S, c + 88 * S, c + 16 * S), fill=(40, 58, 122))
    d.rectangle((c - 88 * S, c - 16 * S, c + 88 * S, c - 13 * S), fill=(206, 60, 44))
    d.rectangle((c - 88 * S, c + 13 * S, c + 88 * S, c + 16 * S), fill=(206, 60, 44))
    centred(d, (c, c), "RINGSIDE", font(30 * S), (236, 238, 244))
    a = np.asarray(im.filter(ImageFilter.GaussianBlur(1)), float)
    rng = np.random.default_rng(4)
    m = Image.new("L", im.size, 0)
    dm = ImageDraw.Draw(m)
    for _ in range(70):   # scuffs
        x, y = rng.integers(20 * S, 236 * S, 2)
        w, h = rng.integers(3 * S, 22 * S, 2)
        dm.ellipse((x, y, x + w, y + h), fill=int(rng.integers(20, 90)))
    m = np.asarray(m.filter(ImageFilter.GaussianBlur(4 * S)), float)[..., None] / 255
    a = a * (1 - m * .5)
    for k in range(1, 4):   # the boards under the canvas
        a[k * 64 * S - 2:k * 64 * S + 2] *= .9
        a[:, k * 64 * S - 2:k * 64 * S + 2] *= .93
    return grain(Image.fromarray(a.astype(np.uint8)).resize((256, 256), Image.LANCZOS), 3, 5)


def crowd():
    """two phases of three bands of people; index colour 255,0,255 is clear"""
    S = 4
    out = Image.new("RGB", (256, 256), (255, 0, 255))
    rng = np.random.default_rng(21)
    skins = [(226, 178, 146), (200, 146, 110), (150, 100, 70), (104, 68, 48), (236, 196, 168)]
    shirts = [(176, 44, 40), (40, 62, 140), (60, 60, 66), (222, 222, 226), (210, 160, 50), (44, 110, 70), (110, 50, 120), (96, 74, 54), (30, 30, 36)]
    signs = ["VALE!", "BUCK", "HAMMER", "SHOW", "TIMBER", "3:16PM", "HI MUM", "NO. 1"]
    signs[5] = "OUCH"
    for band in range(4):
        people = []
        n = 17
        for i in range(n):
            people.append((i * 256 / n + rng.uniform(-3, 3), rng.uniform(17, 25), skins[rng.integers(5)], shirts[rng.integers(9)],
                           [(40, 28, 20), (90, 60, 34), (20, 18, 18), (170, 130, 70), (120, 120, 124)][rng.integers(5)], rng.random(), rng.random()))
        sg = [(int(rng.integers(n)), signs[int(rng.integers(8))]) for _ in range(2)]
        for ph in range(2):
            im = Image.new("RGB", (256 * S, 64 * S), (255, 0, 255))
            d = ImageDraw.Draw(im)
            d.rectangle((0, 46 * S, 256 * S, 64 * S), fill=(24, 22, 30))
            for i, (x, y, sk, sh, hr, a1, a2) in enumerate(people):
                y2 = y + (3 if (i + ph) % 2 else 0)
                for wrap in (-256, 0, 256):
                    X = (x + 7 + wrap) * S
                    Y = y2 * S
                    if X < -20 * S or X > 276 * S:
                        continue
                    up = (a1 > .55 and ph == 0) or a1 > .85
                    d.rounded_rectangle((X - 8 * S, Y + 8 * S, X + 8 * S, 66 * S), 4 * S, fill=sh)
                    d.rectangle((X - 1 * S, Y + 10 * S, X + 1 * S, 66 * S), fill=tuple(int(c * .8) for c in sh))
                    if up:
                        for s in ((-1, 1) if a2 > .4 else (1,)):
                            d.line((X + s * 7 * S, Y + 11 * S, X + s * 10 * S, Y - 7 * S), fill=sk, width=3 * S)
                    d.rectangle((X - 2 * S, Y + 5 * S, X + 2 * S, Y + 9 * S), fill=tuple(int(c * .8) for c in sk))
                    d.ellipse((X - 5 * S, Y - 6 * S, X + 5 * S, Y + 7 * S), fill=sk)
                    d.pieslice((X - 5.5 * S, Y - 7 * S, X + 5.5 * S, Y + 6 * S), 180, 360, fill=hr)
                    d.ellipse((X - 3 * S, Y, X - 1.4 * S, Y + 1.6 * S), fill=(30, 20, 20))
                    d.ellipse((X + 1.4 * S, Y, X + 3 * S, Y + 1.6 * S), fill=(30, 20, 20))
                    if a2 > .3:
                        d.ellipse((X - 1.8 * S, Y + 2.8 * S, X + 1.8 * S, Y + 5.2 * S), fill=(90, 30, 30))
            for i, word in sg:
                x = min(max(people[i][0], 22), 230) * S
                y = (10 + ph * 2) * S
                d.rectangle((x - 20 * S, y - 9 * S, x + 20 * S, y + 7 * S), fill=(238, 236, 224))
                centred(d, (x, y - 1 * S), word, font(9 * S if len(word) < 6 else 8 * S), (170, 30, 30) if i % 2 else (30, 40, 120))
            a = np.asarray(im)
            key = (a == (255, 0, 255)).all(2)
            rgb = np.where(key[..., None], (40, 36, 44), a).astype(np.uint8)
            small = np.asarray(Image.fromarray(rgb).resize((256, 64), Image.BOX), float)
            cover = np.asarray(Image.fromarray(((~key) * 255).astype(np.uint8)).resize((256, 64), Image.BOX))
            small = small * .78 * np.linspace(1.0, .55, 64)[:, None, None]
            small[cover < 128] = (255, 0, 255)
            if band < 2:
                out.paste(Image.fromarray(np.clip(small, 0, 255).astype(np.uint8)), (0, band * 64 + ph * 128))
    return out


def misc():
    """128 x 256: apron, barricade, floor, post, pad, wall"""
    S = 4
    im = Image.new("RGB", (128 * S, 256 * S), (40, 40, 48))
    d = ImageDraw.Draw(im)

    def box(x, y, w, h, col):
        d.rectangle((x * S, y * S, (x + w) * S - 1, (y + h) * S - 1), fill=col)
    # apron 0..47
    box(0, 0, 128, 48, (30, 44, 100))
    box(0, 0, 128, 4, (200, 58, 42))
    box(0, 4, 128, 2, (226, 226, 232))
    for i in range(16):
        d.polygon([((i * 8 + 1) * S, 7 * S), ((i * 8 + 3) * S, 7 * S), ((i * 8 + 4) * S, 48 * S), ((i * 8) * S, 48 * S)], fill=(24, 34, 82))
    centred(d, (64 * S, 27 * S), "RINGSIDE", font(21 * S), (232, 234, 240), 2 * S, (180, 48, 36))
    # barricade 48..79
    box(0, 48, 128, 32, (34, 34, 40))
    box(0, 48, 128, 3, (150, 152, 160))
    for i in range(2):
        box(i * 64 + 2, 53, 60, 22, (170, 44, 34) if i else (34, 54, 124))
        centred(d, ((i * 64 + 32) * S, 64 * S), "LIVE!" if i else "1 ON 1", font(13 * S), (240, 236, 220))
    # floor 80..143
    box(0, 80, 128, 64, (58, 60, 70))
    for i in range(3):
        box(i * 64, 80, 1, 64, (40, 42, 50))
        box(0, 80 + i * 32, 128, 1, (42, 44, 52))
    # post 144..175 (left), pad (right)
    for i in range(32):
        k = 1 - abs(i - 11) / 24
        box(i, 144, 1, 32, tuple(int(c * k) for c in (150, 156, 170)))
    box(32, 144, 48, 32, (196, 52, 38))
    box(32, 144, 48, 3, (236, 120, 100))
    box(32, 173, 48, 3, (110, 26, 20))
    d.polygon([(56 * S, 150 * S), (66 * S, 160 * S), (56 * S, 170 * S), (46 * S, 160 * S)], fill=(238, 236, 226))
    box(80, 144, 48, 32, (34, 54, 124))
    box(80, 144, 48, 3, (110, 140, 220))
    box(80, 173, 48, 3, (18, 28, 70))
    d.polygon([(104 * S, 150 * S), (114 * S, 160 * S), (104 * S, 170 * S), (94 * S, 160 * S)], fill=(238, 236, 226))
    # the back wall: rig and drapes 176..255
    for y in range(80):
        k = y / 79
        box(0, 176 + y, 128, 1, tuple(int(a + (b - a) * k) for a, b in zip((5, 5, 12), (26, 22, 44))))
    for i in range(8):
        box(i * 16, 200, 7, 56, (16, 14, 32))
    box(0, 188, 128, 2, (74, 78, 94)), box(0, 198, 128, 2, (74, 78, 94))
    for i in range(16):
        x = i * 8
        d.line((x * S, 189 * S, (x + 8) * S, 198 * S) if i % 2 else (x * S, 198 * S, (x + 8) * S, 189 * S), fill=(58, 62, 76), width=S)
    return grain(im.resize((128, 256), Image.LANCZOS), 2.5, 7)


CHARS = " !\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ"


def hud():
    """256 x 256 of 4 bits: font, big digits, glow, shadow, spark. Returns indices and three palettes."""
    a = np.zeros((256, 256), np.uint8)
    widths = []
    f = ImageFont.truetype(FONT.replace("-Bold", "-BoldOblique"), 11) if __import__("os").path.exists(FONT.replace("-Bold", "-BoldOblique")) else font(11)

    def put(text, f, x, y, w, h):
        """index 1 outline, 2..15 a fill that brightens upward"""
        S = 4
        ff = f.font_variant(size=f.size * S)
        o = Image.new("L", (w * S, h * S))
        i = Image.new("L", (w * S, h * S))
        ImageDraw.Draw(o).text((2 * S, h * S / 2), text, font=ff, fill=255, anchor="lm", stroke_width=int(1.2 * S), stroke_fill=255)
        ImageDraw.Draw(i).text((2 * S, h * S / 2), text, font=ff, fill=255, anchor="lm")
        o = np.asarray(o.resize((w, h), Image.BOX))
        i = np.asarray(i.resize((w, h), Image.BOX), float) / 255
        g = np.linspace(15, 9, h)[:, None]
        v = np.where(i > .25, np.clip(np.round(2 + (g - 2) * i), 2, 15), np.where(o > 90, 1, 0))
        a[y:y + h, x:x + w] = v
        return ff.getlength(text) / S
    for k, ch in enumerate(CHARS):
        widths.append(int(round(put(ch, f, k % 16 * 16, k // 16 * 16, 16, 16))) + 1 if ch != " " else 5)
    for k in range(4):   # the count: 1 2 3 and !
        put("123!"[k], font(44), k * 48, 64, 48, 56)
    yy, xx = np.mgrid[0:64, 0:64] - 31.5
    r = np.hypot(xx, yy) / 32
    a[128:192, 0:64] = np.clip(np.round(15 * np.clip(1 - r, 0, 1) ** 1.6), 0, 15)            # a lamp's glow
    a[128:192, 64:128] = np.clip(np.round(15 * np.clip(1.25 * (1 - r), 0, 1) ** .8), 0, 15)  # a soft shadow
    th = np.arctan2(yy, xx)
    ray = np.clip(1 - r / (.45 + .5 * np.abs(np.cos(th * 4)) ** 6), 0, 1)
    a[128:192, 128:192] = np.clip(np.round(15 * ray ** .8), 0, 15)                            # an impact
    a[192:200, 0:64] = 15
    return a, widths
