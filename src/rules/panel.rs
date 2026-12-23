use super::*;
mod collection;
mod events;
mod groups;
mod launch;
mod manage;
mod order;
mod settings;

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
    Live(String),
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
        if !search {
            for path in &profile.groups {
                if let Some(tail) = path.strip_prefix(start) {
                    let mut group = &mut root;
                    for part in tail {
                        group = group.children.entry(part.clone()).or_default();
                    }
                }
            }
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
            if !app_name(rule).contains(&query)
                && !rule
                    .alias
                    .as_ref()
                    .is_some_and(|s| s.to_lowercase().contains(&query))
            {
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
            Item::App(_) | Item::Live(_) => {}
        }
    }
}

fn app_name(rule: &Rule) -> &str {
    rule.app.rsplit('\\').next().unwrap_or_default()
}

struct Panel {
    undo: Option<String>,
    picker: manage::Picker,
    live: collection::Collection,
    events: events::Tracker,
    source: String,
    file: Option<PathBuf>,
    config: Config,
    selected: usize,
    roots: Vec<String>,
    view: View,
    rows: Vec<Item>,
    click: Option<std::thread::JoinHandle<Option<bool>>>,
    approved: BTreeSet<(usize, String)>,
    demo: bool,
}

fn paths(profile: &Profile) -> impl Iterator<Item = &Vec<String>> {
    profile
        .groups
        .iter()
        .chain(profile.rules.iter().filter_map(|rule| match &rule.place {
            Place::Group(path) => Some(path),
            _ => None,
        }))
}

fn roots(profile: &Profile) -> Vec<String> {
    paths(profile)
        .filter_map(|path| path.first())
        .collect::<BTreeSet<_>>()
        .into_iter()
        .take(16)
        .cloned()
        .collect()
}

impl Panel {
    fn app(&self, index: usize, flyout: bool) -> Option<&Rule> {
        let n = if flyout {
            index
        } else if let Item::App(n) = self.rows.get(index)? {
            *n
        } else {
            return None;
        };
        let rule = self.config.profiles[self.selected].rules.get(n)?;
        matches!(rule.place, Place::Panel | Place::Group(_)).then_some(rule)
    }

    fn open_button(&mut self, index: usize) {
        self.view.path.clear();
        if index > 0
            && let Some(group) = self.roots.get(index - 1)
        {
            self.view.path.push(group.clone());
        }
    }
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

// 0/1 — профиль/выбранный профиль, 2 — переход, 3 — приложение, 4 — подпись, 5 — группа трея.
type Emit = extern "C" fn(i32, usize, *const u16);
type Update = extern "C" fn(*mut c_void, i32, usize, *const u16, usize, bool, Emit);
unsafe extern "C" {
    fn show_panel(
        ctx: *mut c_void,
        updates: *mut c_void,
        service: extern "C" fn(*mut c_void, i32, *mut u16) -> i32,
        failed: bool,
        update: Update,
        reorder: extern "C" fn(*mut c_void, usize, usize, i32) -> i32,
        group: extern "C" fn(*mut c_void, i32, usize, *mut u16, usize) -> i32,
        detect: extern "C" fn(*mut c_void) -> i32,
        click: extern "C" fn(*mut c_void, usize, i32, bool) -> i32,
        setting: extern "C" fn(*mut c_void, i32, i32) -> i32,
        states: extern "C" fn(*mut c_void, bool, *const usize, *mut u8, usize),
        launch: extern "C" fn(*mut c_void, usize, bool, i32, *mut u16, usize) -> i32,
        mode: i32,
        version: *const u16,
        demo: bool,
        tray: bool,
        visible: bool,
    ) -> i32;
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
    if action == 11 {
        panel.rows = Vec::new();
        return;
    }
    if (8..=10).contains(&action) {
        events::update(panel, action, index, emit);
        return;
    }
    // Список в трее не зависит от свёрнутых секций и не меняет открытую папку.
    if action == 6 || action == 7 {
        if let Some(root) = index.checked_sub(1).and_then(|i| panel.roots.get(i)) {
            if action == 7 {
                match panel.config.profiles[panel.selected]
                    .icons
                    .get(root)
                    .map(String::as_str)
                {
                    Some("collage") => emit(8, 1, wide("").as_ptr()),
                    Some(path) => {
                        emit(8, 2, wide(path).as_ptr());
                        return;
                    }
                    None => return,
                }
            }
            for (n, rule) in panel.config.profiles[panel.selected]
                .rules
                .iter()
                .enumerate()
            {
                if let Place::Group(path) = &rule.place
                    && path.first() == Some(root)
                {
                    emit(7, n, wide(&rule.app).as_ptr());
                    if action == 6
                        && let Some(alias) = &rule.alias
                    {
                        emit(9, n, wide(alias).as_ptr());
                    }
                }
            }
        }
        return;
    }
    let query = String::from_utf16_lossy(unsafe { std::slice::from_raw_parts(text, len) });
    match action {
        1 if index < panel.config.profiles.len() => {
            panel.live.grants.clear();
            panel.events = events::Tracker::default();
            panel.selected = index;
            panel.roots = roots(&panel.config.profiles[index]);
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
        4 => panel.open_button(index),
        _ => {}
    }
    let translate = panel.demo && en;
    for (i, name) in panel.roots.iter().enumerate() {
        emit(5, i + 1, wide(label(name, translate)).as_ptr());
        panel.events.emit(i, emit);
    }
    if action == 5 {
        emit(1, panel.selected, wide("").as_ptr());
        return;
    }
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
    if panel.view.path.is_empty() || !query.is_empty() {
        panel.live.append(&mut panel.rows, profile, &query);
    }
    let mut live_heading = false;
    for (i, row) in panel.rows.iter().enumerate() {
        match row {
            Item::Back => {
                let name = panel
                    .view
                    .path
                    .last()
                    .map(|s| label(s, translate))
                    .unwrap_or_default();
                let back = if en { "Back" } else { "Назад" };
                emit(6, i, wide(&format!("‹  {back}    {name}")).as_ptr());
            }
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
            Item::Live(path) => {
                if !live_heading {
                    emit(
                        4,
                        usize::MAX - 1,
                        wide(if en { "From tray" } else { "Из трея" }).as_ptr(),
                    );
                    live_heading = true;
                }
                emit(3, i, wide(path).as_ptr());
            }
            Item::App(n) => {
                let rule = &profile.rules[*n];
                emit(3, i, wide(&rule.app).as_ptr());
                if let Some(alias) = &rule.alias {
                    emit(9, i, wide(alias).as_ptr());
                }
            }
        }
    }
}

extern "C" fn click(ctx: *mut c_void, index: usize, action: i32, flyout: bool) -> i32 {
    // SAFETY: доступ к модели только из цикла сообщений. В поток уходит копия пути.
    let panel = unsafe { &mut *ctx.cast::<Panel>() };
    if action == 0 {
        let Some(task) = panel.click.as_ref() else {
            return -1;
        };
        if !task.is_finished() {
            return 0;
        }
        return if panel
            .click
            .take()
            .and_then(|task| task.join().ok())
            .flatten()
            == Some(true)
        {
            1
        } else {
            -1
        };
    }
    if panel.demo || panel.click.is_some() || !(1..=3).contains(&action) {
        return -1;
    }
    let path = if !flyout && let Some(Item::Live(path)) = panel.rows.get(index) {
        path.clone()
    } else if let Some(rule) = panel.app(index, flyout) {
        rule.app.clone()
    } else {
        return -1;
    };
    panel.click = std::thread::Builder::new()
        .spawn(move || crate::owners::forward(path, action as u8))
        .ok();
    if panel.click.is_some() { 0 } else { -1 }
}

extern "C" fn candidate(ctx: *mut c_void, name: *const u16, len: u32) -> bool {
    // SAFETY: обработчик снимка передаёт имя и контекст только до возврата.
    let (list, name) = unsafe {
        (
            &*ctx.cast::<Processes>(),
            std::slice::from_raw_parts(name, len as usize),
        )
    };
    list.candidates
        .contains(&String::from_utf16_lossy(name).to_lowercase())
}

fn detect_profile(config: &Config) -> Option<usize> {
    let mut list = Processes::default();
    for trigger in config.profiles.iter().filter_map(|p| p.trigger.as_deref()) {
        list.candidates
            .insert(trigger.rsplit('\\').next()?.to_string());
    }
    if list.candidates.is_empty() {
        return Some(0);
    }
    // SAFETY: оба обработчика вызываются последовательно до возврата из running_apps.
    let ok = unsafe { running_apps(std::ptr::from_mut(&mut list).cast(), visit, Some(candidate)) };
    ok.then(|| config.triggered(&list))
}

extern "C" fn detect(ctx: *mut c_void) -> i32 {
    // SAFETY: таймер окна вызывает обработчик из потока панели вне обновления.
    let panel = unsafe { &*ctx.cast::<Panel>() };
    detect_profile(&panel.config).map_or(-1, |i| i as i32)
}

pub fn show(portable: bool, demo: bool, tray: bool, visible: bool) -> Result<()> {
    let file = if demo {
        None
    } else {
        Some(location(portable)?)
    };
    let source = match &file {
        Some(path) => read(path, true)?,
        None => DEMO.to_owned(),
    };
    let config = parse(&source)?;
    let mode = if tray && config.profiles.iter().any(|p| p.trigger.is_some()) {
        i32::from(config.manual.is_none())
    } else {
        -1
    };
    let selected = config
        .manual
        .or_else(|| detect_profile(&config))
        .ok_or("processes")?;
    let mut panel = Panel {
        undo: None,
        picker: Default::default(),
        live: Default::default(),
        file,
        source,
        roots: roots(&config.profiles[selected]),
        config,
        selected,
        view: View::default(),
        rows: vec![],
        click: None,
        approved: BTreeSet::new(),
        events: events::Tracker::default(),
        demo,
    };
    let version = wide(env!("CARGO_PKG_VERSION"));
    let mut failed = false;
    loop {
        let mut service = updates::Updates::new(portable);
        // SAFETY: цикл сообщений завершается до освобождения модели и строки.
        match unsafe {
            show_panel(
                std::ptr::from_mut(&mut panel).cast(),
                std::ptr::from_mut(&mut service).cast(),
                updates::control,
                failed,
                update,
                order::reorder,
                groups::edit,
                detect,
                click,
                settings::setting,
                launch::states,
                launch::run,
                mode,
                version.as_ptr(),
                demo,
                tray,
                visible,
            )
        } {
            1 => return Ok(()),
            2 => return Err("already running"),
            3 => match service.restart(portable, demo) {
                Ok(()) => return Ok(()),
                Err("restore") => return Err("restore backup manually"),
                Err(_) => failed = true,
            },
            _ => return Err("window or tray registration"),
        }
    }
}

#[test]
fn trigger_priority_and_manual_override() {
    let config=parse("tray-commander:1\nselect\tbase\nprofile\tbase\t-\nprofile\tA\tC:\\A.exe\nprofile\tB\tC:\\B.exe").unwrap();
    let mut processes = Processes::default();
    processes.running.insert("d:\\a.exe".into());
    assert_eq!(config.triggered(&processes), 0);
    processes.running.insert("c:\\b.exe".into());
    assert_eq!(config.triggered(&processes), 2);
    processes.running.insert("c:\\a.exe".into());
    assert_eq!(config.triggered(&processes), 1);
    assert_eq!(config.select(&processes), 0);
}

#[test]
fn tray_targets() {
    let config = parse(DEMO).unwrap();
    let mut panel = Panel {
        undo: None,
        picker: Default::default(),
        live: Default::default(),
        file: None,
        source: DEMO.to_owned(),
        roots: roots(&config.profiles[0]),
        config,
        selected: 0,
        view: View::default(),
        rows: vec![],
        click: None,
        approved: BTreeSet::new(),
        events: events::Tracker::default(),
        demo: true,
    };
    assert_eq!(panel.roots, ["Связь", "Устройства", "Утилиты"]);
    panel.open_button(2);
    assert_eq!(panel.view.path, ["Устройства"]);
    assert_eq!(panel.view.rows(&panel.config.profiles[0], "").len(), 5);
    panel.open_button(0);
    assert!(panel.view.path.is_empty());
    assert_eq!(roots(&panel.config.profiles[1]), ["Связь"]);
    let mut data = DEFAULT.to_string();
    for i in 0..20 {
        data += &format!("app\tC:\\App{i}.exe\tgroup:G{i:02}/A\tremember\n");
    }
    let many = parse(&data).unwrap();
    let buttons = roots(&many.profiles[0]);
    assert_eq!(buttons.len(), 16);
    assert_eq!(buttons.last().unwrap(), "G15");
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
