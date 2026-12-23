use std::collections::{BTreeMap, BTreeSet};
use std::ffi::c_void;
use std::fs::{self, File};
use std::io::{Read, Write};
use std::os::windows::ffi::OsStrExt;
use std::path::{Path, PathBuf};

pub mod panel;
mod updates;

const MAX: u64 = 1024 * 1024;
const DEFAULT: &str = "tray-commander:1\nselect\tauto\nprofile\tbase\t-\n";
type Result<T> = std::result::Result<T, &'static str>;

#[derive(Clone, Debug, PartialEq)]
enum Place {
    Pin,
    Panel,
    Hide,
    Group(Vec<String>),
}

struct Rule {
    alias: Option<String>,
    app: String,
    place: Place,
    launch: bool,
}

struct Profile {
    notifications: BTreeMap<String, String>,
    icons: BTreeMap<String, String>,
    name: String,
    trigger: Option<String>,
    rules: Vec<Rule>,
    groups: BTreeSet<Vec<String>>,
}

struct Config {
    manual: Option<usize>,
    profiles: Vec<Profile>,
}

fn executable(s: &str) -> Result<String> {
    local_file(s, ".exe").map(str::to_lowercase)
}

fn local_file<'a>(s: &'a str, extension: &str) -> Result<&'a str> {
    let b = s.as_bytes();
    if b.len() < 8
        || !b[0].is_ascii_alphabetic()
        || &b[1..3] != b":\\"
        || !s.to_ascii_lowercase().ends_with(extension)
        || s[3..].split('\\').any(|p| {
            p.is_empty()
                || p.ends_with(['.', ' '])
                || p.contains([':', '/', '"', '*', '?', '<', '>', '|'])
        })
    {
        return Err("path");
    }
    Ok(s)
}

fn label(s: &str) -> bool {
    !s.is_empty()
        && !s.chars().any(char::is_control)
        && s.len() <= 256
        && s.trim() == s
        && !s.contains(['/', '\\'])
        && !matches!(s, "." | "..")
}

fn group_path(path: &str) -> Result<Vec<String>> {
    let parts: Vec<_> = path.split('/').collect();
    if parts.len() > 3 || !parts.iter().all(|s| label(s)) {
        return Err("group");
    }
    Ok(parts.into_iter().map(str::to_owned).collect())
}

fn parse(text: &str) -> Result<Config> {
    if text.len() > MAX as usize {
        return Err("size");
    }
    let mut lines = text.trim_start_matches('\u{feff}').lines();
    if lines.next() != Some("tray-commander:1") {
        return Err("format");
    }
    let select = lines
        .next()
        .and_then(|s| s.strip_prefix("select\t"))
        .ok_or("selection")?;
    let mut profiles = Vec::<Profile>::new();
    let mut names = BTreeSet::new();
    let mut apps = BTreeSet::new();
    for line in lines {
        if line.is_empty() {
            continue;
        }
        if line.chars().any(|c| c.is_control() && c != '\t') {
            return Err("control");
        }
        let fields: Vec<_> = line.split('\t').collect();
        match fields.as_slice() {
            ["profile", name, trigger] => {
                if !label(name) || *name == "auto" || !names.insert(*name) {
                    return Err("profile");
                }
                if profiles.is_empty() && (*name != "base" || *trigger != "-") {
                    return Err("base");
                }
                let trigger = if *trigger == "-" {
                    None
                } else {
                    Some(executable(trigger)?)
                };
                profiles.push(Profile {
                    notifications: BTreeMap::new(),
                    icons: BTreeMap::new(),
                    groups: BTreeSet::new(),
                    name: name.to_string(),
                    trigger,
                    rules: vec![],
                });
                apps.clear();
            }
            ["notify", group, id] => {
                if !label(group) || id.is_empty() || id.len() > 512 || id.trim() != *id {
                    return Err("notify");
                }
                if profiles
                    .last_mut()
                    .ok_or("profile")?
                    .notifications
                    .insert(id.to_string(), group.to_string())
                    .is_some()
                {
                    return Err("duplicate");
                }
            }
            ["icon", group, source] => {
                if !label(group)
                    || (*source != "collage"
                        && (source.encode_utf16().count() >= 1024
                            || local_file(source, ".ico").is_err()))
                {
                    return Err("icon");
                }
                if profiles
                    .last_mut()
                    .ok_or("profile")?
                    .icons
                    .insert(group.to_string(), source.to_string())
                    .is_some()
                {
                    return Err("duplicate");
                }
            }
            ["group", path] => {
                if !profiles
                    .last_mut()
                    .ok_or("profile")?
                    .groups
                    .insert(group_path(path)?)
                {
                    return Err("duplicate");
                }
            }
            ["app", path, place, closed, ..] => {
                let alias = match &fields[4..] {
                    [] => None,
                    [name] if label(name) => Some(name.to_string()),
                    _ => return Err("name"),
                };
                let profile = profiles.last_mut().ok_or("profile")?;
                let app = executable(path)?;
                if !apps.insert(app.clone()) {
                    return Err("duplicate");
                }
                let place = match *place {
                    "pin" => Place::Pin,
                    "panel" => Place::Panel,
                    "hide" => Place::Hide,
                    other => {
                        Place::Group(group_path(other.strip_prefix("group:").ok_or("place")?)?)
                    }
                };
                let launch = match *closed {
                    "launch" => true,
                    "remember" => false,
                    _ => return Err("closed"),
                };
                profile.rules.push(Rule {
                    app,
                    place,
                    launch,
                    alias,
                });
            }
            _ => return Err("syntax"),
        }
    }
    if profiles.is_empty() {
        return Err("base");
    }
    let manual = if select == "auto" {
        None
    } else {
        Some(
            profiles
                .iter()
                .position(|p| p.name == select)
                .ok_or("selection")?,
        )
    };
    Ok(Config { manual, profiles })
}

#[derive(Default)]
struct Processes {
    candidates: BTreeSet<String>,
    paths: BTreeMap<u32, String>,
    running: BTreeSet<String>,
    uncertain: BTreeSet<String>,
}

type Visit = extern "C" fn(*mut c_void, u32, *const u16, u32, bool);
type Candidate = extern "C" fn(*mut c_void, *const u16, u32) -> bool;
unsafe extern "C" {
    fn running_apps(ctx: *mut c_void, emit: Visit, candidate: Option<Candidate>) -> bool;
}
unsafe extern "system" {
    fn MoveFileW(from: *const u16, to: *const u16) -> i32;
}

extern "C" fn visit(ctx: *mut c_void, pid: u32, path: *const u16, size: u32, known: bool) {
    // SAFETY: SDK передаёт буфер UTF-16 только на время синхронного вызова.
    let (list, wide) = unsafe {
        (
            &mut *ctx.cast::<Processes>(),
            std::slice::from_raw_parts(path, size as usize),
        )
    };
    let name = String::from_utf16_lossy(wide).to_lowercase();
    if known {
        list.running.insert(name.clone());
        list.paths.insert(pid, name);
    } else {
        list.uncertain.insert(name);
    }
}

impl Config {
    fn select(&self, processes: &Processes) -> usize {
        self.manual.unwrap_or_else(|| self.triggered(processes))
    }

    fn triggered(&self, processes: &Processes) -> usize {
        self.profiles
            .iter()
            .position(|p| {
                p.trigger
                    .as_ref()
                    .is_some_and(|app| processes.running.contains(app))
            })
            .unwrap_or(0)
    }

    fn evaluate(&self, processes: &Processes, registrations: &[u32]) -> String {
        let index = self.select(processes);
        let profile = &self.profiles[index];
        let mut live = BTreeMap::<&str, usize>::new();
        for pid in registrations {
            if let Some(path) = processes.paths.get(pid) {
                *live.entry(path).or_default() += 1;
            }
        }
        let (mut pin, mut panel, mut hide, mut group, mut launch, mut pending) = (0, 0, 0, 0, 0, 0);
        for rule in &profile.rules {
            if let Some(&n) = live.get(rule.app.as_str()) {
                match rule.place {
                    Place::Pin => pin += n,
                    Place::Panel => panel += n,
                    Place::Hide => hide += n,
                    Place::Group(_) => group += n,
                }
            } else if processes.running.contains(&rule.app)
                || processes
                    .uncertain
                    .contains(rule.app.rsplit('\\').next().unwrap_or_default())
            {
                pending += 1;
            } else if rule.launch {
                launch += 1;
            }
        }
        let unchanged = registrations.len() - pin - panel - hide - group;
        format!(
            "status=preview profile={} unchanged={unchanged} pin={pin} group={group} panel={panel} hide={hide} launch={launch} pending={pending} applied=0",
            index + 1
        )
    }
}

fn location(portable: bool) -> Result<PathBuf> {
    if portable {
        Ok(std::env::current_exe()
            .map_err(|_| "location")?
            .with_file_name("tray-commander.tsv"))
    } else {
        let root = PathBuf::from(std::env::var_os("LOCALAPPDATA").ok_or("location")?);
        if !root.is_absolute() {
            return Err("location");
        }
        Ok(root.join("TrayCommander").join("rules.tsv"))
    }
}

fn read(path: &Path, default: bool) -> Result<String> {
    let file = match File::open(path) {
        Ok(f) => f,
        Err(e) if default && e.kind() == std::io::ErrorKind::NotFound => {
            return Ok(DEFAULT.to_owned());
        }
        _ => return Err("read"),
    };
    let mut text = String::new();
    file.take(MAX + 1)
        .read_to_string(&mut text)
        .map_err(|_| "encoding")?;
    if text.len() > MAX as usize {
        return Err("size");
    }
    Ok(text)
}

fn save(dest: &Path, text: &str, replace: bool) -> Result<()> {
    parse(text)?;
    let tmp = dest.with_added_extension(format!("{}.tmp", std::process::id()));
    let mut file = File::create_new(&tmp).map_err(|_| "create")?;
    let written = file
        .write_all(text.as_bytes())
        .and_then(|_| file.sync_all());
    drop(file);
    let result = written.and_then(|_| {
        if replace {
            fs::rename(&tmp, dest)
        } else {
            // MoveFileW отказывает при наличии цели и работает также на FAT/exFAT.
            let wide = |path: &Path| {
                path.as_os_str()
                    .encode_wide()
                    .chain([0])
                    .collect::<Vec<_>>()
            };
            // SAFETY: буферы с завершающим нулём действуют до возврата.
            if unsafe { MoveFileW(wide(&tmp).as_ptr(), wide(dest).as_ptr()) } == 0 {
                Err(std::io::Error::last_os_error())
            } else {
                Ok(())
            }
        }
    });
    if result.is_err() {
        let _ = fs::remove_file(&tmp);
    }
    result.map_err(|_| "write")
}

pub fn transfer(portable: bool, import: bool, path: &Path) -> Result<()> {
    let current = location(portable)?;
    if import {
        let text = read(path, false)?;
        parse(&text)?;
        fs::create_dir_all(current.parent().ok_or("location")?).map_err(|_| "directory")?;
        if current.try_exists().map_err(|_| "read")? {
            let previous = read(&current, false)?;
            if previous != text && parse(&previous).is_ok() {
                save(&current.with_added_extension("bak"), &previous, true)?;
            }
        }
        save(&current, &text, true)
    } else {
        save(path, &read(&current, true)?, false)
    }
}

pub fn preview(portable: bool) -> Result<String> {
    let config = parse(&read(&location(portable)?, true)?)?;
    let registrations = crate::owners::registrations().ok_or("interface")?;
    let mut list = Processes::default();
    // SAFETY: снимок принадлежит текущему потоку, указатель не сохраняется.
    if !unsafe { running_apps(std::ptr::from_mut(&mut list).cast(), visit, None) } {
        return Err("processes");
    }
    Ok(config.evaluate(&list, &registrations))
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn rejects_invalid_rules() {
        for bad in [
            "..\\a.exe",
            "C:\\a\\..\\b.exe",
            "C:\\a.exe:ads",
            "C:\\app.bat",
            "\\\\server\\x.exe",
        ] {
            assert!(executable(bad).is_err());
        }
        let a = "app\tC:\\A.exe\tgroup:one/two/three\tlaunch\n";
        let text = format!("{DEFAULT}{a}");
        assert!(parse(&text).is_ok());
        assert!(parse(&text.replace("three", "three/four")).is_err());
        assert!(parse(&(text + &a.to_lowercase())).is_err());
        assert!(parse(&DEFAULT.replace("auto", "missing")).is_err());
    }

    #[test]
    fn process_priority_and_offline_rules() {
        let text = format!(
            "{DEFAULT}profile\twork\tC:\\a.exe\napp\tC:\\a.exe\tgroup:A/B/C\tlaunch\napp\tC:\\b.exe\tpanel\tlaunch\napp\tC:\\c.exe\tpin\tlaunch\napp\tC:\\d.exe\thide\tremember\nprofile\tgames\tC:\\b.exe\n"
        );
        let mut list = Processes::default();
        let config = parse(&text).unwrap();
        assert_eq!(config.select(&list), 0);
        for (pid, name) in [(1, "c:\\a.exe"), (2, "c:\\b.exe"), (3, "c:\\other.exe")] {
            list.paths.insert(pid, name.into());
            list.running.insert(name.into());
        }
        assert_eq!(config.select(&list), 1);
        assert_eq!(
            parse(&text.replace("auto", "games")).unwrap().select(&list),
            2
        );
        assert_eq!(
            config.evaluate(&list, &[1, 1, 3]),
            "status=preview profile=2 unchanged=1 pin=0 group=2 panel=0 hide=0 launch=1 pending=1 applied=0"
        );
        list.uncertain.insert("c.exe".into());
        assert!(
            config
                .evaluate(&list, &[2])
                .contains("panel=1 hide=0 launch=0 pending=2")
        );
    }
}
