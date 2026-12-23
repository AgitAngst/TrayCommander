use super::*;
unsafe extern "C" {
    fn transfer_token(window: usize, pid: u32) -> u64;
}
pub(super) struct Source {
    pub path: String,
    pub window: usize,
    pub token: u64,
}

#[derive(Default)]
pub(super) struct Collection {
    job: Option<std::thread::JoinHandle<Option<Batch>>>,
    apps: Vec<String>,
    drag: Option<std::thread::JoinHandle<Option<Source>>>,
    pub grants: BTreeMap<String, (usize, u64)>,
    pub restored: BTreeSet<String>,
    release: Option<std::sync::mpsc::Sender<()>>,
}

struct Batch {
    apps: Vec<String>,
    status: u16,
}

fn classify(paths: impl Iterator<Item = Option<String>>, own: &str, windows: &str) -> Batch {
    let mut found = BTreeMap::new();
    let mut status = 1;
    for path in paths {
        let Some(path) = path
            .filter(|s| !s.chars().any(char::is_control))
            .and_then(|s| executable(&s).ok())
        else {
            status = 2;
            continue;
        };
        if path == own || path.starts_with(windows) {
            if status == 1 {
                status = 3;
            }
            continue;
        }
        *found.entry(path).or_insert(0usize) += 1;
    }
    // Переадресация по EXE допустима только для одной регистрации.
    let mut apps = Vec::new();
    for (path, count) in found {
        if count == 1 {
            apps.push(path);
        } else {
            status = 4;
        }
    }
    if !apps.is_empty() && matches!(status, 1 | 3) {
        status = 0;
    }
    apps.sort_by_cached_key(|s| s.rsplit('\\').next().unwrap_or_default().to_owned());
    Batch { apps, status }
}

fn collect() -> Option<Batch> {
    let own = std::env::current_exe().ok()?.to_str()?.to_lowercase();
    let windows = format!(
        "{}\\",
        std::env::var("SystemRoot")
            .ok()?
            .trim_end_matches('\\')
            .to_lowercase()
    );
    Some(classify(
        crate::owners::catalog()?
            .into_iter()
            .map(settings::process_path),
        &own,
        &windows,
    ))
}

impl Collection {
    pub(super) fn permit(&mut self, profile: &Profile, path: String, owner: (usize, u64)) -> bool {
        if self.restored.contains(&path) {
            return false;
        }
        if let Some(previous) = self.grants.get(&path) {
            return *previous == owner;
        }
        if !self.apps.contains(&path)
            || profile
                .rules
                .iter()
                .any(|r| r.app == path && !matches!(r.place, Place::Panel | Place::Group(_)))
        {
            return false;
        }
        self.grants.insert(path, owner);
        true
    }
    pub(super) fn begin_drag(&mut self, point: [i32; 2]) -> i32 {
        if self.drag.as_ref().is_some_and(|job| !job.is_finished()) {
            return -1;
        }
        let (tx, rx) = std::sync::mpsc::channel();
        self.release = Some(tx);
        self.drag = std::thread::Builder::new()
            .spawn(move || {
                let key = crate::owners::hit(point)?;
                let window = key[1] as usize | ((key[2] as usize) << 32);
                // SAFETY: только чтение свойства окна с повторной сверкой PID.
                let token = unsafe { transfer_token(window, key[0]) };
                let path = settings::process_path(key[0])?;
                rx.recv_timeout(std::time::Duration::from_secs(15)).ok()?;
                if crate::owners::hit(point)? != key || settings::process_path(key[0])? != path {
                    return None;
                }
                let path = executable(&path).ok()?;
                if !launch::local(&path) || path.chars().any(char::is_control) {
                    return None;
                }
                collect()?.apps.into_iter().find(|p| p == &path)?;
                // SAFETY: регистрация и путь повторно проверены после отпускания.
                let same = unsafe { transfer_token(window, key[0]) } == token;
                same.then_some(Source {
                    path,
                    window,
                    token,
                })
            })
            .ok();
        if self.drag.is_some() { 1 } else { -1 }
    }
    pub(super) fn cancel_drag(&mut self) {
        self.release = None;
    }
    pub(super) fn drop_path(&mut self) -> Result<Option<Source>> {
        if let Some(tx) = self.release.take() {
            let _ = tx.send(());
        }
        if self.drag.as_ref().is_some_and(|j| !j.is_finished()) {
            return Ok(None);
        }
        self.drag
            .take()
            .and_then(|j| j.join().ok().flatten())
            .map(Some)
            .ok_or("source")
    }
    pub(super) fn start(&mut self) -> i32 {
        if self.job.is_none() {
            self.job = std::thread::Builder::new().spawn(collect).ok();
        }
        i32::from(self.job.is_some())
    }
    pub(super) fn finish(&mut self, buf: &mut [u16]) -> i32 {
        if self.job.as_ref().is_some_and(|j| !j.is_finished()) {
            return -2;
        }
        let Some(batch) = self.job.take().and_then(|j| j.join().ok().flatten()) else {
            buf[0] = 5;
            return 0;
        };
        buf[0] = batch.status;
        let count = self.grants.len();
        self.grants.retain(|_, (window, token)| {
            // SAFETY: сверяем поколение без отправки сообщений в приложение.
            unsafe { transfer_token(*window, 0) == *token }
        });
        if self.apps == batch.apps && count == self.grants.len() {
            return 0;
        }
        self.apps = batch.apps;
        1
    }
    pub(super) fn append(&self, rows: &mut Vec<Item>, profile: &Profile, query: &str) {
        let query = query.to_lowercase();
        rows.extend(
            self.apps
                .iter()
                .chain(self.grants.keys().filter(|path| !self.apps.contains(path)))
                .filter(|app| app.contains(&query) && !profile.rules.iter().any(|r| r.app == **app))
                .cloned()
                .map(Item::Live),
        );
    }
}

#[test]
fn automatic_tiles_respect_rules_and_ambiguity() {
    let batch = |items: Vec<Option<&str>>| {
        classify(
            items.into_iter().map(|s| s.map(str::to_owned)),
            r"c:\demo\self.exe",
            "c:\\windows\\",
        )
    };
    assert_eq!(batch(vec![]).status, 1);
    assert_eq!(batch(vec![None]).status, 2);
    let a = r"C:\Demo\A.exe";
    let b = r"C:\Demo\B.exe";
    let data = batch(vec![
        Some(a),
        Some(b),
        Some(b),
        Some(r"C:\Windows\Explorer.exe"),
        Some(r"C:\Demo\Self.exe"),
    ]);
    assert_eq!(data.status, 4);
    assert_eq!(data.apps, [a.to_lowercase()]);
    let config=parse("tray-commander:1\nselect\tbase\nprofile\tbase\t-\napp\tC:\\Demo\\A.exe\thide\tremember\nprofile\tOther\t-\n").unwrap();
    let mut live = Collection {
        apps: data.apps,
        ..Default::default()
    };
    let mut status = [0];
    assert_eq!(live.finish(&mut status), 0);
    assert_eq!(status, [5]);
    let mut rows = vec![];
    live.append(&mut rows, &config.profiles[0], "");
    assert!(rows.is_empty());
    live.append(&mut rows, &config.profiles[1], "A.exe");
    assert!(matches!(&rows[..], [Item::Live(_)]));
    assert!(!live.permit(&config.profiles[0], a.to_lowercase(), (4, 1)));
    assert!(live.permit(&config.profiles[1], a.to_lowercase(), (4, 1)));
    assert!(!live.permit(&config.profiles[1], a.to_lowercase(), (4, 2)));
    live.apps.clear();
    rows.clear();
    live.append(&mut rows, &config.profiles[1], "");
    assert!(matches!(&rows[..], [Item::Live(_)]));
}
