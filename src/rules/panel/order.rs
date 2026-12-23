use super::*;

impl Panel {
    fn move_app(&mut self, from: usize, to: usize, zone: i32) -> Result<bool> {
        if let Some(Item::Live(app)) = self.rows.get(from) {
            let dest = match self.rows.get(to) {
                Some(Item::Heading(path, ..)) => path.join("/"),
                Some(Item::App(i)) => match &self.config.profiles[self.selected].rules[*i].place {
                    Place::Group(path) => path.join("/"),
                    _ => String::new(),
                },
                None if to == usize::MAX => String::new(),
                _ => return Ok(false),
            };
            return manage::add(self, &app.clone(), &dest);
        }
        let Some(Item::App(src)) = self.rows.get(from) else {
            return Ok(false);
        };
        let profile = &self.config.profiles[self.selected];
        if let Some(Item::App(dst)) = self.rows.get(to) {
            if src == dst {
                return Ok(false);
            }
            let target = profile.rules[*dst].place.clone();
            let swap = zone == 0 && target == profile.rules[*src].place;
            let dest = if swap {
                *dst
            } else {
                dst - usize::from(src < dst) + usize::from(zone > 0)
            };
            return self.commit_move(*src, dest, &target, swap);
        }
        let target = match self.rows.get(to) {
            Some(Item::Heading(path, ..)) => Place::Group(path.clone()),
            Some(Item::Back) if self.view.path.len() > 1 => {
                Place::Group(self.view.path[..self.view.path.len() - 1].to_vec())
            }
            Some(Item::Back) => Place::Panel,
            None if to == usize::MAX => Place::Panel,
            _ => return Ok(false),
        };
        let dest = profile
            .rules
            .iter()
            .rposition(|r| r.place == target)
            .map_or(*src, |last| last + usize::from(*src > last));
        self.commit_move(*src, dest, &target, false)
    }

    fn commit_move(&mut self, src: usize, dst: usize, target: &Place, swap: bool) -> Result<bool> {
        let place = match target {
            Place::Panel => "panel".to_string(),
            Place::Group(names) => format!("group:{}", names.join("/")),
            _ => return Ok(false),
        };
        let mut lines: Vec<_> = self.source.lines().collect();
        let mut profile = 0;
        let mut positions = vec![];
        for (i, line) in lines.iter().enumerate() {
            if line.starts_with("profile\t") {
                profile += 1;
            }
            if profile == self.selected + 1 && line.starts_with("app\t") {
                positions.push(i);
            }
        }
        let path = positions[src];
        let mut fields: Vec<_> = lines[path].split('\t').collect();
        fields[2] = &place;
        let changed = fields.join("\t");
        lines[path] = &changed;
        // Сохраняем на месте строки заголовков и пустые строки.
        let mut apps: Vec<_> = positions.iter().map(|i| lines[*i]).collect();
        if swap {
            apps.swap(src, dst);
        } else {
            let moved = apps.remove(src);
            apps.insert(dst, moved);
        }
        for (i, line) in positions.into_iter().zip(apps) {
            lines[i] = line;
        }
        let mut next = String::new();
        for (old, new) in self.source.split_inclusive('\n').zip(lines) {
            next.push_str(new);
            if old.ends_with("\r\n") {
                next.push_str("\r\n");
            } else if old.ends_with('\n') {
                next.push('\n');
            }
        }
        let profile = &self.config.profiles[self.selected];
        if let Place::Group(path) = &profile.rules[src].place
            && target != &profile.rules[src].place
            && !profile.groups.contains(path)
            && !profile
                .rules
                .iter()
                .enumerate()
                .any(|(i, r)| i != src && r.place == profile.rules[src].place)
        {
            next = groups::declare(&next, self.selected, path);
        }
        self.persist(next)
    }
}

pub(super) extern "C" fn reorder(ctx: *mut c_void, from: usize, to: usize, zone: i32) -> i32 {
    // SAFETY: отдельный синхронный вызов из цикла окна вне построения списка.
    let panel = unsafe { &mut *ctx.cast::<Panel>() };
    groups::status(panel.move_app(from, to, zone))
}

#[cfg(test)]
mod tests {
    use super::*;
    fn example() -> Panel {
        let source = DEMO.replace('\n', "\r\n").trim_end().to_owned();
        let config = parse(&source).unwrap();
        let view = View::default();
        Panel {
            undo: None,
            rows: view.rows(&config.profiles[0], ""),
            roots: roots(&config.profiles[0]),
            config,
            selected: 0,
            view,
            source,
            file: None,
            click: None,
            approved: BTreeSet::new(),
            picker: Default::default(),
            live: Default::default(),
            events: events::Tracker::default(),
            demo: true,
        }
    }
    #[test]
    fn reorder_and_move() {
        let mut p = example();
        let other = p.source.split_once("profile\tРабота").unwrap().1.to_owned();
        assert!(p.move_app(1, 3, 0).unwrap());
        assert_eq!(app_name(&p.config.profiles[0].rules[2]), "wireleaf.exe");
        assert_eq!(app_name(&p.config.profiles[0].rules[0]), "relay.exe");
        p.rows = p.view.rows(&p.config.profiles[0], "");
        assert!(p.move_app(3, 4, 0).unwrap());
        assert!(
            p.source
                .contains("Wireleaf.exe\tgroup:Устройства\tremember\r\n")
        );
        assert!(p.source.ends_with(&other));
    }
    #[test]
    fn external_edit_survives() {
        let mut p = example();
        let file = std::env::temp_dir().join(format!("panel-order-{}.tsv", std::process::id()));
        File::create_new(&file)
            .unwrap()
            .write_all(p.source.as_bytes())
            .unwrap();
        p.file = Some(file.clone());
        assert!(p.move_app(1, 2, 0).unwrap());
        assert_eq!(read(&file, false).unwrap(), p.source);
        p.rows = p.view.rows(&p.config.profiles[0], "");
        fs::write(&file, DEFAULT).unwrap();
        assert_eq!(p.move_app(1, 2, 0), Err("conflict"));
        assert_eq!(read(&file, false).unwrap(), DEFAULT);
        fs::remove_file(file).unwrap();
    }
    #[test]
    fn drop_to_parent_and_root_keeps_empty_group() {
        let mut p = example();
        p.selected = 1;
        p.view.path = vec!["Связь".into(), "Команда".into(), "Чат".into()];
        p.rows = p.view.rows(&p.config.profiles[1], "");
        p.move_app(1, 0, 0).unwrap();
        assert!(
            p.source
                .contains("Relay.exe\tgroup:Связь/Команда\tremember")
        );
        assert!(p.source.contains("group\tСвязь/Команда/Чат\r\n"));
        p.view.path.pop();
        p.rows = p.view.rows(&p.config.profiles[1], "");
        p.move_app(1, usize::MAX, 0).unwrap();
        assert!(p.source.contains("Relay.exe\tpanel\tremember"));
    }

    #[test]
    fn insert_at_edges_and_adopt_group() {
        for (zone, pos) in [(-1, 2), (0, 2), (1, 3)] {
            let mut p = example();
            p.move_app(1, 5, zone).unwrap();
            let rule = &p.config.profiles[0].rules[pos];
            assert_eq!(app_name(rule), "wireleaf.exe");
            assert_eq!(rule.place, Place::Group(vec!["Устройства".into()]));
        }
        let mut p = example();
        p.move_app(1, 3, -1).unwrap();
        assert_eq!(app_name(&p.config.profiles[0].rules[1]), "wireleaf.exe");
        p.rows = p.view.rows(&p.config.profiles[0], "");
        p.move_app(3, 1, 1).unwrap();
        assert_eq!(app_name(&p.config.profiles[0].rules[1]), "relay.exe");
    }
}
