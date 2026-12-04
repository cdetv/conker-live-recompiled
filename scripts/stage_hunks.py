"""Stage only the hunks of one file whose changed lines contain one of the given words (a shared checkout:
several sessions / agents edit the same file; docs/architecture.md gotcha "Several agents in one checkout").
  .venv\\Scripts\\python scripts\\stage_hunks.py <file> word1 [word2 ...]
  .venv\\Scripts\\python scripts\\stage_hunks.py --not <file> word1 ...   (the hunks WITHOUT any of the words)
Prints keep / skip per hunk. Bytes throughout: text mode on Windows would turn the patch's LF into CRLF.
Two features in ONE hunk (adjacent lines) can't be split this way: stage that file by hand.
"""
import subprocess
import sys

args = sys.argv[1:]
invert = args[0] == '--not'          # stage the hunks WITHOUT any of the words
if invert:
    args = args[1:]
path, words = args[0], [w.encode('utf-8') for w in args[1:]]
diff = subprocess.run(['git', 'diff', '-U3', '--', path], capture_output=True, check=True).stdout
lines = diff.splitlines(keepends=True)
head, hunks, cur = [], [], None
for ln in lines:
    if ln.startswith(b'@@'):
        cur = [ln]
        hunks.append(cur)
    elif cur is None:
        head.append(ln)
    else:
        cur.append(ln)
keep = []
for h in hunks:
    changed = b''.join(l for l in h[1:] if l[:1] in (b'+', b'-'))
    tag = 'keep' if any(w in changed for w in words) != invert else 'skip'
    if tag == 'keep':
        keep.append(h)
    print(tag, h[0].decode('utf-8', 'replace').strip())
if not keep:
    sys.exit('nothing to stage')
patch = b''.join(head) + b''.join(b''.join(h) for h in keep)
subprocess.run(['git', 'apply', '--cached', '--recount', '-'], input=patch, check=True)
print('staged', len(keep), 'of', len(hunks))
