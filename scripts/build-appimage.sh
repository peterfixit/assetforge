#!/usr/bin/env bash
# AssetForge 1.0.0: minimal Wayland-only AppImage packager.
# Avoid linuxdeploy Qt auto-plugin loading and ELF rewriting/stripping entirely.
set -Eeuo pipefail
ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)"
source "$ROOT/scripts/logging.sh"
assetforge_start_log 'build-appimage'
info(){ printf '[AssetForge AppImage] %s\n' "$*"; }
fail(){ printf '[AssetForge AppImage] ERROR: %s\n' "$*" >&2; exit 1; }
ARCH="${ARCH:-$(uname -m)}"
case "$ARCH" in x86_64|aarch64) ;; *) fail "Unsupported architecture: $ARCH" ;; esac
VERSION=1.0.0
BUILD_DIR="${BUILD_DIR:-$ROOT/build}"
APPDIR="$ROOT/dist/AssetForge.AppDir"
RESULT="$ROOT/dist/assetforge-${VERSION}-${ARCH}.AppImage"
info 'Building C++/Qt6 application and running functional tests.'
BUILD_DIR="$BUILD_DIR" bash "$ROOT/scripts/build.sh"
[[ -x "$BUILD_DIR/assetforge" ]] || fail 'The compiled application was not found.'

QT_PLUGINS="${QT_PLUGIN_DIR:-}"
if [[ -z "$QT_PLUGINS" ]] && command -v qmake6 >/dev/null 2>&1; then
    QT_PLUGINS="$(qmake6 -query QT_INSTALL_PLUGINS)"
fi
if [[ -z "$QT_PLUGINS" ]] && command -v qtpaths6 >/dev/null 2>&1; then
    QT_PLUGINS="$(qtpaths6 --query QT_INSTALL_PLUGINS)"
fi
[[ -d "$QT_PLUGINS/platforms" ]] || fail 'Qt6 plugin directory not available. Install the Wayland and SQLite Qt6 runtime packages.'

info 'Staging only the required Qt6 plugins; avoiding linuxdeploy Qt plugin and RPATH patching.'
mkdir -p -- "$ROOT/dist"
rm -rf -- "$APPDIR"
mkdir -p -- "$APPDIR/usr/bin" "$APPDIR/usr/share/applications" "$APPDIR/usr/share/icons/hicolor/scalable/apps" "$APPDIR/usr/share/icons/hicolor/256x256/apps"
cp -- "$BUILD_DIR/assetforge" "$APPDIR/usr/bin/assetforge"
cp -- "$ROOT/packaging/assetforge.desktop" "$APPDIR/usr/share/applications/assetforge.desktop"
cp -- "$ROOT/packaging/assetforge.svg" "$APPDIR/usr/share/icons/hicolor/scalable/apps/assetforge.svg"
cp -- "$ROOT/packaging/assetforge.png" "$APPDIR/usr/share/icons/hicolor/256x256/apps/assetforge.png"
ln -s 'usr/share/applications/assetforge.desktop' "$APPDIR/assetforge.desktop"
ln -s 'usr/share/icons/hicolor/scalable/apps/assetforge.svg' "$APPDIR/assetforge.svg"
cat > "$APPDIR/AppRun" <<'APP_RUN'
#!/usr/bin/env bash
set -Eeuo pipefail
HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
export LD_LIBRARY_PATH="$HERE/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_PLUGIN_PATH="$HERE/usr/plugins"
export QT_QPA_PLATFORM_PLUGIN_PATH="$HERE/usr/plugins/platforms"
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-wayland}"
exec "$HERE/usr/bin/assetforge" "$@"
APP_RUN
chmod 755 "$APPDIR/AppRun"
python3 "$ROOT/scripts/bundle-runtime.py" --appdir "$APPDIR" --qt-plugins "$QT_PLUGINS"
[[ ! -e "$APPDIR/usr/plugins/platforms/libqxcb.so" ]] || fail 'Unexpected X11 platform plugin in staging.'
[[ ! -e "$APPDIR/usr/lib/libQt6XcbQpa.so.6" ]] || fail 'Unexpected X11 Qt6 platform library.'
info "AppDir size: $(du -sh "$APPDIR" | cut -f1)"

# A deterministic, documented smoke test with no customer data.
run_smoke(){
    local surface="$1" cmd="$2"
    info "Testing $surface: Qt6+SQLite offscreen startup"
    if ! (cd "$ROOT/dist" && env -u QT_PLUGIN_PATH -u QT_QPA_PLATFORM_PLUGIN_PATH -u LD_LIBRARY_PATH -u QT_QPA_FONTDIR QT_QPA_PLATFORM=offscreen "$cmd" --smoke-test); then
        info "Running Qt plugin diagnostics on failed $surface test (no credentials or user records)."
        (cd "$ROOT/dist" && env -u QT_PLUGIN_PATH -u QT_QPA_PLATFORM_PLUGIN_PATH -u LD_LIBRARY_PATH -u QT_QPA_FONTDIR QT_DEBUG_PLUGINS=1 QT_QPA_PLATFORM=offscreen "$cmd" --smoke-test) || true
        fail "$surface failed Qt6/SQLite offscreen smoke test. Inspect the Qt diagnostics above."
    fi
    info "Testing $surface: label PDF rendering (offline, no user records)"
    (cd "$ROOT/dist" && env -u QT_PLUGIN_PATH -u QT_QPA_PLATFORM_PLUGIN_PATH -u LD_LIBRARY_PATH -u QT_QPA_FONTDIR QT_QPA_PLATFORM=offscreen "$cmd" --qa-label-pdf) || fail "$surface label PDF QA failed."
    info "Testing $surface: interactive label settings (offscreen Qt dialog)"
    (cd "$ROOT/dist" && env -u QT_PLUGIN_PATH -u QT_QPA_PLATFORM_PLUGIN_PATH -u LD_LIBRARY_PATH -u QT_QPA_FONTDIR QT_QPA_PLATFORM=offscreen "$cmd" --qa-label-dialog) || fail "$surface label dialog QA failed."
    (cd "$ROOT/dist" && env -u QT_PLUGIN_PATH -u QT_QPA_PLATFORM_PLUGIN_PATH -u LD_LIBRARY_PATH -u QT_QPA_FONTDIR QT_QPA_PLATFORM=offscreen "$cmd" --qa-auto-sync-ui) || fail "$surface automatic sync GUI QA failed."
    info "Testing $surface: QL-800 print queue aliases (no printer contacted)"
    (cd "$ROOT/dist" && env -u QT_PLUGIN_PATH -u QT_QPA_PLATFORM_PLUGIN_PATH -u LD_LIBRARY_PATH -u QT_QPA_FONTDIR QT_QPA_PLATFORM=offscreen "$cmd" --qa-ql800-printer-alias) || fail "$surface QL-800 queue alias QA failed."
    info "Testing $surface: AssetForge website QL-800 300-DPI bridge bitplanes"
    (cd "$ROOT/dist" && env -u QT_PLUGIN_PATH -u QT_QPA_PLATFORM_PLUGIN_PATH -u LD_LIBRARY_PATH -u QT_QPA_FONTDIR QT_QPA_PLATFORM=offscreen "$cmd" --qa-ql800-bridge) || fail "$surface QL-800 bridge QA failed."
    if [[ -n "${WAYLAND_DISPLAY:-}" ]]; then
        info "Testing $surface: Qt6+SQLite native Wayland startup"
        (cd "$ROOT/dist" && env -u QT_PLUGIN_PATH -u QT_QPA_PLATFORM_PLUGIN_PATH -u LD_LIBRARY_PATH QT_QPA_PLATFORM=wayland "$cmd" --smoke-test) || fail "$surface failed Wayland startup."
    else
        info 'Native Wayland test unavailable (no Wayland compositor in this session).'
    fi
}
# Never skip the staged test by default; a crash means the bundle is invalid.
if [[ "${ASSETFORGE_SKIP_SMOKE_TEST:-0}" != 1 ]]; then
    run_smoke 'AppDir' "$APPDIR/AppRun"
else
    info 'WARNING: Smoke tests explicitly skipped. Output is unverified.'
fi

# appimagetool only compresses the already-staged runtime: it does not replace
# Qt libraries, invoke old patchelf, or strip Fedora's SHT_RELR binaries.
TOOL="${APPIMAGETOOL:-}"
if [[ -n "$TOOL" ]]; then
    command -v "$TOOL" >/dev/null 2>&1 || fail "APPIMAGETOOL is not executable: $TOOL"
    TOOL="$(command -v "$TOOL")"
    info "Using supplied appimagetool: $TOOL"
else
    TAG="${ASSETFORGE_APPIMAGETOOL_TAG:-1.9.1}"
    CACHE="${ASSETFORGE_TOOL_DIR:-${XDG_CACHE_HOME:-${HOME:?HOME required}/.cache}/assetforge/appimagetool}"
    mkdir -p -- "$CACHE/$TAG/$ARCH"
    chmod 700 -- "$CACHE" "$CACHE/$TAG" "$CACHE/$TAG/$ARCH" 2>/dev/null || true
    TOOL="$CACHE/$TAG/$ARCH/appimagetool-${ARCH}.AppImage"
    if [[ ! -s "$TOOL" || ! -x "$TOOL" ]]; then
        [[ "${ASSETFORGE_OFFLINE:-0}" != 1 ]] || fail 'Offline mode: appimagetool not cached. Run once with network access or set APPIMAGETOOL.'
        command -v curl >/dev/null 2>&1 || fail 'Install curl to download appimagetool.'
        URL="https://github.com/AppImage/appimagetool/releases/download/${TAG}/appimagetool-${ARCH}.AppImage"
        TMP="$(mktemp "${TOOL}.download.XXXXXXXX")"
        info "Downloading tagged official appimagetool: $URL"
        if ! curl --fail --location --silent --show-error --retry 3 --connect-timeout 15 --max-time 300 --proto '=https' --tlsv1.2 --output "$TMP" "$URL"; then
            rm -f "$TMP"; fail 'Download failed (override APPIMAGETOOL with an installed executable).'
        fi
        [[ "$(head -c 4 "$TMP" | od -An -tx1 | tr -d ' \n')" == 7f454c46 ]] || { rm -f "$TMP"; fail 'Downloaded tool is not an ELF AppImage.'; }
        [[ "$(stat -c '%s' "$TMP")" -gt 1024000 ]] || { rm -f "$TMP"; fail 'Truncated tool download.'; }
        if [[ -n "${ASSETFORGE_APPIMAGETOOL_SHA256:-}" ]]; then
            printf '%s  %s\n' "$ASSETFORGE_APPIMAGETOOL_SHA256" "$TMP" | sha256sum -c - || { rm -f "$TMP"; fail 'Pinned download checksum failed.'; }
        fi
        chmod 755 "$TMP"; mv -f -- "$TMP" "$TOOL"
        (cd "$(dirname "$TOOL")" && sha256sum "$(basename "$TOOL")" > "$(basename "$TOOL").sha256")
        chmod 600 "$TOOL.sha256"
    fi
    if [[ -n "${ASSETFORGE_APPIMAGETOOL_SHA256:-}" ]]; then
        printf '%s  %s\n' "$ASSETFORGE_APPIMAGETOOL_SHA256" "$TOOL" | sha256sum -c - || fail 'Pinned cached tool checksum mismatch.'
    elif [[ -f "$TOOL.sha256" ]]; then
        (cd "$(dirname "$TOOL")" && sha256sum -c "$(basename "$TOOL").sha256") || fail 'Cached tool checksum mismatch.'
    else
        info 'WARNING: existing cached tool has no checksum record; supply a preapproved digest for independent provenance.'
    fi
fi
# appimagetool >= 1.9 downloads its runtime dynamically unless one is provided.
# Pin a dated runtime release to avoid that extra unpredictable network step.
RUNTIME="${APPIMAGE_RUNTIME_FILE:-}"
if [[ -z "$RUNTIME" ]] && [[ -z "${APPIMAGETOOL:-}" ]]; then
    RUNTIME_TAG="${ASSETFORGE_APPIMAGE_RUNTIME_TAG:-20251108}"
    RUNTIME="$CACHE/runtime-$RUNTIME_TAG-$ARCH"
    if [[ ! -s "$RUNTIME" ]]; then
        [[ "${ASSETFORGE_OFFLINE:-0}" != 1 ]] || fail 'Offline mode: type2 AppImage runtime not cached; set APPIMAGE_RUNTIME_FILE.'
        command -v curl >/dev/null 2>&1 || fail 'Install curl for the AppImage runtime download.'
        TMP="$(mktemp "${RUNTIME}.download.XXXXXXXX")"
        URL="https://github.com/AppImage/type2-runtime/releases/download/${RUNTIME_TAG}/runtime-${ARCH}"
        info "Downloading tagged AppImage type2 runtime: $URL"
        if ! curl --fail --location --silent --show-error --retry 3 --connect-timeout 15 --max-time 300 --proto '=https' --tlsv1.2 --output "$TMP" "$URL"; then
            rm -f "$TMP"; fail 'AppImage runtime download failed.'
        fi
        [[ "$(head -c 4 "$TMP" | od -An -tx1 | tr -d ' \n')" == 7f454c46 ]] || { rm -f "$TMP"; fail 'Invalid AppImage runtime ELF.'; }
        if [[ -n "${ASSETFORGE_RUNTIME_SHA256:-}" ]]; then
            printf '%s  %s\n' "$ASSETFORGE_RUNTIME_SHA256" "$TMP" | sha256sum -c - || { rm -f "$TMP"; fail 'Pinned runtime checksum mismatch.'; }
        fi
        chmod 755 "$TMP"; mv -f "$TMP" "$RUNTIME"
        (cd "$(dirname "$RUNTIME")" && sha256sum "$(basename "$RUNTIME")" > "$(basename "$RUNTIME").sha256")
        chmod 600 "$RUNTIME.sha256"
    fi
    if [[ -n "${ASSETFORGE_RUNTIME_SHA256:-}" ]]; then
        printf '%s  %s\n' "$ASSETFORGE_RUNTIME_SHA256" "$RUNTIME" | sha256sum -c - || fail 'Pinned cached runtime checksum mismatch.'
    elif [[ -f "$RUNTIME.sha256" ]]; then
        (cd "$(dirname "$RUNTIME")" && sha256sum -c "$(basename "$RUNTIME").sha256") || fail 'Cached runtime checksum mismatch.'
    fi
fi
[[ -z "$RUNTIME" || -s "$RUNTIME" ]] || fail "AppImage runtime missing: $RUNTIME"
APPIMAGETOOL_FLAGS=()
if [[ -n "$RUNTIME" ]]; then
    APPIMAGETOOL_FLAGS=(--runtime-file "$RUNTIME")
fi
export APPIMAGE_EXTRACT_AND_RUN=1
info 'Compressing AppDir with appimagetool (no RPATH or ELF modifications).'
rm -f -- "$RESULT" "$RESULT.sha256"
(cd "$ROOT/dist" && ARCH="$ARCH" "$TOOL" "${APPIMAGETOOL_FLAGS[@]}" "$APPDIR" "$RESULT") || fail 'appimagetool failed.'
[[ -s "$RESULT" ]] || fail 'appimagetool did not create the output.'
chmod 755 -- "$RESULT"
if [[ "${ASSETFORGE_SKIP_SMOKE_TEST:-0}" != 1 ]]; then
    run_smoke 'Final AppImage' "$RESULT"
fi
sha256sum "$RESULT" > "$RESULT.sha256"
info "SUCCESS: $RESULT"
info "SHA256: $RESULT.sha256"
info "Build log: $ASSETFORGE_LOG_FILE"
