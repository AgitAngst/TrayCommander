use super::*;

impl Panel {
    fn move_app(&mut self, from: usize, to: usize) -> Result<bool> {
        let Some(Item::App(src)) = self.rows.get(from) else {
            return Ok(false);
        };
        let profile = &self.config.profiles[self.selected];
        let (dest, place) = match self.rows.get(to) {
            Some(Item::App(dst)) if dst != src => (*dst, profile.rules[*dst].place.clone()),
            Some(Item::Heading(path, ..)) => {
                let target = Place::Group(path.clone());
                let Some(last) = profile.rules.iter().rposition(|r| r.place == target) else {
                    return self.commit_move(*src, *src, &target);
                };
                let insert = if *src > last { last + 1 } else { last };
                return self.commit_move(*src, insert, &target);
            }
            _ => return Ok(false),
        };
        self.commit_move(*src, dest, &place)
    }

    fn commit_move(&mut self, src: usize, dst: usize, target: &Place) -> Result<bool> {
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
        let moved = apps.remove(src);
        apps.insert(dst, moved);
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
        if next == self.source {
            return Ok(false);
        }
        let config = parse(&next)?;
        if let Some(file) = &self.file {
            if read(file, false)? != self.source {
                return Err("conflict");
            }
            save(file, &next, true)?;
        }
        self.source = next;
        self.config = config;
        self.roots = roots(&self.config.profiles[self.selected]);
        self.rows.clear();
        Ok(true)
    }
}

pub(super) extern "C" fn reorder(ctx: *mut c_void, from: usize, to: usize) -> i32 {
    // SAFETY: отдельный синхронный вызов из цикла окна вне построения списка.
    let panel = unsafe { &mut *ctx.cast::<Panel>() };
    match panel.move_app(from, to) {
        Ok(changed) => i32::from(changed),
        Err("conflict") => -2,
        Err(_) => -1,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn example() -> Panel {
        let source = DEMO.replace('\n', "\r\n").trim_end().to_owned();
        let config = parse(&source).unwrap();
        let view = View::default();
        Panel {
            rows: view.rows(&config.profiles[0], ""),
            roots: roots(&config.profiles[0]),
            config,
            selected: 0,
            view,
            source,
            file: None,
            demo: true,
        }
    }
    #[test]
    fn reorder_and_move() {
        let mut p = example();
        let other = p.source.split_once("profile\tРабота").unwrap().1.to_owned();
        assert!(p.move_app(1, 3).unwrap());
        assert_eq!(app_name(&p.config.profiles[0].rules[2]), "wireleaf.exe");
        p.rows = p.view.rows(&p.config.profiles[0], "");
        assert!(p.move_app(3, 4).unwrap());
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
        assert!(p.move_app(1, 2).unwrap());
        assert_eq!(read(&file, false).unwrap(), p.source);
        p.rows = p.view.rows(&p.config.profiles[0], "");
        fs::write(&file, DEFAULT).unwrap();
        assert_eq!(p.move_app(1, 2), Err("conflict"));
        assert_eq!(read(&file, false).unwrap(), DEFAULT);
        fs::remove_file(file).unwrap();
    }
}
