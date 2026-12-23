use super::*;
use std::thread::JoinHandle;

type Toasts = BTreeSet<(String, u32)>;
struct Filter<'a> {
    ids: &'a BTreeMap<String, String>,
    items: Toasts,
}
unsafe extern "C" {
    fn tray_notifications(
        ctx: *mut c_void,
        emit: extern "C" fn(*mut c_void, *const u16, u32, u32),
    ) -> bool;
}
extern "C" fn collect(ctx: *mut c_void, name: *const u16, len: u32, id: u32) {
    // SAFETY: WinRT удерживает строку на время синхронного вызова.
    let (items, text) = unsafe {
        (
            &mut *ctx.cast::<Filter<'_>>(),
            std::slice::from_raw_parts(name, len as usize),
        )
    };
    if let Ok(value) = String::from_utf16(text)
        && items.ids.contains_key(&value)
    {
        items.items.insert((value, id));
    }
}

#[derive(Default)]
pub(super) struct Tracker {
    states: BTreeMap<usize, bool>,
    counts: [u16; 16],
    previous: Option<Toasts>,
    job: Option<JoinHandle<Option<Toasts>>>,
    unavailable: bool,
}

impl Tracker {
    pub(super) fn emit(&self, i: usize, emit: Emit) {
        emit(100 + i as i32, self.counts[i] as usize, wide("").as_ptr());
    }
    fn record(&mut self, roots: &[String], name: &str) {
        if let Some(i) = roots.iter().position(|root| root == name) {
            self.counts[i] = self.counts[i].saturating_add(1)
        }
    }
    fn processes(&mut self, profile: &Profile, roots: &[String], list: &Processes) {
        for (i, rule) in profile.rules.iter().enumerate() {
            if let Place::Group(path) = &rule.place {
                let active = list.running.contains(&rule.app);
                if !active && list.uncertain.contains(app_name(rule)) {
                    continue;
                }
                if self
                    .states
                    .insert(i, active)
                    .is_some_and(|old| active != old)
                {
                    self.record(roots, &path[0]);
                }
            }
        }
    }
    fn notifications(&mut self, profile: &Profile, roots: &[String], items: Option<Toasts>) {
        self.unavailable = items.is_none();
        let Some(items) = items else {
            self.previous = None;
            return;
        };
        if let Some(old) = self.previous.take() {
            for (id, _) in items.difference(&old) {
                if let Some(name) = profile.notifications.get(id) {
                    self.record(roots, name);
                }
            }
        }
        self.previous = Some(items);
    }
    fn finish(&mut self, profile: &Profile, roots: &[String]) {
        if self.job.as_ref().is_some_and(|j| j.is_finished())
            && let Some(job) = self.job.take()
        {
            self.notifications(profile, roots, job.join().ok().flatten());
        }
    }
    fn poll(&mut self, profile: &Profile, roots: &[String]) {
        if let Some(list) = launch::snapshot(
            profile
                .rules
                .iter()
                .filter(|r| matches!(r.place, Place::Group(_))),
        ) {
            self.processes(profile, roots, &list);
        }
        if profile.notifications.is_empty() {
            return;
        }
        self.finish(profile, roots);
        if self.job.is_some() {
            return;
        }
        let ids = profile.notifications.clone();
        self.job = std::thread::Builder::new()
            .spawn(move || {
                let mut filter = Filter {
                    ids: &ids,
                    items: Toasts::new(),
                };
                // SAFETY: сбор идёт в этом потоке до возврата из функции.
                let ok =
                    unsafe { tray_notifications(std::ptr::from_mut(&mut filter).cast(), collect) };
                ok.then_some(filter.items)
            })
            .ok();
        if self.job.is_none() {
            self.unavailable = true
        }
    }
}

pub(super) fn update(panel: &mut Panel, action: i32, index: usize, emit: Emit) {
    let tracker = &mut panel.events;
    match action {
        8 if !panel.demo => tracker.poll(&panel.config.profiles[panel.selected], &panel.roots),
        9 => *tracker = Tracker::default(),
        10 => tracker.finish(&panel.config.profiles[panel.selected], &panel.roots),
        _ => {}
    }
    if (1..=16).contains(&index) {
        tracker.counts[index - 1] = 0;
    }
    for i in 0..panel.roots.len() {
        tracker.emit(i, emit)
    }
    emit(116, usize::from(tracker.unavailable), wide("").as_ptr());
}

#[test]
#[ignore = "requires Windows notification access"]
fn notification_access() {
    let config=parse("tray-commander:1\nselect\tbase\nprofile\tbase\t-\ngroup\tTest\nnotify\tTest\tDemo.TrayCommander.Test\n").unwrap();
    let p = &config.profiles[0];
    let mut t = Tracker::default();
    t.poll(p, &roots(p));
    assert!(t.job.take().unwrap().join().unwrap().is_some());
}

#[test]
fn changes_only_after_baseline() {
    let config=parse("tray-commander:1\nselect\tbase\nprofile\tbase\t-\nnotify\tChat\tDemo.Chat\napp\tC:\\Demo\\Chat.exe\tgroup:Chat/Sub\tremember\n").unwrap();
    let p = &config.profiles[0];
    let groups = roots(p);
    let mut t = Tracker::default();
    let mut list = Processes::default();
    t.processes(p, &groups, &list);
    list.running.insert(p.rules[0].app.clone());
    t.processes(p, &groups, &list);
    t.processes(p, &groups, &list);
    list.running.clear();
    list.uncertain.insert("chat.exe".into());
    t.processes(p, &groups, &list);
    assert_eq!(t.counts[0], 1);
    list.uncertain.clear();
    t.processes(p, &groups, &list);
    for ids in [vec![1], vec![1, 2], vec![1, 2], vec![2]] {
        t.notifications(
            p,
            &groups,
            Some(ids.into_iter().map(|i| ("Demo.Chat".into(), i)).collect()),
        );
    }
    assert_eq!(t.counts[0], 3);
    t.notifications(p, &groups, None);
    assert!(t.unavailable);
    t.notifications(p, &groups, Some(Toasts::from([("Demo.Chat".into(), 4)])));
    assert_eq!(t.counts[0], 3);
}
