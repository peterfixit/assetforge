#!/usr/bin/env bash
# Read-only health check for the same Fedora loopback bridge used by assets.example.org.
set -Eeuo pipefail
umask 077
[[ ${EUID:-$(id -u)} != 0 ]] || { echo 'Run as the Fedora desktop user, not sudo.' >&2; exit 2; }
LOGDIR="${ASSETFORGE_LOG_DIR:-$HOME/Downloads/logs}"
mkdir -p -- "$LOGDIR"
LOG="$LOGDIR/ql800-bridge-$(date +%Y%m%d-%H%M%S)-$$.log"
exec > >(tee -a "$LOG") 2>&1
finish(){ local rc=$?; trap - EXIT; echo "[AssetForge] QL-800 bridge check exit=$rc; log=$LOG"; exit "$rc"; }
trap finish EXIT
command -v curl >/dev/null || { echo 'Missing curl.' >&2; exit 3; }
command -v python3 >/dev/null || { echo 'Missing python3.' >&2; exit 3; }
echo '[AssetForge] Checking existing website QL-800 bridge at 127.0.0.1:18769'
raw="$(curl --noproxy '*' --connect-timeout 2 --max-time 6 -fsS \
    -H 'Origin: https://assets.example.org' \
    -H 'Accept: application/json' \
    'http://127.0.0.1:18769/health')" || {
  echo 'STOP: Local AssetForge bridge is not responding. Run: systemctl --user status assetforge-label-bridge.service' >&2
  exit 4
}
python3 - "$raw" <<'PY'
import sys,json
try: d=json.loads(sys.argv[1])
except ValueError: sys.exit('STOP: Bridge returned invalid JSON')
if not isinstance(d,dict) or d.get('ok') is not True:sys.exit('STOP: Bridge is not ready')
print('Printer:',d.get('printer','missing'))
print('Bridge version:',d.get('version','unknown'))
print('Physical calibration:',d.get('orientation','managed by bridge'))
print('Supported profiles:',', '.join(str(x) for x in d.get('profiles',[])))
if d.get('printer')!='QL-800':sys.exit('STOP: Website bridge is configured for a different printer')
if not {'62-black-red','29-black'}.issubset(set(d.get('profiles',[]))):sys.exit('STOP: Expected website continuous-roll profiles are missing')
if d.get('orientation')=='unconfigured':sys.exit('STOP: Physical orientation calibration is incomplete')
print('PASS: QL-800 website bridge is ready. This did not send a print job.')
PY
if command -v lpstat >/dev/null;then
  echo '[AssetForge] CUPS queue state:'
  lpstat -p QL-800 -l || true
fi
