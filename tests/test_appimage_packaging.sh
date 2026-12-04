#!/usr/bin/env bash
# Offline regression tests for the deterministic Wayland-only AppImage pipeline.
# Uses a tiny compiled ELF and a mocked appimagetool; DOES NOT validate Qt itself.
set -Eeuo pipefail
ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)"
TMP="$(mktemp -d)"
trap 'rm -rf -- "$TMP"' EXIT
mkdir -p "$TMP/project/scripts" "$TMP/project/packaging" "$TMP/fake-bin" "$TMP/qt/platforms" "$TMP/qt/sqldrivers" "$TMP/qt/tls" "$TMP/qt/printsupport" "$TMP/qt/platformthemes" "$TMP/qt/imageformats" "$TMP/qt/wayland-shell-integration" "$TMP/logs" "$TMP/compiler"
cp "$ROOT/scripts/build-appimage.sh" "$ROOT/scripts/bundle-runtime.py" "$ROOT/scripts/logging.sh" "$TMP/project/scripts/"
cp "$ROOT/packaging/assetforge.desktop" "$ROOT/packaging/assetforge.svg" "$ROOT/packaging/assetforge.png" "$TMP/project/packaging/"
cat > "$TMP/compiler/helper.c" <<'C'
int helper_number(void){return 7;}
C
cat > "$TMP/compiler/main.c" <<'C'
#include <stdio.h>
#include <string.h>
extern int helper_number(void);
int main(int argc, char **argv){
 if(argc == 2 && strcmp(argv[1],"--qa-ql800-printer-alias") == 0){
  puts("MOCK_QL800_ALIAS_QA_PASS");
  return 0;
 }
 if(argc == 2 && strcmp(argv[1],"--qa-ql800-bridge") == 0){
  puts("MOCK_QL800_BRIDGE_QA_PASS");
  return 0;
 }
 if(argc == 2 && strcmp(argv[1],"--qa-auto-sync-ui") == 0){
  puts("MOCK_AUTOSYNC_GUI_PASS");
  return 0;
 }
 if(argc == 2 && strcmp(argv[1],"--qa-label-dialog") == 0){
  puts("MOCK_LABEL_DIALOG_QA_PASS");
  return 0;
 }
 if(argc == 2 && strcmp(argv[1],"--qa-label-pdf") == 0){
  puts("MOCK_LABEL_PDF_QA_PASS");
  return 0;
 }
 if(argc == 2 && strcmp(argv[1],"--smoke-test") == 0){
  if(helper_number()!=7) return 1;
  puts("MOCK_QT_SQLITE_SMOKE_PASS");
  return 0;
 }
 return 5;
}
C
cc -shared -fPIC -Wl,-soname,libassetforgebundle-test.so.1 -o "$TMP/compiler/libassetforgebundle-test.so.1" "$TMP/compiler/helper.c"
cc -Wl,-rpath,"$TMP/compiler" -L"$TMP/compiler" "$TMP/compiler/main.c" -l:libassetforgebundle-test.so.1 -o "$TMP/compiler/assetforge"
for relative in platforms/libqwayland.so platforms/libqoffscreen.so sqldrivers/libqsqlite.so tls/libqopensslbackend.so printsupport/libcupsprintersupport.so platformthemes/libqxdgdesktopportal.so imageformats/libqjpeg.so wayland-shell-integration/libxdg-shell.so; do
    cc -shared -fPIC -x c -o "$TMP/qt/$relative" - <<<'int mock_qt_plugin(void){return 1;}'
done
# A plugin that should NEVER be collected, with an unnecessary dependency.
mkdir -p "$TMP/qt/platforminputcontexts" "$TMP/qt/imageformats"
cc -shared -fPIC -x c -o "$TMP/qt/platforms/libqxcb.so" - <<<'int xcb(void){return 0;}'
cc -shared -fPIC -x c -o "$TMP/qt/imageformats/libqheif.so" - <<<'int heif(void){return 0;}'

cat > "$TMP/project/scripts/build.sh" <<'SH'
#!/usr/bin/env bash
set -Eeuo pipefail
mkdir -p "${BUILD_DIR:?}"
cp -- "${MOCK_BINARY:?}" "$BUILD_DIR/assetforge"
chmod 755 "$BUILD_DIR/assetforge"
SH
chmod +x "$TMP/project/scripts/build.sh"
cat > "$TMP/fake-bin/appimagetool" <<'SH'
#!/usr/bin/env bash
set -Eeuo pipefail
[[ $# == 2 ]] || exit 61
[[ -f "$1/assetforge.desktop" ]] || exit 62
[[ -x "$1/AppRun" ]] || exit 63
[[ ! -f "$1/usr/plugins/platforms/libqxcb.so" ]] || exit 64
[[ ! -f "$1/usr/plugins/imageformats/libqheif.so" ]] || exit 65
# Mock AppImage delegates to the already staged AppDir's wrapper.
printf '#!/usr/bin/env bash\nexec %q "$@"\n' "$1/AppRun" > "$2"
chmod +x "$2"
SH
chmod +x "$TMP/fake-bin/appimagetool"
(
 export ARCH=x86_64 ASSETFORGE_OFFLINE=1
 export ASSETFORGE_LOG_DIR="$TMP/logs"
 export QT_PLUGIN_DIR="$TMP/qt"
 export BUILD_DIR="$TMP/project/build"
 export MOCK_BINARY="$TMP/compiler/assetforge"
 export APPIMAGETOOL="$TMP/fake-bin/appimagetool"
 export HOME="$TMP"
 # Deliberate messy user Qt settings: the launcher must override them.
 export QT_PLUGIN_PATH='/invalid/user/qt'
 export QT_QPA_PLATFORM_PLUGIN_PATH='/invalid/user/platforms'
 bash "$TMP/project/scripts/build-appimage.sh" > "$TMP/run.log" 2>&1
)
APPDIR="$TMP/project/dist/AssetForge.AppDir"
[[ -s "$TMP/project/dist/assetforge-1.0.0-x86_64.AppImage" ]]
[[ -s "$TMP/project/dist/assetforge-1.0.0-x86_64.AppImage.sha256" ]]
[[ -f "$APPDIR/usr/plugins/platforms/libqwayland.so" ]]
[[ -f "$APPDIR/usr/plugins/sqldrivers/libqsqlite.so" ]]
[[ -f "$APPDIR/usr/plugins/printsupport/libcupsprintersupport.so" ]]
[[ -f "$APPDIR/usr/lib/libassetforgebundle-test.so.1" ]]
[[ ! -e "$APPDIR/usr/plugins/platforms/libqxcb.so" ]]
[[ ! -e "$APPDIR/usr/plugins/imageformats/libqheif.so" ]]
[[ ! -e "$APPDIR/usr/lib/libQt6XcbQpa.so.6" ]]
# ELF objects must remain byte-for-byte identical; never call patchelf or strip.
cmp "$TMP/compiler/libassetforgebundle-test.so.1" "$APPDIR/usr/lib/libassetforgebundle-test.so.1"
cmp "$TMP/compiler/assetforge" "$APPDIR/usr/bin/assetforge"
grep -q 'Selected 8 Qt plugins' "$TMP/run.log"
grep -q 'MOCK_QT_SQLITE_SMOKE_PASS' "$TMP/run.log"
grep -q 'MOCK_LABEL_PDF_QA_PASS' "$TMP/run.log"
grep -q 'MOCK_LABEL_DIALOG_QA_PASS' "$TMP/run.log"
grep -q 'MOCK_AUTOSYNC_GUI_PASS' "$TMP/run.log"
grep -q 'MOCK_QL800_BRIDGE_QA_PASS' "$TMP/run.log"
grep -q 'MOCK_QL800_ALIAS_QA_PASS' "$TMP/run.log"
grep -q 'SUCCESS:' "$TMP/run.log"
! grep -Ei 'linuxdeploy-plugin-qt|Setting rpath in ELF|Calling strip on library' "$TMP/run.log"
logs=("$TMP/logs"/*.log)
[[ ${#logs[@]} -eq 1 ]]
[[ "$(stat -c '%a' "${logs[0]}")" == 600 ]]
grep -q 'SUCCESS' "${logs[0]}"
# Verify no output archive is produced if a required plugin is missing.
rm -f "$TMP/qt/sqldrivers/libqsqlite.so"
if (export ARCH=x86_64 ASSETFORGE_OFFLINE=1 ASSETFORGE_LOG_DIR="$TMP/logs" QT_PLUGIN_DIR="$TMP/qt" BUILD_DIR="$TMP/project/build" MOCK_BINARY="$TMP/compiler/assetforge" APPIMAGETOOL="$TMP/fake-bin/appimagetool" HOME="$TMP"; bash "$TMP/project/scripts/build-appimage.sh") > "$TMP/negative.log" 2>&1; then
 echo 'FAIL: missing SQLite plugin accepted' >&2; exit 1
fi
grep -q 'required Qt6 plugin missing' "$TMP/negative.log"
echo 'PASS: minimal Qt plugin selection, library closure, byte-identical ELF, AppDir/final smoke tests, fail closed on missing SQLite (offline mock).'
