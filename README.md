# Tray Commander

An experimental Windows x64 notification area panel by **AgitAngst**. Organize application rules into groups, open a group from its own tray button, and switch profiles when a program starts or exits.

**Closed apps:** the tile stays in its saved position and turns gray. Click it or press Enter to launch the local EXE. Check the full path before confirming. `remember` asks each time; `launch` remembers approval for this path in the current profile until Tray Commander exits. No automatic launches. Only import rules you trust.

**Windows 10 classic tray:** click, double-click or right-click a running app in the panel or a numbered group. Tray Commander asks Windows to activate the matching tray button or open its menu. This requires one identifiable icon per executable. The original stays available. Demo tiles and ambiguous matches do not forward actions.

**Windows 11 XAML tray (experimental):** for a visible, unobstructed icon, a click requests the default action and a right-click requests the menu through UI Automation. Double-clicks and icons behind the closed arrow are unsupported. Tested with a simulated provider on Windows 10. Actual Windows 11 tray behavior is unverified.

## Try it

**Double-click `tray-commander.exe` to open the panel.** Press Esc or click outside to keep it running in the tray. Double-click the EXE again to reopen it. Right-click the tray button and choose **Exit** to quit. Use `--tray` for a hidden start or `--portable` to keep settings beside the EXE.

The **From tray** section lists detected apps automatically. Drag a tile onto a group to save it, or choose **+ Add EXE** to add a local executable without launching it. Use **••• → Add from tray…** for manual selection. System paths, ambiguous registrations and apps already covered by rules are excluded from automatic collection. Detection depends on the Windows shell and may fail on Windows 11.

**Drag from tray:** open the panel, press Ctrl+T and drag a visible icon by the clock onto the panel, a group heading or the visible Tray Commander icon. Esc cancels. Dropping on the manager keeps the current group and requests hiding when supported. Physical drag behavior and Windows 11 still need verification.

**Cooperative hiding:** only an app integrating `native/owner_visibility.h` with `enableTransfer()` can automatically hide its own icon. Click its tile to request restoration. In **••• → Settings… → Groups → Hide completely**, automatic hiding is on by default for these apps. **Hide rules and drops until exit** enables legacy `hide` rules and individual drop requests. The app restores its icon if the manager exits or stops responding. For standard apps use **Windows overflow → Windows taskbar settings…** and move them manually.

In `--tray`, open **••• → Settings… → Groups** to enable group hover (250, 500 or 900 ms). Click-only is the default.

Download `tray-commander.exe` from [Releases](https://github.com/AgitAngst/TrayCommander/releases) or build it below. Run from PowerShell:

```powershell
.\tray-commander.exe --demo
.\tray-commander.exe --tray --demo
```

The first command opens a temporary panel. The second starts a resident demo with a main button and three group buttons. Right-click a Tray Commander button and select **Exit** to stop it.

Click a numbered tray button for a compact grid of icons above it. Hover for filenames. Right-click the number and choose **Open group** to edit the group. The main tray button opens the full panel.

After a resume or taskbar recreation notification, Tray Commander restores its own buttons. If a group button stays unavailable after five retries, use the main button to reach the group. Existing application icons stay under Windows control.

Click **+ Group** to create a group. Right-click its heading to create a subgroup, rename or delete it. Drop on the left or right edge of a tile to insert before or after it. Drop in the center to swap within a group or join the destination group. The panel header moves a tile back to the root.

Use `--panel` or `--tray` for your own rules. Place `--portable` before the command to use settings beside the executable. **Dragging tiles or editing groups outside the demo saves changes to the rules file.** Export a backup before importing a replacement or downgrading.

## Updates

If you have a version earlier than 1.3.0, install the latest executable manually once. In `--tray`, open **••• → Settings… → Updates** to choose **Ask before installing** (default), **Install automatically**, or **Disable automatic checks**. Checks contact GitHub Releases at startup and daily, including previews. **Check** always asks before installation. Choose **Update** or **Later** inside Settings. The resident demo offers manual checking only.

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
