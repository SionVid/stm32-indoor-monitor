"""Compose the 320 x 240 LCD sheets and plate assembly frames (ui_plates.inc).

Layout follows the graphic language of the "The Masses' Travels" catalogue:
staggered serif titles over small Chinese captions, label chips, ring
inscriptions, a cobalt disc on halftone, and collage pieces that assemble by
depth. Optional local overlays (--flight, --glint, ...) are pasted on top.
"""
import argparse
import math
from functools import lru_cache
from pathlib import Path
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont, ImageOps

ROOT = Path(__file__).resolve().parent
SIZE = (320, 240)
S = 2  # supersampling factor for vector art
COLORS = ["#1a202b","#263758","#475264","#697383","#99a4b1","#bdc4cc",
          "#dbe1e9","#f2f3f0","#2342a8","#385bd4","#afc5ff","#985015",
          "#a33240","#f1b4c4","#ffffff","#8675aa"]
INK,PANEL,SLATE,RULE,GRAY,MIST,PALE,PAPER,BLUE,COBALT,ICE,AMBER,RUST,CORAL,WHITE,PERIWINKLE=COLORS
palette = Image.new("P", (1, 1))
palette.putpalette([int(c[i:i+2], 16) for c in COLORS for i in (1, 3, 5)] + [0] * 720)

FRAMES = 8
COVER_START = .2                  # the cover opens with its rings already printed
ART_BOX = (150, 22, 170, 138)     # settings plate, x y w h
COVER_BOX = (168, 20, 152, 190)   # boot plate
PLOT = (124, 34, 132)             # left x, y at 4095 ADC, y at 0 ADC
DISC = (236, 84, 46)              # home disc centre and radius
CELLS = (8, 112, 216)             # home metric columns
NAMES = ("气体", "光照", "温度", "湿度")
WORDS = (("Gas", "response"), ("Incident", "light"), ("Air", "temperature"), ("Relative", "humidity"))
SPACED = ("GAS RESPONSE", "INCIDENT LIGHT", "AIR TEMPERATURE", "RELATIVE HUMIDITY")
UNITS = ("ADC", "ADC", "°C", "%RH")
PINS = ("MQ-2 · PC2", "LDR · PC5", "DHT11 · PE6", "DHT11 · PE6")
NOTES = ("步进 50 · 五次确认", "步进 50 · 回差 80", "步进 1 · 回差 2", "步进 1 · 回差 5")
RANGES = ("RANGE 100-4095", "RANGE 0-4095", "RANGE 5-50", "RANGE 5-100")
ACCENTS = (COBALT, PERIWINKLE, RUST, BLUE)
INSCRIPTIONS = ("GAS RESPONSE · MQ-2 · DIFFUSION · CONFIRM 5 · ",
                "INCIDENT LIGHT · LDR · REFRACTION · HYSTERESIS · ",
                "AIR TEMPERATURE · DHT11 · GRADIENT · FAN LINK · ",
                "RELATIVE HUMIDITY · DHT11 · VAPOUR · RIPPLE · ")

def ease(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)

@lru_cache(None)
def font(name, size):
    return ImageFont.truetype(str(Path("C:/Windows/Fonts") / name), size)

MONO, SERIF, ITALIC, HEI = "consola.ttf", "times.ttf", "timesi.ttf", "msyh.ttc"

def rgba(color, alpha=255):
    return tuple(bytes.fromhex(color[1:])) + (alpha,)


class Art:
    """Transparent vector layer drawn at S x resolution, in screen coordinates."""
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.im = Image.new("RGBA", (w * S, h * S))
        self.d = ImageDraw.Draw(self.im)

    def _p(self, pts):
        return [(x * S, y * S) for x, y in pts]

    def _w(self, width):
        return max(1, round(width * S))

    def line(self, pts, color, width=1):
        self.d.line(self._p(pts), fill=color, width=self._w(width), joint="curve")

    def poly(self, pts, fill=None, outline=None, width=1):
        self.d.polygon(self._p(pts), fill=fill, outline=outline, width=self._w(width) if outline else 0)

    def rect(self, x0, y0, x1, y1, fill=None, outline=None, width=1):
        self.d.rectangle((x0 * S, y0 * S, x1 * S - 1, y1 * S - 1), fill=fill, outline=outline,
                         width=self._w(width) if outline else 0)

    def ellipse(self, cx, cy, rx, ry, fill=None, outline=None, width=1):
        self.d.ellipse(((cx - rx) * S, (cy - ry) * S, (cx + rx) * S, (cy + ry) * S),
                       fill=fill, outline=outline, width=self._w(width) if outline else 0)

    def circle(self, cx, cy, r, **kw):
        self.ellipse(cx, cy, r, r, **kw)

    def arc(self, cx, cy, r, a0, a1, color, width=1):
        self.d.arc(((cx - r) * S, (cy - r) * S, (cx + r) * S, (cy + r) * S), a0, a1,
                   fill=color, width=self._w(width))

    def text(self, x, y, s, face, size, color, track=0, anchor="lt"):
        f = font(face, size * S)
        if not track:
            self.d.text((x * S, y * S), s, font=f, fill=color, anchor=anchor)
            return
        for ch in s:
            self.d.text((x * S, y * S), ch, font=f, fill=color, anchor=anchor)
            x += f.getlength(ch) / S + track

    def ring_text(self, cx, cy, r, s, size, color, start=-90, face=MONO, span=360):
        """Upright glyphs walk clockwise around the circle, baseline outward."""
        f = font(face, size * S)
        step = span / len(s)
        for k, ch in enumerate(s):
            if ch == " ":
                continue
            a = math.radians(start + k * step)
            g = Image.new("RGBA", (size * S * 2, size * S * 2))
            ImageDraw.Draw(g).text((size * S, size * S), ch, font=f, fill=color, anchor="mm")
            g = g.rotate(-math.degrees(a) - 90, resample=Image.Resampling.BICUBIC)
            x, y = cx + math.cos(a) * r, cy + math.sin(a) * r
            self.im.alpha_composite(g, (round(x * S - size * S), round(y * S - size * S)))

    def clip_circle(self, cx, cy, r):
        mask = Image.new("L", self.im.size)
        ImageDraw.Draw(mask).ellipse(((cx - r) * S, (cy - r) * S, (cx + r) * S, (cy + r) * S), fill=255)
        self.im.putalpha(ImageChops.multiply(self.im.getchannel("A"), mask))

    def over(self, other, dx=0, dy=0):
        self.im.alpha_composite(other.im, (round(dx * S), round(dy * S)))

    def down(self):
        return self.im.resize((self.w, self.h), Image.Resampling.LANCZOS)


# Collage pieces. Each one is a small, recognisable printed object.
def star(a, x, y, r, color):
    k = r * .2
    a.poly([(x, y - r), (x + k, y - k), (x + r, y), (x + k, y + k), (x, y + r),
            (x - k, y + k), (x - r, y), (x - k, y - k)], fill=color)

def bird(a, x, y, s, color, flip=False):
    pts = [(-1, -.05), (-.62, -.42), (-.18, -.12), (0, .08), (.16, -.2), (.5, -.62), (1, -.42),
           (.52, -.28), (.2, .12), (.04, .34), (-.14, .2), (-.52, -.12)]
    a.poly([(x + (-px if flip else px) * s, y + py * s) for px, py in pts], fill=color)

def window(a, x, y, w, h, title, color, lines=3):
    a.rect(x, y, x + w, y + h, fill=rgba(WHITE), outline=color)
    a.rect(x, y, x + w, y + 6, fill=rgba(PALE), outline=color)
    a.text(x + 2, y + 1, title, MONO, 4, rgba(INK))
    a.line([(x + w - 5, y + 1.5), (x + w - 2, y + 4.5)], rgba(INK), .6)
    a.line([(x + w - 2, y + 1.5), (x + w - 5, y + 4.5)], rgba(INK), .6)
    for k in range(lines):
        yy = y + 9 + k * (h - 11) / max(1, lines)
        a.rect(x + 3, yy, x + 3 + (w - 6) * (.85 - .22 * (k % 2)), yy + 1.6, fill=rgba(GRAY))

def envelope(a, x, y, w, color):
    h = w * .66
    a.rect(x, y, x + w, y + h, fill=rgba(WHITE), outline=color, width=.7)
    a.line([(x, y), (x + w / 2, y + h * .55), (x + w, y)], color, .7)

def hexes(a, x, y, r, outline, fills):
    for k, (dx, dy) in enumerate(((0, 0), (1.75, 1), (0, 2))):
        cx, cy = x + dx * r, y + dy * r
        pts = [(cx + r * math.cos(math.radians(30 + 60 * j)), cy + r * math.sin(math.radians(30 + 60 * j)))
               for j in range(6)]
        a.poly(pts, fill=fills[k], outline=outline, width=.7)

def mosaic(a, x, y, cell, rows, colors):
    for j, row in enumerate(rows):
        for i, ch in enumerate(row):
            if ch != ".":
                a.rect(x + i * cell, y + j * cell, x + (i + 1) * cell - .5, y + (j + 1) * cell - .5,
                       fill=rgba(colors[int(ch)]))

def barcode(a, x, y, w, h, seed, color):
    k, xx = seed, x
    while xx < x + w:
        k = (k * 1103515245 + 12345) & 0x7fffffff
        bar = .5 + (k >> 8) % 3 * .5
        a.rect(xx, y, xx + bar, y + h, fill=color)
        xx += bar + .5 + (k >> 4) % 2 * .5

def reg(a, x, y, r, color):
    a.line([(x - r, y), (x + r, y)], color, .6)
    a.line([(x, y - r), (x, y + r)], color, .6)
    a.circle(x, y, r * .45, outline=color, width=.6)

def ticks(a, cx, cy, r, n, color, minor=2, major=5, every=4, width=.6, a0=0, a1=360):
    for k in range(n):
        ang = a0 + (a1 - a0) * k / n
        t = math.radians(ang)
        length = major if k % every == 0 else minor
        a.line([(cx + math.cos(t) * r, cy + math.sin(t) * r),
                (cx + math.cos(t) * (r + length), cy + math.sin(t) * (r + length))], color, width)

def halftone(a, x0, y0, x1, y1, step, color, weight):
    """Dot screen whose dot size follows weight(x, y) in [0, 1]."""
    y = y0
    while y < y1:
        x = x0 + (step / 2 if int((y - y0) / step) % 2 else 0)
        while x < x1:
            w = weight(x, y)
            if w > .08:
                a.circle(x, y, .25 + .55 * min(1, w), fill=color)
            x += step
        y += step

def blade(a, x0, y0, x1, y1, width, color):
    dx, dy = x1 - x0, y1 - y0
    n = math.hypot(dx, dy) or 1
    nx, ny = -dy / n * width, dx / n * width
    a.poly([(x0, y0), (x0 + dx * .35 + nx, y0 + dy * .35 + ny), (x1, y1),
            (x0 + dx * .6 - nx * .4, y0 + dy * .6 - ny * .4)], fill=color)

def hollow(a, x, y, s, size, color, face=SERIF):
    mask = Image.new("L", a.im.size)
    ImageDraw.Draw(mask).text((x * S, y * S), s, font=font(face, size * S), fill=255)
    ring = ImageChops.subtract(mask.filter(ImageFilter.MaxFilter(3)), mask.filter(ImageFilter.MinFilter(3)))
    layer = Image.new("RGBA", a.im.size, rgba(color))
    layer.putalpha(ring)
    a.im.alpha_composite(layer)

def ghost(a, x, y, letter, size, color, blur=1.6):
    """A mirrored, defocused capital: the far plane of the collage."""
    mask = Image.new("L", a.im.size)
    ImageDraw.Draw(mask).text((x * S, y * S), letter, font=font(SERIF, size * S), fill=255)
    bbox = mask.getbbox()
    if bbox:
        part = ImageOps.mirror(mask.crop(bbox))
        mask = Image.new("L", a.im.size)
        mask.paste(part, bbox[:2])
    layer = Image.new("RGBA", a.im.size, rgba(color))
    layer.putalpha(mask.filter(ImageFilter.GaussianBlur(blur * S)))
    a.im.alpha_composite(layer)

def axis_arrow(a, x, y0, y1, color):
    a.line([(x, y0), (x, y1)], color, .6)
    for y, sgn in ((y0, 1), (y1, -1)):
        a.line([(x - 1.5, y + 2.5 * sgn), (x, y), (x + 1.5, y + 2.5 * sgn)], color, .6)
        a.circle(x, y - 2 * sgn, .9, outline=color, width=.5)
    a.circle(x, (y0 + y1) / 2, 1, fill=color)


PAGES = (("00", "主页"), ("01", "气体"), ("02", "光照"), ("03", "温度"), ("04", "湿度"))

def chip(a, x, y, label, fg=WHITE, bg=INK, size=6):
    w = font(MONO, size * S).getlength(label) / S
    a.rect(x, y, x + w + 6, y + size + 3, fill=bg)
    a.text(x + 3, y + 1.5, label, MONO, size, fg)
    return x + w + 6

def chrome(a, page, label, index):
    """Top label row, output strip and the page index shared by every working sheet."""
    end = chip(a, 8, 5, label)
    a.text(end + 5, 6.5, index, MONO, 5.5, SLATE, track=.6)
    a.line([(8, 19.5), (312, 19.5)], MIST, .6)
    a.rect(0, 190, 320, 208, fill=INK)
    a.text(8, 193, "风扇", HEI, 10, PALE)
    a.text(31, 196, "FAN", MONO, 5.5, GRAY)
    a.text(98, 193, "照明", HEI, 10, PALE)
    a.text(121, 196, "LAMP", MONO, 5.5, GRAY)
    a.line([(176, 193), (176, 205)], SLATE, .6)
    a.text(8, 213, "ATMOS", MONO, 5.5, SLATE, track=.8)
    a.text(41, 209, "06", SERIF, 12, INK)
    for k, (num, name) in enumerate(PAGES):
        x = 82 + k * 47
        on = k == page
        a.text(x, 214, num, MONO, 5.5, COBALT if on else GRAY)
        a.text(x + 12, 211, name, HEI, 10, INK if on else RULE)
        if on:
            a.rect(x - 3, 223, x + 37, 224.5, fill=COBALT)
    a.line([(8, 225.5), (312, 225.5)], PALE, .6)
    star(a, 307, 216, 3.5, SLATE)


def caption(a, x, y, s, size=10, color=INK, mark=SLATE):
    """— 中文小标 ✦ : the small Chinese line under a large Latin title."""
    a.line([(x, y + size * .62), (x + 14, y + size * .62)], color, .7)
    w = sum(font(HEI, size * S).getlength(c) / S + 2.2 for c in s)
    a.text(x + 19, y, s, HEI, size, color, track=2.2)
    star(a, x + 23 + w, y + size * .62, 3, mark)

def fit(s, face, size, width):
    while size > 10 and font(face, size * S).getlength(s) / S > width:
        size -= 1
    return size

def disc_field(a, cx, cy, r, reach, seed=0):
    """Far plane: radiating rules and a halftone that thins away from the disc."""
    for k in range(18):
        t = math.radians(k * 20 + 7 + seed * 11)
        a.line([(cx + math.cos(t) * (r + 6), cy + math.sin(t) * (r + 6)),
                (cx + math.cos(t) * reach, cy + math.sin(t) * reach)], PALE, .5 if k % 3 else .8)
    halftone(a, cx - reach, cy - reach * .8, cx + reach, cy + reach * .8, 4, MIST,
             lambda x, y: 1.15 - 1.4 * math.hypot(x - cx, y - cy) / reach)

def home():
    a = Art(*SIZE)
    a.rect(0, 0, *SIZE, fill=PAPER)
    cx, cy, r = DISC
    disc_field(a, cx, cy, r, 92)
    blade(a, 160, 136, 304, 36, 1.8, ICE)
    ghost(a, 268, 70, "A", 54, PALE)
    a.circle(cx, cy, r + 5, outline=PERIWINKLE, width=.6)
    ticks(a, cx, cy, r + 7, 48, RULE, minor=1.5, major=3.5, every=8, width=.5)
    a.ring_text(cx, cy, r + 14, "MQ-2 · GAS RESPONSE · 200 MS × 48 · ", 5, SLATE, start=-200, span=220)
    a.ellipse(cx, cy - r - 2, r * .72, 4, outline=COBALT, width=.8)
    a.circle(cx, cy, r, fill=COBALT)
    halftone(a, cx - r, cy - r, cx + r, cy + r, 4, BLUE,
             lambda x, y: .9 - math.hypot(x - cx + 18, y - cy + 18) / r)
    for adc in (1024, 2048, 3072):
        y = PLOT[2] - adc * (PLOT[2] - PLOT[1]) / 4095
        a.line([(PLOT[0] - 2, y), (312, y)], MIST, .5)
    grid = Art(*SIZE)
    for adc in (1024, 2048, 3072):
        y = PLOT[2] - adc * (PLOT[2] - PLOT[1]) / 4095
        grid.line([(cx - r, y), (cx + r, y)], BLUE, .8)
    for x in range(PLOT[0], 312, 32):
        grid.line([(x, cy - r), (x, cy + r)], BLUE, .5)
    grid.clip_circle(cx, cy, r)
    a.over(grid)
    axis_arrow(a, PLOT[0] - 5, PLOT[1] - 4, PLOT[2] + 2, RULE)
    window(a, 154, 28, 34, 19, "RECORD · 01", BLUE)
    envelope(a, 279, 119, 11, BLUE)
    hexes(a, 297, 30, 4.4, BLUE, (rgba(PAPER), rgba(COBALT), rgba(INK)))
    mosaic(a, 182, 112, 2.5, ("1.0", ".21", "0.."), (INK, COBALT, ICE))
    for x, y, s in ((274, 26, 5), (285, 21, 3.6), (292, 46, 2.6)):
        bird(a, x, y, s, INK)
    star(a, 182, 34, 3.5, COBALT)
    star(a, 303, 96, 2.5, INK)
    a.text(PLOT[0] + 3, 25, "4095 ADC", MONO, 5.5, SLATE)
    a.text(PLOT[0], 134, "−9.4 s", MONO, 5.5, SLATE)
    a.text(312, 134, "0 s", MONO, 5.5, SLATE, anchor="rt")
    a.text(12, 21, "Air", ITALIC, 19, RULE)
    a.text(23, 33, "Index", SERIF, 31, INK)
    a.text(98, 47, "01", MONO, 5.5, COBALT)
    caption(a, 12, 70, "室内观测")
    chip(a, 12, 86, "GAS · MQ-2", bg=COBALT)
    a.text(68, 87.5, "PC2", MONO, 5.5, SLATE)
    for k, x in enumerate(CELLS):
        a.text(x, 144, f"0{k + 1}", MONO, 5.5, COBALT)
        a.text(x + 12, 141, ("温度", "湿度", "光照")[k], HEI, 10, INK)
        a.text(x + 38, 144, ("TEMP · °C", "HUMID · %RH", "LIGHT · ADC")[k], MONO, 5.5, SLATE)
        if k:
            a.line([(x - 5, 142), (x - 5, 184)], MIST, .6)
    reg(a, 312, 180, 3, RULE)
    chrome(a, 0, "ATMOS · 06", "LOCAL MONITOR / 200 MS")
    im = a.down()
    layer(im, "flight", 262, 14, 50, 36)
    layer(im, "glint", 170, 22, 22, 22)
    return im


def emblem(a, i, cx, cy, r, ink, soft):
    """Channel figure inside the disc: diffusion, refraction, gradient, ripple."""
    if i == 0:
        # MQ-2 head: a mesh cap on a stepped body, gas lines diffusing outward.
        for k in range(4):
            a.arc(cx, cy - r * .1, r * (.5 + k * .13), 200, 340, soft, .7 if k % 2 else 1)
        a.rect(cx - r * .34, cy - r * .02, cx + r * .34, cy + r * .44, fill=ink)
        a.rect(cx - r * .44, cy + r * .44, cx + r * .44, cy + r * .56, fill=ink)
        a.ellipse(cx, cy - r * .02, r * .34, r * .13, fill=soft, outline=ink, width=.8)
        for row in range(-1, 2):
            for col in range(-4, 5):
                if (col / 4.6) ** 2 + (row / 1.6) ** 2 < 1:
                    a.circle(cx + col * r * .07, cy - r * .02 + row * r * .05, r * .018, fill=ink)
        for k in range(3):
            a.line([(cx - r * .2 + k * r * .2, cy + r * .56), (cx - r * .2 + k * r * .2, cy + r * .78)], ink, .8)
    elif i == 1:
        # A prism splits one incident beam into a fan.
        a.line([(cx - r * 1.3, cy + r * .16), (cx - r * .2, cy + r * .02)], ink, 1.2)
        tri = [(cx - r * .42, cy + r * .5), (cx + r * .02, cy - r * .55), (cx + r * .46, cy + r * .5)]
        a.poly(tri, fill=soft, outline=ink, width=1)
        a.poly([tri[1], (cx + r * .16, cy + r * .3), tri[2]], fill=ink)
        for k in range(5):
            a.line([(cx + r * .2, cy + r * .02), (cx + r * 1.32, cy - r * .5 + k * r * .2)],
                   ink if k % 2 else soft, .7)
    elif i == 2:
        # Isotherms bend around a heat source; a scale reads them off.
        for k in range(7):
            pts = []
            for j in range(41):
                x = (j / 40 - .5) * 1.8
                pts.append((cx + x * r, cy + r * (.6 - k * .19 - .4 * math.exp(-((x + k * .05) / .42) ** 2))))
            a.line(pts, ink if k in (2, 5) else soft, 1.1 if k in (2, 5) else .6)
        a.line([(cx + r * .62, cy - r * .72), (cx + r * .62, cy + r * .72)], ink, .8)
        for k in range(9):
            y = cy - r * .64 + k * r * .16
            a.line([(cx + r * .62, y), (cx + r * (.74 if k % 2 else .82), y)], ink, .6)
    else:
        # A drop and the rings it leaves.
        pts = [(cx + math.sin(k / 60 * math.tau) * r * (.36 - .16 * math.cos(k / 60 * math.tau)),
                cy - r * .1 - r * .5 * math.cos(k / 60 * math.tau)) for k in range(61)]
        for k in range(3):
            a.ellipse(cx, cy + r * .5, r * (.38 + k * .2), r * (.1 + k * .06), outline=soft, width=.8)
        a.poly(pts, fill=ink)
        a.line([(cx - r * .1, cy - r * .3), (cx - r * .16, cy - r * .02)], soft, 1)


PLATE_DISC = (238, 90, 48)

def settings_plate(a, i, t):
    """The right-hand plate. Back, middle and front planes arrive in that order."""
    cx, cy, r = PLATE_DISC
    accent = ACCENTS[i]
    pb, pm, pf = ease(t / .55), ease((t - .12) / .6), ease((t - .3) / .7)
    def piece(lag):
        return ease((pf - lag) / (1 - lag)) if pf > lag else 0
    disc_field(a, cx, cy, r, 96, seed=i)
    if pb > 0:
        ghost(a, 156, 18, WORDS[i][0][0], 50, PALE)
        a.ring_text(cx, cy, r + 14, INSCRIPTIONS[i], 5, SLATE, start=-215 - 50 * (1 - pb), span=250)
        ticks(a, cx, cy, r + 6, 60, RULE, minor=1.5, major=4, every=5, width=.5,
              a0=-40 * (1 - pb), a1=360 - 40 * (1 - pb))
    if pm > 0:
        rr = r * (.76 + .24 * pm)
        dark = i in (0, 3)
        if dark:
            a.circle(cx, cy, rr + 3, outline=PERIWINKLE, width=.6)
            a.circle(cx, cy, rr, fill=accent)
            halftone(a, cx - rr, cy - rr, cx + rr, cy + rr, 4, BLUE,
                     lambda x, y: .9 - math.hypot(x - cx - 14, y - cy + 16) / rr)
        else:
            a.arc(cx, cy, rr + 4, 110, 110 + 250 * pm, accent, 5)
            a.circle(cx, cy, rr, fill=WHITE, outline=INK, width=1)
            a.circle(cx, cy, rr * .72, outline=MIST, width=.6)
        ink, soft = (WHITE, ICE) if dark else (INK, accent)
        sub = Art(*SIZE)
        emblem(sub, i, cx, cy + 10 * (1 - pm), rr, ink, soft)
        if i != 1:
            sub.clip_circle(cx, cy, rr)
        a.over(sub)
    p = piece(0)
    if p:
        window(a, 156 - 26 * (1 - p), 40, 42, 22, f"SENSOR · 0{i + 1}", accent)
    p = piece(.12)
    if p:
        window(a, 270 + 26 * (1 - p), 28, 38, 16, "LIMIT", INK, lines=2)
    p = piece(.2)
    if p:
        hollow(a, 160, 104 + 16 * (1 - p), f"0{i + 1}", 38, accent)
    p = piece(.3)
    if p:
        hexes(a, 296, 92 - 12 * (1 - p), 4.5, accent, (rgba(PAPER), rgba(accent), rgba(INK)))
        mosaic(a, 186, 126 + 8 * (1 - p), 2.5, ("1.0.", ".21.", "0..1"), (INK, accent, ICE))
    p = piece(.4)
    if p:
        for k, color in enumerate((accent, INK, PALE)):
            a.rect(274 + k * 9, 126 + 6 * (1 - p), 281 + k * 9, 133 + 6 * (1 - p), fill=color)
        barcode(a, 258 + 20 * (1 - p), 146, 40, 6, 17 + i, INK)
        a.text(258 + 20 * (1 - p), 154, f"ATMOS-0{i + 1} · 2026", MONO, 4.5, SLATE)
    p = piece(.5)
    if p:
        flock = ((282, 52, 5), (296, 60, 3.4), (272, 44, 2.6)) if i in (0, 3) else ((290, 62, 3),)
        for x, y, s in flock:
            bird(a, x + 22 * (1 - p), y - 10 * (1 - p), s, INK)
        star(a, 196, 58, 3.6 * p, accent)
        star(a, 300, 112, 2.6 * p, INK)
        if i in (1, 2):
            blade(a, 180, 150, 300, 60 + 30 * (1 - p), 1.6, accent)
        if i == 3:
            envelope(a, 202, 140, 11, BLUE)
    for k, ch in enumerate(f"{SPACED[i].split()[0]}-0{i + 1}"):
        a.text(316, 40 + k * 7, ch, MONO, 5.5, accent if pb > 0 else PAPER, anchor="rt")


def settings(i, t=1):
    a = Art(*SIZE)
    a.rect(0, 0, *SIZE, fill=PAPER)
    accent = ACCENTS[i]
    settings_plate(a, i, t)
    first, second = WORDS[i]
    a.text(12, 21, first, ITALIC, 19, RULE)
    size = fit(second, SERIF, 31, 128)
    a.text(23, 33 + (31 - size) * .7, second, SERIF, size, accent)
    caption(a, 12, 70, NAMES[i] + "阈值")
    a.text(12, 85, SPACED[i], MONO, 5, SLATE, track=1.2)
    a.line([(8, 94.5), (146, 94.5)], MIST, .6)
    a.line([(8, 145.5), (146, 145.5)], MIST, .6)
    a.text(144, 98, RANGES[i], MONO, 5, GRAY, anchor="rt")
    a.text(144, 134, UNITS[i], MONO, 7, accent, anchor="rt")
    a.text(12, 149, NOTES[i], HEI, 8, SLATE)
    for j in range(4):
        x = 8 + j * 78
        if j == i:
            a.rect(x - 2, 162, x + 74, 188, fill=PALE)
            a.rect(x - 2, 162, x + 74, 164, fill=accent)
        else:
            a.line([(x - 2, 187.5), (x + 74, 187.5)], MIST, .6)
        a.text(x + 2, 168, f"0{j + 1}", MONO, 5, accent if j == i else GRAY)
        a.text(x + 13, 165.5, NAMES[j], HEI, 9, INK if j == i else SLATE)
        a.text(x + 72, 168, UNITS[j], MONO, 5, SLATE, anchor="rt")
    chrome(a, i + 1, "THRESHOLD", f"0{i + 1} / 04 · {PINS[i]}")
    im = a.down()
    if t >= 1:
        if i in (0, 3):
            layer(im, "flight", 266, 38, 44, 32)
        if i == 1:
            layer(im, "reflect", 286, 24, 28, 60)
        if i == 2:
            layer(im, "arch", 160, 24, 30, 54)
        layer(im, "glint", 186, 46, 20, 20)
    return im


COVER_DISC = (246, 108, 54)
TYPE_BOX = (8, 40, 160, 170)
TYPE_BANDS = ((40, 18), (58, 42), (100, 50), (150, 60))

def cover(a, t):
    cx, cy, r = COVER_DISC
    pb, pm, pf = ease(t / .5), ease((t - .1) / .6), ease((t - .28) / .72)
    def piece(lag):
        return ease((pf - lag) / (1 - lag)) if pf > lag else 0
    disc_field(a, cx, cy, r, 114, seed=5)
    a.line([(172.5, 34), (172.5, 206)], MIST, .6)
    if pb > 0:
        a.ring_text(cx, cy, r + 16, "INDOOR ENVIRONMENT · LOCAL MONITOR · FOUR CHANNELS · ", 5, SLATE,
                    start=-90 - 60 * (1 - pb))
        ticks(a, cx, cy, r + 7, 72, RULE, minor=1.5, major=4, every=6, width=.5, a0=30 * (1 - pb),
              a1=360 + 30 * (1 - pb))
        for k in range(24):
            a.arc(cx, cy, r + 23, k * 15, k * 15 + 7 * pb, PALE, .8)
    if pm > 0:
        rr = r * (.72 + .28 * pm)
        a.circle(cx, cy, rr + 3, outline=PERIWINKLE, width=.7)
        a.circle(cx, cy, rr, fill=COBALT)
        halftone(a, cx - rr, cy - rr, cx + rr, cy + rr, 4, BLUE,
                 lambda x, y: .9 - math.hypot(x - cx - 16, y - cy + 18) / rr)
        sub = Art(*SIZE)
        sub.circle(cx, cy, rr * .4, outline=WHITE, width=1.2)
        sub.circle(cx, cy, rr * .16, outline=ICE, width=.8)
        for k in range(4):
            t0 = k * math.pi / 2
            sub.line([(cx + math.cos(t0) * rr * .2, cy + math.sin(t0) * rr * .2),
                      (cx + math.cos(t0) * rr * .96, cy + math.sin(t0) * rr * .96)], WHITE, .9)
        sub.poly([(cx, cy - 4), (cx + 4, cy), (cx, cy + 4), (cx - 4, cy)], fill=WHITE)
        for k, (dx, dy) in enumerate(((-.62, -.62), (.62, -.62), (.62, .62), (-.62, .62))):
            emblem(sub, k, cx + dx * rr, cy + dy * rr, rr * .3, WHITE, ICE)
        sub.clip_circle(cx, cy, rr)
        a.over(sub)
        a.ellipse(cx, cy - rr - 5, rr * .78, 5, outline=COBALT, width=1.6)
    p = piece(0)
    if p:
        hollow(a, 178, 138 + 20 * (1 - p), "06", 48, COBALT)
    p = piece(.1)
    if p:
        window(a, 178 - 28 * (1 - p), 34, 44, 20, "RECORD · 06", BLUE)
    p = piece(.2)
    if p:
        window(a, 268 + 30 * (1 - p), 156, 44, 18, "SENSOR ARRAY", INK, lines=2)
        envelope(a, 290, 136 + 10 * (1 - p), 12, BLUE)
    p = piece(.3)
    if p:
        hexes(a, 300, 40 - 10 * (1 - p), 5, BLUE, (rgba(PAPER), rgba(COBALT), rgba(INK)))
        mosaic(a, 182, 184, 3, ("10.2", ".210", "0..1"), (INK, COBALT, ICE))
    p = piece(.4)
    if p:
        blade(a, 186, 206, 316, 70 - 30 * (1 - p), 2, ICE)
        barcode(a, 258, 192, 46, 7, 61, INK)
        a.text(258, 201, "ATMOS-06 · 2026", MONO, 4.5, SLATE)
    p = piece(.5)
    if p:
        for x, y, s in ((282, 46, 6), (298, 30, 4.2), (270, 30, 3), (308, 52, 2.6), (290, 20, 2.2)):
            bird(a, x + 26 * (1 - p), y - 12 * (1 - p), s, INK)
        star(a, 196, 70, 4 * p, COBALT)
        star(a, 304, 120, 3 * p, INK)
        star(a, 214, 178, 2.4 * p, BLUE)


def boot(t, title):
    a = Art(*SIZE)
    a.rect(0, 0, *SIZE, fill=PAPER)
    cover(a, t)
    end = chip(a, 8, 5, "ATMOS · 06")
    a.text(end + 5, 6.5, "INDOOR ENVIRONMENT / LOCAL MONITOR", MONO, 5.5, SLATE, track=.6)
    a.line([(8, 19.5), (312, 19.5)], MIST, .6)
    for k, ch in enumerate("ATMOS-06"):
        a.text(4, 60 + k * 8, ch, MONO, 5.5, RULE, anchor="mt")
    a.rect(0, 222, 320, 240, fill=INK)
    a.text(8, 228, "STM32F103 · FIRE GUIDE", MONO, 5.5, ICE, track=.6)
    a.text(312, 225, "本地监测终端", HEI, 9, PAPER, anchor="rt")
    if title:
        a.text(14, 42, "Indoor", ITALIC, 21, RULE)
        a.text(22, 56, "Atmo", SERIF, 46, INK)
        a.text(44, 98, "sphere", SERIF, 46, COBALT)
        caption(a, 14, 154, "室内环境观测", 11)
        a.text(33, 171, "感知 · 判定 · 联动", HEI, 8, SLATE, track=1)
        a.rect(14, 188, 156, 205, fill=INK)
        a.text(22, 190.5, "启 动", HEI, 10, WHITE)
        a.text(52, 194, "SYSTEM BOOT · 4 CH", MONO, 5, GRAY, track=.4)
        a.line([(134, 196.5), (148, 196.5)], WHITE, .7)
        a.line([(144, 193.5), (148, 196.5), (144, 199.5)], WHITE, .7)
    im = a.down()
    if t >= 1:
        layer(im, "flight", 262, 18, 54, 40)
        layer(im, "sky", 184, 176, 70, 30)
    return im


def cutout(path, w, h):
    with Image.open(path) as src:
        rgba_im = src.convert("RGBA")
        bbox = rgba_im.getchannel("A").getbbox()
        if bbox:
            rgba_im = rgba_im.crop(bbox)
        return ImageOps.contain(rgba_im, (w, h), Image.Resampling.LANCZOS)

def layer(im, name, x, y, w, h):
    """Optional local overlay, e.g. --flight bird.webp. Absent by default."""
    path = getattr(args, name, None)
    if path:
        sprite = cutout(path, w, h)
        im.paste(sprite, (round(x), round(y)), sprite)


def pack(im):
    q = im.convert("RGB").quantize(palette=palette, dither=Image.Dither.NONE)
    indices = bytes(q.getdata())
    return bytes(((a & 15) << 4) | (b & 15) for a, b in zip(indices[::2], indices[1::2]))

def rle(src):
    """Literal blocks store n-1 in the low seven bits; the high bit marks a repeated byte."""
    out = bytearray()
    pos = 0
    def run(i):
        n = 1
        while i + n < len(src) and n < 128 and src[i + n] == src[i]:
            n += 1
        return n
    while pos < len(src):
        n = run(pos)
        if n >= 3:
            out.extend((127 + n, src[pos]))
            pos += n
        else:
            start = pos
            while pos < len(src) and pos - start < 128 and run(pos) < 3:
                pos += 1
            out.append(pos - start - 1)
            out.extend(src[start:pos])
    return out

def rows_rle(im):
    """Blocks never cross a row, so any row can be decoded on its own."""
    packed = pack(im)
    stride = im.width // 2
    data, offsets = bytearray(), []
    for y in range(im.height):
        offsets.append(len(data))
        data += rle(packed[y * stride:(y + 1) * stride])
    assert len(data) < 65536
    return data, offsets

def crop(im, box):
    x, y, w, h = box
    return im.crop((x, y, x + w, y + h))


def sheets():
    return [home()] + [settings(i) for i in range(4)] + [boot(COVER_START, False), boot(1, True)]

def main():
    lines = ["/* Generated by art/build_plates.py. */",
             "static const uint16_t palette[] = {" + ",".join(
                 "0x%04x" % (((int(c[1:3], 16) >> 3) << 11) | ((int(c[3:5], 16) >> 2) << 5) | (int(c[5:7], 16) >> 3))
                 for c in COLORS) + "};"]
    rgb = [tuple(bytes.fromhex(c[1:])) for c in COLORS]
    lines.append("static const uint8_t ramps[16][16][16] = {")
    for fg in rgb:
        lines.append("{")
        for bg in rgb:
            ramp = []
            for k in range(16):
                v = [(a * k + b * (15 - k)) / 15 for a, b in zip(fg, bg)]
                ramp.append(min(range(16), key=lambda n: sum((p - q) ** 2 for p, q in zip(v, rgb[n]))))
            lines.append("{" + ",".join(map(str, ramp)) + "},")
        lines.append("},")
    lines.append("};")
    geometry = dict(ART_X=ART_BOX[0], ART_Y=ART_BOX[1], ART_W=ART_BOX[2], ART_H=ART_BOX[3],
                    COVER_X=COVER_BOX[0], COVER_Y=COVER_BOX[1], COVER_W=COVER_BOX[2], COVER_H=COVER_BOX[3],
                    COVER_CX=COVER_DISC[0], COVER_CY=COVER_DISC[1],
                    TYPE_X=TYPE_BOX[0], TYPE_Y=TYPE_BOX[1], TYPE_W=TYPE_BOX[2], TYPE_H=TYPE_BOX[3],
                    PLOT_X=PLOT[0], PLOT_TOP=PLOT[1], PLOT_BOTTOM=PLOT[2],
                    DISC_X=DISC[0], DISC_Y=DISC[1], DISC_R=DISC[2], ART_FRAMES=FRAMES - 1)
    lines.append("enum { " + ", ".join(f"{k}={v}" for k, v in geometry.items()) + " };")
    lines.append("static const uint8_t type_bands[][2] = {" +
                 ",".join(f"{{{y},{h}}}" for y, h in TYPE_BANDS) + "};")
    lines.append("static const uint16_t cells[] = {" + ",".join(map(str, CELLS)) + "};")
    def emit(name, data):
        lines.append(f"static const unsigned char {name}[] =")
        for j in range(0, len(data), 24):
            lines.append('"' + "".join(chr(92) + f"x{v:02x}" for v in data[j:j + 24]) + '"')
        lines.append(";")
    for i, im in enumerate(sheets()):
        data, offsets = rows_rle(im)
        emit(f"sheet_{i}", data)
        lines.append(f"static const uint16_t sheet_{i}_rows[] = {{" + ",".join(map(str, offsets)) + "};")
    count = 7
    lines.append("static const unsigned char *const sheets[] = {" +
                 ",".join(f"sheet_{i}" for i in range(count)) + "};")
    lines.append("static const uint16_t *const sheet_rows[] = {" +
                 ",".join(f"sheet_{i}_rows" for i in range(count)) + "};")
    # The last assembly frame is the sheet itself, so it is restored rather than stored.
    passes = []
    for i in range(5):
        names = []
        for frame in range(FRAMES - 1):
            t = frame / (FRAMES - 1)
            if i < 4:
                im = crop(settings(i, t), ART_BOX)
            else:
                im = crop(boot(COVER_START + (1 - COVER_START) * t, False), COVER_BOX)
            emit(f"pass_{i}_{frame}", rle(pack(im)))
            names.append(f"pass_{i}_{frame}")
        passes.append("{" + ",".join(names) + "}")
    lines.append("static const unsigned char *const passes[5][ART_FRAMES] = {" + ",".join(passes) + "};")
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("flight", "glint", "sky", "arch", "shard", "reflect"):
        parser.add_argument("--" + name, type=Path, help="local transparent overlay")
    parser.add_argument("--output", type=Path, default=ROOT.parent / "ui_plates.inc")
    parser.add_argument("--review", type=Path, help="write a PNG contact sheet instead")
    args = parser.parse_args()
    if args.review:
        canvas = Image.new("RGB", (4 + 324 * 4, 4 + 244 * 2), "#34343c")
        for i, im in enumerate(sheets()):
            canvas.paste(im.convert("RGB").quantize(palette=palette, dither=Image.Dither.NONE).convert("RGB"),
                         (4 + i % 4 * 324, 4 + i // 4 * 244))
        canvas.resize((canvas.width * 2, canvas.height * 2), Image.Resampling.NEAREST).save(args.review)
    else:
        main()
