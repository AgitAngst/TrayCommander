use super::*;

fn placement(path: &[String]) -> String {
    if path.is_empty() {
        "panel".into()
    } else {
        format!("group:{}", path.join("/"))
    }
}

fn append_line(text: &mut String, line: &str, eol: &str) {
    if !text.ends_with('\n') {
        text.push_str(eol);
    }
    text.push_str(line);
    text.push_str(eol);
}

impl Panel {
    pub(super) fn persist(&mut self, next: String) -> Result<bool> {
        if next == self.source {
            return Ok(false);
        }
        let config = parse(&next)?;
        if let Some(file) = &self.file {
            if read(file, true)? != self.source {
                return Err("conflict");
            }
            if let Some(parent) = file.parent() {
                fs::create_dir_all(parent).map_err(|_| "directory")?;
            }
            save(&file.with_added_extension("bak"), &self.source, true)?;
            save(file, &next, true)?;
        }
        self.undo = Some(std::mem::replace(&mut self.source, next));
        self.events = events::Tracker::default();
        self.config = config;
        self.live.grants.retain(|app, _| {
            self.config.profiles[self.selected]
                .rules
                .iter()
                .any(|rule| {
                    rule.app == *app && matches!(rule.place, Place::Panel | Place::Group(_))
                })
        });
        self.roots = roots(&self.config.profiles[self.selected]);
        self.rows.clear();
        Ok(true)
    }

    fn heading(&self, index: usize) -> Result<&[String]> {
        match self.rows.get(index) {
            Some(Item::Heading(path, ..)) => Ok(path),
            _ => Err("group"),
        }
    }

    fn change_icon(&mut self, index: usize, source: &str) -> Result<bool> {
        let root = self
            .roots
            .get(index.checked_sub(1).ok_or("group")?)
            .ok_or("group")?;
        let mut number = 0;
        let mut next = String::new();
        let eol = if self.source.contains("\r\n") {
            "\r\n"
        } else {
            "\n"
        };
        let prefix = format!("icon\t{root}\t");
        for raw in self.source.split_inclusive('\n') {
            if raw.starts_with("profile\t") {
                number += 1;
                next.push_str(raw);
                if number == self.selected + 1 && !source.is_empty() {
                    append_line(&mut next, &format!("{prefix}{source}"), eol);
                }
            } else if number != self.selected + 1 || !raw.starts_with(&prefix) {
                next.push_str(raw);
            }
        }
        self.persist(next)
    }

    fn change_group(&mut self, action: i32, index: usize, name: &str) -> Result<bool> {
        let old = if action == 1 {
            self.view.path.clone()
        } else {
            self.heading(index)?.to_vec()
        };
        let creating = matches!(action, 1 | 2);
        let deleting = action == 4;
        let mut target = old.clone();
        if !creating {
            target.pop();
        }
        if !deleting {
            if !crate::rules::label(name) {
                return Err("name");
            }
            if target.len() >= 3 {
                return Err("depth");
            }
            target.push(name.to_owned());
            if target == old {
                return Ok(false);
            }
        }
        let profile = &self.config.profiles[self.selected];
        // Сравниваем только соседей, включая неявные узлы из старых файлов.
        let parent = if creating {
            old.as_slice()
        } else {
            &old[..old.len() - 1]
        };
        let siblings = paths(profile)
            .filter_map(|p| p.strip_prefix(parent)?.first())
            .filter(|part| creating || Some(*part) != old.last())
            .map(|s| s.to_lowercase())
            .collect::<BTreeSet<_>>();
        if deleting {
            if paths(profile)
                .filter_map(|p| p.strip_prefix(old.as_slice())?.first())
                .any(|s| siblings.contains(&s.to_lowercase()))
            {
                return Err("duplicate");
            }
        } else if siblings.contains(&name.to_lowercase()) {
            return Err("duplicate");
        }

        let eol = if self.source.contains("\r\n") {
            "\r\n"
        } else {
            "\n"
        };
        let mut next = String::new();
        let mut number = 0;
        let rewrite = |path: &[String]| {
            if !creating && let Some(tail) = path.strip_prefix(old.as_slice()) {
                let mut new = target.clone();
                new.extend_from_slice(tail);
                return new;
            }
            path.to_vec()
        };
        let mut declared = false;
        for raw in self.source.split_inclusive('\n') {
            let line = raw.trim_end_matches(['\r', '\n']);
            if line.starts_with("profile\t") {
                number += 1;
                next.push_str(raw);
                if number == self.selected + 1 && creating {
                    append_line(&mut next, &format!("group\t{}", target.join("/")), eol);
                }
                continue;
            }
            if number != self.selected + 1 || creating {
                next.push_str(raw);
                continue;
            }
            let ending = &raw[line.len()..];
            let fields: Vec<_> = line.split('\t').collect();
            match fields.as_slice() {
                ["notify", root, id] if old.len() == 1 && old[0] == *root => {
                    if !deleting {
                        next.push_str(&format!("notify\t{}\t{id}{ending}", target[0]));
                    }
                }
                ["icon", root, source] if old.len() == 1 && old[0] == *root => {
                    if !deleting {
                        next.push_str(&format!("icon\t{}\t{source}{ending}", target[0]));
                    }
                }
                ["group", path] => {
                    let parts = group_path(path)?;
                    if deleting && parts == old {
                        continue;
                    }
                    let new = rewrite(&parts);
                    declared |= new == target;
                    next.push_str(&format!("group\t{}{ending}", new.join("/")));
                }
                ["app", app, place, ..] if place.starts_with("group:") => {
                    let policy = fields[3..].join("\t");
                    let new = rewrite(&group_path(&place[6..])?);
                    next.push_str(&format!(
                        "app\t{app}\t{}\t{policy}{ending}",
                        placement(&new)
                    ));
                }
                _ => next.push_str(raw),
            }
        }
        // Переименованный неявный узел и родитель удалённого узла остаются и без плиток.
        if !creating && !declared && !target.is_empty() {
            next = declare(&next, self.selected, &target);
        }
        let changed = self.persist(next)?;
        self.view.folded.retain(|path| !path.starts_with(&old));
        Ok(changed)
    }
}

pub(super) fn declare(text: &str, selected: usize, path: &[String]) -> String {
    let eol = if text.contains("\r\n") { "\r\n" } else { "\n" };
    let mut next = String::new();
    let mut profile = 0;
    for raw in text.split_inclusive('\n') {
        next.push_str(raw);
        if raw.starts_with("profile\t") {
            if profile == selected {
                append_line(&mut next, &format!("group\t{}", path.join("/")), eol);
            }
            profile += 1;
        }
    }
    next
}

pub(super) fn status(result: Result<bool>) -> i32 {
    match result {
        Ok(changed) => i32::from(changed),
        Err("conflict") => -2,
        Err("duplicate") => -3,
        Err("name" | "group") => -4,
        Err("depth") => -5,
        _ => -1,
    }
}

pub(super) extern "C" fn edit(
    ctx: *mut c_void,
    action: i32,
    index: usize,
    buffer: *mut u16,
    len: usize,
) -> i32 {
    // SAFETY: окно передаёт изменяемый буфер UTF-16 и модель на время вызова.
    let (panel, buf) = unsafe {
        (
            &mut *ctx.cast::<Panel>(),
            std::slice::from_raw_parts_mut(buffer, len),
        )
    };
    if action >= 6 {
        return manage::command(panel, action, index, buf);
    }
    if action == 0 {
        let Ok(path) = panel.heading(index) else {
            return -4;
        };
        let name = wide(path.last().unwrap());
        if name.len() > len {
            return -4;
        }
        buf[..name.len()].copy_from_slice(&name);
        return path.len() as i32;
    }
    if !(1..=5).contains(&action) {
        return -4;
    }
    let end = buf.iter().position(|&c| c == 0).unwrap_or(len);
    let Ok(name) = String::from_utf16(&buf[..end]) else {
        return -4;
    };
    if action == 5 {
        return status(panel.change_icon(index, &name));
    }
    status(panel.change_group(action, index, name.trim()))
}

#[cfg(test)]
mod tests {
    use super::*;
    fn panel() -> Panel {
        let config = parse(DEMO).unwrap();
        Panel {
            undo: None,
            source: DEMO.into(),
            file: None,
            config,
            selected: 1,
            roots: vec![],
            view: View::default(),
            rows: vec![],
            click: None,
            approved: BTreeSet::new(),
            picker: Default::default(),
            live: Default::default(),
            events: events::Tracker::default(),
            demo: true,
        }
    }
    #[test]
    fn add_preserves_other_profile_and_rejects_duplicate() {
        let mut p = panel();
        let first = p.source.split("profile\tРабота").next().unwrap().to_owned();
        manage::add(&mut p, r"C:\Demo\New.exe", "Команда").unwrap();
        assert!(p.source.starts_with(&first));
        let saved = p.source.clone();
        assert_eq!(
            manage::add(&mut p, r"c:\demo\new.exe", ""),
            Err("duplicate")
        );
        assert_eq!(saved, p.source);
    }
    fn find(p: &mut Panel, name: &str) -> usize {
        p.rows = p.view.rows(&p.config.profiles[1], "");
        p.rows
            .iter()
            .position(|item| matches!(item,Item::Heading(path,..) if path.last().unwrap()==name))
            .unwrap()
    }
    #[test]
    fn icon_follows_root() {
        let mut p = panel();
        p.roots = roots(&p.config.profiles[1]);
        let root = p.roots[0].clone();
        assert!(p.change_icon(1, "collage").unwrap());
        assert!(p.change_icon(1, r"C:\Demo\Blue.ico").unwrap());
        assert!(p.change_icon(1, r"C:\Demo\Not.exe").is_err());
        let i = find(&mut p, &root);
        p.change_group(3, i, "Renamed").unwrap();
        assert_eq!(p.config.profiles[1].icons["Renamed"], r"C:\Demo\Blue.ico");
        assert!(p.config.profiles[0].icons.is_empty());
        let i = find(&mut p, "Renamed");
        p.change_group(4, i, "").unwrap();
        assert!(p.config.profiles[1].icons.is_empty());
    }
    #[test]
    fn empty_and_nested_groups() {
        let mut p = panel();
        assert!(p.change_group(1, 0, "Empty").unwrap());
        let row = find(&mut p, "Empty");
        assert_eq!(p.change_group(1, 0, "empty"), Err("duplicate"));
        assert_eq!(p.change_group(2, row, "A/B"), Err("name"));
        assert!(p.change_group(2, row, "Nested").unwrap());
        let row = find(&mut p, "Empty");
        p.change_group(3, row, "Renamed").unwrap();
        assert!(p.source.contains("group\tRenamed/Nested\n"));
        let row = find(&mut p, "Renamed");
        p.change_group(4, row, "").unwrap();
        assert!(p.source.contains("group\tNested\n"));
        assert!(!p.source.contains("Renamed"));
    }
    #[test]
    fn first_group_persists_without_an_existing_file() {
        let mut p = panel();
        let dir = std::env::temp_dir().join(format!("groups-{}", std::process::id()));
        let file = dir.join("rules.tsv");
        p.selected = 0;
        p.config = parse(DEFAULT).unwrap();
        p.source = DEFAULT.into();
        p.file = Some(file.clone());
        p.demo = false;
        assert!(p.change_group(1, 0, "New").unwrap());
        let saved = parse(&read(&file, false).unwrap()).unwrap();
        assert_eq!(roots(&saved.profiles[0]), ["New"]);
        let row = find_root(&mut p);
        assert!(p.change_group(4, row, "").unwrap());
        assert_eq!(read(&file, false).unwrap(), DEFAULT);
        let backup = file.with_added_extension("bak");
        assert!(read(&backup, false).unwrap().contains("group\tNew"));
        fs::remove_file(backup).unwrap();
        fs::remove_file(file).unwrap();
        fs::remove_dir(dir).unwrap();
    }

    fn find_root(p: &mut Panel) -> usize {
        p.rows = p.view.rows(&p.config.profiles[0], "");
        p.rows
            .iter()
            .position(|item| matches!(item, Item::Heading(..)))
            .unwrap()
    }

    #[test]
    fn preserve_apps_and_block_merges() {
        let mut p = panel();
        let row = find(&mut p, "Чат");
        assert_eq!(p.change_group(2, row, "D"), Err("depth"));
        p.change_group(1, 0, "Команда").unwrap();
        let row = find(&mut p, "Связь");
        assert_eq!(p.change_group(4, row, ""), Err("duplicate"));
        p.change_group(3, row, "Links").unwrap();
        assert!(p.source.contains("Relay.exe\tgroup:Links/Команда/Чат"));
        let row = find(&mut p, "Чат");
        p.change_group(4, row, "").unwrap();
        assert!(
            p.source
                .contains("Relay.exe\tgroup:Links/Команда\tremember")
        );
        assert!(
            p.source
                .starts_with(DEMO.split("profile\tРабота").next().unwrap())
        );
    }
}
