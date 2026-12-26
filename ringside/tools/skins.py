"""Paints the wrestlers' textures: 128 x 256 pages of 8 bits a pixel, drawn four times larger and reduced.

Everything here is drawn by this program; nothing is taken from a photograph or another game."""
import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter
from rig import R_TORSO, R_HEAD, R_ARM, R_LEG, R_FOOT, R_HAIR

S = 4


class Page:
    def __init__(self, skin):
        self.im = Image.new("RGB", (128 * S, 256 * S), skin)
        self.skin = skin

    def rect(self, r):
        return Part(self, r)


class Part:
    """one unwrapped part: x from -1 (behind, the body's right) by 0 (front) to 1, y from 0 (top) to 1"""

    def __init__(self, page, r):
        self.page, self.r = page, r
        self.w, self.h = r[2] * S, r[3] * S
        self.im = Image.new("RGB", (self.w, self.h), page.skin)

    def p(self, pts):
        return [((x + 1) / 2 * self.w, y * self.h) for x, y in pts]

    def fill(self, y0, y1, col, x0=-1, x1=1):
        ImageDraw.Draw(self.im).rectangle(self.p([(x0, y0), (x1, y1)]), fill=col)

    def poly(self, pts, col):
        ImageDraw.Draw(self.im).polygon(self.p(pts), fill=col)

    def line(self, pts, col, w):
        ImageDraw.Draw(self.im).line(self.p(pts), fill=col, width=int(w * S), joint="curve")

    def oval(self, cx, cy, rx, ry, col):
        ImageDraw.Draw(self.im).ellipse(self.p([(cx - rx, cy - ry), (cx + rx, cy + ry)]), fill=col)

    def tone(self, draw, blur, amount):
        """a soft shadow (amount < 1) or light (> 1) where draw paints white on a mask"""
        m = Image.new("L", (self.w, self.h), 0)
        draw(ImageDraw.Draw(m), self)
        m = m.filter(ImageFilter.GaussianBlur(blur * S))
        a = np.asarray(self.im, float)
        k = np.asarray(m, float)[..., None] / 255
        a = a * (1 + k * (amount - 1))
        self.im = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))

    def shade_line(self, pts, w, blur, amount):
        self.tone(lambda d, s: d.line(s.p(pts), fill=255, width=int(w * S), joint="curve"), blur, amount)

    def shade_oval(self, cx, cy, rx, ry, blur, amount):
        self.tone(lambda d, s: d.ellipse(s.p([(cx - rx, cy - ry), (cx + rx, cy + ry)]), fill=255), blur, amount)

    def noise(self, amount, seed, y0=0, y1=1):
        a = np.asarray(self.im, float).copy()
        g = np.random.default_rng(seed).normal(0, amount, (self.r[3] * 2, self.r[2] * 2, 1)).repeat(2, 0).repeat(2, 1)
        i0, i1 = int(y0 * self.h), int(y1 * self.h)
        a[i0:i1] += g[i0:i1]
        self.im = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))

    def done(self):
        self.page.im.paste(self.im, (self.r[0] * S, self.r[1] * S))


def muscles(t):
    """the trunk's muscles: front in the middle, the back at both edges"""
    for s in (-1, 1):
        t.shade_oval(s * .19, .27, .17, .10, 2.5, 1.13)
        t.shade_line([(s * .03, .37), (s * .2, .40), (s * .36, .31), (s * .42, .2)], 2.2, 1.2, .62)
        t.shade_line([(s * .02, .13), (s * .22, .11), (s * .4, .14)], 1.5, 1.2, .78)
        for y in (.46, .55, .64):
            t.shade_oval(s * .075, y, .06, .035, 1.2, 1.13)
            t.shade_line([(s * .02, y + .045), (s * .14, y + .045)], 1.2, .8, .72)
        t.shade_line([(s * .16, .44), (s * .19, .6), (s * .13, .76)], 1.5, 1.2, .72)
        for y in (.42, .5, .58):
            t.shade_line([(s * .26, y + .02), (s * .38, y - .03)], 1.4, 1, .8)
        t.shade_line([(s * .5, .2), (s * .47, .5), (s * .42, .72)], 5, 4, .8)
        # the back
        t.shade_oval(s * .74, .24, .14, .10, 2.5, 1.12)
        t.shade_line([(s * .9, .12), (s * .82, .3), (s * .66, .36)], 1.8, 1.2, .7)
        t.shade_line([(s * .62, .4), (s * .78, .58), (s * .9, .72)], 2, 1.5, .74)
        t.shade_line([(s * .995, .06), (s * .995, .78)], 2, 1.2, .62)
        t.shade_oval(s * .93, .64, .05, .12, 1.8, 1.1)
    t.shade_line([(0, .16), (0, .7)], 1.4, .9, .66)
    t.shade_oval(0, .685, .02, .018, .5, .45)
    for s in (-1, 1):
        t.shade_oval(s * .235, .335, .022, .018, .4, .62)


def arm(t, skin, pad=None, wrist=None, glove=None, ink=None):
    for s in (0, 1, -1):
        t.shade_oval(s, .3, .22, .08, 2.5, 1.12)
    for s in (-.5, .5):
        t.shade_line([(s, .1), (s, .5)], 3, 3, .82)
    t.shade_line([(-.5, .22), (0, .27), (.5, .22)], 1.6, 1.4, .76)
    t.shade_line([(-1, .24), (-.6, .22)], 1.6, 1.4, .8)
    t.shade_line([(1, .24), (.6, .22)], 1.6, 1.4, .8)
    t.shade_line([(-.3, .47), (.3, .47)], 1.3, 1, .72)
    t.shade_line([(-.2, .55), (-.12, .8)], 1.6, 1.4, .82)
    if ink:
        ink(t)
    if pad:
        t.fill(.43, .57, pad)
        t.shade_line([(-1, .435), (1, .435)], 1, .7, .6)
        t.shade_line([(-1, .565), (1, .565)], 1, .7, .6)
        t.shade_oval(0, .5, .3, .03, 1.5, 1.2)
    # the fist
    t.shade_line([(-1, .86), (1, .86)], 1, .8, .7)
    for x in (-.75, -.45, -.15, .15, .45, .75):
        t.shade_line([(x, .93), (x, 1)], .8, .5, .6)
    if wrist:
        t.fill(.70, .86, wrist)
        for y in (.73, .77, .81):
            t.shade_line([(-1, y), (1, y + .01)], .7, .5, .82)
    if glove:
        t.fill(.72, .93, glove)
        t.shade_line([(-1, .73), (1, .73)], 1, .7, 1.4)


def face(t, brow, eye=(70, 50, 34)):
    """eyes, nose, mouth; the head's height runs 0 (crown) to 1 (into the collar)"""
    t.shade_line([(-.5, .3), (-.46, .5), (-.3, .68)], 3, 3, .8)
    t.shade_line([(.5, .3), (.46, .5), (.3, .68)], 3, 3, .8)
    t.shade_oval(0, .74, .4, .05, 2, .62)
    for s in (-1, 1):
        t.shade_oval(s * .155, .40, .105, .042, 1, .52)
        t.oval(s * .155, .405, .072, .021, (232, 228, 220))
        t.oval(s * .145, .405, .03, .024, eye)
        t.oval(s * .145, .405, .014, .013, (12, 10, 10))
        t.line([(s * .08, .388), (s * .16, .378), (s * .235, .395)], (30, 20, 16), 1.0)
        t.line([(s * .055, .368), (s * .14, .338), (s * .265, .358)], brow, 2.1)
        t.shade_line([(s * .09, .47), (s * .15, .53), (s * .16, .6)], 1.2, .9, .76)
        t.shade_oval(s * .21, .49, .06, .035, 1.5, 1.12)
        t.oval(s * .56, .43, .045, .05, tuple(int(c * .9) for c in t.page.skin))
        t.shade_oval(s * .56, .43, .02, .028, .7, .6)
        t.shade_oval(s * .035, .528, .016, .009, .4, .35)
    t.shade_line([(0, .4), (0, .5)], 1.6, .8, 1.15)
    t.shade_line([(-.05, .345), (.05, .345)], .8, .5, .72)
    t.shade_line([(-.18, .27), (.18, .27)], .9, .7, .82)


def mouth(t, lip):
    t.line([(-.1, .592), (0, .585), (.1, .592)], (60, 22, 20), 1.1)
    t.line([(-.07, .608), (.07, .608)], lip, 1.3)
    t.shade_line([(-.07, .632), (.07, .632)], 1, .6, .7)


def leg_muscles(t):
    t.shade_line([(-.14, .05), (-.12, .3), (-.2, .42)], 1.8, 1.6, .8)
    t.shade_line([(.2, .05), (.16, .3), (.2, .42)], 1.8, 1.6, .8)
    for s in (-1, 1):
        t.shade_oval(s * .92, .62, .16, .08, 2.5, 1.14)
        t.shade_line([(s * .7, .55), (s * .74, .74)], 1.6, 1.4, .8)
        t.shade_line([(s * .5, 0), (s * .5, .5)], 4, 4, .82)


def buck():
    """Buck Holloran: a red crest and beard, work-blue trunks, brown boots, a hammer on the seat"""
    skin, red, dark = (226, 164, 128), (176, 58, 22), (110, 32, 14)
    pg = Page(skin)
    t = pg.rect(R_TORSO)
    muscles(t)
    for s in (-1, 1):   # chest hair
        t.shade_oval(s * .09, .27, .09, .07, 2, .84)
    blue, light = (34, 62, 128), (120, 156, 214)
    t.fill(.70, 1, blue)
    t.noise(9, 1, .7, 1)
    t.fill(.70, .745, (70, 40, 22))
    t.line([(-1, .705), (1, .705)], (120, 78, 44), .7)
    t.fill(.695, .75, (206, 174, 84), -.07, .07)
    t.fill(.71, .735, (90, 60, 30), -.035, .035)
    for s in (-1, 1):
        t.line([(s * .5, .75), (s * .5, 1)], light, 1.2)
        t.line([(s * .54, .75), (s * .54, 1)], light, .7)
        t.fill(.80, .85, (214, 218, 226), s * 1 - .12 * (s > 0), s * 1 + .12 * (s < 0))   # the hammer behind
    t.shade_line([(-1, .75), (1, .75)], 1.2, 1, .6)
    t.shade_line([(0, .85), (0, 1)], 1.5, 1, .7)
    t.done()
    h = pg.rect(R_HEAD)
    face(h, dark, (60, 96, 120))
    # shaved sides
    for s in (-1, 1):
        h.shade_oval(s * .85, .3, .33, .2, 2, .74)
        h.shade_oval(s * .45, .2, .15, .12, 2, .82)
    h.fill(0, .2, dark, -.1, .1)
    h.fill(0, .5, dark, -1, -.93)
    h.fill(0, .5, dark, .93, 1)
    # the beard
    h.poly([(-.5, .44), (-.4, .54), (-.2, .57), (-.13, .562), (0, .556), (.13, .562), (.2, .57), (.4, .54), (.5, .44),
            (.44, .68), (.22, .77), (0, .79), (-.22, .77), (-.44, .68)], red)
    h.poly([(-.1, .588), (.1, .588), (.09, .618), (-.09, .618)], (150, 84, 70))
    mouth(h, (170, 96, 80))
    for i in range(26):
        x = -.42 + i * .034
        h.shade_line([(x, .62), (x * .9, .76)], .6, .3, .72 if i % 2 else 1.25)
    h.shade_line([(-.3, .8), (.3, .8)], 3, 2, .6)
    h.done()
    a = pg.rect(R_ARM)

    def ink(t):   # a band of rivets round the arm
        t.fill(.31, .315, (46, 60, 70)), t.fill(.365, .37, (46, 60, 70))
        for i in range(9):
            t.oval(-.9 + i * .225, .34, .05, .016, (46, 60, 70))
    arm(a, skin, pad=(28, 26, 30), wrist=(232, 226, 212), ink=ink)
    a.done()
    g = pg.rect(R_LEG)
    leg_muscles(g)
    g.fill(0, .17, blue)
    g.noise(9, 2, 0, .17)
    g.line([(-1, .165), (1, .165)], light, 1.2)
    g.line([(0, 0), (0, .17)], light, 1)
    g.fill(.42, .565, (30, 28, 32))
    g.shade_oval(0, .49, .3, .05, 1.5, 1.5)
    g.shade_line([(-1, .425), (1, .425)], 1, .7, .6)
    boot(g, .66, (92, 54, 28), (214, 190, 140))
    g.done()
    foot(pg, (92, 54, 28), (40, 26, 18))
    c = pg.rect(R_HAIR)
    c.fill(0, 1, red)
    for i in range(30):
        x = -1 + i * .07
        c.shade_line([(x, 0), (x + .02, 1)], .9, .5, .68 if i % 2 else 1.3)
    c.shade_line([(-1, 1), (1, 1)], 5, 4, .5)
    c.done()
    return pg.im


def boot(g, top, col, lace):
    g.fill(top, 1, col)
    g.fill(top, top + .03, tuple(int(c * .6) for c in col))
    g.shade_line([(-.5, top), (-.5, 1)], 3, 3, .75)
    g.shade_line([(.5, top), (.5, 1)], 3, 3, .75)
    for i in range(7):
        y = top + .05 + i * .045
        g.line([(-.1, y), (.1, y + .025)], lace, .8)
        g.line([(.1, y), (-.1, y + .025)], lace, .8)


def foot(pg, col, sole):
    f = pg.rect(R_FOOT)
    f.fill(0, 1, col)
    for s in (-1, 1):
        f.fill(0, 1, sole, *sorted((s, s * .62)))
        f.shade_line([(s * .6, 0), (s * .6, 1)], 1, .6, .6)
    f.shade_oval(0, .1, .4, .14, 2.5, 1.35)
    f.shade_line([(-.6, .3), (.6, .3)], 1, .8, .7)
    f.done()


def silas():
    """Silas Knox: silver hair, violet tights with gold flames, white boots, one gold glove's worth of vanity"""
    skin = (184, 120, 80)
    violet, gold = (92, 32, 132), (236, 186, 62)
    pg = Page(skin)
    t = pg.rect(R_TORSO)
    muscles(t)
    t.shade_oval(0, .3, .5, .2, 6, 1.06)
    t.fill(.695, 1, violet)
    t.noise(6, 3, .7, 1)
    t.fill(.695, .75, gold)
    t.line([(-1, .75), (1, .75)], (120, 80, 20), .8)
    for i in range(16):
        t.shade_line([(-1 + i * .125, .7), (-1 + i * .125, .745)], .8, .4, .7)
    t.poly([(-.1, .69), (0, .67), (.1, .69), (.1, .765), (0, .785), (-.1, .765)], (250, 222, 130))
    t.poly([(-.05, .70), (.05, .70), (0, .765)], violet)
    for s in (-1, 1):
        t.shade_line([(s * .45, .76), (s * .5, 1)], 3, 3, .74)
    t.shade_line([(0, .83), (0, 1)], 1.5, 1, .7)
    # a crown across the seat
    for s in (-1, 1):
        t.poly([(s * 1, .82), (s * .95, .87), (s * .88, .8), (s * .9, .93), (s * 1, .93)], gold)
    t.done()
    h = pg.rect(R_HEAD)
    face(h, (70, 52, 44), (70, 48, 24))
    silver = (214, 214, 224)
    h.fill(0, .235, silver)
    h.poly([(-.5, .2), (-.42, .3), (-.52, .44), (-1, .8), (-1, .2)], silver)
    h.poly([(.5, .2), (.42, .3), (.52, .44), (1, .8), (1, .2)], silver)
    # a fine moustache and a stripe on the chin
    h.line([(-.12, .575), (0, .565), (.12, .575)], (84, 60, 48), 1.1)
    h.line([(0, .635), (0, .69)], (84, 60, 48), 2)
    mouth(h, (150, 84, 66))
    h.shade_line([(-.42, .56), (-.3, .68), (0, .73), (.3, .68), (.42, .56)], 2.6, 1.6, .84)
    h.shade_line([(-.3, .82), (.3, .82)], 3, 2, .62)
    h.done()
    a = pg.rect(R_ARM)

    def ink(t):   # a sun on the shoulder
        for i in range(8):
            an = i * np.pi / 4
            t.line([(.0, .2), (.0 + .34 * np.cos(an), .2 + .075 * np.sin(an))], (64, 40, 38), 1.3)
        t.oval(0, .2, .16, .036, (64, 40, 38))
        t.oval(0, .2, .09, .02, skin)
    arm(a, skin, pad=violet, wrist=gold, ink=ink)
    a.done()
    g = pg.rect(R_LEG)
    g.fill(0, .66, violet)
    g.noise(6, 4, 0, .66)
    for i in range(6):   # flames climbing from the boot
        x = -1 + i * .4
        g.poly([(x - .2, .67), (x - .13, .5), (x - .08, .56), (x - .02, .36), (x + .05, .54), (x + .11, .46), (x + .2, .67)], gold)
        g.poly([(x - .12, .67), (x - .02, .5), (x + .1, .67)], (250, 120, 40))
    for s in (-.5, .5):
        g.shade_line([(s, 0), (s, .6)], 4, 4, .74)
    g.shade_oval(0, .2, .2, .14, 4, 1.25)
    g.shade_oval(0, .49, .22, .04, 2, 1.25)
    boot(g, .66, (228, 226, 232), (120, 60, 150))
    g.done()
    foot(pg, (228, 226, 232), (92, 32, 132))
    c = pg.rect(R_HAIR)
    c.fill(0, 1, silver)
    for i in range(34):
        x = -1 + i * .06
        c.shade_line([(x, 0), (x + .03, 1)], 1, .6, .7 if i % 2 else 1.15)
    c.shade_line([(-1, .95), (1, .95)], 4, 3, .6)
    c.done()
    return pg.im


def referee():
    skin, black, white = (210, 158, 126), (26, 26, 30), (232, 232, 232)
    pg = Page(skin)
    t = pg.rect(R_TORSO)
    for i in range(20):
        t.fill(.03, .72, black if i % 2 else white, -1 + i * .1, -1 + (i + 1) * .1)
    t.shade_oval(0, .3, .36, .14, 5, 1.1)
    for s in (-1, 1):
        t.shade_line([(s * .5, .1), (s * .45, .7)], 5, 4, .75)
        t.shade_line([(s * .2, .44), (s * .3, .66)], 2, 2, .8)
    t.poly([(-.09, 0), (.09, 0), (0, .13)], skin)
    t.poly([(-.12, 0), (-.02, .13), (-.14, .12)], black)
    t.poly([(.12, 0), (.02, .13), (.14, .12)], black)
    t.fill(.72, 1, black)
    t.fill(.70, .74, (60, 40, 24))
    t.fill(.695, .745, (190, 190, 196), -.05, .05)
    t.done()
    h = pg.rect(R_HEAD)
    brown = (74, 48, 28)
    face(h, brown)
    h.fill(0, .22, brown)
    h.poly([(-.45, .18), (-.42, .3), (-.52, .42), (-1, .62), (-1, .15)], brown)
    h.poly([(.45, .18), (.42, .3), (.52, .42), (1, .62), (1, .15)], brown)
    h.noise(5, 9, 0, .3)
    mouth(h, (176, 104, 88))
    h.done()
    a = pg.rect(R_ARM)
    arm(a, skin)
    for i in range(10):
        a.fill(0, .4, black if i % 2 else white, -1 + i * .2, -.8 + i * .2)
    a.shade_line([(-1, .4), (1, .4)], 1.4, 1, .6)
    for s in (-.5, .5):
        a.shade_line([(s, 0), (s, .4)], 4, 3, .78)
    a.done()
    g = pg.rect(R_LEG)
    g.fill(0, 1, black)
    g.shade_oval(0, .3, .2, .3, 4, 1.7)
    g.shade_line([(0, 0), (0, .95)], 1, .8, 1.6)
    g.done()
    foot(pg, (20, 20, 22), (60, 60, 64))
    return pg.im


def small(im):
    return im.resize((128, 256), Image.LANCZOS)
