#!/usr/bin/env python3
"""Copy a minimal Qt6 Wayland runtime without changing any ELF RPATH or strip sections.

The selected Qt plugins are explicit. ELF dependencies are resolved from the current
build host with ldd and copied losslessly. The final AppRun prepends the bundled
library and plugin paths. No source tree/database/user data is included.
"""
import argparse
import os
import re
import shutil
import subprocess
from collections import deque
from pathlib import Path

SYSTEM_SONAMES = {
    'libc.so.6', 'libm.so.6', 'libdl.so.2', 'librt.so.1', 'libpthread.so.0',
    'libresolv.so.2', 'libutil.so.1', 'libnsl.so.1', 'libanl.so.1',
    'libstdc++.so.6', 'libgcc_s.so.1', 'libz.so.1',
    'libGL.so.1', 'libGLX.so.0', 'libGLdispatch.so.0', 'libEGL.so.1',
    'libOpenGL.so.0', 'libwayland-client.so.0', 'libwayland-server.so.0',
    'libfontconfig.so.1', 'libfreetype.so.6', 'libharfbuzz.so.0',
}
# The system's graphics, C runtime, and low-level driver libraries are not bundled.
# These exceptions reflect deliberate ABI compatibility choices.
REQUIRED_PLUGINS = ('sqldrivers/libqsqlite.so', 'platforms/libqoffscreen.so')
WAYLAND_GLOB = 'libqwayland*.so'
OPTIONAL_PLUGINS = (
    'wayland-shell-integration/libxdg-shell.so',
    'platformthemes/libqxdgdesktopportal.so',
    'platforminputcontexts/libcomposeplatforminputcontextplugin.so',
    'printsupport/libcupsprintersupport.so',
    'tls/libqopensslbackend.so',
    'imageformats/libqjpeg.so',
)
LINK_RE = re.compile(r'^\s*(\S+)\s+=>\s+(\S+)')


def fail(message):
    raise SystemExit(f'[AssetForge bundle] ERROR: {message}')


def dependencies(path):
    env = os.environ.copy()
    env.pop('LD_LIBRARY_PATH', None)
    proc = subprocess.run(['ldd', str(path)], text=True, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, env=env, check=False)
    if proc.returncode != 0:
        fail(f'ldd failed for {path}: {proc.stdout.strip()}')
    out = []
    for line in proc.stdout.splitlines():
        m = LINK_RE.match(line)
        if not m:
            continue
        soname, resolved = m.groups()
        if resolved == 'not':
            fail(f'{path} requires unavailable library {soname}')
        if not resolved.startswith('/') or not Path(resolved).is_file():
            fail(f'{path} has unresolved library {soname}: {resolved}')
        out.append((soname, Path(resolved)))
    return out


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--appdir', required=True)
    parser.add_argument('--qt-plugins', required=True)
    args = parser.parse_args()
    appdir = Path(args.appdir).resolve()
    qt_plugins = Path(args.qt_plugins).resolve()
    binary = appdir / 'usr/bin/assetforge'
    if not binary.is_file() or binary.read_bytes()[:4] != b'\x7fELF':
        fail(f'expected a compiled ELF application: {binary}')
    lib_dest = appdir / 'usr/lib'
    plugin_dest = appdir / 'usr/plugins'
    lib_dest.mkdir(parents=True, exist_ok=True)
    plugin_dest.mkdir(parents=True, exist_ok=True)
    paths = []
    for relative in REQUIRED_PLUGINS:
        source = qt_plugins / relative
        if not source.is_file():
            fail(f'required Qt6 plugin missing: {source}')
        paths.append(relative)
    wayland = sorted((qt_plugins / 'platforms').glob(WAYLAND_GLOB))
    if not wayland:
        fail(f'Qt6 Wayland platform driver missing in {qt_plugins}/platforms')
    paths += [str(p.relative_to(qt_plugins)) for p in wayland]
    paths += [p for p in OPTIONAL_PLUGINS if (qt_plugins / p).is_file()]
    queued = deque([binary])
    for rel in paths:
        if 'qxcb' in rel.lower() or '/xcb' in rel.lower():
            fail(f'X11 plugin selection rejected: {rel}')
        source = qt_plugins / rel
        dst = plugin_dest / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, dst)
        queued.append(source)  # resolve dependencies against host origin
    seen = set()
    copied = {}
    while queued:
        entry = queued.popleft()
        key = str(entry.resolve())
        if key in seen:
            continue
        seen.add(key)
        for soname, src in dependencies(entry):
            if soname in SYSTEM_SONAMES or soname.startswith(('ld-linux', 'ld-musl')):
                continue
            if soname.startswith('libQt6XcbQpa'):
                fail('Qt6 XCB backend is unexpectedly required by a selected plugin')
            if soname in copied:
                if copied[soname] != str(src.resolve()):
                    fail(f'conflicting libraries with same SONAME {soname}: {src} and {copied[soname]}')
                continue
            if '/' in soname or soname.startswith('.'):
                fail(f'unsafe ELF dependency name {soname!r}')
            dst = lib_dest / soname
            shutil.copy2(src, dst)
            copied[soname] = str(src.resolve())
            queued.append(src)
    # These are included in the image to make Qt's plugin loading deterministic.
    # Qt generally consults usr/bin/qt.conf; AppRun sets paths explicitly as well.
    (appdir / 'usr/bin/qt.conf').write_text('[Paths]\nPrefix=..\nPlugins=plugins\n', encoding='utf8')
    print(f'[AssetForge bundle] Selected {len(paths)} Qt plugins; copied {len(copied)} unique shared libraries.')
    for item in paths:
        print(f'[AssetForge bundle] Plugin: {item}')
    print(f'[AssetForge bundle] Staged runtime: {appdir}')
    # Guard accidental deployment of X11 QPA and unrelated image decoders.
    if list(appdir.rglob('libqxcb.so')) or list(appdir.rglob('libQt6XcbQpa.so*')):
        fail('XCB platform support found in bundle')


if __name__ == '__main__':
    main()
