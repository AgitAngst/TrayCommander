# Changelog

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
