use std::collections::BTreeMap;
use std::ffi::c_void;

#[derive(Ord, PartialOrd, Eq, PartialEq)]
enum Key {
    Guid([u8; 16]),
    Window(usize, u32),
}

#[derive(Default)]
struct Snapshot(BTreeMap<Key, Option<(usize, bool)>>);

impl Snapshot {
    fn add(&mut self, window: usize, id: u32, guid: [u8; 16], located: bool) {
        let key = if guid == [0; 16] {
            Key::Window(window, id)
        } else {
            Key::Guid(guid)
        };
        self.0
            .entry(key)
            .and_modify(|old| {
                if let Some((owner, seen)) = old {
                    if *owner != window {
                        *old = None;
                    } else {
                        *seen |= located;
                    }
                }
            })
            .or_insert(Some((window, located)));
    }

    fn render(&self) -> String {
        let live = self.0.values().flatten();
        let located = live.clone().filter(|(_, located)| *located).count();
        format!(
            "source=traynotify status=observed live={} located={located}",
            live.count()
        )
    }
}

type Emit = extern "C" fn(*mut c_void, usize, u32, *const [u8; 16], i32);
unsafe extern "C" {
    fn probe_owners(ctx: *mut c_void, emit: Emit) -> bool;
}

extern "C" fn emit(ctx: *mut c_void, window: usize, id: u32, guid: *const [u8; 16], located: i32) {
    // SAFETY: синхронный вызов на том же потоке; GUID копируется до возврата.
    unsafe { (*ctx.cast::<Snapshot>()).add(window, id, *guid, located != 0) }
}

pub fn scan() -> String {
    let mut data = Snapshot::default();
    // SAFETY: указатель действует до конца перечисления и не сохраняется в COM.
    if unsafe { probe_owners(std::ptr::from_mut(&mut data).cast(), emit) } {
        data.render()
    } else {
        crate::report::Report::unavailable("interface")
    }
}

#[test]
fn duplicate_keys_and_conflicts() {
    let mut s = Snapshot::default();
    s.add(7, 1, [0; 16], false);
    s.add(7, 1, [0; 16], true);
    s.add(7, 2, [0; 16], false);
    s.add(7, 3, [1; 16], true);
    s.add(8, 3, [1; 16], true);
    assert_eq!(
        s.render(),
        "source=traynotify status=observed live=2 located=1"
    );
}
