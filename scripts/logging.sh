#!/usr/bin/env bash
# Shared, shell-agnostic AssetForge command log facility (source, do not execute).
# Logs stdout and stderr without echoing passwords or running env/trace dumps.
# Script execution status survives the EXIT trap, including failures.
assetforge_start_log() {
    local task="${1:?log task required}"
    [[ "$task" =~ ^[a-z][a-z0-9-]*$ ]] || { printf 'Invalid log task\n' >&2; return 2; }
    umask 077
    local home="${HOME:-${TMPDIR:-/tmp}}"
    local base="${ASSETFORGE_LOG_DIR:-$home/Downloads/logs}"
    mkdir -p -- "$base" || return 1
    ASSETFORGE_LOG_FILE="${base%/}/assetforge-${task}-$(date +%Y%m%d-%H%M%S)-$$.log"
    ( set -C; : > "$ASSETFORGE_LOG_FILE" ) || return 1
    chmod 600 -- "$ASSETFORGE_LOG_FILE" || return 1
    export ASSETFORGE_LOG_FILE
    trap 'assetforge_log_finish "$?"' EXIT
    exec > >(tee -a -- "$ASSETFORGE_LOG_FILE") 2>&1
    printf '[AssetForge] Task: %s\n' "$task"
    printf '[AssetForge] Started: %s\n' "$(date --iso-8601=seconds 2>/dev/null || date -u +%Y-%m-%dT%H:%M:%SZ)"
    printf '[AssetForge] Full log: %s\n' "$ASSETFORGE_LOG_FILE"
}
assetforge_log_finish() {
    local status="${1:-1}"
    trap - EXIT
    if [[ "$status" -eq 0 ]]; then
        printf '[AssetForge] SUCCESS: %s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    else
        printf '[AssetForge] FAILURE: exit code %s at %s\n' "$status" "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    fi
    printf '[AssetForge] Full log: %s\n' "${ASSETFORGE_LOG_FILE:-unavailable}"
    exit "$status"
}
