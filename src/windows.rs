use crate::report::Report;
use std::os::windows::io::{AsRawHandle, FromRawHandle, OwnedHandle, RawHandle};

unsafe extern "C" {
    fn probe_job() -> RawHandle;
    fn probe_assign(job: RawHandle, process: RawHandle) -> i32;
    fn probe_build() -> u32;
    fn probe_scan(
        overflow: i32,
        ctx: RawHandle,
        emit: extern "C" fn(RawHandle, u32, i32),
        bounds: Option<extern "C" fn(RawHandle, u32, *const [i32; 4])>,
    );
}

pub(crate) struct Job(OwnedHandle);

impl Job {
    pub fn new() -> Option<Self> {
        // SAFETY: получаем новый дескриптор группы или NULL.
        let raw = unsafe { probe_job() };
        (!raw.is_null()).then(|| Self(unsafe { OwnedHandle::from_raw_handle(raw) }))
    }

    pub fn assign(&self, process: RawHandle) -> bool {
        // SAFETY: оба дескриптора живы на протяжении вызова.
        unsafe { probe_assign(self.0.as_raw_handle(), process) != 0 }
    }
}

pub fn build() -> u32 {
    // SAFETY: запрос версии ОС не принимает указателей.
    unsafe { probe_build() }
}

extern "C" fn emit(ctx: RawHandle, source: u32, action: i32) {
    // SAFETY: передан адрес локального отчёта, параллельных вызовов нет.
    let report = unsafe { &mut *ctx.cast::<Report>() };
    let counts = match source {
        1 => &mut report.uia,
        2 => &mut report.msaa,
        _ => {
            report.container = true;
            return;
        }
    };
    counts.buttons += 1;
    counts.actions += u32::from(action & 1 != 0);
    counts.zero_area += u32::from(action & 2 != 0);
}

pub fn scan(overflow: bool) -> String {
    read(overflow, false).render()
}

extern "C" fn bounds(ctx: RawHandle, source: u32, rect: *const [i32; 4]) {
    // SAFETY: прямоугольник прочитан до возврата в SDK; контекст принадлежит read.
    unsafe { (*ctx.cast::<Report>()).bounds[usize::from(source == 2)].push(*rect) }
}

pub(crate) fn geometry(overflow: bool) -> Vec<[i32; 4]> {
    let mut report = read(overflow, true);
    std::mem::take(&mut report.bounds[usize::from(report.msaa.buttons > report.uia.buttons)])
}

fn read(overflow: bool, positions: bool) -> Report {
    let mut report = Report::default();
    // SAFETY: код SDK синхронно возвращает непрозрачный указатель только в emit.
    unsafe {
        probe_scan(
            overflow.into(),
            std::ptr::from_mut(&mut report).cast(),
            emit,
            positions.then_some(bounds),
        )
    };
    report
}

#[cfg(test)]
mod tests {
    use super::*;
    unsafe extern "C" {
        fn probe_area_rank(same_process: bool, visible: bool, toolbar: bool, xaml: bool) -> u32;
        fn probe_candidate(
            toolbar: bool,
            overflow: bool,
            button: bool,
            cls: *const u16,
            id: *const u16,
        ) -> bool;
    }

    #[test]
    fn hidden_overflow_is_readable_but_visible_shell_window_wins() {
        // SAFETY: чистая функция ранжирования, без указателей и обращения к ОС.
        unsafe {
            let classic = probe_area_rank(true, false, true, false);
            let xaml = probe_area_rank(true, false, false, true);
            assert!(classic > xaml && xaml > 0);
            assert!(probe_area_rank(true, true, false, true) > classic);
            assert!(probe_area_rank(true, true, true, false) > xaml);
            assert_eq!(probe_area_rank(false, true, true, false), 0);
        }
    }

    #[test]
    fn only_app_buttons_are_counted() {
        let mut report = Report::default();
        let mut add = |toolbar, overflow, button, class: &str, id: &str, action| {
            let wide = |s: &str| s.encode_utf16().chain([0]).collect::<Vec<_>>();
            // SAFETY: обе строки завершаются нулём и живут до возврата.
            if unsafe {
                probe_candidate(
                    toolbar,
                    overflow,
                    button,
                    wide(class).as_ptr(),
                    wide(id).as_ptr(),
                )
            } {
                emit(std::ptr::from_mut(&mut report).cast(), 1, action);
            }
        };
        let icon = "SystemTray.NormalIconView";
        add(false, false, true, "ClockButton", "Time", 1);
        add(false, false, true, icon, "Volume", 1);
        add(true, false, false, "Separator", "", 1);
        add(false, false, true, icon, "NotifyItemIcon", 1);
        add(false, false, true, icon, "NotifyItemIcon", 0);
        assert_eq!(
            report.render(),
            "source=uia status=observed buttons=2 actions=1 confirmed=0"
        );
        assert!(unsafe { probe_candidate(true, false, true, std::ptr::null(), std::ptr::null()) });
    }

    #[test]
    fn cached_and_duplicate_names_are_not_identity() {
        let mut report = Report::default();
        let nodes = [
            ("private", false, 0),
            ("private", true, 1),
            ("private", true, 2),
        ];
        for (_caption, live, action) in nodes {
            if live {
                emit(std::ptr::from_mut(&mut report).cast(), 2, action);
            }
        }
        assert_eq!(
            report.render(),
            "source=msaa status=observed buttons=2 actions=1 confirmed=0 zero_area=1"
        );
    }

    #[test]
    fn overflow_requires_an_app_button() {
        let icon: Vec<_> = "SystemTray.NormalIconView\0".encode_utf16().collect();
        let accepts = |button| {
            // SAFETY: строка класса действительна, идентификатор необязателен.
            unsafe { probe_candidate(false, true, button, icon.as_ptr(), std::ptr::null()) }
        };
        assert!(accepts(true));
        assert!(!accepts(false));
        assert_eq!(
            Report::default().render(),
            "source=none status=unavailable reason=missing"
        );
    }
}
