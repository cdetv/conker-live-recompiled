#!/usr/bin/env python3
"""To-do 406 (the name filter): turns the plain word list into the hashed table src/name_filter.c holds, so the
list itself is never in git (the user 2026-12-08: "Don't write the censored word list in plain text if avoidable").

The plain list lives outside git (default _work/namefilter/words.txt), one entry a line, '#' starts a comment:
    any <word>     matched anywhere in a name (after lower-casing, look-alike digits read as letters and
                   separators dropped): words no innocent name contains
    token <word>   matched only as a whole part of a name (split at separators, digits and a small letter
                   followed by a capital): short words innocent names contain ("grape", "raccoon")
    raw <text>     matched anywhere in the lower-cased name as typed (digits kept): number codes
    except <word>  an innocent word that contains an "any" word: a match inside it is left alone

Prints the C table (FNV-1a 32 of the word's bytes, its length, its kind) to paste between the markers in
src/name_filter.c, or with --write replaces it there.
  .venv\\Scripts\\python scripts\\name_filter_hash.py [--list _work\\namefilter\\words.txt] [--write]
"""
import argparse
import io
import os
import re
import sys

KINDS = {'any': 0, 'token': 1, 'raw': 2, 'except': 3}
BEGIN = '/* -- the hashed word table (scripts/name_filter_hash.py) -- */'
END = '/* -- end of the hashed word table -- */'


def fnv1a(s):
    h = 0x811C9DC5
    for b in s.encode('ascii'):
        h ^= b
        h = (h * 0x01000193) & 0xFFFFFFFF
    return h


def main():
    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ap = argparse.ArgumentParser()
    ap.add_argument('--list', default=os.path.join(repo, '_work', 'namefilter', 'words.txt'))
    ap.add_argument('--write', action='store_true')
    a = ap.parse_args()
    rows = []
    for n, line in enumerate(io.open(a.list, encoding='utf-8'), 1):
        line = line.split('#', 1)[0].strip()
        if not line:
            continue
        kind, _, word = line.partition(' ')
        word = word.strip().lower()
        if kind not in KINDS or not word or not re.fullmatch(r'[a-z0-9]+', word) or len(word) > 24:
            sys.exit('%s:%d: not "<any|token|raw|except> <letters>": %r' % (a.list, n, line))
        if kind != 'raw' and not word.isalpha():
            sys.exit('%s:%d: only "raw" entries may hold digits: %r' % (a.list, n, line))
        rows.append((fnv1a(word), len(word), KINDS[kind]))
    rows.sort()
    out = [BEGIN, 'static const NfWord k_words[] = {']
    for i in range(0, len(rows), 4):
        out.append('    ' + ' '.join('{ 0x%08Xu, %2d, %d },' % r for r in rows[i:i + 4]))
    out += ['};', END]
    text = '\n'.join(out)
    if not a.write:
        print(text)
        print('%d entries' % len(rows), file=sys.stderr)
        return
    path = os.path.join(repo, 'src', 'name_filter.c')
    src = io.open(path, encoding='utf-8', newline='').read()
    nl = '\r\n' if '\r\n' in src else '\n'
    i, j = src.find(BEGIN), src.find(END)
    if i < 0 or j < 0:
        sys.exit('markers not found in ' + path)
    src = src[:i] + text.replace('\n', nl) + src[j + len(END):]
    io.open(path, 'w', encoding='utf-8', newline='').write(src)
    print('wrote %d entries into %s' % (len(rows), path))


if __name__ == '__main__':
    main()
