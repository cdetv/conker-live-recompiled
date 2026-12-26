"""A .berri package from a loose folder of our own pictures and shapes (the user 2026-12-24: "do zip").

    .venv\\Scripts\\python scripts\\make_berri.py <loose folder> <out.berri> --name "Context Pads" [--colours 256]
                                                  [--version 1.2.0] [--variant full]

A .berri file is a zip anyone can open (src/berri_pack.c reads it in the game, the launcher installs it):

    berri.json      the manifest: format, name, version, variant, kinds, files
    textures/...    every .png of the loose folder, at its path there (and .rgba: the key badges' plain pixels)
    shapes/...      every .pad3 (the context pads' shape files), at its path there

The loose folders are what scripts/make_pad_pack.py and scripts/make_prompt_pack.py write (build\\Release\\textures\\
pads and prompts): our own art and shapes, nothing of the game's.

PNGs are stored without compression (a PNG is compressed already: zipping it again saves nothing and costs time at
every read); the small files are deflated. Entries are sorted and carry one fixed date, so the same input makes the
same file byte for byte (a download's checksum stays the same when nothing changed).

--colours 256 writes each PNG with a palette of that many colours (with alpha): about a fifth of the size, with a
little banding on smooth faces. The user (2026-12-24) ships full colour as the first choice and this as the smaller
download.
"""
import argparse
import io
import json
import os
import sys
import zipfile

from PIL import Image

FORMAT = 1
DATE = (2026, 1, 1, 0, 0, 0)
KINDS = {".png": "textures", ".rgba": "textures", ".pad3": "shapes"}


def fewer_colours(data, colours):
    im = Image.open(io.BytesIO(data)).convert("RGBA")
    q = im.quantize(colors=colours, method=Image.Quantize.FASTOCTREE)
    out = io.BytesIO()
    q.save(out, "PNG", optimize=True)
    small = out.getvalue()
    return small if len(small) < len(data) else data


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder")
    ap.add_argument("out")
    ap.add_argument("--name", required=True)
    ap.add_argument("--version")
    ap.add_argument("--variant")
    ap.add_argument("--colours", type=int, default=0)
    a = ap.parse_args()

    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    version = a.version or open(os.path.join(repo, "VERSION")).read().strip()
    variant = a.variant or ("%d" % a.colours if a.colours else "full")

    files = []
    for root, dirs, names in os.walk(a.folder):
        dirs.sort(key=str.lower)
        for n in names:
            kind = KINDS.get(os.path.splitext(n)[1].lower())
            if kind:
                full = os.path.join(root, n)
                rel = os.path.relpath(full, a.folder).replace(os.sep, "/")
                files.append((kind + "/" + rel, full))
    if not files:
        sys.exit("no .png or .pad3 files in %s" % a.folder)
    files.sort(key=lambda f: f[0].lower())
    lower = {}
    for inner, full in files:
        if inner.lower() in lower:
            sys.exit("two files differ only in upper / lower case: %s, %s" % (lower[inner.lower()], inner))
        lower[inner.lower()] = inner
    kinds = sorted({f[0].split("/")[0] for f in files})
    manifest = {
        "format": FORMAT,
        "name": a.name,
        "version": version,
        "variant": variant,
        "kinds": " ".join(kinds),
        "files": len(files),
    }

    tmp = a.out + ".tmp"
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    before = after = 0
    with zipfile.ZipFile(tmp, "w") as z:
        def put(inner, data, deflate):
            zi = zipfile.ZipInfo(inner, DATE)
            zi.compress_type = zipfile.ZIP_DEFLATED if deflate else zipfile.ZIP_STORED
            zi.external_attr = 0o644 << 16
            z.writestr(zi, data)

        put("berri.json", (json.dumps(manifest, indent=1) + "\n").encode("utf-8"), True)
        for i, (inner, full) in enumerate(files):
            data = open(full, "rb").read()
            before += len(data)
            png = inner.lower().endswith(".png")
            if png and a.colours:
                data = fewer_colours(data, a.colours)
            after += len(data)
            put(inner, data, not png)
            if i % 200 == 199:
                print("  %d of %d" % (i + 1, len(files)), flush=True)
    os.replace(tmp, a.out)
    print("%s: %d files (%s), %.1f MB loose -> %.1f MB, variant %s, version %s"
          % (a.out, len(files), ", ".join(kinds), before / 1e6, os.path.getsize(a.out) / 1e6, variant, version))


if __name__ == "__main__":
    main()
