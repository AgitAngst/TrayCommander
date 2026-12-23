# Tray Commander

An experimental Windows x64 notification area panel by **AgitAngst**. Organize application rules into groups, open a group from its own tray button, and switch profiles when a program starts or exits.

**Preview limitation:** tiles show configured applications. They do not launch apps, forward clicks or replace third-party tray icons. Windows decides which buttons appear next to the clock and which go under the overflow arrow.

## Try it

Download `tray-commander.exe` from [Releases](https://github.com/AgitAngst/TrayCommander/releases) or build it below. Run from PowerShell:

```powershell
.\tray-commander.exe --demo
.\tray-commander.exe --tray --demo
```

The first command opens a temporary panel. The second starts a resident demo with a main button and three group buttons. Right-click a Tray Commander button and select **Exit** to stop it.

Click a numbered tray button for a compact grid of icons above it. Hover for filenames. Right-click the number and choose **Open group** to edit the group. The main tray button opens the full panel.

Click **+ Group** to create a group. Right-click its heading to create a subgroup, rename or delete it. Drop on the left or right edge of a tile to insert before or after it. Drop in the center to swap within a group or join the destination group. The panel header moves a tile back to the root.

Use `--panel` or `--tray` for your own rules. Place `--portable` before the command to use settings beside the executable. **Dragging tiles or editing groups outside the demo saves changes to the rules file.** Export a backup before importing a replacement or downgrading.

## Updates

Install version 1.3.0 manually once. In `--tray`, open **•••** to choose **Ask before installing** (default), **Install automatically**, or **Disable automatic checks**. Checks contact GitHub Releases at startup and daily, including previews. **Check for updates** always asks before installation. The resident demo offers manual checking only.

The updater checks an RSA-3072 signature over the release tag and SHA-256 digest before replacing the executable. It needs a writable directory. It keeps a `.bak` file and rolls back if the new tray fails to start. The detached update signature is separate from Windows Authenticode. [Details](docs/updates.md).

## Build and test

Windows x64, Visual Studio 2022 with Desktop development with C++ and Windows SDK, Rust 1.98.1 (`x86_64-pc-windows-msvc`).

```powershell
cargo fmt --check
cargo clippy --locked --workspace --all-targets -j 4 -- -D warnings
cargo test --locked -j 4
cargo build --release --locked -j 4
.\target\release\tray-commander.exe --demo
```

Tested locally on Windows 10 build 19045. A user confirmed the previous 0.9.0.11 preview on Windows 11; the new group editor still needs Windows 11 validation. Some read-only diagnostics rely on undocumented Windows shell interfaces and may be unavailable. Interactive tests are separate from the automated build.

## Documentation

[Руководство](docs/README.md) · [Панель и группы](docs/panel.md) · [Правила и профили](docs/rules.md) · [Замеры](docs/resident-cost.md) · [Changelog](CHANGELOG.md)
