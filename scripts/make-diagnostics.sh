#!/usr/bin/env bash
# Create a shareable log archive; no database, tokens, server source or app documents.
set -Eeuo pipefail
ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)"
source "$ROOT/scripts/logging.sh"
assetforge_start_log "diagnostics"
command -v python3 >/dev/null || { echo 'python3 required for diagnostic report' >&2; exit 1; }
python3 "$ROOT/scripts/diagnostics.py" "$@"
