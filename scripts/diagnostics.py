#!/usr/bin/env python3
"""Export a redacted AssetForge-only terminal/runtime log bundle. No project data."""
from __future__ import annotations
import hashlib
import io
import json
import os
from pathlib import Path
import platform
import re
import sys
import tarfile
from datetime import datetime, timezone

SECRETS = [
    re.compile(r"(?i)(\bBearer\s+)[^\s\"']+"),
    re.compile(r"(?i)(\b(?:password|passwd|token|api[_-]?key|secret|authorization|cookie|session[_-]?id)\s*(?:[:=]|\s)\s*)[^\s,;&]+"),
    re.compile(r"(?i)(--(?:password|token|api[_-]?key|secret)(?:=|\s+))\S+"),
    re.compile(r"(?i)([?&](?:token|access_token|api_key|password)=)[^&#\s]+"),
]


def scrub(content: str) -> str:
    for pattern in SECRETS:
        content = pattern.sub(r"\1[REDACTED]", content)
    return content


def main() -> int:
    base = Path(os.environ.get("ASSETFORGE_LOG_DIR") or (Path.home() / "Downloads" / "logs"))
    destination = Path(sys.argv[1]).expanduser() if len(sys.argv) > 1 else Path.home() / "Downloads"
    destination.mkdir(parents=True, exist_ok=True)
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    outfile = destination / f"assetforge-diagnostics-{stamp}-{os.getpid()}.tar.gz"
    selected = sorted(base.glob("assetforge-*.log")) if base.is_dir() else []
    manifest = {
        "generated_utc": datetime.now(timezone.utc).isoformat(),
        "app": "AssetForge", "version": "0.3.2", "python": platform.python_version(),
        "system": platform.system(), "architecture": platform.machine(),
        "log_count": 0, "sha256": {},
        "note": "Only redacted log files are included. No SQLite databases, user documents, credentials, or private server source. Review the archive before sharing.",
    }
    fd = os.open(outfile, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "wb") as raw, tarfile.open(fileobj=raw, mode="w:gz") as archive:
        for log in selected:
            if not log.is_file() or log.is_symlink():
                continue
            data = scrub(log.read_text(encoding="utf-8", errors="replace")).encode("utf-8")
            name = "logs/" + log.name
            info = tarfile.TarInfo(name)
            info.size = len(data); info.mode = 0o600; info.mtime = 0
            archive.addfile(info, io.BytesIO(data))
            manifest["sha256"][name] = hashlib.sha256(data).hexdigest()
            manifest["log_count"] += 1
        payload = json.dumps(manifest, indent=2).encode("utf-8")
        info = tarfile.TarInfo("manifest.json")
        info.size = len(payload); info.mode = 0o600; info.mtime = 0
        archive.addfile(info, io.BytesIO(payload))
    print("Diagnostic archive:", outfile)
    print("Included log files:", manifest["log_count"])
    print("Review the archive before uploading; automated secret redaction cannot guarantee detection of every private value.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
