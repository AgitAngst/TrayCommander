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

Use `--panel` or `--tray` for your own rules. Place `--portable` before the command to use settings beside the executable. **Dragging a tile in a non-demo panel saves the new order to the rules file.** Export a backup before importing a replacement.

## Build and test

Windows x64, Visual Studio 2022 with Desktop development with C++ and Windows SDK, Rust 1.98.1 (`x86_64-pc-windows-msvc`).

```powershell
cargo fmt --check
cargo clippy --locked --workspace --all-targets -j 4 -- -D warnings
cargo test --locked -j 4
cargo build --release --locked -j 4
.\target\release\tray-commander.exe --demo
```

Tested locally on Windows 10 build 19045. Windows 11 desktop validation is pending. Some read-only diagnostics rely on undocumented Windows shell interfaces and may be unavailable. Interactive tests are separate from the automated build.

## Documentation

[Руководство](docs/README.md) · [Панель и группы](docs/panel.md) · [Правила и профили](docs/rules.md) · [Замеры](docs/resident-cost.md) · [Changelog](CHANGELOG.md)
