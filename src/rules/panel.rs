use super::*;

const DEMO: &str = "tray-commander:1
select\tbase
profile\tbase\t-
app\tC:\\Demo\\Wireleaf.exe\tgroup:Связь\tremember
app\tC:\\Demo\\Postbox.exe\tgroup:Связь\tremember
app\tC:\\Demo\\Relay.exe\tgroup:Связь\tremember
app\tC:\\Demo\\Wave.exe\tgroup:Устройства\tremember
app\tC:\\Demo\\Lens.exe\tgroup:Устройства\tremember
app\tC:\\Demo\\Screen.exe\tgroup:Устройства\tremember
app\tC:\\Demo\\Pocket.exe\tgroup:Устройства\tremember
app\tC:\\Demo\\Nimbus.exe\tgroup:Утилиты\tremember
app\tC:\\Demo\\Pulse.exe\tgroup:Утилиты\tremember
app\tC:\\Demo\\Tile.exe\tgroup:Утилиты\tremember
app\tC:\\Demo\\Mixer.exe\tgroup:Утилиты\tremember
profile\tРабота\t-
app\tC:\\Demo\\Postbox.exe\tpanel\tremember
app\tC:\\Demo\\Relay.exe\tgroup:Связь/Команда/Чат\tremember
";

#[derive(Default)]
struct Group {
    count: usize,
    apps: Vec<usize>,
    children: BTreeMap<String, Group>,
}

#[derive(Default)]
struct View {
    folders: bool,
    path: Vec<String>,
    folded: BTreeSet<Vec<String>>,
}

enum Item {
    Back,
    Heading(Vec<String>, usize, bool),
    App(usize),
}

impl View {
    fn rows(&self, profile: &Profile, query: &str) -> Vec<Item> {
        let mut root = Group::default();
        let mut rows = vec![];
        let search = !query.is_empty();
        let query = query.to_lowercase();
        let start = if search { &[][..] } else { &self.path[..] };
        if !start.is_empty() {
            rows.push(Item::Back);
        }
        for (index, rule) in profile.rules.iter().enumerate() {
            let path = match &rule.place {
                Place::Group(path) => path.as_slice(),
                Place::Panel => &[],
                _ => continue,
            };
            let Some(tail) = path.strip_prefix(start) else {
                continue;
            };
            if !app_name(rule).contains(&query) {
                continue;
            }
            let mut group = &mut root;
            for part in tail {
                group = group.children.entry(part.clone()).or_default();
                group.count += 1;
            }
            group.apps.push(index);
        }
        self.append(&root, start, search, &mut rows);
        rows
    }

    fn append(&self, group: &Group, path: &[String], search: bool, rows: &mut Vec<Item>) {
        rows.extend(group.apps.iter().copied().map(Item::App));
        for (name, child) in &group.children {
            let mut next = path.to_vec();
            next.push(name.clone());
            let open = search || !(self.folders || self.folded.contains(&next));
            rows.push(Item::Heading(next.clone(), child.count, open));
            if open {
                self.append(child, &next, search, rows);
            }
        }
    }

    fn activate(&mut self, item: &Item) {
        match item {
            Item::Back => {
                self.path.pop();
            }
            Item::Heading(path, ..) if self.folders => self.path.clone_from(path),
            Item::Heading(path, ..) => {
                if !self.folded.remove(path) {
                    self.folded.insert(path.clone());
                }
            }
            Item::App(_) => {}
        }
    }
}

fn app_name(rule: &Rule) -> &str {
    rule.app.rsplit('\\').next().unwrap_or_default()
}

struct Panel {
    config: Config,
    selected: usize,
    view: View,
    rows: Vec<Item>,
    demo: bool,
}

fn label(s: &str, translate: bool) -> &str {
    if !translate {
        return s;
    }
    match s {
        "Связь" => "Messages",
        "Устройства" => "Devices",
        "Утилиты" => "Utilities",
        "Работа" => "Work",
        "Команда" => "Team",
        "Чат" => "Chat",
        _ => s,
    }
}

// 0/1 — профиль/выбранный профиль, 2 — переход, 3 — приложение, 4 — подпись.
type Emit = extern "C" fn(i32, usize, *const u16);
type Update = extern "C" fn(*mut c_void, i32, usize, *const u16, usize, bool, Emit);
unsafe extern "C" {
    fn show_panel(ctx: *mut c_void, update: Update, version: *const u16, demo: bool) -> bool;
}

fn wide(value: &str) -> Vec<u16> {
    value.encode_utf16().chain([0]).collect()
}

extern "C" fn update(
    ctx: *mut c_void,
    action: i32,
    index: usize,
    text: *const u16,
    len: usize,
    en: bool,
    emit: Emit,
) {
    // SAFETY: show_panel передаёт контекст и строку на время одного вызова без вложенности.
    let panel = unsafe { &mut *ctx.cast::<Panel>() };
    let query = String::from_utf16_lossy(unsafe { std::slice::from_raw_parts(text, len) });
    match action {
        1 if index < panel.config.profiles.len() => {
            panel.selected = index;
            panel.view.path.clear();
            panel.view.folded.clear();
        }
        2 => {
            panel.view.folders = !panel.view.folders;
            panel.view.path.clear();
        }
        3 if query.is_empty() => {
            if let Some(item) = panel.rows.get(index) {
                panel.view.activate(item);
            }
        }
        _ => {}
    }
    let translate = panel.demo && en;
    for (i, profile) in panel.config.profiles.iter().enumerate() {
        let name = if profile.name == "base" {
            if en { "Default" } else { "Основной" }
        } else {
            label(&profile.name, translate)
        };
        emit(i32::from(i == panel.selected), i, wide(name).as_ptr());
    }
    let profile = &panel.config.profiles[panel.selected];
    panel.rows = panel.view.rows(profile, &query);
    for (i, row) in panel.rows.iter().enumerate() {
        match row {
            Item::Back => emit(2, i, wide(if en { "‹  Back" } else { "‹  Назад" }).as_ptr()),
            Item::Heading(path, count, open) => {
                let name = path
                    .iter()
                    .skip(if query.is_empty() {
                        panel.view.path.len()
                    } else {
                        0
                    })
                    .map(|s| label(s, translate))
                    .collect::<Vec<_>>()
                    .join(" / ");
                let arrow = if *open { "⌄" } else { "›" };
                emit(
                    if query.is_empty() { 2 } else { 4 },
                    i,
                    wide(&format!("{arrow}   {name}    {count}")).as_ptr(),
                );
            }
            Item::App(n) => emit(3, i, wide(app_name(&profile.rules[*n])).as_ptr()),
        }
    }
}

pub fn show(portable: bool, demo: bool) -> Result<()> {
    let config = if demo {
        parse(DEMO)?
    } else {
        parse(&read(&location(portable)?, true)?)?
    };
    let mut list = Processes::default();
    // SAFETY: указатель доступен только при синхронном перечислении.
    if config.manual.is_none()
        && !unsafe { running_apps(std::ptr::from_mut(&mut list).cast(), visit) }
    {
        return Err("processes");
    }
    let selected = config.select(&list);
    drop(list);
    let mut panel = Panel {
        config,
        selected,
        view: View::default(),
        rows: vec![],
        demo,
    };
    let version = wide(env!("CARGO_PKG_VERSION"));
    // SAFETY: цикл сообщений завершается до освобождения модели и строки.
    if unsafe {
        show_panel(
            std::ptr::from_mut(&mut panel).cast(),
            update,
            version.as_ptr(),
            demo,
        )
    } {
        Ok(())
    } else {
        Err("window")
    }
}

#[test]
fn sections_and_search() {
    let config = parse(DEMO).unwrap();
    let profile = &config.profiles[0];
    let mut view = View::default();
    let rows = view.rows(profile, "");
    assert_eq!(rows.len(), 14);
    view.activate(&rows[0]);
    assert_eq!(view.rows(profile, "").len(), 11);
    assert_eq!(view.rows(profile, "WIRE").len(), 2);
    assert!(view.rows(profile, "missing").is_empty());
}

#[test]
fn folders_and_search() {
    let config = parse(DEMO).unwrap();
    let profile = &config.profiles[1];
    let mut view = View {
        folders: true,
        ..View::default()
    };
    for _ in 0..3 {
        let rows = view.rows(profile, "");
        view.activate(&rows[1]);
    }
    assert!(matches!(
        view.rows(profile, "")[..],
        [Item::Back, Item::App(1)]
    ));
    assert!(matches!(view.rows(profile, "post")[..], [Item::App(0)]));
    view.activate(&Item::Back);
    assert_eq!(view.path.len(), 2);
}

#[test]
fn skip_non_panel_rules() {
    let config = parse(&format!(
        "{DEFAULT}app\tC:\\A.exe\tpin\tremember\napp\tC:\\B.exe\thide\tlaunch"
    ))
    .unwrap();
    assert!(View::default().rows(&config.profiles[0], "").is_empty());
}
