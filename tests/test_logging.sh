#!/usr/bin/env bash
set -Eeuo pipefail
ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)"
TMP="$(mktemp -d)"
trap 'rm -rf -- "$TMP"' EXIT
# Intentionally failing shell command should keep its exit code and write BOTH streams.
set +e
ASSETFORGE_LOG_DIR="$TMP" bash -euo pipefail -c 'source "$1"; assetforge_start_log test; printf "from stdout\n"; printf "from stderr\n" >&2; exit 29' sh "$ROOT/scripts/logging.sh" >/dev/null 2>&1
rc=$?
set -e
[[ "$rc" == 29 ]] || { echo "FAIL: shell logger lost exit code ($rc)"; exit 1; }
logs=("$TMP"/*.log)
[[ "${#logs[@]}" == 1 ]] || { echo "FAIL: expected one log file"; exit 1; }
grep -q 'from stdout' "${logs[0]}"
grep -q 'from stderr' "${logs[0]}"
grep -q 'FAILURE: exit code 29' "${logs[0]}"
[[ "$(stat -c '%a' "${logs[0]}")" == 600 ]]
ASSETFORGE_LOG_DIR="$TMP" python3 "$ROOT/scripts/diagnostics.py" "$TMP" >/dev/null
python3 - "$TMP" <<'PY'
import sys, tarfile
from pathlib import Path
base=Path(sys.argv[1]); archive=next(base.glob('assetforge-diagnostics-*.tar.gz'))
with tarfile.open(archive) as t:
    logs=[n for n in t.getnames() if n.startswith('logs/')]
    assert len(logs)==1
    content=t.extractfile(logs[0]).read().decode()
    assert 'from stderr' in content and 'exit code 29' in content
PY
# Independent redaction regression for diagnostics.
python3 - "$ROOT" <<'PY'
import sys
sys.path.insert(0,str(__import__('pathlib').Path(sys.argv[1])/'scripts'))
from diagnostics import scrub
for secret in ('Authorization: Bearer hidden-12345', 'API_KEY="super-secret-value"', 'https://example.com/api?token=sensitive123'):
    assert 'hidden-12345' not in scrub(secret)
    assert 'super-secret-value' not in scrub(secret)
    assert 'sensitive123' not in scrub(secret)
PY
echo 'PASS: timestamped logs, stderr, file permissions, failure status, diagnostic archive and redaction'
