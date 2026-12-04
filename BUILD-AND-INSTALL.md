# Build and install AssetForge 1.0.0

Use a Linux desktop with Wayland, a C++17 compiler, CMake, Qt 6 and libqrencode.

```sh
bash scripts/install-build-deps.sh
bash scripts/build.sh
bash scripts/run-logged.sh
```

The dependency script previews its changes by default. Add `--yes` only if you want it to install the listed packages. The build compiles the desktop app and runs the SQLite, sync and label tests without real account data.

To build and install a Wayland AppImage:

```sh
bash scripts/build-appimage.sh
bash scripts/install-desktop.sh --install
```

Build and install logs are normally under `~/Downloads/logs`. Keep a backup of the local database before upgrading.
