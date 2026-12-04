#!/usr/bin/env bash
# The native Linux AppImage (to-do 346, SPEC 9.8; user 2026-12-03: an AppImage beside the tarball in the release),
# made from the release tarball (scripts/package_linux.sh), so both downloads hold the same files.
#
#   scripts/package_appimage.sh -t TARBALL [-o OUT] [-T TOOLS]
#
#   -t FILE  the tarball, conker-lr-recomp-linux-x64-<version>.tar.gz
#   -o DIR   where the .AppImage goes (default: the tarball's folder)
#   -T DIR   appimagetool-x86_64.AppImage and runtime-x86_64 (default ~/conker/tools/appimage, where
#            scripts/linux/appimage_tools22.sh puts them, pinned and checked). Nothing is downloaded here: the
#            runtime is given as a file (--runtime-file), and it must be the pinned one.
#
# The AppDir: the tarball's files without run_native.sh and SHA256SUMS (the tarball's own), plus AppRun
# (release/appimage/AppRun: the data folder beside the .AppImage, the launcher, then a wait while the game runs),
# the .desktop entry, the icon (art/launcher.ico's 256x256 picture) as conker-lr-recomp.png and .DirIcon, and
# licenses/appimage-runtime/ (release/appimage/licenses/: the licence texts of the runtime's libraries; the notices'
# PART 3, which the tarball's THIRD_PARTY_NOTICES.txt already has). The file: conker-lr-recomp-linux-x64.AppImage,
# no version in its name: the launcher's updater keeps the player's file name, so a Steam shortcut still finds it.
# Checks after: the file starts with the pinned runtime, and --appimage-extract (no FUSE needed) gives back the
# AppDir's files byte for byte, with their modes.
REPO=${CONKER_REPO:-$(cd "$(dirname "$0")/.." && pwd)}
TGZ=""
OUT=""
TOOLS=$HOME/conker/tools/appimage
while getopts "t:o:T:h" o; do
    case $o in
        t) TGZ=$OPTARG ;; o) OUT=$OPTARG ;; T) TOOLS=$OPTARG ;;
        *) sed -n '2,22p' "$0"; exit 2 ;;
    esac
done
die() { echo "package_appimage.sh: $*" >&2; exit 1; }
RT_SHA=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d    # type2-runtime 20251108
TOOL=$TOOLS/appimagetool-x86_64.AppImage
RT=$TOOLS/runtime-x86_64
[ -f "$TGZ" ] || die "no tarball: -t FILE"
[ -x "$TOOL" ] && [ -f "$RT" ] || die "no appimagetool / runtime in $TOOLS (scripts/linux/appimage_tools22.sh)"
echo "$RT_SHA  $RT" | sha256sum -c --quiet - || die "$RT is not the pinned runtime (type2-runtime 20251108)"
command -v python3 > /dev/null || die "python3 is needed (scripts/ico_png.py)"
NAME=$(basename "$TGZ" .tar.gz)                 # conker-lr-recomp-linux-x64-<version>
VER=${NAME##*-}
OUT=${OUT:-$(cd "$(dirname "$TGZ")" && pwd)}
STAGE=${XDG_CACHE_HOME:-$HOME/.cache}/conker-lr-recomp-pkg/$VER/appimage
A=$STAGE/AppDir
FILE=conker-lr-recomp-linux-x64.AppImage

# ── the AppDir: the tarball's files and ours ──
rm -rf "$STAGE"; mkdir -p "$STAGE"
tar -C "$STAGE" -xzf "$TGZ" || die "couldn't unpack $TGZ"
[ -d "$STAGE/$NAME" ] || die "$TGZ has no $NAME/ folder"
mv "$STAGE/$NAME" "$A"
[ -x "$A/conker" ] && [ -x "$A/conker-launcher" ] || die "the tarball has no conker or conker-launcher"
grep -q '^PART 3: the AppImage runtime' "$A/THIRD_PARTY_NOTICES.txt" \
    || die "the tarball's THIRD_PARTY_NOTICES.txt has no AppImage runtime part (a tarball from before to-do 346)"
rm -f "$A/run_native.sh" "$A/SHA256SUMS"
tr -d '\r' < "$REPO/release/appimage/AppRun" > "$A/AppRun"
tr -d '\r' < "$REPO/release/appimage/conker-lr-recomp.desktop" > "$A/conker-lr-recomp.desktop"
python3 "$REPO/scripts/ico_png.py" "$REPO/art/launcher.ico" "$A/conker-lr-recomp.png" > /dev/null \
    || die "no icon from art/launcher.ico"
cp "$A/conker-lr-recomp.png" "$A/.DirIcon"
mkdir -p "$A/licenses/appimage-runtime"
for f in "$REPO"/release/appimage/licenses/*; do
    tr -d '\r' < "$f" > "$A/licenses/appimage-runtime/$(basename "$f")"
done
find "$A" -type d -exec chmod 755 {} +
chmod 755 "$A/AppRun"
chmod 644 "$A/conker-lr-recomp.desktop" "$A/conker-lr-recomp.png" "$A/.DirIcon" "$A"/licenses/appimage-runtime/*
for f in AppRun conker-lr-recomp.desktop; do
    if grep -q $'\r' "$A/$f"; then die "$f has CR line ends"; fi
done

# ── the AppImage: appimagetool unpacks itself (no FUSE needed), the pinned runtime as a file ──
mkdir -p "$OUT"
rm -f "$OUT/$FILE"
if ! APPIMAGE_EXTRACT_AND_RUN=1 ARCH=x86_64 VERSION=$VER nice "$TOOL" --no-appstream --runtime-file "$RT" \
        "$A" "$OUT/$FILE" > "$STAGE/appimagetool.log" 2>&1; then
    tail -20 "$STAGE/appimagetool.log"; die "appimagetool failed (log $STAGE/appimagetool.log)"
fi
F=$OUT/$FILE
[ -x "$F" ] || die "no $F"

# ── checks ──
rt_size=$(stat -c %s "$RT")
offset=$("$F" --appimage-offset 2> /dev/null)
[ "$offset" = "$rt_size" ] || die "the image starts at $offset, the runtime is $rt_size bytes"
# appimagetool fills the runtime's own reserved sections (its update and signature fields): count what differs.
differ=$(cmp -l <(head -c "$rt_size" "$F") "$RT" | wc -l)
X=$STAGE/extract
rm -rf "$X"; mkdir -p "$X"
(cd "$X" && "$F" --appimage-extract > /dev/null 2>&1) || die "--appimage-extract failed"
diff -r --no-dereference "$A" "$X/squashfs-root" > "$STAGE/extract.diff" 2>&1 \
    || { head -20 "$STAGE/extract.diff"; die "the extracted files differ from the AppDir"; }
modes_a=$(cd "$A" && find . -printf '%m %p\n' | sort)
modes_x=$(cd "$X/squashfs-root" && find . -printf '%m %p\n' | sort)
[ "$modes_a" = "$modes_x" ] || die "the extracted files' modes differ from the AppDir's"
rm -rf "$X"
comp=$(grep -oiE '(compression|comp)[^,]*(zstd|gzip|xz|lzo|lz4)' "$STAGE/appimagetool.log" | head -1)
echo "== $F ($(du -h "$F" | cut -f1), $(stat -c %s "$F") bytes)"
echo "   sha256 $(sha256sum "$F" | cut -d' ' -f1)"
echo "   from $TGZ; staged in $A"
echo "   runtime: type2-runtime 20251108, $rt_size bytes ($differ bytes filled in by appimagetool)${comp:+; $comp}"
echo "   --appimage-extract: $(cd "$A" && find . -type f | wc -l) files, the same bytes and modes as the AppDir"
