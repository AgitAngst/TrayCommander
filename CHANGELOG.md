# Changelog

## 0.2.0

- Added `--owners` for bounded, anonymous registration and rectangle checks. Resolve known-folder prefixes and exclude conflicting GUIDs.
- Report invisible zero-size MSAA buttons separately in `--probe`.
- Added a two-process Windows 10 test for reversible hiding, callback delivery, controller failure and simulated taskbar recreation. Third-party icons remain untouched.

## 0.1.1

- Read closed overflow toolbars, prefer visible shell windows and avoid a second accessibility scan when MSAA already covers every button.

## 0.1.0

- Added the read-only, time-limited Windows tray probe and a job-wide peak memory measurement script.
