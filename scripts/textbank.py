"""textbank.py: the game's own texts in all six languages side by side, for the names our translations should use.

  python scripts/textbank.py <bank> [regex on the key or the English]      e.g. MPCable, MPToth, Menus, mpClasses
  python scripts/textbank.py                                               the banks

Read only, from CONKER_GAME_DIR or the build's game folder. What it prints is the game's text: never into git.
Layout: docs/conker-notes.md, 2026-11-18 "the text banks".
"""
import io
import os
import re
import struct
import sys

LANGS = ('English', 'German', 'French', 'Spanish', 'Italian', 'Japanese')
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def text_dir():
    dirs = [os.environ.get('CONKER_GAME_DIR', '')]
    cache = os.path.join(ROOT, 'build', 'CMakeCache.txt')
    if os.path.exists(cache):
        m = re.search(r'^CONKER_GAME_DIR:[A-Z]+=(.+)$', io.open(cache, encoding='utf-8', errors='replace').read(), re.M)
        if m:
            dirs.append(m.group(1).strip())
    for d in dirs:
        for sub in ('dvddata/aid/text', 'aid/text'):
            if d and os.path.isdir(os.path.join(d, sub)):
                return os.path.join(d, sub)
    sys.exit('no game folder: set CONKER_GAME_DIR')


def utf16z(b, at):
    end = at
    while b[end:end + 2] not in (b'\0\0', b''):
        end += 2
    return b[at:end].decode('utf-16le', 'replace')


def read(path):
    """{key: text} of one bank."""
    b = open(path, 'rb').read()
    d = 0x180
    bank, keys, n = struct.unpack_from('<III', b, d + 0x20)
    at = d + bank
    count = struct.unpack_from('<I', b, at + 0x20)[0]
    where = dict(struct.unpack_from('<HI', b, at + 0x24 + 6 * i) for i in range(count))
    texts = at + 0x24 + 6 * count + 6
    out = {}
    for i in range(n):
        name, v = struct.unpack_from('<II', b, d + keys + 8 * i)
        if v >> 16 in where:
            out[utf16z(b, d + name)] = utf16z(b, texts + 2 * where[v >> 16])
    return out


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    root = text_dir()
    if len(sys.argv) < 2:
        print(' '.join(sorted(os.listdir(os.path.join(root, 'English')))))
        return
    rx = re.compile(sys.argv[2], re.I) if len(sys.argv) > 2 else None
    banks = {}
    for lang in LANGS:
        p = os.path.join(root, lang, sys.argv[1], 'default.bin')
        banks[lang] = read(p) if os.path.exists(p) else {}
    for key, en in banks['English'].items():
        if not rx or rx.search(key) or rx.search(en):
            print(key)
            for lang in LANGS:
                print('   %s: %s' % (lang[:2], banks[lang].get(key, '-').replace('\n', ' ')))


if __name__ == '__main__':
    main()
