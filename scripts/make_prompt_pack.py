"""The button prompt pictures per controller in the form that ships (to-do 292, its first layer; 2026-12-23).

    .venv\\Scripts\\python scripts\\make_prompt_pack.py <pictures project> <out folder> [--size 256]

The pictures project (the user's art after the game's own, made with Antigravity; docs/research/button-prompts.md
"The picture project") holds each button at 512 x 512 on the same spot as the game's picture, so a picture replaces
the game's by its hash and nothing else. This writes one folder per controller kind, each a texture pack of PNGs named
by hash:

    <out>\\Xbox\\<HASH>_<name>.png          the game's own buttons redrawn (the project's Upscaled\\, "-HD")
    <out>\\PlayStation\\..., <out>\\Switch\\..., <out>\\Generic\\...
    <out>\\Keyboard\\keys\\<key>.png       the keyboard's keys and the mouse (make_key_pack.py)

The game puts the folder for the controller used last above the sharper text and buttons and under the player's
texture packs (src/prompt_set.c, tex_packs_prompts). Which picture stands for which button: the table in
docs/research/button-prompts.md "Which picture for which controller" (by place, so the same press).

Not in these folders (nothing of the game's has a picture of its own for them, or they are part of a bigger
picture): the weapon panel's X and Y badges (painted into the panel pictures), White, Start, Back, the stick clicks,
the D-pad. `l_but_1` (the Training Level) has no new picture.
"""
import argparse
import os
import sys

from PIL import Image

import make_key_pack

# the game's picture: its hash(es) and the new picture per set (Xbox, PlayStation, Switch, Generic); None = that set
# has none and the set underneath (the sharper Xbox one, or the game's own) shows
SETS = ["Xbox", "PlayStation", "Switch", "Generic"]
FOLDER = dict(Xbox="Upscaled", PlayStation="Playstation", Switch="Switch", Generic="Generic")
STICKS = ["27602D00CABA401F", "99901ADC5F61CF4B", "DA78C95B250DABA5", "4564E86A6E18C201", "B5B90EEB85F79143", "B8CF123B7F1A9724"]
ROWS = [
    ("A_BUTT", ["C6BBCBD6733AA0EE"], ("A-HD", "A-PS-CROSS", "A-NS-B", "A-GEN")),
    ("B_BUTT", ["1375621266E95999"], ("B-HD", "B-PS-CIRCLE", "B-NS-A", "B-GEN")),
    ("X_BUTT", ["7769E76DF4A39526"], ("X-HD", "X-PS-SQUARE", "X-NS-Y", "X-GEN")),
    ("Y_BUTT", ["25A2CEF4D4D12F37"], ("Y-HD", "Y-PS-TRIANGLE", "Y-NS-X", "Y-GEN")),
    # the left trigger: one picture for every language (the user 2026-12-15: "All languages can use LB/LT/RB/RT")
    ("L_BUTT", ["1F4C57215C3E1C5F", "1EFD5CC62735D180", "1950CFEF0520CD73", "60972C3AB57BCABE"],
     ("LT-HD", "LT-PS-L2", "LT-NS-ZL", "LT-GEN")),
    ("R_BUTT", ["D75F0DD10C3D18A2", "813384DE4A84E174"], ("RT-HD", "RT-PS-R2", "RT-NS-ZR", "RT-GEN")),
    # multiplayer: the use prompt's A (only the Xbox set has its own; the others take their A), the B nothing shows,
    # the vote's Black (LB on a controller of today: the user 2026-12-21), the weapon panel's fire mode
    ("A_MP", ["196E867E2D6AE75D"], ("A_MP-HD", "A-PS-CROSS", "A-NS-B", "A-GEN")),
    # the multiplayer B nothing of the game's shows (button-prompt-uses.md O4): the game draws it as the weapon
    # panel's ability badge once more, on top of the ability's icon (src/mp_badge_top.c), so it is the X badge
    ("B_MP", ["5B8E543B6EEA4E09"], ("X_HUD-HD", "X_HUD-PS-SQUARE", "X_HUD-NS-Y", "X_HUD-GEN")),
    ("BLACK_BUTT", ["501B9FEE8F9C380A"], ("LB-HD", "LB-PS-L1", "LB-NS-L", "LB-GEN")),
    ("trigger", ["190993FBE8B23D29", "094E4D6C21EABB58", "D959B940422DA879", "9C9384C2BA8BC6FE"],
     ("LT_HUD-HD", "LT_HUD-PS-L2", "LT_HUD-NS-ZL", "LT_HUD-GEN")),
] + [("joystick%d" % (100 + i), [h], ("STICK_%d-HD" % (i + 1),) * 4) for i, h in enumerate(STICKS)]


# The weapon panel's X and Y badges are painted into the panel pictures: a set changes them with a layer (the
# toolkit's tex_replace_set_layers), a see-through picture 4 times the panel's size with only the badge on it, so
# nothing of the game's picture ships. The panel's hash and name, its size, the badge's middle on it, the button.
LAYER_K = 4
BADGE = 92          # across, on the layer: a little over the game's badge (radius 9.6), to cover its rim
PANELS = [
    ("49A60840DA2E809E", "invSelectL", (128, 128), (102.7, 56.1), "X"),
    ("3EE6A5B81CD18C26", "invSelectMultiL", (128, 64), (57.0, 12.0), "X"),
    ("BC075C2B35F019D0", "invSelectR", (128, 128), (68.4, 31.1), "Y"),
    ("9ED21CE53A249576", "invSelectMultiU", (128, 128), (48.0, 33.0), "Y"),
]
BADGES = dict(X=("X_HUD-HD", "X_HUD-PS-SQUARE", "X_HUD-NS-Y", "X_HUD-GEN"),
              Y=("Y_HUD-HD", "Y_HUD-PS-TRIANGLE", "Y_HUD-NS-X", "Y_HUD-GEN"))


def layers(project, out, k, s):
    """<out>/layers/<set>/<hash>_<panel>.png for the set's X and Y badges (not inside the set's folder: a pack is
    listed with its subfolders, and these are no replacements); the bytes written."""
    total = 0
    dst = os.path.join(out, "layers", s)
    for h, name, (w, ht), (cx, cy), which in PANELS:
        f = BADGES[which][k]
        src = os.path.join(project, "Upscaled" if f.endswith("-HD") else FOLDER[s], f + ".png")
        if not os.path.exists(src):
            print(f"  {s}: no {src}: {name} keeps its badge")
            continue
        os.makedirs(dst, exist_ok=True)
        im = Image.new("RGBA", (w * LAYER_K, ht * LAYER_K), (0, 0, 0, 0))
        b = Image.open(src).convert("RGBA").resize((BADGE, BADGE), Image.LANCZOS)
        im.alpha_composite(b, (round(cx * LAYER_K - BADGE / 2), round(cy * LAYER_K - BADGE / 2)))
        p = os.path.join(dst, f"{h}_{name}.png")
        im.save(p, optimize=True)
        total += os.path.getsize(p)
    return total


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("project")
    ap.add_argument("out")
    ap.add_argument("--size", type=int, default=256)
    a = ap.parse_args()
    total = 0
    for k, s in enumerate(SETS):
        dst = os.path.join(a.out, s)
        os.makedirs(dst, exist_ok=True)
        n = 0
        for name, hashes, files in ROWS:
            f = files[k]
            # the sticks are the Xbox set's for every controller (the user 2026-12-15)
            src = os.path.join(a.project, "Upscaled" if f.endswith("-HD") else FOLDER[s], f + ".png")
            if not os.path.exists(src):
                print(f"  {s}: no {src}: {name} keeps the picture underneath")
                continue
            im = Image.open(src).convert("RGBA")
            if im.size != (a.size, a.size):
                im = im.resize((a.size, a.size), Image.LANCZOS)
            for h in hashes:
                p = os.path.join(dst, f"{h}_{name}.png")
                im.save(p, optimize=True)
                total += os.path.getsize(p)
                n += 1
        total += layers(a.project, a.out, k, s)
        print(f"{s}: {n} pictures")
    # the keyboard and mouse (the second layer): one picture per key
    total += make_key_pack.make(a.project, a.out, a.size)
    print(f"all: {total / 1e6:.1f} MB in {a.out}")


if __name__ == "__main__":
    sys.exit(main())
