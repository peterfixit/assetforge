#!/usr/bin/env bash
set -Eeuo pipefail
ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)"
source "$ROOT/scripts/logging.sh"
assetforge_start_log "build"
BUILD_DIR="${BUILD_DIR:-$ROOT/build}"
GENERATOR="${CMAKE_GENERATOR:-Ninja}"
command -v cmake >/dev/null || { echo 'cmake is required' >&2; exit 1; }
command -v c++ >/dev/null || { echo 'A C++17 compiler is required' >&2; exit 1; }
if [[ "$GENERATOR" == Ninja ]] && ! command -v ninja >/dev/null; then GENERATOR='Unix Makefiles'; fi
cmake -S "$ROOT" -B "$BUILD_DIR" -G "$GENERATOR" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build "$BUILD_DIR" --parallel "${JOBS:-2}"
ctest --test-dir "$BUILD_DIR" --repeat until-fail:5 --output-on-failure
QT_QPA_PLATFORM=offscreen "$BUILD_DIR/assetforge" --qa-auto-sync-ui
QT_QPA_PLATFORM=offscreen "$BUILD_DIR/assetforge" --qa-ql800-bridge
python3 "$ROOT/tests/test_ql800_bridge_contract.py" "$BUILD_DIR/assetforge"
python3 "$ROOT/tests/test_asset_features_static.py"
python3 "$ROOT/tests/test_label_features_static.py"
python3 "$ROOT/tests/test_autosync_static.py"
printf '\nAssetForge compiled and tests passed.\nBinary: %s/assetforge\n' "$BUILD_DIR"
