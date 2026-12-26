"""The keyboard and mouse prompt pictures in the form that ships (to-do 292, its second layer; 2026-12-24).

    .venv\\Scripts\\python scripts\\make_key_pack.py <pictures project> <out folder> [--size 256] [--font <ttf>]

Called by make_prompt_pack.py too (the folder Keyboard beside Xbox, PlayStation ...). The user (2026-12-24): "the
blank key pictures with the letter on them". One picture per key the F3 menus can bind, named by the key's
settings.ini name (src/controls.c s_keys, controls_key_name):

    <out>\\Keyboard\\keys\\e.png, space.png, mouse1.png, wheelup.png ...
    <out>\\Keyboard\\keys\\wasd.png, arrows.png      the four move keys as one prompt (the left stick)
    <out>\\Keyboard\\keys\\mousemove.png             moving the mouse (the right stick)
    <out>\\Keyboard\\badges\\<key>.rgba            each key 92 x 92 as RGBA rows: the weapon panel's badges
    <out>\\Keyboard\\keys\\none.png                  nothing (a button that gives way to our own arrows)

Each is square, as the game's button pictures are: a wide key (Shift, Space ...) is the project's wide blank made
smaller until it fits. The game copies the ones a screen needs under the button pictures' hashes
(src/prompt_keys.c). The letters: Lilita One (OFL), white; only the pictures ship, not the font.
"""
import argparse
import os
import sys

from PIL import Image, ImageDraw, ImageFont

FONT = r"E:\AI\Local\Projects\Conker\ContextPads\fonts\LilitaOne-Regular.ttf"

# the blank key's face in KEY.png (512 high): its middle, and the room for a letter
FACE_CX, FACE_CY = 257.0, 226.0
FACE_H = 250.0          # a letter's room, top to bottom
FACE_PAD = 105.0        # left and right, from the picture's edge to the face's room
WHITE = (255, 255, 255, 255)
BADGE = 92             # a weapon panel badge on its layer: pixels across (make_prompt_pack.py)

# settings.ini name -> what the key shows (None: the picture as it is)
NAMED = {
    "space": "Space", "enter": "Enter", "backspace": "Bksp", "tab": "Tab", "esc": "Esc", "shift": "Shift",
    "ctrl": "Ctrl", "alt": "Alt", "capslock": "Caps", "insert": "Ins", "delete": "Del", "home": "Home", "end": "End",
    "pageup": "PgUp", "pagedown": "PgDn", "semicolon": ";", "equals": "=", "comma": ",", "minus": "-", "period": ".",
    "slash": "/", "backquote": "`", "lbracket": "[", "backslash": "\\", "rbracket": "]", "quote": "'",
    "nummul": "Num *", "numadd": "Num +", "numsub": "Num -", "numdot": "Num .", "numdiv": "Num /",
}
for _c in "abcdefghijklmnopqrstuvwxyz":
    NAMED[_c] = _c.upper()
for _d in "0123456789":
    NAMED[_d] = _d
    NAMED["num" + _d] = "Num " + _d
for _f in (4, 5, 6, 7, 8, 10, 12):
    NAMED["f%d" % _f] = "F%d" % _f
ARROWS = {"up": (0, -1), "down": (0, 1), "left": (-1, 0), "right": (1, 0)}
MOUSE = {"mouse1": "M1", "mouse2": "M2", "mouse3": "M3", "mouse4": "M4", "mouse5": "M5", "wheelup": "SCROLL_UP",
         "wheeldown": "SCROLL_DOWN", "mousemove": "MOUSE_MOVE"}
# the wide blanks, narrow to wide: the first one a text fits on is taken
BLANKS = ["KEY", "KEY_CTRL", "KEY_TAB", "KEY_CAPS"]
# the four keys' places in KEY_WASD.png: left edge, top edge, width (each key is KEY made smaller)
WASD_KEYS = {"up": (180, 97, 151), "left": (14, 263, 151), "down": (180, 263, 151), "right": (346, 263, 151)}


def fit_font(path, text, max_w, max_h):
    size = int(max_h * 1.3)
    while size > 8:
        f = ImageFont.truetype(path, size)
        l, t, r, b = f.getbbox(text)
        if r - l <= max_w and b - t <= max_h:
            return f
        size -= 2
    return ImageFont.truetype(path, 8)


def write(im, font_path, text, cx, cy, max_w, max_h):
    """text in white with a soft dark edge, its ink centred on cx, cy."""
    f = fit_font(font_path, text, max_w, max_h)
    d = ImageDraw.Draw(im)
    # centre by the height of a capital, so letters with tails (g, ;) don't sit higher than the others
    l, t, r, b = f.getbbox(text)
    ct, cb = f.getbbox("E")[1], f.getbbox("E")[3]
    tall = len(text) > 1 or text.isalnum()
    y = cy - (ct + cb) / 2.0 if tall else cy - (t + b) / 2.0
    x = cx - (l + r) / 2.0
    edge = max(2, int(f.size / 22))
    d.text((x, y), text, font=f, fill=WHITE, stroke_width=edge, stroke_fill=(0, 0, 0, 150))
    d.text((x, y), text, font=f, fill=WHITE)


def arrow(im, dx, dy, cx, cy, r):
    """An arrow: a head and a shaft, white."""
    d = ImageDraw.Draw(im)
    px, py = -dy, dx                    # across the arrow
    pts = [(cx + dx * r, cy + dy * r),
           (cx + px * r * 0.8, cy + py * r * 0.8), (cx + px * r * 0.32, cy + py * r * 0.32),
           (cx - dx * r + px * r * 0.32, cy - dy * r + py * r * 0.32),
           (cx - dx * r - px * r * 0.32, cy - dy * r - py * r * 0.32),
           (cx - px * r * 0.32, cy - py * r * 0.32), (cx - px * r * 0.8, cy - py * r * 0.8)]
    d.polygon(pts, fill=WHITE, outline=(0, 0, 0, 150))


def square(im):
    """A picture of any width on a 512 x 512 transparent square, whole and centred."""
    w, h = im.size
    if (w, h) == (512, 512):
        return im
    k = 512.0 / max(w, h)
    small = im.resize((max(1, round(w * k)), max(1, round(h * k))), Image.LANCZOS)
    out = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
    out.alpha_composite(small, ((512 - small.size[0]) // 2, (512 - small.size[1]) // 2))
    return out


def key_picture(src, font_path, text):
    probe = ImageFont.truetype(font_path, 100)
    l, t, r, b = probe.getbbox(text)
    ratio = (r - l) / 100.0            # the text's width for a letter 1 high (roughly)
    for name in BLANKS:
        im = Image.open(os.path.join(src, name + ".png")).convert("RGBA")
        room = im.size[0] - 2 * FACE_PAD
        # a single letter fills the square key; a word is kept at least 40 % of the face high
        if len(text) == 1 or room >= ratio * FACE_H * 0.42 or name == BLANKS[-1]:
            break
    write(im, font_path, text, im.size[0] / 2.0 + (FACE_CX - 256.0), FACE_CY, room, FACE_H * (1.0 if len(text) == 1 else 0.62))
    return square(im)


def group(src, font_path, raw, texts):
    """The four move keys as one picture: KEY_WASD.png with a letter or an arrow on each key."""
    im = Image.open(raw).convert("RGBA")
    for way, (x, y, w) in WASD_KEYS.items():
        k = w / 484.0
        cx, cy = x + (FACE_CX - 14.0) * k, y + (FACE_CY - 13.0) * k
        t = texts[way]
        if t is None:
            arrow(im, *ARROWS[way], cx, cy, 30)
        else:
            write(im, font_path, t, cx, cy, (512 - 2 * FACE_PAD) * k, FACE_H * k)
    return im


def make(project, out, size=256, font=FONT):
    src = os.path.join(project, "Keyboard+Mouse")
    dst = os.path.join(out, "Keyboard", "keys")
    if not os.path.exists(font):
        print(f"Keyboard: no font {font} (--font): no key pictures")
        return 0
    if not os.path.exists(os.path.join(src, "KEY.png")):
        print(f"Keyboard: no {src}\\KEY.png: no key pictures")
        return 0
    os.makedirs(dst, exist_ok=True)
    pics = {}
    for name, text in NAMED.items():
        pics[name] = key_picture(src, font, text)
    for name, (dx, dy) in ARROWS.items():
        im = Image.open(os.path.join(src, "KEY.png")).convert("RGBA")
        arrow(im, dx, dy, FACE_CX, FACE_CY, 95)
        pics[name] = im
    for name, f in MOUSE.items():
        p = os.path.join(src, f + ".png")
        if os.path.exists(p):
            pics[name] = square(Image.open(p).convert("RGBA"))
    raw = os.path.join(src, "KEY_WASD.png")
    if not os.path.exists(raw):
        raw = os.path.join(project, "Work", "raw", "KEY_WASD.png")
    if os.path.exists(raw):
        pics["wasd"] = group(src, font, raw, dict(up="W", left="A", down="S", right="D"))
        pics["arrows"] = group(src, font, raw, dict(up=None, left=None, down=None, right=None))
    else:
        print("Keyboard: no KEY_WASD.png: no picture for the four move keys")
    pics["none"] = Image.new("RGBA", (512, 512), (0, 0, 0, 0))     # a button that gives way (the menus' triggers)
    total = 0
    for name, im in pics.items():
        if im.size != (size, size):
            im = im.resize((size, size), Image.LANCZOS)
        p = os.path.join(dst, name + ".png")
        im.save(p, optimize=True)
        total += os.path.getsize(p)
    # the weapon panel's badges (make_prompt_pack.py PANELS): each key small, as plain RGBA rows, for the game to
    # lay on a panel's layer itself (src/prompt_set.c: a key per bind is too many to ship ready-made)
    bdst = os.path.join(out, "Keyboard", "badges")
    os.makedirs(bdst, exist_ok=True)
    for name, im in pics.items():
        if name in ("none", "wasd", "arrows", "mousemove"):
            continue
        with open(os.path.join(bdst, name + ".rgba"), "wb") as f:
            f.write(im.resize((BADGE, BADGE), Image.LANCZOS).tobytes())
        total += BADGE * BADGE * 4
    print(f"Keyboard: {len(pics)} pictures, {total / 1e6:.1f} MB")
    return total


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("project")
    ap.add_argument("out")
    ap.add_argument("--size", type=int, default=256)
    ap.add_argument("--font", default=FONT)
    a = ap.parse_args()
    make(a.project, a.out, a.size, a.font)


if __name__ == "__main__":
    sys.exit(main())
