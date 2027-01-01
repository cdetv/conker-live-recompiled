#!/usr/bin/env bash
# The native Linux tarball (N3.13, r5-linux-n3-plan.md 2.8 "tarball first"; SPEC 9.8), from a Linux build in WSL.
#
#   scripts/package_linux.sh [-b BUILD] [-o OUT] [-l LAUNCHER_WORK | -L] [-t TEXTURES] [-c CHEAT_WORDS]
#                            [-V VKD3D_SRC] [-D DXVK_SRC]
#
#   -b DIR   the game build (default ~/conker/nbuild/game_dxvk: the GPU renderer on DXVK-native + vkd3d-shader;
#            a build without it ships the CPU renderer only)
#   -o DIR   where the .tar.gz goes (default <repo>/_work/release/linux/<version>). The folder it is made from is
#            staged on a Linux file system, ${XDG_CACHE_HOME:-~/.cache}/conker-lr-recomp-pkg/<version> (WSL's
#            /mnt/<drive> keeps no file modes), and stays there to look at.
#   -l DIR   a launcher published earlier, in _work/nl/s9/n312_build.sh's layout (~/conker/n312):
#            DIR/pub/conker-launcher and DIR/src/launcher/obj/project.assets.json. Default: publish it now (dotnet
#            publish -r linux-x64: one self-contained file, as N3.12) from a copy of the repo's launcher/, VERSION
#            and art/ in the staging folder, never in the repo's own launcher/bin, obj (Windows' restore).
#            The .NET SDK: dotnet from PATH, else ~/.dotnet/dotnet.
#   -L       no launcher (the game only)
#   -t DIR   the title logo (textures/*.png; default <repo>/build/Release/textures, the Windows build's)
#   -c FILE  the cheat words, shipped as textures/fire_imps.journal as in the Windows zip (default
#            <repo>/_work/research/cheat_words_release.txt; left out with a warning when missing)
#   -V DIR   the vkd3d source tree libvkd3d-shader.so.1 was built in (default: the newest ~/conker/src/vkd3d-*/):
#            its licence files, version, source link and configure line go into the notices
#   -D DIR   a DXVK source checkout of the shipped version, with its submodules (git clone --recursive at the
#            tag), for DXVK's licence texts. Without it the notices say they are missing: not for a release.
#
# The shape of the Windows zip: conker (RUNPATH $ORIGIN/lib: no wrapper script needed, a Steam shortcut can point
# at it), conker-launcher, lib/ with libSDL3.so.0, libxemu_apu.so (LGPL: a replaceable .so, as xemu_apu.dll), and
# with the GPU renderer libdxvk_d3d11.so.0, libdxvk_dxgi.so.0, libvkd3d-shader.so.1 (unmodified upstream builds);
# run_native.sh; lang/; maps/ (mp.berri, the official multiplayer maps); textures/ (our title logo, the cheat words); README.txt (release/README_LINUX.txt with the
# Windows README.txt's game sections), LICENSE.txt, THIRD_PARTY_NOTICES.txt (make_notices.py --linux),
# DEBUG_MODE.txt, TEXTURE_PACKS.txt; licenses/ (SDL3's, vkd3d's own files); SHA256SUMS. userdata/ and game/ are
# made by the game and the launcher. The launcher's updater (launcher/Services/Updater.cs) takes this tarball:
# one top folder conker-lr-recomp-linux-x64-<version>/, regular files only, conker, lib/libxemu_apu.so and
# conker-launcher in it. Never game material: only our build, our own text and pictures, and the libraries.
#
# A release tarball (native Linux = 1.0.0) is made on the Ubuntu 22.04 WSL distro (r5 2.8: glibc 2.35 at most; a
# build on the 24.04 box needs 2.38+) with -D. The script warns at the end about what keeps a package from release.
set -euo pipefail
# The repository: this script's parent folder, or CONKER_REPO (a copy of the script run from elsewhere, e.g. with
# its CR line ends taken out in WSL). Its submodules must be git checkouts (make_notices.py reads their versions).
REPO=${CONKER_REPO:-$(cd "$(dirname "$0")/.." && pwd)}
BUILD=$HOME/conker/nbuild/game_dxvk
OUT=""
LWORK=""
NO_LAUNCHER=no
TEXTURES=""
CHEATS=""
VKD3D_SRC=""
DXVK_SRC=""
while getopts "b:o:l:Lt:c:V:D:h" o; do
    case $o in
        b) BUILD=$OPTARG ;; o) OUT=$OPTARG ;; l) LWORK=$OPTARG ;; L) NO_LAUNCHER=yes ;;
        t) TEXTURES=$OPTARG ;; c) CHEATS=$OPTARG ;; V) VKD3D_SRC=$OPTARG ;; D) DXVK_SRC=$OPTARG ;;
        *) sed -n '2,38p' "$0"; exit 2 ;;
    esac
done
die() { echo "package_linux.sh: $*" >&2; exit 1; }
VER=$(head -1 "$REPO/VERSION" | tr -d '\r \n')
OUT=${OUT:-$REPO/_work/release/linux/$VER}
TEXTURES=${TEXTURES:-$REPO/build/Release/textures}
CHEATS=${CHEATS:-$REPO/_work/research/cheat_words_release.txt}
STAGE=${XDG_CACHE_HOME:-$HOME/.cache}/conker-lr-recomp-pkg/$VER
NAME=conker-lr-recomp-linux-x64-$VER
P=$STAGE/$NAME
[ -x "$BUILD/conker" ] || die "no game build at $BUILD/conker"
command -v python3 > /dev/null || die "python3 is needed (make_notices.py)"
WARN=()

# ── the launcher: published here unless -l / -L ──
LPUB=""; ASSETS=""
if [ "$NO_LAUNCHER" = no ]; then
    if [ -z "$LWORK" ]; then
        LWORK=$STAGE/launcher
        DOTNET=$(command -v dotnet || echo "$HOME/.dotnet/dotnet")
        [ -x "$DOTNET" ] || die "no .NET SDK (dotnet) to publish the launcher: install it, or pass -l DIR or -L"
        [ -f "$REPO/art/launcher.ico" ] && [ -f "$REPO/art/logo.png" ] \
            || die "art/launcher.ico or art/logo.png missing in $REPO (scripts/make_art.py on Windows)"
        rm -rf "$LWORK"; mkdir -p "$LWORK/src"
        tar -C "$REPO" --exclude=launcher/bin --exclude=launcher/obj -cf - launcher VERSION art | tar -C "$LWORK/src" -xf -
        echo "publishing the launcher (linux-x64, log $LWORK/publish.log)"
        if ! DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1 DOTNET_ROOT=$(dirname "$(readlink -f "$DOTNET")") \
             nice "$DOTNET" publish "$LWORK/src/launcher" -c Release -r linux-x64 -o "$LWORK/pub" --nologo \
             > "$LWORK/publish.log" 2>&1; then
            tail -20 "$LWORK/publish.log"; die "dotnet publish failed (log $LWORK/publish.log)"
        fi
    fi
    LPUB=$LWORK/pub/conker-launcher
    ASSETS=$LWORK/src/launcher/obj/project.assets.json
    [ -x "$LPUB" ] || die "no published launcher at $LPUB"
    [ -f "$ASSETS" ] || die "no $ASSETS (the launcher's linux-x64 restore, for its notices)"
    grep -q '"net10.0/linux-x64"' "$ASSETS" || die "$ASSETS is not a linux-x64 restore"
    extra=$(cd "$LWORK/pub" && find . -type f ! -name conker-launcher ! -name '*.pdb' ! -name '*.dbg' | sort)
    [ -z "$extra" ] || die "the launcher publish has more than one file (not self-contained single-file?): $extra"
fi

# ── the game and its libraries ──
rm -rf "$P" "$STAGE/$NAME.tar.gz"
mkdir -p "$P/lib" "$P/lang" "$P/maps" "$P/textures" "$P/licenses"
cp "$BUILD/conker" "$P/conker"
strip --strip-unneeded "$P/conker" 2>/dev/null || true
# The release RUNPATH is $ORIGIN/lib alone. The build's own binary also names the build box's folders (CMake adds the
# linked libraries' folders, so dev runs find DXVK, vkd3d and SDL3 where they were built): only the copy here is
# rewritten, with CMake's file(RPATH_SET) (CMake 3.21+, no other tool).
printf 'file(RPATH_SET FILE "%s" NEW_RPATH "$ORIGIN/lib")\n' "$P/conker" > "$STAGE/rpath.cmake"
cmake -P "$STAGE/rpath.cmake" || die "could not set conker's RUNPATH (CMake 3.21+ needed: $(cmake --version | head -1))"
rm -f "$STAGE/rpath.cmake"
cp -L "$BUILD/SDL/libSDL3.so.0" "$P/lib/"
cp "$BUILD/libxemu_apu.so" "$P/lib/"
GPU=no; DXVK_LIB=""; VKD3D_SO=""
NEEDS=$(objdump -p "$BUILD/conker" | awk '/NEEDED/ {print $2}')
for l in libdxvk_d3d11.so.0 libdxvk_dxgi.so.0 libvkd3d-shader.so.1; do
    if echo "$NEEDS" | grep -qx "$l"; then
        src=$(ldd "$BUILD/conker" | awk -v l="$l" '$1 == l {print $3}')
        [ -f "$src" ] || die "$l: not found for $BUILD/conker"
        cp -L "$src" "$P/lib/$l"   # unmodified: never stripped or patched (the notices say so)
        GPU=yes
        case $l in libdxvk_d3d11*) DXVK_LIB=$(dirname "$src") ;; libvkd3d-shader*) VKD3D_SO=$P/lib/$l ;; esac
    fi
done
[ -n "$LPUB" ] && cp "$LPUB" "$P/conker-launcher"
tr -d '\r' < "$REPO/scripts/run_native.sh" > "$P/run_native.sh"
chmod 755 "$P/conker" "$P/run_native.sh"
[ -n "$LPUB" ] && chmod 755 "$P/conker-launcher"
for f in "$REPO"/lang/*.txt; do tr -d '\r' < "$f" > "$P/lang/$(basename "$f")"; done

# The official multiplayer maps (to-do 444), as the Windows zip has them: the build's package, checked against maps/.
[ -f "$BUILD/maps/mp.berri" ] || die "no $BUILD/maps/mp.berri (the build target mp_berri)"
python3 "$REPO/scripts/check_mp_berri.py" "$BUILD/maps/mp.berri" || die "$BUILD/maps/mp.berri is not this checkout's maps"
cp "$BUILD/maps/mp.berri" "$P/maps/mp.berri"

# The title logo and the cheat words, as the Windows zip has them.
n=0
for f in "$TEXTURES"/*.png; do [ -f "$f" ] && cp "$f" "$P/textures/" && n=$((n + 1)); done
# The button sets per controller (to-do 292), one package (scripts/make_berri.py; package_release.ps1 makes it).
# The context pads are a download, never in the package.
if [ -f "$TEXTURES/buttons.berri" ]; then cp "$TEXTURES/buttons.berri" "$P/textures/"
else WARN+=("no button sets at $TEXTURES/buttons.berri (make_berri.py from textures/prompts)"); fi
[ "$n" -gt 0 ] || WARN+=("no title logo in $TEXTURES (pass -t <the Windows build's build/Release/textures>)")
if [ -f "$CHEATS" ]; then tr -d '\r' < "$CHEATS" > "$P/textures/fire_imps.journal"
else WARN+=("no cheat words at $CHEATS (textures/fire_imps.journal left out; -c FILE)"); fi

# The newest glibc symbol the binaries need (the README says it).
glibc=$(objdump -T "$P/conker" "$P"/lib/*.so* ${LPUB:+"$P/conker-launcher"} 2>/dev/null \
        | grep -oE 'GLIBC_[0-9.]+' | sed 's/GLIBC_//' | sort -u -V | tail -1)
built_on=$( (. /etc/os-release && echo "$PRETTY_NAME") 2>/dev/null || uname -sr)

# ── notices and licence files ──
for f in LICENSE.txt; do tr -d '\r' < "$REPO/$f" > "$P/$f"; done
tr -d '\r' < "$REPO/third_party/SDL/LICENSE.txt" > "$P/licenses/SDL3.txt"
NOTICES=(--linux --out "$P/THIRD_PARTY_NOTICES.txt")
if [ -n "$LPUB" ]; then NOTICES+=(--assets "$ASSETS"); else NOTICES+=(--no-launcher); fi
if [ "$GPU" = yes ]; then
    [ -n "$DXVK_LIB" ] && [ -n "$VKD3D_SO" ] || die "the GPU build needs both DXVK and vkd3d-shader"
    if [ -z "$VKD3D_SRC" ]; then
        VKD3D_SRC=$(ls -d "$HOME"/conker/src/vkd3d-*/ 2>/dev/null | sort -V | tail -1 || true)
        VKD3D_SRC=${VKD3D_SRC%/}
    fi
    [ -f "$VKD3D_SRC/config.log" ] || die "no vkd3d source tree with config.log at '$VKD3D_SRC' (-V DIR)"
    # The source link must name the shipped library's source: compare its version string with the tree's.
    have=$(grep -aom1 -E 'vkd3d-shader [0-9][0-9.]*[0-9]' "$VKD3D_SO" || true)
    want=$(grep -om1 -E 'created by vkd3d configure [0-9][0-9.]*[0-9]' "$VKD3D_SRC/config.log" | awk '{print $NF}')
    [ "$have" = "vkd3d-shader $want" ] || die "lib/libvkd3d-shader.so.1 says '$have', $VKD3D_SRC is vkd3d $want"
    mkdir -p "$P/licenses/vkd3d"
    for f in LICENSE COPYING AUTHORS; do cp "$VKD3D_SRC/$f" "$P/licenses/vkd3d/$f"; done
    NOTICES+=(--dxvk-lib "$DXVK_LIB" --vkd3d-src "$VKD3D_SRC")
    if [ -n "$DXVK_SRC" ]; then
        [ -f "$DXVK_SRC/LICENSE" ] || die "no LICENSE in the DXVK checkout $DXVK_SRC"
        mkdir -p "$P/licenses/dxvk"; cp "$DXVK_SRC/LICENSE" "$P/licenses/dxvk/LICENSE"
        NOTICES+=(--dxvk-src "$DXVK_SRC")
    else
        WARN+=("DXVK's licence texts missing from THIRD_PARTY_NOTICES.txt (no -D: a DXVK source checkout)")
    fi
fi
python3 "$REPO/scripts/make_notices.py" "${NOTICES[@]}" > /dev/null

# ── README.txt: release/README_LINUX.txt, its {{README.txt: A, B, ...}} line replaced by those sections of the
# Windows README.txt (each a title line underlined with dashes, up to the next one), @GLIBC@ / @BUILT_ON@ filled ──
tr -d '\r' < "$REPO/README.txt" > "$STAGE/README.windows.txt"
tr -d '\r' < "$REPO/release/README_LINUX.txt" > "$STAGE/README.linux.txt"
awk -v linux="$STAGE/README.linux.txt" -v glibc="$glibc" -v built="$built_on" '
    { line[NR] = $0 }
    END {
        for (i = 1; i < NR; i++)
            if (line[i] != "" && line[i + 1] ~ /^-+$/ && length(line[i + 1]) == length(line[i])) head[++h] = i
        head[h + 1] = NR + 1
        for (k = 1; k <= h; k++) { start[line[head[k]]] = head[k]; stop[line[head[k]]] = head[k + 1] - 1 }
        while ((getline l < linux) > 0) {
            if (l ~ /^[{][{]README[.]txt: .*[}][}]$/) {
                m = split(substr(l, 15, length(l) - 16), want, ", ")
                for (j = 1; j <= m; j++) {
                    if (!(want[j] in start)) { print "README.txt has no section " want[j] > "/dev/stderr"; exit 1 }
                    e = stop[want[j]]
                    while (e > start[want[j]] && line[e] == "") e--
                    for (x = start[want[j]]; x <= e; x++) print line[x]
                    if (j < m) { print ""; print "" }
                }
                continue
            }
            gsub(/@GLIBC@/, glibc, l); gsub(/@BUILT_ON@/, built, l)
            print l
        }
    }' "$STAGE/README.windows.txt" > "$P/README.txt"
rm -f "$STAGE/README.windows.txt" "$STAGE/README.linux.txt"
# The two guides the README points at, as the Windows zip has them (Markdown read as plain text).
tr -d '\r' < "$REPO/release/DEBUG_MODE.md" > "$P/DEBUG_MODE.txt"
tr -d '\r' < "$REPO/release/TEXTURE_PACKS.md" > "$P/TEXTURE_PACKS.txt"

# ── modes: 644, the programs and libraries 755 (files copied from /mnt/<drive> come 755) ──
find "$P" -type d -exec chmod 755 {} +
find "$P" -type f -exec chmod 644 {} +
chmod 755 "$P/conker" "$P/run_native.sh" "$P"/lib/*.so*
[ -n "$LPUB" ] && chmod 755 "$P/conker-launcher"

# ── checks: modes kept, what the loader finds from the folder itself ($ORIGIN/lib first in conker's RUNPATH) ──
[ "$(stat -c %a "$P/conker")" = 755 ] && [ "$(stat -c %a "$P/README.txt")" = 644 ] \
    || die "file modes not kept in $STAGE (a file system without Unix modes?): set XDG_CACHE_HOME elsewhere"
missing=$(cd "$P" && ldd ./conker | grep -c 'not found' || true)
# ldd names them $P/./lib/<name> ($ORIGIN = the folder as given).
from_lib=$(cd "$P" && ldd ./conker | awk -v p="$P/" '$2 == "=>" && index($3, p) == 1 && $3 ~ /[/]lib[/][^/]+$/' | wc -l)
want_lib=$(ls "$P/lib" | grep -vc '^libxemu_apu' || true)
[ "$missing" -eq 0 ] || die "$missing libraries not found for conker"
[ "$from_lib" -eq "$want_lib" ] || WARN+=("only $from_lib of the $want_lib libraries conker links come from lib/")
# conker's RUNPATH: $ORIGIN/lib alone (set above; the build box's folders never ship).
runpath=$(objdump -p "$P/conker" | awk '/RUNPATH|RPATH/ {print $2}')
[ "$runpath" = '$ORIGIN/lib' ] || die "conker's RUNPATH is '$runpath', not \$ORIGIN/lib"
for f in run_native.sh README.txt THIRD_PARTY_NOTICES.txt DEBUG_MODE.txt TEXTURE_PACKS.txt; do
    if grep -q $'\r' "$P/$f"; then die "$f has CR line ends"; fi
done

( cd "$P" && find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS )
tar -C "$STAGE" --sort=name --owner=0 --group=0 --numeric-owner -czf "$STAGE/$NAME.tar.gz" "$NAME"
mkdir -p "$OUT"
cp "$STAGE/$NAME.tar.gz" "$OUT/"
echo "== $OUT/$NAME.tar.gz ($(du -h "$OUT/$NAME.tar.gz" | cut -f1)); GPU renderer: $GPU; launcher: $([ -n "$LPUB" ] && echo yes || echo no)"
echo "   staged in $P"
echo "   libraries from lib/: $from_lib of $want_lib, not found: $missing; needs glibc $glibc or newer (built on $built_on)"
# The release floor: Ubuntu 22.04's glibc 2.35 (Debian 12, SteamOS, Fedora and Arch are newer).
if [ "$(printf '%s\n' "$glibc" 2.35 | sort -V | tail -1)" != 2.35 ]; then
    WARN+=("NOT for release: needs glibc $glibc (built on $built_on); the release build is Ubuntu 22.04 (glibc 2.35)")
fi
for w in "${WARN[@]}"; do echo "   WARNING: $w"; done
