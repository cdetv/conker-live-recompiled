"""The official maps' package before it ships (to-do 444; package_release.ps1, package_linux.sh): maps/mp.berri must hold
every maps/*.berrimp of this checkout byte for byte, its berri.json of this VERSION, and nothing else. Refuses an older
build's package (a map changed or added since) and anything that isn't a map.

  python scripts/check_mp_berri.py <mp.berri>      prints the maps, exit 0; else says what is wrong, exit 1
"""
import json
import sys
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    want = {p.name: p.read_bytes() for p in sorted((REPO / 'maps').glob('*.berrimp'))}
    version = (REPO / 'VERSION').read_text(encoding='utf-8').split('\n')[0].strip()
    wrong = []
    try:
        with zipfile.ZipFile(sys.argv[1]) as z:
            have = {n: z.read(n) for n in z.namelist()}
        info = json.loads(have.pop('berri.json', b'{}'))
    except (OSError, ValueError, zipfile.BadZipFile) as e:
        print('mp.berri: can\'t be read: %s' % e)
        return 1
    if not want:
        wrong.append('no .berrimp in maps/')
    if info.get('kinds') != 'maps' or info.get('version') != version or info.get('files') != len(want):
        wrong.append('berri.json says kinds %s, version %s, files %s; it should be maps, %s, %d'
                     % (info.get('kinds'), info.get('version'), info.get('files'), version, len(want)))
    for n in sorted(want.keys() | have.keys()):
        if n not in have:
            wrong.append('%s is missing' % n)
        elif n not in want:
            wrong.append('%s does not belong in it' % n)
        elif want[n] != have[n]:
            wrong.append('%s is not the one in maps/' % n)
    for w in wrong:
        print('mp.berri: %s' % w)
    if wrong:
        print('Build again (the target mp_berri), then package.')
        return 1
    print('mp.berri: %s' % ', '.join('%s (%.0f KB)' % (n, len(d) / 1024) for n, d in want.items()))
    return 0


if __name__ == '__main__':
    sys.exit(main())
