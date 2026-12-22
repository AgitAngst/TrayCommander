use std::collections::BTreeMap;
use std::ffi::c_void;

#[derive(Ord, PartialOrd, Eq, PartialEq)]
enum Key {
    Guid([u8; 16]),
    Window(usize, u32),
}

#[derive(Default)]
struct Snapshot(BTreeMap<Key, Option<(usize, bool, u32)>>);

impl Snapshot {
    fn add(&mut self, window: usize, id: u32, guid: [u8; 16], located: bool, pid: u32) {
        let key = if guid == [0; 16] {
            Key::Window(window, id)
        } else {
            Key::Guid(guid)
        };
        self.0
            .entry(key)
            .and_modify(|old| {
                if let Some((owner, seen, process)) = old {
                    if *owner != window || *process != pid {
                        *old = None;
                    } else {
                        *seen |= located;
                    }
                }
            })
            .or_insert(Some((window, located, pid)));
    }

    fn render(&self) -> String {
        let live = self.0.values().flatten();
        let located = live.clone().filter(|(_, located, _)| *located).count();
        format!(
            "source=traynotify status=observed live={} located={located}",
            live.count()
        )
    }
}

type Emit = extern "C" fn(*mut c_void, usize, u32, *const [u8; 16], i32, u32);
unsafe extern "C" {
    fn probe_owners(ctx: *mut c_void, emit: Emit) -> bool;
}

extern "C" fn emit(
    ctx: *mut c_void,
    window: usize,
    id: u32,
    guid: *const [u8; 16],
    located: i32,
    pid: u32,
) {
    // SAFETY: синхронный вызов на том же потоке; GUID копируется до возврата.
    unsafe { (*ctx.cast::<Snapshot>()).add(window, id, *guid, located != 0, pid) }
}

fn snapshot() -> Option<Snapshot> {
    let mut data = Snapshot::default();
    // SAFETY: указатель действует до конца перечисления и не сохраняется в COM.
    if unsafe { probe_owners(std::ptr::from_mut(&mut data).cast(), emit) } {
        Some(data)
    } else {
        None
    }
}

pub fn scan() -> String {
    snapshot()
        .map(|s| s.render())
        .unwrap_or_else(|| crate::report::Report::unavailable("interface"))
}

pub(crate) fn registrations() -> Option<Vec<u32>> {
    Some(
        snapshot()?
            .0
            .into_values()
            .flatten()
            .map(|(_, _, pid)| pid)
            .collect(),
    )
}

#[test]
fn duplicate_keys_and_conflicts() {
    let mut s = Snapshot::default();
    s.add(7, 1, [0; 16], false, 1);
    s.add(7, 1, [0; 16], true, 1);
    s.add(7, 2, [0; 16], false, 1);
    s.add(7, 3, [1; 16], true, 1);
    s.add(8, 3, [1; 16], true, 2);
    assert_eq!(
        s.render(),
        "source=traynotify status=observed live=2 located=1"
    );
}
