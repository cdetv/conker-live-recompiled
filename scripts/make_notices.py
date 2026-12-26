r"""Write THIRD_PARTY_NOTICES.txt (repo root) for the release zip (SPEC 9.5).

Every licence text is copied from the file its project ships (the submodules,
the toolkit's LICENSES\ folder, the NuGet package cache), so the notices are
exact and follow a version change: rerun this after moving a submodule or a
NuGet package, and commit the result. Packages whose NuGet entry gives only
the expression "MIT" get the standard MIT text with the copyright line from
their .nuspec.

Covers what the zip ships: conker.exe and xemu_apu.dll (toolkit, xemu APU,
Dear ImGui, SDL3 + HIDAPI, the picture filters, GamepadMotionHelpers, the
package reader's extraction, the Frying Pan, the Milk Fix and Free Swing after
Txukie's MIT code, the Full DSP sound effects and the ambient occlusion
after yacineolivier-maker's MIT code) and conker-launcher.exe (the
.NET runtime, Avalonia and what it pulls in, CommunityToolkit.Mvvm,
SharpCompress). Build-only packages (ILLink, Avalonia.BuildServices) and tools
that never ship (capstone, Ghidra, xemu itself) are credits, not notices.

Usage: .venv\Scripts\python scripts\make_notices.py
Needs the submodules checked out and the launcher restored once
(launcher\obj\project.assets.json, %USERPROFILE%\.nuget\packages).

Native Linux (SPEC 9.8; scripts/package_linux.sh runs it in WSL, nothing is
committed): --linux writes the tarball's notices instead, LF line ends:
  python3 scripts/make_notices.py --linux --out <file>
      [--assets <launcher obj/project.assets.json of a linux-x64 restore> | --no-launcher]
      [--dxvk-lib <dxvk-native usr/lib> [--dxvk-src <DXVK source checkout>]]
      [--vkd3d-src <the vkd3d source tree libvkd3d-shader was built in>]
It adds what the tarball ships and the zip doesn't: SDL3 as the shared
lib/libSDL3.so.0 with its Linux parts' notices (Appendix E), DXVK-native
(zlib/libpng; unmodified prebuilt .so files), vkd3d-shader (LGPL-2.1+;
unmodified, built from the release tarball: version, source link and configure
line read from its tree) and a note on the LGPL libraries in lib/; the
launcher's linux-x64 packages replace the Windows ones (no ANGLE). DXVK's own
licence texts come from a DXVK source checkout (--dxvk-src): its prebuilt
package holds none; without one the section says the text is missing.
Both Linux downloads share the file: PART 3 is the AppImage's runtime and the
libraries linked into it (to-do 346; marked as the .AppImage's only), from the
licence texts in release/appimage/licenses/.
"""
import argparse
import glob
import json
import os
import re
import subprocess
import sys
import textwrap
import xml.etree.ElementTree as ET

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NUGET = os.path.join(os.path.expanduser('~'), '.nuget', 'packages')
OUT = os.path.join(REPO, 'THIRD_PARTY_NOTICES.txt')

MIT = """Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE."""

INTRO = """Conker: Live & Recompiled - third-party notices
==============================================

Conker: Live & Recompiled is built from its own code (MIT, see LICENSE.txt)
and the work of the projects below. Each is listed with what it is used for,
where it comes from and its licence text; the longer notice files that come
with some of them are the appendices at the end. Thank you to everyone who
made them.

No game content is included. Conker: Live & Reloaded, Conker and Xbox are
trademarks of Microsoft Corporation / Rare Ltd. This project is not affiliated
with or endorsed by Microsoft or Rare. Players use their own copy of the game.
"""

CREDITS = """Credits for knowledge used (no code from these is included)
-----------------------------------------------------------

  - xemu (https://github.com/xemu-project/xemu): besides the APU code above,
    the reference for how the Xbox hardware behaves, used to check this port
    frame by frame against the real game.
  - Cxbx-Reloaded and xboxdevwiki: hardware and kernel facts (register
    offsets, kernel export ordinals, structure layouts).
  - codepdbh/xboxrecomp-conker: an earlier attempt at recompiling Conker with
    xboxrecomp, a useful map of the road.
  - The "Conker Xbox 60fps + Widescreen" patch by picardsfish (ModDB): where
    the game keeps its frame-rate and screen settings.
  - giacomozama/live-and-recompiled: another Conker recompilation, whose
    change log pointed us at frame-rate bugs (barn roof, swimming height,
    Harbour cannons).
  - XboxDev/ghidra-xbe and Ghidra (NSA): loading and studying the game's code.
  - nastys, Vaani and Theconker64: the Conker: Live & Reloaded decensor patch.
    It is not included; the launcher downloads it from their GitHub releases
    if the player asks.
"""

# Native Linux: the files compiled into the shared libSDL3.so.0 (X11 / Wayland video) whose notices are not SDL's
# own zlib text (checked 2026-12-01 against every object of the WSL build; the Windows build, gamepad parts only,
# has none of them). Their licence comment is copied from the file's top.
SDL_LINUX_FILES = [
    ('src/video/x11/edid-parse.c', 'reading the monitor\'s EDID (X11)'),
    ('src/video/x11/xsettings-client.c', 'the desktop\'s XSETTINGS (X11)'),
    ('src/events/imKStoUCS.c', 'key symbols to Unicode (X11 and Wayland)'),
]


def read(path):
    with open(path, encoding='utf-8-sig', errors='replace') as f:
        text = f.read().replace('\r\n', '\n').strip('\n')
    # A git symbolic link checked out on Windows (core.symlinks off) is a text file holding the target's path:
    # miniupnp's miniupnpc/LICENSE is "../LICENSE" (1.0.0's notices printed that line instead of the licence).
    if '\n' not in text and len(text) < 200 and not text.startswith(('Copyright', 'MIT', 'BSD')):
        target = os.path.normpath(os.path.join(os.path.dirname(path), text))
        if os.path.isfile(target) and os.path.abspath(target) != os.path.abspath(path):
            return read(target)
    return text


def git_version(path):
    try:
        out = subprocess.run(['git', '-C', path, 'describe', '--tags', '--always'],
                             capture_output=True, text=True, check=True)
    except (OSError, subprocess.CalledProcessError) as e:
        sys.exit(f'git describe failed in {path} ({e}): run this from a git checkout with its submodules')
    return out.stdout.strip()


def nuget_versions(assets_path=None):
    with open(assets_path or os.path.join(REPO, 'launcher', 'obj', 'project.assets.json'),
              encoding='utf-8') as f:
        assets = json.load(f)
    versions = {}
    for lib in assets['libraries']:
        name, ver = lib.split('/')
        versions[name.lower()] = ver
    for fw in assets['project']['frameworks'].values():
        for dep in fw.get('downloadDependencies', []):
            versions[dep['name'].lower()] = dep['version'].strip('[]').split(',')[0].strip()
    return versions


def nuspec_copyright(pkg, ver):
    path = os.path.join(NUGET, pkg, ver, pkg + '.nuspec')
    text = read(path)
    start = text.find('<copyright>')
    if start < 0:
        sys.exit(f'no <copyright> in {path}')
    line = text[start + len('<copyright>'):text.find('</copyright>')]
    line = line.replace('&amp;', '&').replace('&#169;', '(c)').replace('©', '(c)').strip()
    return line if line.lower().startswith('copyright') or line.startswith('(c)') \
        else 'Copyright (c) ' + line


def section(title, text):
    return f'{title}\n{"-" * len(title)}\n\n{text}\n'


def part(title):
    return f'\n{title}\n{"=" * len(title)}\n'


class Launcher:
    """The launcher's NuGet packages, from one restore's project.assets.json (Windows' or a linux-x64 one)."""

    def __init__(self, assets_path=None):
        self.nv = nuget_versions(assets_path)

    def pkg(self, name):
        ver = self.nv.get(name.lower())
        if not ver:
            sys.exit(f'{name} is not in launcher\\obj\\project.assets.json: restore the launcher first')
        return name.lower(), ver

    @staticmethod
    def file(p, *names):
        for n in names:
            path = os.path.join(NUGET, p[0], p[1], n)
            if os.path.exists(path):
                return read(path)
        sys.exit(f'none of {names} in {p[0]} {p[1]}')

    @staticmethod
    def mit_from_nuspec(p):
        return f'MIT License\n\n{nuspec_copyright(*p)}\n\n{MIT}'


# ── the game: sections both packages share ──

def toolkit_section(toolkit):
    return section(
        '1. xboxrecomp (the recompilation toolkit and runtime)',
        'https://github.com/sp00nznet/xboxrecomp by Ned Heller (sp00nznet) and\n'
        'contributors, used through the fork https://github.com/cdetv/xboxrecomp\n'
        f'(version {git_version(toolkit)}). It translated the game\'s code and provides\n'
        'the runtime around it: the Xbox kernel, graphics, sound and controllers.\n'
        'MIT licence:\n\n' + read(os.path.join(toolkit, 'LICENSE')))


def xemu_section(apu):
    """apu: the library's file in the package (xemu_apu.dll, lib/libxemu_apu.so)."""
    return section(
        f'2. xemu: MCPX APU sound emulation (in {apu})',
        'https://github.com/xemu-project/xemu\n'
        'The Xbox sound chip emulation, taken from xemu into the toolkit (folder\n'
        'src/apu: apu_core.c, apu_vp.c, apu_dsp.c and their headers).\n'
        'Copyright (c) 2012 espes; 2018-2019 Jannik Vogel; 2019-2025 Matt Borgerson.\n\n'
        'Licensed under the GNU Lesser General Public License, version 2.1 or (at\n'
        'your option) any later version; the full text is Appendix A. It is built\n'
        f'as its own file, {apu}, so you may replace it with one you built\n'
        'from changed source. The complete source of the library, as used here, is\n'
        'in https://github.com/cdetv/xboxrecomp (src/apu) and in this release\'s\n'
        'source at https://github.com/cdetv/conker-live-recompiled.')


def imgui_section(imgui):
    return section(
        '3. Dear ImGui (the F2/F3 menus and photo mode panel)',
        f'https://github.com/ocornut/imgui ({git_version(imgui)})\n'
        'It includes the ProggyClean and ProggyForever fonts (MIT; Copyright (c)\n'
        '2004, 2005, 2019, 2023 Tristan Grimmer; 2026 Disco Hello).\n\n'
        + read(os.path.join(imgui, 'LICENSE.txt')))


def sdl_section(sdl, title, scope, extra=''):
    return section(
        title,
        f'https://github.com/libsdl-org/SDL ({git_version(sdl)}), {scope}\n'
        'zlib licence:\n\n' + read(os.path.join(sdl, 'LICENSE.txt'))
        + '\n\nSDL includes HIDAPI (src/hidapi), used here under its BSD-style licence:\n\n'
        + read(os.path.join(sdl, 'src', 'hidapi', 'LICENSE-bsd.txt')) + extra)


def filter_and_credit_sections(lic):
    """Sections 5 to 11: the picture filters, the gyro helper and the two Conker projects we took code from."""
    return [
        section(
            '5. AMD FidelityFX CAS (sharpening)',
            'Ported to HLSL in the toolkit (src/kernel/postfx_d3d11.c).\n\n'
            + read(os.path.join(lic, 'FidelityFX-CAS.txt'))),
        section(
            '6. AMD FidelityFX Super Resolution 1.0 (FSR 1 upscaler)',
            'Included unchanged in the toolkit (third_party/fsr1).\n\n'
            + read(os.path.join(lic, 'FidelityFX-FSR.txt'))),
        section(
            '7. NVIDIA FXAA 3.11 (anti-aliasing)',
            'Included unchanged in the toolkit (third_party/fxaa).\n\n'
            + read(os.path.join(lic, 'FXAA-3.11.txt'))),
        section(
            '8. SMAA (anti-aliasing)',
            'https://github.com/iryoku/smaa, included unchanged in the toolkit\n'
            '(third_party/smaa).\n\n' + read(os.path.join(lic, 'SMAA.txt'))),
        section(
            '9. GamepadMotionHelpers (gyro aiming)',
            'https://github.com/JibbSmart/GamepadMotionHelpers, included unchanged in\n'
            'the toolkit (third_party/gamepadmotionhelpers).\n\n'
            + read(os.path.join(lic, 'GamepadMotionHelpers.txt'))),
        section(
            "10. Txukie's xboxrecomp-conker (extraction, Frying Pan, Milk Fix, Free Swing)",
            'https://github.com/Txukie/xboxrecomp-conker (commit d0edebc,\n'
            'work/conker/project/src/conker_caff.c, conker_weapon.c, conker_intro.c,\n'
            'conker_swing.c, recomp_manual.c).\n'
            "The package reader's resource extraction (src/caff.c: one model and all it\n"
            "needs written as a loose package) follows their conker_caff.c, written anew\n"
            'in this project. They worked out how a single model can be written as a\n'
            'loose file; thank you.\n'
            "Extras' Frying Pan (src/addons.c) follows their conker_weapon.c: the\n"
            "held-object name and sound-table swap. The Milk Fix's glass of milk\n"
            '(src/milk_glass.c) is their make_milk() from conker_intro.c, changed only to\n'
            'work on the carved bytes in memory, and their idea of the goblet\'s name\n'
            'letter.\n'
            "Extras' Free Swing (src/swing.c) follows their Swing Button (conker_swing.c):\n"
            'its press logic and timings (presses kept until the weapon can take them,\n'
            'the retry, the chain gap, the press life, the idle put-away) and running\n'
            "the way the stick points with the weapon out (the stick straight ahead and\n"
            "their facing hook on 0x002DEF80, recomp_manual.c), written anew in this\n"
            'project.\n'
            'MIT licence:\n\nCopyright (c) 2026 sp00nz\n\n' + MIT),
        section(
            "11. yacineolivier-maker's ConkerLR-Recomp (Full DSP, ambient occlusion)",
            'https://github.com/yacineolivier-maker/ConkerLR-Recomp (commit 2013160,\n'
            'sdk/runtime/xdk/dsp_image.cpp, src/common/rendu_shaders.h).\n'
            'Processing "Full DSP" runs the console\'s own sound effects (gain, mixer,\n'
            'filter, speaker crosstalk, the I3DL2 reverb) natively: the toolkit\'s\n'
            'src/apu/apu_fx.c is a C port of their dsp_image.cpp. Ambient occlusion\n'
            '(F2 Graphics) uses their GTAO shader and its blur, taken over to D3D11\n'
            "in the toolkit's src/kernel/ao_d3d11.c. Thank you.\n"
            'MIT licence:\n\nCopyright (c) 2026 yacineolivier-maker and the ConkerLR-Recomp '
            'contributors\n\n' + MIT),
    ]


# ── the launcher ──

def launcher_sections(ln, n, runtime, skia_native, linux):
    """The launcher's sections, numbered from n; Windows' list has ANGLE, the Linux one Avalonia's X11 parts."""
    avalonia = ln.pkg('Avalonia')
    skia = ln.pkg('SkiaSharp')
    harfbuzz = ln.pkg('HarfBuzzSharp')
    mvvm = ln.pkg('CommunityToolkit.Mvvm')
    sharpcompress = ln.pkg('SharpCompress')
    microcom = ln.pkg('MicroCom.Runtime')
    dbus = ln.pkg('Tmds.DBus.Protocol')
    out = []

    def add(title, text):
        nonlocal n
        out.append(section(f'{n}. {title}', text))
        n += 1

    add('.NET runtime',
        f'https://github.com/dotnet/runtime ({runtime[1]}), built into the launcher so\n'
        'no .NET install is needed. Its own third-party notices are Appendix B.\n\n'
        + ln.file(runtime, 'LICENSE.TXT', 'LICENSE.txt'))
    parts = ('Avalonia, Avalonia.Desktop,\nAvalonia.X11, Avalonia.FreeDesktop, Avalonia.Skia, Avalonia.HarfBuzz,\n'
             'Avalonia.Themes.Fluent and the packages they bring along.') if linux else \
        ('Avalonia, Avalonia.Desktop,\nAvalonia.Win32, Avalonia.Skia, Avalonia.HarfBuzz, Avalonia.Themes.Fluent\n'
         'and the packages they bring along.')
    add('Avalonia (the launcher\'s window and controls)',
        f'https://github.com/AvaloniaUI/Avalonia ({avalonia[1]}): {parts}\n\n' + ln.mit_from_nuspec(avalonia))
    if not linux:
        angle = ln.pkg('Avalonia.Angle.Windows.Natives')
        add('ANGLE (graphics for Avalonia, via Avalonia.Angle.Windows.Natives)',
            f'https://chromium.googlesource.com/angle/angle ({angle[1]})\n\n' + ln.file(angle, 'LICENSE'))
    add('SkiaSharp and HarfBuzzSharp (drawing and text for Avalonia)',
        f'https://github.com/mono/SkiaSharp (SkiaSharp {skia[1]}, HarfBuzzSharp {harfbuzz[1]}).\n'
        'Their native libraries contain Skia, HarfBuzz and the libraries those use;\n'
        'those notices are Appendix C.\n\n' + ln.file(skia, 'LICENSE.txt'))
    add('CommunityToolkit.Mvvm',
        f'https://github.com/CommunityToolkit/dotnet ({mvvm[1]}). Its own third-party\n'
        'notices are Appendix D.\n\n' + ln.file(mvvm, 'License.md', 'LICENSE.md'))
    add('SharpCompress (opening .zip, .7z and .rar files when importing)',
        f'https://github.com/adamhathcock/sharpcompress ({sharpcompress[1]})\n\n'
        + ln.mit_from_nuspec(sharpcompress))
    add('MicroCom.Runtime (used by Avalonia)',
        f'https://github.com/kekekeks/MicroCom ({microcom[1]})\n\n' + ln.mit_from_nuspec(microcom))
    add('Tmds.DBus.Protocol (used by Avalonia)',
        f'https://github.com/tmds/Tmds.DBus ({dbus[1]})\n\n' + ln.mit_from_nuspec(dbus))

    appendices = [
        section('Appendix B. .NET runtime third-party notices',
                ln.file(runtime, 'THIRD-PARTY-NOTICES.TXT', 'THIRD-PARTY-NOTICES.txt')),
        section('Appendix C. SkiaSharp and HarfBuzzSharp native library notices',
                ln.file(skia_native, 'THIRD-PARTY-NOTICES.txt')),
        section('Appendix D. CommunityToolkit.Mvvm third-party notices',
                ln.file(mvvm, 'ThirdPartyNotices.txt')),
    ]
    return out, appendices


def router_sections(n):
    """Online play's router libraries (1.0.0) and the .berri packages' zip reader (1.2.0), static in the game on
    Windows and Linux alike (cmake/net_router.cmake, CMakeLists.txt): sections n to n + 2."""
    miniupnp = os.path.join(REPO, 'third_party', 'miniupnp')
    natpmp = os.path.join(REPO, 'third_party', 'libnatpmp')
    miniz = os.path.join(REPO, 'third_party', 'miniz')
    return [
        section(
            f'{n}. miniupnpc (online play: the router port, UPnP)',
            f'https://github.com/miniupnp/miniupnp ({git_version(miniupnp)}), its miniupnpc\n'
            'part (src/net_router.c asks the router to open the UDP port while hosting).\n'
            'BSD 3-Clause licence:\n\n' + read(os.path.join(miniupnp, 'miniupnpc', 'LICENSE'))),
        section(
            f'{n + 1}. libnatpmp (online play: the router port, NAT-PMP)',
            f'https://github.com/miniupnp/libnatpmp ({git_version(natpmp)}).\n'
            'BSD 3-Clause licence:\n\n' + read(os.path.join(natpmp, 'LICENSE'))),
        section(
            f'{n + 2}. miniz (reading .berri packages: the button sets, the context pads)',
            f'https://github.com/richgel999/miniz ({git_version(miniz)}).\n'
            'MIT licence:\n\n' + read(os.path.join(miniz, 'LICENSE'))),
    ]


def windows_notices():
    ln = Launcher()
    toolkit = os.path.join(REPO, 'xboxrecomp')
    lic = os.path.join(toolkit, 'LICENSES')
    sdl = os.path.join(REPO, 'third_party', 'SDL')
    imgui = os.path.join(REPO, 'third_party', 'imgui')
    runtime = ln.pkg('Microsoft.NETCore.App.Runtime.win-x64')
    skia_native = ln.pkg('SkiaSharp.NativeAssets.Win32')

    parts = [INTRO]

    # ── conker.exe and xemu_apu.dll ──
    parts.append('\nPART 1: conker.exe and xemu_apu.dll (the game)\n'
                 '===============================================\n')
    parts.append(toolkit_section(toolkit))
    parts.append(xemu_section('xemu_apu.dll'))
    parts.append(imgui_section(imgui))
    parts.append(sdl_section(sdl, '4. SDL3 (PlayStation controllers)', 'only its gamepad parts.'))
    parts += filter_and_credit_sections(lic)
    parts += router_sections(12)    # 12 to 14

    # ── conker-launcher.exe ──
    parts.append('\nPART 2: conker-launcher.exe (the launcher)\n'
                 '==========================================\n')
    sections, launcher_appendices = launcher_sections(ln, 15, runtime, skia_native, linux=False)
    parts += sections

    parts.append('\n' + CREDITS)

    # ── appendices: the long texts ──
    parts.append('\nAPPENDICES\n==========\n')
    parts.append(section('Appendix A. GNU Lesser General Public License, version 2.1',
                         read(os.path.join(lic, 'LGPL-2.1.txt'))))
    parts += launcher_appendices
    return parts


# ── native Linux ──

def c_licence_comment(path):
    """The licence comment at the top of a C file, without its comment marks."""
    text = read(path)
    start, end = text.find('/*'), text.find('*/')
    if start != 0 or end < 0:
        sys.exit(f'{path}: no licence comment at its top')
    lines = [re.sub(r'^\s*\*( |$)', '', line).rstrip() for line in text[2:end].split('\n')]
    return '\n'.join(lines).strip('\n')


def wayland_copyrights(folder):
    """(file, copyright block) for every Wayland protocol file SDL builds from, in name order."""
    out = []
    for path in sorted(glob.glob(os.path.join(folder, '*.xml'))):
        node = ET.parse(path).getroot().find('copyright')
        if node is not None and node.text and node.text.strip():
            out.append((os.path.basename(path), textwrap.dedent(node.text.strip('\n')).strip('\n')))
    if not out:
        sys.exit(f'no Wayland protocol files with a copyright in {folder}')
    return out


def sdl_linux_appendix(sdl):
    blocks = ['SDL\'s Linux build (the shared lib/libSDL3.so.0: window, sound, controllers)\n'
              'also holds code under the notices below.',
              'yuv2rgb by Adrien Descamps (src/video/yuv2rgb, picture format conversion):\n\n'
              + read(os.path.join(sdl, 'src', 'video', 'yuv2rgb', 'LICENSE'))]
    for rel, what in SDL_LINUX_FILES:
        blocks.append(f'{rel}, {what}:\n\n' + c_licence_comment(os.path.join(sdl, *rel.split('/'))))
    blocks.append('The Wayland protocol descriptions (wayland-protocols/*.xml), compiled into\n'
                  'its Wayland support; each file\'s notice:')
    for name, text in wayland_copyrights(os.path.join(sdl, 'wayland-protocols')):
        blocks.append(f'{name}:\n\n{text}')
    return section('Appendix E. Other notices in libSDL3.so.0 (Linux)', '\n\n'.join(blocks))


# What the folders of a DXVK source checkout hold (the notices name them so; checked on v3.1.1's tree). A folder
# not listed is named by its path alone.
DXVK_PARTS = {
    'include/native/directx': 'the Direct3D headers DXVK-native ships (from MinGW-w64; conker is compiled '
                              'against them too; their README: LGPL-2.1, whose section 5 leaves code using '
                              'them unrestricted)',
    'include/spirv': 'SPIRV-Headers (DXVK\'s SPIR-V shaders)',
    'include/vulkan': 'Vulkan-Headers (Apache-2.0 OR MIT; taken here under MIT)',
    'subprojects/dxbc-spirv': 'dxbc-spirv (its shader translator, linked in)',
    'subprojects/dxbc-spirv/submodules/spirv_headers': 'SPIRV-Headers (dxbc-spirv\'s copy)',
    'subprojects/libdisplay-info': 'libdisplay-info (display information, linked into lib/libdxvk_dxgi.so.0)',
}
# Licence files in a checkout that cover nothing in the native libraries: OpenVR (dxvk_openvr.cpp is built for
# Windows only, src/dxvk/meson.build) and test data.
DXVK_SKIP = re.compile(r'^include/openvr/|(^|/)tests?/')


def dxvk_info(lib_dir, src_dir):
    """Version, build commit and licence texts of the DXVK-native the package ships."""
    pc = os.path.join(lib_dir, 'pkgconfig', 'dxvk-d3d11.pc')
    text = read(pc)
    ver = re.search(r'^Version:\s*(\S+)', text, re.M)
    prefix = re.search(r'^prefix=.*dxvk-native-v?[0-9.]+-([0-9a-f]{40})/usr$', text, re.M)
    if not ver:
        sys.exit(f'{pc}: no Version line')
    info = {'ver': ver.group(1), 'commit': prefix.group(1) if prefix else None, 'licences': []}
    if src_dir:
        main = os.path.join(src_dir, 'LICENSE')
        if not os.path.exists(main):
            sys.exit(f'{src_dir} has no LICENSE: not a DXVK source checkout')
        info['licences'].append(('DXVK', read(main)))
        # What DXVK builds in: its subprojects and header submodules (also nested ones, e.g. dxbc-spirv's own
        # SPIRV-Headers), each with its own licence file, and a LICENSES/MIT.txt where a dual licence leaves the
        # choice (Vulkan-Headers). A source archive without submodules has none of these; a "git clone
        # --recursive" at the tag has them. The same text in two places is printed once, naming both.
        found = []
        for top in ('include', 'subprojects'):
            for dirpath, dirnames, filenames in os.walk(os.path.join(src_dir, top)):
                dirnames[:] = sorted(d for d in dirnames if d != '.git')
                for name in sorted(filenames):
                    rel = os.path.relpath(os.path.join(dirpath, name), src_dir).replace(os.sep, '/')
                    if DXVK_SKIP.search(rel):
                        continue
                    if (re.match(r'(LICENSE|COPYING|LICENCE)', name, re.I)
                            or (os.path.basename(dirpath) == 'LICENSES' and name.upper().startswith('MIT'))):
                        found.append(rel)
        bodies = {}
        for rel in sorted(found):
            bodies.setdefault(read(os.path.join(src_dir, rel)), []).append(rel)
        for body, rels in sorted(bodies.items(), key=lambda kv: kv[1][0]):
            names = []
            for rel in rels:
                folder = rel.rsplit('/', 1)[0]
                folder = folder[:-len('/LICENSES')] if folder.endswith('/LICENSES') else folder
                what = DXVK_PARTS.get(folder)
                names.append(f'  {rel}' + ('\n' + textwrap.fill(what, 78, initial_indent='    ',
                                                                 subsequent_indent='    ') if what else ''))
            info['licences'].append(('\n'.join(names), body))
    return info


def dxvk_section(n, info):
    ver, commit = info['ver'], info['commit']
    built = f', built by DXVK\'s own\nbuild service from commit {commit}' if commit else ''
    text = (f'https://github.com/doitsujin/dxvk, version {ver}, unmodified: the prebuilt\n'
            f'dxvk-native package of the release\nhttps://github.com/doitsujin/dxvk/releases/tag/v{ver}{built}.\n'
            f'Its source: https://github.com/doitsujin/dxvk/tree/v{ver}\n'
            'conker is compiled against the Direct3D headers DXVK-native ships (from\n'
            'MinGW-w64; their README in DXVK says using them does not put code under\n'
            'their LGPL).\n\nzlib/libpng licence:\n\n')
    if info['licences']:
        text += info['licences'][0][1]
        for name, body in info['licences'][1:]:
            text += f'\n\nFrom DXVK\'s source:\n{name}\n\n{body}'
    else:
        text += ('[Not included yet: DXVK\'s own LICENSE file and the licence files of the code\n'
                 'built into it were not on the machine that made this package. A release\n'
                 'build passes a DXVK source checkout of this version to make_notices.py\n'
                 '(--dxvk-src).]')
    return section(f'{n}. DXVK-native (Direct3D 11 on Vulkan: lib/libdxvk_d3d11.so.0, lib/libdxvk_dxgi.so.0)', text)


def vkd3d_info(src):
    log = read(os.path.join(src, 'config.log'))
    ver = re.search(r'created by vkd3d configure ([0-9.]*[0-9])', log)
    line = re.search(r'^\s*\$ (\./configure.*)$', log, re.M)
    url = re.search(r'<(https://\S+/vkd3d-[0-9.]+\.tar\.xz)>', read(os.path.join(src, 'ANNOUNCE')))
    if not (ver and line and url):
        sys.exit(f'{src}: no vkd3d version, configure line or source link (config.log, ANNOUNCE)')
    configure = re.sub(r'--prefix=\S+', '--prefix=<prefix>', line.group(1))
    with open(os.path.join(src, 'include', 'private', 'spirv.core.grammar.json'), encoding='utf-8') as f:
        grammar = json.load(f)
    return {'ver': ver.group(1), 'configure': configure, 'url': url.group(1),
            'copying': read(os.path.join(src, 'COPYING')), 'authors': read(os.path.join(src, 'AUTHORS')),
            'spirv_ver': '{}.{}.{}'.format(grammar['major_version'], grammar['minor_version'], grammar['revision']),
            'spirv': '\n'.join(grammar['copyright']).rstrip()}


def vkd3d_section(n, info):
    authors = textwrap.fill(', '.join(a.strip() for a in info['authors'].split('\n') if a.strip()), 78,
                            break_on_hyphens=False)
    return section(
        f'{n}. vkd3d-shader (the shader compiler: lib/libvkd3d-shader.so.1)',
        f'https://gitlab.winehq.org/wine/vkd3d, version {info["ver"]}, unmodified: built from the\n'
        f'source release {info["url"]} with\n\n'
        f'    {info["configure"]}\n    make\n    make install\n\n'
        'Only libvkd3d-shader is shipped, as its own file, so you may replace it\n'
        '(see "The LGPL libraries in lib/" above).\n\n'
        + info['copying'] + '\n\n'
        'The licence text is Appendix A. vkd3d\'s own copy is licenses/vkd3d/LICENSE;\n'
        'it differs only in the Free Software Foundation\'s address and the example\n'
        'names. Its authors (vkd3d\'s AUTHORS file):\n\n' + authors + '\n\n'
        f'vkd3d-shader holds tables made from the SPIR-V grammar, version {info["spirv_ver"]}:\n\n'
        + info['spirv'])


def lgpl_note(vkd3d):
    lines = ['Two of the libraries in lib/ are under the GNU Lesser General Public' if vkd3d else
             'One of the libraries in lib/ is under the GNU Lesser General Public',
             'License, version 2.1 or later (Appendix A):',
             '',
             '  lib/libxemu_apu.so        the xemu sound emulation (section 2); its',
             '                            source is src/apu in',
             '                            https://github.com/cdetv/xboxrecomp']
    if vkd3d:
        lines += [f'  lib/libvkd3d-shader.so.1  vkd3d-shader {vkd3d["ver"]} (the vkd3d-shader section),',
                  '                            unmodified; its source:',
                  f'                            {vkd3d["url"]}']
    lines += ['',
              'Each is a file of its own that conker loads from the lib/ folder next to',
              'it (conker looks in $ORIGIN/lib first). To use one you built yourself',
              'from changed source, put it in lib/ under the same name; it has to keep',
              'the functions conker calls. The other libraries in lib/ (SDL3 and, with',
              'the GPU renderer, DXVK) are under zlib-style licences and can be',
              'replaced the same way.']
    return section('The LGPL libraries in lib/', '\n'.join(lines))


# The AppImage (to-do 346, SPEC 9.8): the AppImage project's type 2 runtime is the start-up part of the .AppImage
# file (the tarball has none; scripts/linux/appimage_tools22.sh pins it). It links in the libraries below: the
# versions from its build scripts at the release's tag and the strings in the file (checked 2026-12-03); their
# licence texts at those versions, and the libfuse patch, are in release/appimage/licenses/ (shipped in the
# AppImage as licenses/appimage-runtime/).
APPIMAGE_RUNTIME_TAG = '20251108'
APPIMAGE_LIBS = [
    # name, version, what it does there, licence, licence file (None: Appendix A), source
    ('musl libc', '1.2.5 (Alpine Linux 3.21\'s)', 'the C library', 'MIT', 'musl_COPYRIGHT.txt',
     'https://musl.libc.org/releases/musl-1.2.5.tar.gz'),
    ('libfuse', '3.15.0 with the AppImage project\'s change to lib/mount.c', 'mounting the AppImage (FUSE)',
     'GNU LGPL 2.1', None, 'https://github.com/libfuse/libfuse/releases/tag/fuse-3.15.0'),
    ('squashfuse', '0.5.2', 'reading the AppImage\'s SquashFS image', 'BSD 2-clause', 'squashfuse_LICENSE.txt',
     'https://github.com/vasi/squashfuse/releases/tag/0.5.2'),
    ('Zstandard (libzstd)', '1.5.6', 'unpacking', 'BSD 3-clause (dual licensed; taken here under BSD)',
     'zstd_LICENSE.txt', 'https://github.com/facebook/zstd/releases/tag/v1.5.6'),
    ('zlib', '1.3.1', 'unpacking', 'zlib', 'zlib_LICENSE.txt', 'https://github.com/madler/zlib/releases/tag/v1.3.1'),
    ('mimalloc', '(Alpine Linux 3.21\'s package)', 'memory allocation', 'MIT', 'mimalloc_LICENSE.txt',
     'https://github.com/microsoft/mimalloc'),
]


def appimage_runtime_section(n):
    lic = os.path.join(REPO, 'release', 'appimage', 'licenses')
    tag = APPIMAGE_RUNTIME_TAG
    head = read(os.path.join(lic, 'type2-runtime_LICENSE.txt'))
    head = head[:head.find('The AppImage runtime executable contains')].rstrip('\n')
    rows = '\n'.join(f'  {name} {ver}: {what}; {licence}.\n    Source: {src}'
                     for name, ver, what, licence, _, src in APPIMAGE_LIBS)
    texts = '\n\n'.join(f'{name}:\n\n' + read(os.path.join(lic, f))
                        for name, _, _, _, f, _ in APPIMAGE_LIBS if f)
    return section(
        f'{n}. The AppImage runtime (only in the .AppImage download)',
        f'https://github.com/AppImage/type2-runtime, release {tag}, unmodified (that release\'s\n'
        'runtime-x86_64). It is the start of the .AppImage file: it mounts the files\n'
        'inside (or unpacks them, --appimage-extract-and-run) and starts them. It is\n'
        'not part of conker or the launcher. Its own licence:\n\n'
        + head + '\n\n'
        'It holds these libraries, linked in (a copy of each licence text is in\n'
        'licenses/appimage-runtime/ inside the AppImage):\n\n' + rows + '\n\n'
        'libfuse is under the GNU Lesser General Public License, version 2.1\n'
        '(Appendix A). Its source: the release above with the change in\n'
        f'patches/libfuse/mount.c.diff of type2-runtime at {tag} (also\n'
        'licenses/appimage-runtime/libfuse_mount.c.diff). The runtime\'s own source and\n'
        f'the scripts that build it with these libraries: type2-runtime at {tag},\n'
        f'https://github.com/AppImage/type2-runtime/tree/{tag}. To use a runtime you built\n'
        'yourself: run the AppImage with --appimage-extract (its files go to\n'
        'squashfs-root/), then pack that folder again with appimagetool\n'
        '--runtime-file <your runtime>.\n\n' + texts)


def linux_notices(args):
    toolkit = os.path.join(REPO, 'xboxrecomp')
    lic = os.path.join(toolkit, 'LICENSES')
    sdl = os.path.join(REPO, 'third_party', 'SDL')
    imgui = os.path.join(REPO, 'third_party', 'imgui')
    dxvk = dxvk_info(args.dxvk_lib, args.dxvk_src) if args.dxvk_lib else None
    vkd3d = vkd3d_info(args.vkd3d_src) if args.vkd3d_src else None

    title = 'Conker: Live & Recompiled - third-party notices (native Linux)'
    parts = [f'{title}\n{"=" * len(title)}\n' + INTRO.split('\n', 2)[2], lgpl_note(vkd3d)]

    parts.append(part('PART 1: conker and the libraries in lib/ (the game)'))
    parts.append(toolkit_section(toolkit))
    parts.append(xemu_section('lib/libxemu_apu.so'))
    parts.append(imgui_section(imgui))
    parts.append(sdl_section(sdl, '4. SDL3 (the window, sound and controllers: lib/libSDL3.so.0)',
                             'built from its source\nas a shared library.',
                             '\n\nOn Linux the library also holds code under the notices in Appendix E.'))
    parts += filter_and_credit_sections(lic)
    parts += router_sections(12)    # 1.0.0's Linux packages first had them only in the Windows notices
    n = 15
    if dxvk:
        parts.append(dxvk_section(n, dxvk))
        n += 1
    if vkd3d:
        parts.append(vkd3d_section(n, vkd3d))
        n += 1

    launcher_appendices = []
    if not args.no_launcher:
        ln = Launcher(args.assets)
        parts.append(part('PART 2: conker-launcher (the launcher)'))
        sections, launcher_appendices = launcher_sections(
            ln, n, ln.pkg('Microsoft.NETCore.App.Runtime.linux-x64'), ln.pkg('SkiaSharp.NativeAssets.Linux'),
            linux=True)
        parts += sections
        n += len(sections)

    # One notices file for both Linux downloads: the AppImage's runtime, marked as the .AppImage's only.
    parts.append(part('PART 3: the AppImage runtime (the .AppImage download only)'))
    parts.append(appimage_runtime_section(n))

    parts.append('\n' + CREDITS)
    parts.append('\nAPPENDICES\n==========\n')
    parts.append(section('Appendix A. GNU Lesser General Public License, version 2.1',
                         read(os.path.join(lic, 'LGPL-2.1.txt'))))
    parts += launcher_appendices
    parts.append(sdl_linux_appendix(sdl))
    return parts, dxvk


def main():
    ap = argparse.ArgumentParser(description='Write the release\'s THIRD_PARTY_NOTICES.txt (SPEC 9.5; Linux: 9.8).')
    ap.add_argument('--linux', action='store_true', help='the native Linux tarball\'s notices (LF line ends)')
    ap.add_argument('--out', help=f'where to write (default {OUT}; --linux needs it)')
    ap.add_argument('--assets', help='--linux: the launcher\'s project.assets.json of a linux-x64 restore')
    ap.add_argument('--no-launcher', action='store_true', help='--linux: a package without the launcher')
    ap.add_argument('--dxvk-lib', help='--linux: dxvk-native\'s usr/lib (its pkgconfig gives version and commit)')
    ap.add_argument('--dxvk-src', help='--linux: a DXVK source checkout of that version, with its submodules')
    ap.add_argument('--vkd3d-src', help='--linux: the vkd3d source tree libvkd3d-shader was built in')
    args = ap.parse_args()

    if not args.linux:
        if any((args.assets, args.no_launcher, args.dxvk_lib, args.dxvk_src, args.vkd3d_src)):
            ap.error('--assets, --no-launcher, --dxvk-lib, --dxvk-src and --vkd3d-src go with --linux')
        out, newline, parts, dxvk = args.out or OUT, '\r\n', windows_notices(), None
    else:
        if not args.out:
            ap.error('--linux needs --out')
        if not args.no_launcher and not args.assets:
            ap.error('--linux needs --assets (or --no-launcher)')
        if args.dxvk_src and not args.dxvk_lib:
            ap.error('--dxvk-src goes with --dxvk-lib')
        parts, dxvk = linux_notices(args)
        out, newline = args.out, '\n'

    text = '\n'.join(parts).rstrip('\n') + '\n'
    with open(out, 'w', encoding='utf-8', newline=newline) as f:
        f.write(text)
    print(f'{out}: {len(text.splitlines())} lines, {os.path.getsize(out)} bytes')
    if dxvk and not dxvk['licences']:
        print('WARNING: DXVK\'s licence texts are missing (no --dxvk-src): not for a release')


if __name__ == '__main__':
    main()
