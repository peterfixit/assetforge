#!/usr/bin/env bash
# Installs OS development packages only when explicitly called with --yes.
set -Eeuo pipefail
ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)"
source "$ROOT/scripts/logging.sh"
assetforge_start_log "install"
if [[ "${1:-}" != --yes ]]; then
    cat <<'HELP'
AssetForge build dependency installer (optional)
This changes installed system packages. Review this file, then run:
  bash scripts/install-build-deps.sh --yes
Supported: Fedora, Arch/Manjaro, Debian/Ubuntu. Qt6 6.4+ required.
HELP
    exit 0
fi
[[ -r /etc/os-release ]] || { echo 'Cannot identify distro' >&2; exit 1; }
# shellcheck disable=SC1091
source /etc/os-release
SUDO=(); if (( EUID != 0 )); then command -v sudo >/dev/null || exit 1; SUDO=(sudo); fi
case "${ID,,}" in
    arch|manjaro|endeavouros)
        "${SUDO[@]}" pacman -S --needed --noconfirm base-devel cmake ninja qt6-base qt6-wayland qrencode cups pkgconf ;;
    fedora|rhel|centos)
        "${SUDO[@]}" dnf install -y gcc-c++ cmake ninja-build qt6-qtbase-devel qt6-qtbase qt6-qtbase-gui qt6-qtwayland qrencode-devel cups-devel pkgconf-pkg-config ;;
    debian|ubuntu|linuxmint|pop)
        "${SUDO[@]}" apt-get update
        "${SUDO[@]}" apt-get install -y build-essential cmake ninja-build qt6-base-dev qt6-wayland libqt6sql6-sqlite libqrencode-dev libcups2-dev pkg-config ;;
    *) echo "Unsupported installer for ${ID}; install Qt6 Widgets, SQL, Network, PrintSupport, CMake and a C++17 toolchain manually." >&2; exit 2 ;;
esac
