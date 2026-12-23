# Changelog

## 3.1.1

- Supplement the Windows 11 tray catalog with read-only notification settings. Require a matching running executable, window and shell-confirmed icon ID. Ignore stale history and duplicate registrations. Tested with a temporary catalog and a live icon on Windows 10; Windows 11 still needs validation.
- Keep one Windows 10 tray subscription across both right-click checks instead of reading the icon history twice. Abort on intervening notifications. Batch classic toolbar enumeration and query roles only for matching buttons.
- Allow the verified application to take foreground focus when opening its context menu. Disable animation for Tray Commander’s own tray menu and end it on deactivation. Exercise Escape against real test menus.
- Expose Windows taskbar settings in both placement modes and explain why standard apps require manual overflow placement. Automatic hiding still requires explicit support from the application.

## 3.1.0

- Add a single-use Ctrl+T drag mode for visible notification icons. Drop onto the panel or a group heading to save a rule. Drop onto the manager to preserve the current group and request cooperative hiding. Escape, lost capture and a 15-second timeout cancel the gesture.
- Check the application path, window, registration key and button geometry in isolated workers. Reject overlapping buttons and changes between checks. Keep ordinary Windows rearrangement outside drag mode.
- Allow participating apps to opt into automatic hiding with `Visibility::enableTransfer()`. Bind permission to the registration generation. Clicking the tile requests restoration and exempts the app from automatic hiding for the session.
- Separate automatic hiding from session permission for legacy rules and individual drops. Standard apps still require manual Windows overflow settings. The manager drop target was simulated on Windows 10; real mouse gestures and Windows 11 remain unverified.

## 3.0.0

- Collect verified tray applications in the background on startup and refresh the From tray section approximately every five seconds. Honor existing profile rules and exclude the current executable, Windows directory and ambiguous owners.
- Keep discovered tiles temporary. Drag a tile onto a group or the panel header to save it. Discovery alone never writes a rule or authorizes launching an application.
- Add a direct local EXE picker to the panel, including the empty state. Distinguish unavailable, empty, filtered and ambiguous catalog results.
- Remember the choice between manual Windows overflow settings and cooperative hiding. Selecting overflow revokes session permission to hide. Automatic movement of third-party registrations and dragging directly from the Windows notification area are not included.

## 2.9.0

- Move preferences into one Settings window with General, Groups, Notifications and Updates tabs. Keep app and profile actions directly in the panel menu. Remember the selected tab for the current session.
- Show the installed version, update status, retry, download and restart confirmation inside Settings. Background checks leave the foreground app alone. Keep all three policies, manual consent, signature checks and rollback.
- Display notifications, diagnostics and help inside the panel or Settings. Keep explicit confirmation for launches and sensitive rule changes.
- Reapply the Windows 11 Acrylic backdrop after leaving a group and on activation. Render free space with zero alpha and keep text opaque. Explain fallback when transparency is disabled, high contrast is active or Windows rejects the effect.
- Add window checks for settings, inline diagnostics and visibility permissions, plus simulated update results and compositor responses. Actual Windows 11 blur still needs verification.

## 2.8.0

- Embed the jade C and two tiles in the executable at 11 sizes from 16 to 256 px. Use this artwork for the panel window and header, with a monochrome header in contrast themes.
- Match the main notification icon to the Windows taskbar theme, including when the editor has been unloaded. Keep group numbers, custom icons, collages and event counts unchanged.

## 2.7.0

- Fix double-click startup: running the EXE without arguments opens the main panel and keeps the app in the tray when dismissed. Running it again brings the resident copy back. `--portable` works on its own, and `--tray` still starts hidden.
- Start without a console window, preserve redirected diagnostic output and show a visible error if normal startup fails.

- Add optional Windows accent and Acrylic panel background, a system drop shadow, and short hover, press and tile movement transitions. Respect contrast themes and reduced motion.
- Add opt-in group hotkeys and per-user startup. Preserve portable mode and leave another copy's startup entry intact.
- Accept a local EXE or an argument-free shortcut from Explorer after destination and path confirmation. Never launch a dropped file.
- Add searchable application names as an optional fifth TSV field. Clear custom names before downgrading.
- Check file availability and tray registration counts on demand, flag possible moves and allow confirmed path changes with launch approval reset.
- Undo the last saved rule edit in the current session and keep one backup of the previous valid configuration beside the TSV.

## 2.6.0

- Position the panel and quick grid on the tray button's monitor. Fall back to the cursor when Windows has no button rectangle. Fit the window to the available work area.
- Recalculate scale, text and layout after DPI and display changes. Preserve text in the editor. Honor Windows high contrast over the selected theme and add an inner focus outline.
- Allocate tile controls on first use instead of reserving 36 buttons on every opening. Request heap compaction after hiding and allocate extra process path storage only for long paths.
- Extend Windows 10 coverage with simulated secondary work areas, five scale factors, high contrast and a display change in the running panel.

## 2.5.0

- Explain exactly what Hide removes and where to manage ordinary tray icons in Windows. Include the route for restoring a tile.
- Extend the Windows 10 test fixture with three hidden-icon cases: no further owner action, replacement under the same ID, and an independent hide request by the owner. Compare process, button state, count and notification rectangle without using private generation markers to decide restoration.
- Keep direct third-party hiding disabled. The tests use a temporary icon and make no Explorer configuration changes.

## 2.4.0

- Manage app rules from the options menu. Move a tile to a group or the main panel, change launch confirmation, hide a tile or delete its rule. Hidden rules remain editable.
- Create, rename and delete profiles. Protect the default profile and update the startup selection when a profile is renamed or removed.
- Choose an executable to trigger a profile, remove the trigger or save manual or automatic startup selection. Selecting a trigger does not launch it.
- Clear cached launch approvals on rule or profile edits. Confirm rule removal, hiding and profile deletion before writing.

## 2.3.0

- Add **Add from tray…** to the options menu in the panel and resident mode. Scan on demand in an isolated worker with a three-second timeout.
- List one entry per executable, skipping Tray Commander and paths already configured in the active profile. Choose the main panel or an existing group, including nested groups.
- Show the full executable path and destination before saving. New rules ask before each launch. Canceling leaves the file untouched.

## 2.2.0

- Add cooperative icon hiding for applications that integrate the owner helper. Require an exact executable path, an active `hide` rule and **Allow hiding until exit**. The switch starts off and is unavailable in demo mode.
- Keep all visibility changes inside the icon owner's process. The owner checks the manager path, times out after 250 ms per request and restores its icon on loss of permission. A replacement registration gets its own state.
- Add a Windows taskbar settings shortcut for applications without integration. Tray Commander never forces those icons out of the tray.
- Add a Windows 10 integration test with a separate icon owner. Check the actual button state after toggling permission, exiting, terminating the manager and reusing an icon ID.

## 2.1.0

- Delay loading Windows libraries for file selection, accessibility, HTTP and common controls until first use.
- Release child windows, fonts, menu handles and cached rows after the panel has been hidden for three seconds. Keep quick switches warm and recreate controls on demand.
- Filter process names from a bounded snapshot before opening candidate processes. Fall back to Toolhelp if Windows returns an unsupported layout or the buffer cannot be allocated.
- Disable automatic update checks in the portable benchmark so network requests no longer distort the results.

## 2.0.0

- Enable group event counters in the tray panel options. Detect application starts and exits in the active profile and its nested groups. The initial snapshot does not count as activity.
- Map Windows toast notifications to groups with optional `notify` rows and exact AppUserModelIDs. Older versions require removing those rows. Use existing Windows permissions only. Process changes remain available if Windows denies access.
- Highlight group buttons until viewed, showing up to nine on the button and a larger count in its tooltip and menu. Counts represent observed changes, not unread messages. Five-second snapshots can miss brief events.
- Keep counters in memory. Do not extract notification text. Monitoring is off by default and disabled in demo mode.

## 1.9.0

- Right-click a tray group to choose a local ICO file, show an app collage or restore its number. The menu marks the current choice.
- Combine up to four available executable icons in rule order, including nested apps. Use a single icon at full size and fall back to the group number if no image is available.
- Save the selection per profile, carry it across group renames and remove it when deleting a group. Older versions require removing `icon` rows before downgrade. ICO files stay on disk and are not included in exports.

## 1.8.0

- Open group grids on hover after 250, 500 or 900 ms. Click-only remains the default. Choose a delay or read the explanation in the main tray panel's options.
- Cancel early departures, keep keyboard focus in the active app and allow 400 ms to move into the grid. Click access remains available when Windows cannot locate the icon.
- Save the delay alongside the rules, separately for portable copies. Demo changes last only for the session.

## 1.7.0

- Keep closed applications in their saved slots in the panel and numbered groups. Show grayscale EXE icons and a localized closed-state label. Restore color when the process starts, including external launches.
- Check visible applications when opening a view and every two seconds while it is open. Keep drag-and-drop, search and keyboard access available for closed apps.
- Click a gray tile or press Enter to launch its local executable without arguments. Show the full path with No selected by default. Ask each time for `remember`; for `launch`, keep approval for the path and profile until exit.
- Recheck processes and the rules file before launching. Refuse incomplete process information, missing or redirected paths, changed rules and demo launches. Keep tray actions for running applications.
- Added a desktop test with a temporary executable, pixel checks, cancellation, duplicate prevention, missing file handling, saved order and both confirmation modes.

## 1.6.0

- Restore Tray Commander's main and group buttons when Windows reports an automatic resume or a recreated taskbar.
- Retry incomplete tray registrations up to five times at one-second intervals, even if only a group failed. Keep the main panel available if a group cannot be restored. Do not delete a working button on a temporary update error.
- Extended the resident test to remove one demo group, then all demo registrations, and verify recovery after simulated Windows notifications.
- Added an independent recovery process to the test suite. It checks normal exit, crashes before and after callbacks, a replacement registration and an initially hidden icon. The installed app does not hide other applications' icons or run the test process.

## 1.5.0

- Added an experimental Windows 11 XAML tray path for default actions and context menus on visible app icons. Kept classic Windows 10 click handling.
- Verify the live executable registration, shell process, window, button identity, bounds, visibility and enabled state before invoking UI Automation. Reject a changed or ambiguous target.
- Skip double-clicks on XAML buttons to avoid executing two independent commands. Leave the original tray and pointer in place.
- Added an interactive UI Automation provider test and a Windows 11 mode for the WinForms tray test. Real Windows 11 validation is pending.

## 1.4.0

- Route single left clicks, double clicks and context menu requests from panel tiles and group grids through the classic Windows 10 tray. Leave the original icons in place and the pointer untouched.
- Match the executable path to a live registration and check the selected accessible button again before activation. Skip ambiguous registrations and unsupported toolbars. Never retry an uncertain action.
- Use the Windows double-click interval and movement thresholds to separate clicks from reordering. Demo applications stay isolated.
- Added a Windows desktop test with a separate WinForms application, event recording, a real context menu and a second icon for ambiguity checks.

## 1.3.0

- Added startup and daily GitHub Releases checks in resident mode. Choose Ask before installing (default), Install automatically or Disable automatic checks. Manual checks always ask first. Resident demos check manually only.
- Added bilingual update controls, explanation, version confirmation, error messages and a separate local or portable preference file. Profile imports do not change update policy.
- Verify the Windows x64 tag and SHA-256 image digest with a pinned RSA-3072 public key. Reject malformed versions, unsigned updates, altered images, oversized downloads and downgrades. Includes preview releases.
- Stage the new image beside the executable, retain the previous version as a backup, preserve portable and demo flags, and wait for tray readiness. Restore the old executable when startup fails.
- Added a release signing script, signature and feed checks, numeric version tests and rollback tests. The first upgrade from older builds requires manually replacing the executable.

## 1.2.1

- Fixed a source of flashing at the right edge of the desktop when switching tray groups. Keep the popup compact until the editor is explicitly opened.
- Hide the popup before releasing its icon handles, clipping region and animation layer. Cancel interrupted slides without moving the window to their final frame. Suppress overlapping DWM transitions on the resident window.
- Added a desktop regression check that switches groups twelve times during animation, checks the hidden popup size and verifies the original editor bounds on return.

## 1.2.0

- Replaced the vertical tray group list with a rounded, content-sized grid inspired by Windows 11. Each row fits up to five icons. Filenames remain available as tooltips and accessible button names.
- Added a 170 ms upward slide and fade with cubic easing. Windows client-area animation preferences are respected. The animation timer stops on completion or dismissal.
- Browse up to 30 icons per page, move focus with arrow keys and navigate larger groups with the mouse wheel or Page Up / Page Down. The empty state keeps an explicit Open group button.
- Retained the editable panel through the tray context menu and icon selection. Updated the desktop checks for icon placement and editor access.

## 1.1.0

- Left-click a numbered tray button to open a vertical list above it. Each row pairs an executable name with its small icon, a demo symbol or a fallback initial. The list includes nested apps even when the corresponding sections are collapsed.
- Show the group name, an empty state, and the item count or page number. Browse eight entries at a time with the wheel, page buttons or Page Up / Page Down.
- Select a row or Open group to return to the editable group grid. The main tray button and right-click menu keep their previous behavior. No app is launched.
- Release icon handles on page changes and dismissal. Extended desktop checks for row names, vertical placement, nested entries and returning to the grid.

## 1.0.0

- Create groups directly in the panel, including empty groups and subgroups up to three levels deep. Rename a whole subtree or confirm deletion to move its contents up one level. Conflicting sibling names block the operation.
- Drop between tiles, insert before or after a tile, swap positions within a group, or automatically adopt another tile's group. Move a tile to the panel header for root placement or to Back for the parent. Use the wheel to change pages during a drag.
- Added insertion markers, localized drop hints, keyboard shortcuts and an inline name editor. Refresh group tray buttons after edits. Demo changes stay in memory.
- Added optional `group` records to local and portable TSV settings. Existing profiles still load. Older builds cannot read the new records; keep a backup before downgrading.
- Extended model and Windows desktop tests for exact insertion, empty groups, nested renames, collision protection, deletion, cancellation and preservation of app rules.

## 0.9.0

- Defer resident panel controls, fonts and initial layout until the first opening. Continue registering group shortcuts and following process triggers while the panel has never been shown.
- Added a Windows x64 measurement script covering idle, visible and hidden states for demo and portable automatic profiles. Documented private memory, single-core CPU time and remaining budget overruns.

## 0.8.0

- Added automatic profile switching to resident mode. Check configured process names every five seconds while the panel is hidden, verify full executable paths and select the first matching profile in file order. Refresh tray shortcuts on changes.
- Added an Automatic menu option and a localized active-mode label. Manual selection stops monitoring until automatic selection is restored or the application restarts. Profiles without executable triggers require no timer.
- Added tests for trigger precedence, full-path matching, manual overrides and a portable Windows process lifecycle.

## 0.7.0

- Added drag-and-drop between visible application tiles and onto group headers, with a drop highlight and Escape to cancel. Alt+Up/Down reorders neighboring tiles on the current page. Reordering is disabled while searching.
- Save the active profile's new order and placement to the original local or portable TSV while retaining path spelling, closed-app policies, line endings and other profiles. Reject a changed settings snapshot and report write failures. Demo edits stay in memory.
- Refresh group shortcuts after moves and cover reordering, profile isolation, external edits and portable keyboard/mouse input with tests.

## 0.6.0

- Added `--tray`, `--portable --tray` and `--tray --demo`. The resident window starts hidden, with one main notification icon and numbered shortcuts for the first 16 top-level groups in panel order.
- Added direct group navigation, group names on the back button, per-icon tooltips and localized Open/Exit menus. Profile changes update the resident buttons. Closing the panel keeps the resident process running.
- Restricted resident mode to one instance per Windows session. Re-register icons on `TaskbarCreated`, retry a missing main button and remove owned registrations on exit. No Explorer modifications, startup entries or third-party icon changes.
- Added model tests and a Windows desktop smoke test for registration counts, duplicate instances, navigation, profile changes and cleanup.

## 0.5.0

- Added a native Windows panel preview with `--panel`, `--portable --panel` and a standalone `--demo` with fictional applications. The panel reads the selected profile once and leaves settings and third-party tray icons untouched.
- Added collapsible sections, three-level folder navigation, six-column pages, temporary profile switching and case-insensitive filename search across the profile.
- Added English and Russian controls, system/light/dark themes, keyboard navigation and filename feedback on focus, hover or click. Configured apps use letter tiles; demo icons use Windows fonts.
- Kept the panel session temporary: no background service, app launch, click forwarding or persistent tray buttons.

## 0.4.0

- Added `--links` to cross-check stable registrations against unique physical button rectangles in an isolated DPI-aware worker.
- Excluded collapsed overflow geometry, conflicting registrations and ambiguous or empty rectangles. Kept the read-only probe independent.
- Fixed intermittent fixture failures by reading actual MSAA child identifiers instead of assuming contiguous indexes.

## 0.3.0

- Added `--preview` for process-triggered profiles, explicit profile selection, three-level groups and closed-app policies. The report counts requested placements and leaves all icons unchanged.
- Added validated UTF-8 TSV imports, no-overwrite exports and separate local and portable storage. Reject invalid paths, duplicate applications, unsupported versions and files over 1 MiB.
- Isolated the test icon by process ID to distinguish concurrent fixture runs.

## 0.2.0

- Added `--owners` for bounded, anonymous registration and rectangle checks. Resolve known-folder prefixes and exclude conflicting GUIDs.
- Report invisible zero-size MSAA buttons separately in `--probe`.
- Added a two-process Windows 10 test for reversible hiding, callback delivery, controller failure and simulated taskbar recreation. Third-party icons remain untouched.

## 0.1.1

- Read closed overflow toolbars, prefer visible shell windows and avoid a second accessibility scan when MSAA already covers every button.

## 0.1.0

- Added the read-only, time-limited Windows tray probe and a job-wide peak memory measurement script.
