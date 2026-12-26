"""The context pads' pictures in the form that ships (to-do 464; the user's patch idea, 2026-12-22): nothing of the
game's own picture, only what we made.

    .venv\\Scripts\\python scripts\\make_pad_pack.py <pads project> <out folder> [--size 1024] [--pads A,B] [--check]

A picture-only pad (the B is paint) becomes two kinds of layer, which the game lays over the player's own picture
(the toolkit's tex_replace_set_layers; src/pad3d.c):

    <out>\\<Pad>\\patch.png      the part of our empty pad that covers the game's B, "a little larger than the B", soft
                               at its edge, see-through everywhere else
    <out>\\<Pad>\\<NAME>.png     the letter with its shadow on see-through (the pads project's layer\\<NAME>.png)

Cog Land's picture (both versions) is the letter itself, cut out of see-through: it has no plate, so its pictures
replace the game's (<out>\\CogLand\\<NAME>.png, <out>\\CogLandDoors\\<NAME>.png).

The six 3D pads (--export <the texture export with textures.tsv>; the B is geometry: BarnOutside, DogFishNursery,
HarbourButton, HarbourFloor, TankFactory, WarBoss): each name's shape files as they are, and of each picture the
finished pads replace (finished\\<Pad>\\<NAME>\\tex\\<HASH>_*.png) only what differs from the game's own picture, found
by comparing the two:

    <out>\\<Pad>\\<HASH>_patch.png        what every name changes the same way (the old B taken out)
    <out>\\<Pad>\\<NAME>\\<HASH>.png       what that name changes beyond it (its letter's face, shadow, light)
    <out>\\<Pad>\\<NAME>\\*.pad3           (a file that is the same for every name: once, <out>\\<Pad>\\<file>)

at twice the game's own picture size and no bigger than --size (the user 2026-12-23: "Ship at 512"). A picture that is new all over (BarnOutside's
AI plate) is cut to the part the letters reach, grown a little: outside it the game's picture shows.

--fill code: for the pads whose empty plate the AI made (CODE_HOLES below), the patch is made by code alone instead, for
the comparison the user asked for (2026-12-22): the B's place in the game's own picture, at the game's own size, filled
patch by patch from the picture round it (the pads project's plate_bronto.fill, exemplar inpainting), then enlarged as
the game's picture is. It is as soft as the game's picture, so there is no change of sharpness at its edge.

--check: each pad's E laid over the game's picture the way the toolkit does it (bilinear, straight alpha), beside the
approved whole picture, written to <out>\\_check\\<Pad>.png with the biggest and the mean difference printed. The
game's pictures are read from the pads project's originals\\ for that only; nothing of them is written to <out>
but that check sheet (never ship <out>\\_check).
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

# The B's box in each pad's picture (left, top, right, bottom as fractions: the pads project's pads.py, box.letter)
# and how far beyond it the patch reaches, in pixels of the game's own picture (the B's shadow and side wall lie
# outside its box). Cog Land has no patch.
FLAT = {
    "BarnArena":     ((.312, .160, .766, .815), 256),
    "BarnInside":    ((.312, .160, .766, .815), 256),
    "TrainingLevel": ((44 / 256, 44 / 256, 195 / 256, 212 / 256), 256),
    "Windmill":      ((91.5 / 256, 46.5 / 256, 167.5 / 256, 203.5 / 256), 256),
    "PooBoss":       ((27 / 128, 25.8 / 128, 97.6 / 128, 99.6 / 128), 128),
    "BrontoCavern":  ((158.3 / 512, 129.8 / 512, 379.2 / 512, 400.1 / 512), 512),
    "HauntedHouse":  ((44 / 256, 60 / 256, 184 / 256, 172 / 256), 256),
    "Canyon":        ((59 / 256, 44 / 256, 213 / 256, 214 / 256), 256),
}
WHOLE = ["CogLand", "CogLandDoors"]
# --fill code: what to fill, in pixels of the game's picture: boxes over the B, its side wall and its shadow (the same
# boxes the pads project's prefill.py covered before the AI saw the picture; its README)
# where the fill may take its patches from: the round face the B stands on (middle and radius, parts of the picture)
CODE_FROM = {"BarnArena": (.5, .492, .40), "Windmill": (.505, .495, .40), "BarnInside": (.497, .492, .44)}
GROW = 6          # each box that much bigger: bits of the B's side wall and shadow lay just outside some (seen on the first try)
CODE_HOLES = {
    "BarnArena": [(64, 34, 202, 218), (36, 84, 68, 176), (196, 84, 222, 168), (90, 14, 160, 38)],
    "Windmill":  [(74, 26, 188, 222), (24, 60, 74, 200), (192, 70, 230, 190), (92, 222, 168, 236), (96, 12, 164, 26)],
    "BarnInside": [(77, 39, 198, 210)],
}
REACH, ROUND, SOFT = .075, .06, .018      # the patch beyond the B's box, its corners, its soft edge: parts of the picture


def patch_mask(box, size, grow=None):
    """1 over the B's box grown by REACH, falling off softly outside"""
    big = 2
    k = size * big
    g = REACH
    im = Image.new("L", (k, k), 0)
    x0, y0, x1, y1 = box
    ImageDraw.Draw(im).rounded_rectangle([(x0 - g) * k, (y0 - g) * k, (x1 + g) * k, (y1 + g) * k], radius=ROUND * k, fill=255)
    im = im.filter(ImageFilter.GaussianBlur(SOFT * k)).resize((size, size), Image.LANCZOS)
    a = np.asarray(im, np.float32) / 255
    return np.clip((a - .08) / .84, 0, 1)                  # fully there well inside, fully gone well outside


def measured_mask(plate, orig_up, size):
    """where our empty pad differs from the game's picture in its broad tones: the B, its shadow and whatever else the
    plate's maker changed. Used to make sure the patch covers all of it"""
    blur = ImageFilter.GaussianBlur(size / 128)
    return np.abs(np.asarray(plate.convert("RGB").filter(blur), np.float32)
                  - np.asarray(orig_up.convert("RGB").filter(blur), np.float32)).max(-1)


def code_patch(project, pad, size):
    """the B's place filled by code from the game's own picture; the patch (RGBA, size x size) covers the filled boxes"""
    sys.path.insert(0, os.path.join(project, "scripts"))
    import plate_bronto                                   # the pads project's exemplar inpainting
    plate_bronto.SEARCH = 4096                            # sources from the whole picture: its 44 pixels are for narrow gaps, and in
                                                          # the middle of a hole this big nothing was in reach (it copied the B back)
    orig = Image.open(os.path.join(project, "originals", pad + ".png")).convert("RGB")
    n = orig.size[0]
    a = np.asarray(orig, np.float32)
    hole = np.zeros((n, n), bool)
    for x0, y0, x1, y1 in CODE_HOLES[pad]:
        hole[max(y0 - GROW, 0):y1 + GROW, max(x0 - GROW, 0):x1 + GROW] = True
    cx, cy, r = CODE_FROM[pad]
    yy, xx = np.mgrid[0:n, 0:n]
    src = np.hypot(xx - cx * n, yy - cy * n) < r * n        # only the pad's own face: without it bits of the rim came in
    filled = plate_bronto.fill(a, hole, src=src)
    up = Image.fromarray(np.clip(filled + .5, 0, 255).astype("uint8")).resize((size, size), Image.BILINEAR)
    m = Image.fromarray((hole * 255).astype("uint8")).resize((size, size), Image.BILINEAR)
    k = size / n
    m = m.filter(ImageFilter.MaxFilter(int(2 * k) * 2 + 1)).filter(ImageFilter.GaussianBlur(1.0 * k))
    rgba = np.dstack([np.asarray(up), np.asarray(m)])
    rgba[rgba[..., 3] == 0] = 0
    return Image.fromarray(rgba, "RGBA")


PADS3D = ["BarnOutside", "DogFishNursery", "HarbourButton", "HarbourFloor", "TankFactory", "WarBoss"]
DIFF, SAME = 7.0, 10.0       # levels: ours differs from the game's enlarged picture; two names agree
ALL_OVER, GROW3D = .85, .06  # a change over more than this share of the picture is cut to the letters' reach, grown


def to_rgba(im):
    return np.asarray(im.convert("RGBA"), np.float32)


def changed(a, b, size):
    """where picture a differs from b in more than resampling noise: the biggest channel difference, smoothed"""
    d = np.abs(a - b).max(-1)
    d = np.asarray(Image.fromarray(np.clip(d, 0, 255).astype("uint8")).filter(ImageFilter.BoxBlur(max(1, size // 340))), np.float32)
    return d


def soft(mask, size):
    """a mask grown a little, soft at its edge (0..1)"""
    m = Image.fromarray((mask * 255).astype("uint8"))
    k = max(1, size // 256)
    m = m.filter(ImageFilter.MaxFilter(2 * k + 1)).filter(ImageFilter.GaussianBlur(k * .6))
    return np.clip(np.asarray(m, np.float32) / 255 * 1.25, 0, 1)


def as_layer(rgba, alpha, out):
    """a layer (ours where alpha, see-through elsewhere) at the size out (w, h); shrunk with its colours weighted by alpha"""
    a = alpha[..., None]
    pre = np.dstack([rgba[..., :3] * a, alpha * 255])
    if tuple(out) != (rgba.shape[1], rgba.shape[0]):
        ch = [np.asarray(Image.fromarray(pre[..., c]).resize(tuple(out), Image.LANCZOS), np.float32) for c in range(4)]
        pre = np.dstack(ch)
    al = np.clip(pre[..., 3], 0, 255)
    rgb = np.where(al[..., None] > 1, pre[..., :3] / np.maximum(al[..., None] / 255, 1e-3), 0)
    res = np.dstack([np.clip(rgb, 0, 255), al])
    res[al < 2] = 0
    return Image.fromarray((res + .5).astype("uint8"), "RGBA")


def laid(base, rgba, alpha):
    a = alpha[..., None]
    return np.dstack([rgba[..., :3] * a + base[..., :3] * (1 - a), base[..., 3]])


def pack3d(a, pad, originals):
    import filecmp
    import shutil
    src = os.path.join(a.project, "finished", pad)
    dst = os.path.join(a.out, pad)
    names = sorted(n for n in os.listdir(src) if os.path.isfile(os.path.join(src, n, "shape.pad3")))
    if a.names:
        names = [n for n in names if n in a.names.split(",")]
    size = 0
    # the shape files: one that every name has byte for byte goes in once
    files = sorted(f for f in os.listdir(os.path.join(src, names[0])) if f.endswith(".pad3"))
    for f in files:
        first = os.path.join(src, names[0], f)
        same = len(names) > 1 and all(os.path.exists(os.path.join(src, n, f)) and filecmp.cmp(first, os.path.join(src, n, f), False) for n in names)
        for n in ([None] if same else names):
            d = dst if n is None else os.path.join(dst, n)
            os.makedirs(d, exist_ok=True)
            shutil.copyfile(os.path.join(src, n or names[0], f), os.path.join(d, f))
            size += os.path.getsize(os.path.join(d, f))
    tex = sorted(f for f in os.listdir(os.path.join(src, names[0], "tex")) if f.endswith(".png"))
    for f in tex:
        h = f[:16]
        game = Image.open(originals[h]).convert("RGBA")
        full = Image.open(os.path.join(src, names[0], "tex", f)).size
        n_ = max(full)                                              # (blur and soft-edge sizes go by the longer side)
        k = min(1.0, game.size[0] * 2 / full[0], a.size / max(full))      # twice the game's size, at most --size
        out = (int(full[0] * k + .5), int(full[1] * k + .5))
        base = to_rgba(game.resize(full, Image.BILINEAR))           # as the toolkit enlarges it
        first = to_rgba(Image.open(os.path.join(src, names[0], "tex", f)))
        shape = (full[1], full[0])
        agree = np.ones(shape, bool)
        vary = np.zeros(shape, bool)
        for n in names[1:]:
            x = to_rgba(Image.open(os.path.join(src, n, "tex", f)))
            d = np.abs(x - first)[..., :3].max(-1) > SAME
            agree &= ~d
            vary |= d
        differs = changed(first[..., :3], base[..., :3], n_) > DIFF
        limit = np.ones(shape, bool)
        if (differs | vary).mean() > ALL_OVER and vary.any():
            yy, xx = np.nonzero(vary)
            g = int(GROW3D * n_)
            limit[:] = False
            limit[max(yy.min() - g, 0):yy.max() + g, max(xx.min() - g, 0):xx.max() + g] = True
        pm = soft(agree & differs & limit, n_) * soft(limit, n_) if len(names) > 1 else np.zeros(shape, np.float32)
        under = base
        if pm.max() > 0:
            p = os.path.join(dst, h + "_patch.png")
            as_layer(first, pm, out).save(p, optimize=True)
            size += os.path.getsize(p)
            under = laid(base, first, pm)
        kept = 0
        for n in names:
            x = to_rgba(Image.open(os.path.join(src, n, "tex", f)))
            m = (changed(x[..., :3], under[..., :3], n_) > DIFF) & limit
            if not m.any():
                continue
            os.makedirs(os.path.join(dst, n), exist_ok=True)
            p = os.path.join(dst, n, h + ".png")
            as_layer(x, soft(m, n_) * soft(limit, n_), out).save(p, optimize=True)
            size += os.path.getsize(p)
            kept += 1
        cut = "" if limit.all() else ", cut to the letters' reach"
        print(f"  {pad} {f}: {full[0]}x{full[1]} -> {out[0]}x{out[1]}, patch {100 * (pm > .5).mean():.0f} % of the picture, {kept} of {len(names)} names "
              f"have a layer{cut}", flush=True)
    return len(names), size


def clean(layer):
    """a layer with nothing under its see-through parts (it packs far smaller)"""
    a = np.asarray(layer.convert("RGBA")).copy()
    a[a[..., 3] == 0] = 0
    return Image.fromarray(a, "RGBA")


def enlarge(im, size):
    """as the toolkit's layer_enlarge: bilinear, texel middles on texel middles"""
    return im.resize((size, size), Image.BILINEAR)


def over(base, top):
    b = np.asarray(base.convert("RGBA"), np.float32)
    t = np.asarray(top.convert("RGBA"), np.float32)
    a = t[..., 3:4] / 255
    out = b.copy()
    out[..., :3] = t[..., :3] * a + b[..., :3] * (1 - a)
    out[..., 3:4] = t[..., 3:4] + b[..., 3:4] * (1 - a)
    return Image.fromarray((out + .5).clip(0, 255).astype("uint8"), "RGBA")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("project")
    ap.add_argument("out")
    ap.add_argument("--size", type=int, default=1024)
    ap.add_argument("--pads")
    ap.add_argument("--names", help="only these names (a test)")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--fill", choices=["ai", "code"], default="ai")
    ap.add_argument("--export", help="the texture export's folder (textures.tsv): needed for the 3D pads")
    a = ap.parse_args()
    fin = os.path.join(a.project, "finished")
    want = a.pads.split(",") if a.pads else list(FLAT) + WHOLE + (PADS3D if a.export else [])
    total = 0
    originals = {}
    if a.export:
        import csv
        with open(os.path.join(a.export, "textures.tsv"), encoding="utf-8", newline="") as f:
            for row in csv.DictReader(f, delimiter="\t"):
                originals.setdefault(row["hash"], os.path.join(a.export, row["png"]))
    for pad in want:
        if pad in PADS3D:
            n, size = pack3d(a, pad, originals)
            total += size
            print(f"{pad}: {n} names, {size / 1e6:.1f} MB")
            continue
        src = os.path.join(fin, pad)
        dst = os.path.join(a.out, pad)
        os.makedirs(dst, exist_ok=True)
        names = sorted(os.path.splitext(f)[0] for f in os.listdir(os.path.join(src, "layer")))
        if a.names:
            names = [n for n in names if n in a.names.split(",")]
        size = 0
        if pad in FLAT:
            box, _ = FLAT[pad]
            plate = Image.open(os.path.join(src, "plate.png")).convert("RGB")
            full = plate.size[0]
            m = patch_mask(box, full)
            rgba = np.dstack([np.asarray(plate), (m * 255 + .5).astype("uint8")])
            rgba[rgba[..., 3] == 0] = 0
            patch = Image.fromarray(rgba, "RGBA")
            if a.size != full:
                patch = patch.resize((a.size, a.size), Image.LANCZOS)
            if a.fill == "code" and pad in CODE_HOLES:
                patch = code_patch(a.project, pad, a.size)
            patch.save(os.path.join(dst, "patch.png"), optimize=True)
            size += os.path.getsize(os.path.join(dst, "patch.png"))
            for n in names:
                im = clean(Image.open(os.path.join(src, "layer", n + ".png")))
                if a.size != full:
                    im = clean(im.resize((a.size, a.size), Image.LANCZOS))
                p = os.path.join(dst, n + ".png")
                im.save(p, optimize=True)
                size += os.path.getsize(p)
            if a.check:
                orig = Image.open(os.path.join(a.project, "originals", pad + ".png")).convert("RGBA")
                up = enlarge(orig, a.size)
                got = over(over(up, patch), Image.open(os.path.join(dst, "E.png")))
                ref = Image.open(os.path.join(src, "whole", "E.png")).convert("RGBA").resize((a.size, a.size), Image.LANCZOS)
                d = np.abs(np.asarray(got, np.float32)[..., :3] - np.asarray(ref, np.float32)[..., :3]).max(-1)
                # what of the plate's own changes the patch leaves out
                md = measured_mask(plate, enlarge(orig, full), full)
                outside = md * (1 - m)
                os.makedirs(os.path.join(a.out, "_check"), exist_ok=True)
                sheet = Image.new("RGB", (a.size * 3, a.size))
                sheet.paste(ref.convert("RGB"), (0, 0))
                sheet.paste(got.convert("RGB"), (a.size, 0))
                sheet.paste(Image.fromarray(np.clip(d * 4, 0, 255).astype("uint8")).convert("RGB"), (a.size * 2, 0))
                sheet.save(os.path.join(a.out, "_check", pad + ".png"))
                print(f"  check {pad}: against the approved E: mean {d.mean():.2f}, 99.9 % under {np.percentile(d, 99.9):.0f}, "
                      f"biggest {d.max():.0f}; the plate's broad change left outside the patch: biggest {outside.max():.0f}")
        else:
            for n in names:
                im = clean(Image.open(os.path.join(src, "whole", n + ".png")))
                if a.size != im.size[0]:
                    im = clean(im.resize((a.size, a.size), Image.LANCZOS))
                p = os.path.join(dst, n + ".png")
                im.save(p, optimize=True)
                size += os.path.getsize(p)
        total += size
        print(f"{pad}: {len(names)} pictures, {size / 1e6:.1f} MB")
    print(f"all: {total / 1e6:.1f} MB in {a.out}")


if __name__ == "__main__":
    sys.exit(main())
