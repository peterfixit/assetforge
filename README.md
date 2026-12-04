# AssetForge 1.0.0

A native Qt 6 asset register and maintenance tracker for Linux Wayland. Track equipment, inspections, faults, work orders, servicing and attachments offline. Export QR labels to PDF or print using a supported local print queue.

## Build and run

Requires a C++17 compiler, CMake, Qt 6 (Widgets, SQL/SQLite, Network, PrintSupport and Wayland), and libqrencode. Use `bash scripts/install-build-deps.sh` to preview distro-specific build dependencies.

```sh
bash scripts/build.sh
bash scripts/run-logged.sh
```

Run `bash scripts/build-appimage.sh` to build a Wayland AppImage from source. The first AppImage build downloads its versioned packaging tools; set `ASSETFORGE_OFFLINE=1` to require cached tools. See [build and install notes](BUILD-AND-INSTALL.md).

## Data and sync

The local database lives at `~/.local/share/assetforge-next/assets.sqlite`. Logs are written to `~/Downloads/logs`. A compatible AssetForge website connection is optional and starts unconfigured. With a connection configured, use **Pending changes** to compare queued and website values. Click an eligible queued value and then **Upload** to send only that value. Other supported differences remain queued. Delete removes only the queue entry after backup.

The public distribution does not include private server deployment or administration scripts. The optional local QL-800 bridge protocol is retained; the public build does not install a bridge. PDF export and ordinary supported print queues do not require it.
