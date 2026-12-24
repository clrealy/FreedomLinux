#!/usr/bin/python3
"""Draws all of Freedom's pictures out of ASCII, in the PC boot font. No vectors.

    python3 art/eagle.py        # needs python3-pil and console-setup-linux

The eagle itself is overlay/usr/share/fastfetch/freedom.txt. Change him there, run this, and he changes everywhere.
"""
import gzip, os, random
from PIL import Image
HERE = os.path.dirname(os.path.abspath(__file__))
EAGLE = open(HERE + "/../overlay/usr/share/fastfetch/freedom.txt").read().removeprefix("$2").rstrip("\n").split("\n")
FONT = gzip.open("/usr/share/consolefonts/Uni2-VGA16.psf.gz").read()[4:]     # PSF1: 4 byte header, then 16 bytes a letter
BLACK, WHITE = (12, 14, 18, 255), (255, 255, 255, 255)
SUN, HILL, FAR, STAR, RED = (255, 190, 90, 255), (120, 130, 175, 255), (66, 74, 112, 255), (150, 158, 180, 255), (214, 62, 58, 255)

def draw(cells, cols, rows, zoom=1, bg=BLACK):
    im = Image.new("RGBA", (cols * 8, rows * 16), bg); px = im.load()
    for (c, r), (ch, color) in cells.items():
        if not (0 <= c < cols and 0 <= r < rows): continue
        for y, bits in enumerate(FONT[ord(ch) * 16:ord(ch) * 16 + 16]):
            for x in range(8):
                if bits >> (7 - x) & 1: px[c * 8 + x, r * 16 + y] = color
    return im.resize((im.width * zoom, im.height * zoom), Image.NEAREST)

def put(cells, lines, x, y, color=WHITE):
    for r, line in enumerate(lines):
        for c, ch in enumerate(line):
            if ch != " ": cells[x + c, y + r] = ch, color

def ridge(cells, cols, rows, peaks, color):
    """/\\ mountains, and nothing behind them shows through"""
    top = lambda c: min(p[1] + abs(c - p[0]) // 2 for p in peaks)
    for c in range(cols):
        t = top(c)
        for r in range(t, rows): cells.pop((c, r), None)
        near = min(peaks, key=lambda p: p[1] + abs(c - p[0]) // 2)
        if (c - near[0]) % 2 == 0: cells[c, t] = ("^" if c == near[0] else "/" if c < near[0] else "\\"), color

def scene(cols, rows, ex, ey):
    """the eagle over the mountains, sun coming up"""
    cells = {}; rnd = random.Random(1776)
    for _ in range(cols * rows // 110): cells[rnd.randrange(cols), rnd.randrange(rows * 2 // 3)] = rnd.choice("..'.+"), STAR
    sx, sy = cols * 72 // 100, rows * 76 // 100
    for r in range(-6, 7):
        for c in range(-13, 14):
            if (c / 13) ** 2 + (r / 6.5) ** 2 <= 1: cells[sx + c, sy + r] = "@" if (c / 13) ** 2 + (r / 6.5) ** 2 < .55 else "o", SUN
    ridge(cells, cols, rows, [(cols * a // 100, rows * b // 100) for a, b in ((8, 74), (30, 66), (55, 72), (82, 69), (99, 76))], FAR)
    ridge(cells, cols, rows, [(cols * a // 100, rows * b // 100) for a, b in ((0, 86), (19, 80), (44, 86), (68, 81), (92, 85))], HILL)
    for r, line in enumerate(EAGLE):        # keep the stars out of him
        s = len(line) - len(line.lstrip())
        for c in range(s, len(line)): cells.pop((ex + c, ey + r), None)
    put(cells, EAGLE, ex, ey)
    return cells

out = lambda im, name: im.convert("RGB" if im.getextrema()[3][0] == 255 else "RGBA").save(f"{HERE}/{name}", optimize=True)
bird = {}; put(bird, EAGLE, 1, 0)
out(draw(bird, 70, 17, 1, (0, 0, 0, 0)), "eagle.png")                        # boot splash
name = "Freedom GNU/Linux"; logo = {}; put(logo, EAGLE, 1, 1); put(logo, [name], (70 - len(name)) // 2, 19)
out(draw(logo, 70, 21, 2), "logo.png")                                       # README and anywhere big
face = {}; put(face, [l[4:20] for l in EAGLE[7:15]], 0, 0)
out(draw(face, 16, 8, 4), "icon.png")                                        # icons: just his face
out(draw(face, 16, 8, 1, (0, 0, 0, 0)), "face.png")                          # installer sidebar
out(draw(scene(160, 50, 40, 8), 160, 50, 2), "wallpaper.png")                # 2560x1600
out(draw(scene(128, 40, 52, 6), 128, 40, 1), "grub.png")                     # 1024x640
