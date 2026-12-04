"""The largest PNG picture inside a .ico file, written as a .png (the AppImage's icon, to-do 346).

    python3 scripts/ico_png.py art/launcher.ico <out.png>

Our .ico files (scripts/make_art.py) hold PNG frames, the biggest 256x256; nothing is redrawn or converted.
"""
import struct
import sys


def main():
    src, out = sys.argv[1], sys.argv[2]
    with open(src, 'rb') as f:
        data = f.read()
    reserved, kind, count = struct.unpack('<HHH', data[:6])
    if reserved != 0 or kind != 1 or count == 0:
        sys.exit(f'{src}: not an icon file')
    best = None
    for i in range(count):
        w, h, _, _, _, _, size, off = struct.unpack('<BBBBHHII', data[6 + 16 * i:22 + 16 * i])
        w, h = w or 256, h or 256
        frame = data[off:off + size]
        if frame[:8] == b'\x89PNG\r\n\x1a\n' and (best is None or w * h > best[0] * best[1]):
            best = (w, h, frame)
    if best is None:
        sys.exit(f'{src}: no PNG picture inside')
    with open(out, 'wb') as f:
        f.write(best[2])
    print(f'{out}: {best[0]}x{best[1]} from {src}')


if __name__ == '__main__':
    main()
