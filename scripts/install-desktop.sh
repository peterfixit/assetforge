#!/usr/bin/env bash
# AssetForge 1.0.0 — guarded local Wayland desktop install.
# Builds from supplied source and replaces the per-user launcher, NOT user data.
set -Eeuo pipefail
umask 077
MODE="${1:---install}"
case "$MODE" in --check|--install|--status|--launch) ;; *) echo 'Usage: bash scripts/install-desktop.sh [--check|--install|--status|--launch]' >&2; exit 2 ;; esac
[[ ${EUID} -ne 0 ]] || { echo 'Do not run this desktop installer with sudo; install into your own account.' >&2; exit 2; }
BASE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)"
VERSION='1.0.0'
ARCH="$(uname -m)"
APPIMAGE="$BASE/dist/assetforge-$VERSION-$ARCH.AppImage"
TARGET_DIR="${HOME:?HOME must be set}/.local/opt/assetforge"
TARGET="$TARGET_DIR/assetforge-$VERSION-$ARCH.AppImage"
BIN_DIR="$HOME/.local/bin"
WRAPPER="$BIN_DIR/assetforge"
APPS_DIR="$HOME/.local/share/applications"
DESKTOP="$APPS_DIR/assetforge.desktop"
ICON_DIR="$HOME/.local/share/icons/hicolor/256x256/apps"
LOG_DIR="${ASSETFORGE_LOG_DIR:-$HOME/Downloads/logs}"
mkdir -p "$LOG_DIR"
LOG="$LOG_DIR/assetforge-desktop-${MODE#--}-$(date -u +%Y%m%dT%H%M%SZ)-$$.log"
: > "$LOG"
chmod 600 "$LOG"
exec > >(tee -a "$LOG") 2>&1
finish(){ local rc=$?;trap - EXIT; printf '[AssetForge desktop] %s (exit=%s); full log: %s\n' "$( [[ $rc == 0 ]] && echo FINISHED || echo FAILED)" "$rc" "$LOG";exit "$rc"; }
trap finish EXIT
notice(){ printf '[AssetForge desktop] %s\n' "$*"; }
assert_source(){
 [[ -s "$BASE/CMakeLists.txt" && -s "$BASE/src/window.cpp" && -x "$BASE/scripts/build-appimage.sh" ]] || { notice 'ERROR: incomplete source release';exit 3; }
 grep -Fq 'project(AssetForge VERSION 1.0.0' "$BASE/CMakeLists.txt" || { notice 'ERROR: wrong AssetForge source version';exit 3; }
 grep -Fq 'dialog.setWindowTitle(creating?"Create asset"' "$BASE/src/window.cpp" || { notice 'ERROR: asset editor is missing';exit 3; }
 for field in 'Purchase invoice' 'Purchase date' 'Next service date' 'Category (select or type new)'; do
   grep -Fq "$field" "$BASE/src/window.cpp" || { notice "ERROR: client source missing '$field'";exit 3; }
 done
}
case "$MODE" in
--status)
  if [[ -x "$TARGET" ]]; then notice "Installed AppImage: $TARGET";else notice 'No AssetForge 1.0.0 AppImage installed for this user.';fi
  if [[ -x "$WRAPPER" ]];then notice "Launcher: $WRAPPER";else notice 'Launcher not installed.';fi
  if [[ -s "$DESKTOP" ]];then notice "KDE desktop entry: $DESKTOP";grep -E '^Name=|^Exec=' "$DESKTOP" || true;fi
  notice 'Note: a separately opened 0.4.0 AppImage will remain 0.4.0 until closed.'
  exit 0 ;;
--launch)
  [[ -x "$WRAPPER" && -x "$TARGET" ]] || { notice 'Not installed. Run --install first.';exit 3; }
  notice "Launching $TARGET"
  exec "$WRAPPER" ;;
--check|--install)
  assert_source
  notice "Source confirmed: AssetForge $VERSION (new fields present)."
  notice 'Personal asset database is preserved and not opened or deleted by installation.'
  if command -v cmake >/dev/null 2>&1 && command -v c++ >/dev/null 2>&1;then notice 'CMake and C++ compiler present.';else notice 'CMake / C++ compiler missing; see scripts/install-build-deps.sh.';[[ $MODE == --check ]] || exit 3;fi
  if ! command -v qmake6 >/dev/null 2>&1 && ! command -v qtpaths6 >/dev/null 2>&1;then notice 'Qt6 utility not found; check Qt6 development packages before build.';fi
  python3 "$BASE/tests/test_asset_features_static.py"
  python3 "$BASE/tests/test_label_features_static.py"
  python3 "$BASE/tests/test_autosync_static.py"
  if [[ $MODE == --check ]];then notice 'Preflight complete. Run --install to build and replace desktop launcher.';exit 0;fi
  notice 'Building source, running C++ tests and packaging Wayland AppImage.'
  bash "$BASE/scripts/build-appimage.sh"
  [[ -s "$APPIMAGE" && -x "$APPIMAGE" ]] || { notice "ERROR: build did not produce executable $APPIMAGE";exit 4; }
  notice 'Verifying the finished AppImage again before installation.'
  QT_QPA_PLATFORM=offscreen APPIMAGE_EXTRACT_AND_RUN=1 "$APPIMAGE" --smoke-test
  QT_QPA_PLATFORM=offscreen APPIMAGE_EXTRACT_AND_RUN=1 "$APPIMAGE" --qa-label-pdf
  QT_QPA_PLATFORM=offscreen APPIMAGE_EXTRACT_AND_RUN=1 "$APPIMAGE" --qa-label-dialog
  QT_QPA_PLATFORM=offscreen APPIMAGE_EXTRACT_AND_RUN=1 "$APPIMAGE" --qa-auto-sync-ui
  QT_QPA_PLATFORM=offscreen APPIMAGE_EXTRACT_AND_RUN=1 "$APPIMAGE" --qa-ql800-printer-alias
  QT_QPA_PLATFORM=offscreen APPIMAGE_EXTRACT_AND_RUN=1 "$APPIMAGE" --qa-ql800-bridge
  python3 "$BASE/tests/test_ql800_bridge_contract.py" "$APPIMAGE"
  mkdir -p "$TARGET_DIR" "$BIN_DIR" "$APPS_DIR" "$ICON_DIR"
  chmod 700 "$TARGET_DIR" 2>/dev/null || true
  tmp="$(mktemp "$TARGET_DIR/.assetforge-$VERSION-XXXXXXXX")"
  cp -- "$APPIMAGE" "$tmp"
  chmod 755 "$tmp"
  [[ $(stat -c '%s' "$tmp") -eq $(stat -c '%s' "$APPIMAGE") ]] || { rm -f "$tmp";notice 'ERROR: copied AppImage size differs';exit 4; }
  cmp -s "$APPIMAGE" "$tmp" || { rm -f "$tmp";notice 'ERROR: copied AppImage differs';exit 4; }
  mv -f -- "$tmp" "$TARGET"
  # Only replace AssetForge's own per-user entry points. Preserve prior versions as a backup.
  stamp="$(date -u +%Y%m%dT%H%M%SZ)"
  for existing in "$WRAPPER" "$DESKTOP"; do
    if [[ -e "$existing" || -L "$existing" ]]; then
      cp -a -- "$existing" "$existing.previous-$stamp"
      notice "Backed up previous launcher: $existing.previous-$stamp"
    fi
  done
  wrapper_tmp="$(mktemp "$BIN_DIR/.assetforge-XXXXXXXX")"
  cat > "$wrapper_tmp" <<'WRAPPER_SCRIPT'
#!/usr/bin/env bash
set -Eeuo pipefail
image="$HOME/.local/opt/assetforge/assetforge-1.0.0-$(uname -m).AppImage"
[[ -x "$image" ]] || { echo "AssetForge is not installed: $image" >&2;exit 1; }
# Native Wayland on Linux. Explicitly never use X11/XWayland.
export QT_QPA_PLATFORM=wayland
exec "$image" "$@"
WRAPPER_SCRIPT
  chmod 755 "$wrapper_tmp"
  mv -f -- "$wrapper_tmp" "$WRAPPER"
  desktop_tmp="$(mktemp "$APPS_DIR/.assetforge-XXXXXXXX")"
  cat > "$desktop_tmp" <<DESKTOP_ENTRY
[Desktop Entry]
Type=Application
Name=AssetForge 1.0.0
GenericName=Offline Asset Management
Comment=Manage assets, maintenance, service dates and invoices
Exec=$WRAPPER
Icon=assetforge
Terminal=false
Categories=Office;Utility;
StartupNotify=true
DESKTOP_ENTRY
  chmod 644 "$desktop_tmp"
  mv -f -- "$desktop_tmp" "$DESKTOP"
  cp -- "$BASE/packaging/assetforge.png" "$ICON_DIR/assetforge.png"
  chmod 644 "$ICON_DIR/assetforge.png"
  if command -v update-desktop-database >/dev/null 2>&1;then update-desktop-database "$APPS_DIR" || true;fi
  if command -v kbuildsycoca6 >/dev/null 2>&1;then kbuildsycoca6 >/dev/null 2>&1 || true;fi
  notice "SUCCESS: installed $TARGET"
  notice "KDE app menu: AssetForge 1.0.0 (desktop file: $DESKTOP)"
  notice "To launch the NEW version: $WRAPPER"
  notice 'Close any existing AssetForge 0.4.0 window. It will not update itself while running.'
  notice 'The AssetForge website form is a different application; this client installer does not change the website.'
  ;;
esac
