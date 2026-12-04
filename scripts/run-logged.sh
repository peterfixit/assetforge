#!/usr/bin/env bash
# Launch a compiled AssetForge binary under a full terminal log; preserves exit status.
set -Eeuo pipefail
ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)"
source "$ROOT/scripts/logging.sh"
assetforge_start_log "launch"
APP="${1:-$ROOT/build/assetforge}"
if (( $# > 0 )); then shift; fi
[[ -x "$APP" ]] || { echo "Missing executable: $APP" >&2; exit 2; }
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-wayland}"
printf 'Qt platform: %s\n' "$QT_QPA_PLATFORM"
"$APP" "$@"
