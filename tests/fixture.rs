use std::io::{Read, Write};
use std::os::windows::io::{AsRawHandle, RawHandle};
use std::process::{Child, Command, Stdio};

// Подключает архив SDK из основной библиотеки.
use tray_commander::windows;

unsafe extern "C" {
    fn fixture_xaml() -> i32;
    fn fixture_retry() -> bool;
    fn fixture_guard(window: usize, owner: u32, restore: bool) -> i32;
    fn fixture_owner(
        scenario: u32,
        ctx: RawHandle,
        start: extern "C" fn(RawHandle, usize) -> RawHandle,
    ) -> i32;
    fn fixture_control(window: usize, owner: u32, scenario: u32) -> i32;
}

#[test]
fn recovery_retries_are_bounded_and_reset() {
    // SAFETY: локальное состояние без вызовов оболочки.
    assert!(unsafe { fixture_retry() });
}

#[test]
#[ignore = "requires an interactive Windows desktop for a temporary UI Automation provider"]
fn xaml_provider() {
    // SAFETY: стенд создаёт и уничтожает только собственное тестовое окно.
    assert_eq!(unsafe { fixture_xaml() }, 0);
}

struct Run {
    scenario: u8,
    child: Option<Child>,
}

impl Run {
    fn start(&mut self, window: usize) -> std::io::Result<RawHandle> {
        let mut child = Command::new(std::env::current_exe()?)
            .args(["--ignored", "--exact", "guardian"])
            .stdin(Stdio::piped())
            .spawn()?;
        let handle = child.as_raw_handle();
        if let Some(mut input) = child.stdin.take() {
            input.write_all(&window.to_le_bytes())?;
            input.write_all(&std::process::id().to_le_bytes())?;
            input.write_all(&[self.scenario])?;
        }
        self.child = Some(child);
        Ok(handle)
    }
}

extern "C" fn start(ctx: RawHandle, window: usize) -> RawHandle {
    // SAFETY: владелец удерживает Run до завершения синхронного вызова.
    unsafe { &mut *ctx.cast::<Run>() }
        .start(window)
        .unwrap_or(std::ptr::null_mut())
}

fn request() -> Option<(usize, u32, u8)> {
    use std::os::windows::io::AsRawHandle;
    unsafe extern "system" {
        fn GetFileType(handle: RawHandle) -> u32;
    }
    // SAFETY: проверяем только тип открытого стандартного ввода.
    if unsafe { GetFileType(std::io::stdin().as_raw_handle()) } != 3 {
        return None;
    }
    let mut buf = [0; 13];
    if std::io::stdin().read_exact(&mut buf).is_err() {
        return None;
    }
    let window = usize::from_le_bytes(buf[0..8].try_into().unwrap());
    let pid = u32::from_le_bytes(buf[8..12].try_into().unwrap());
    (buf[12] <= 7).then_some((window, pid, buf[12]))
}

#[test]
#[ignore = "launched by guardian only"]
fn controller() {
    let Some((window, pid, scenario)) = request() else {
        return;
    };
    // SAFETY: стенд проверит класс и PID перед использованием дескриптора.
    std::process::exit(unsafe { fixture_control(window, pid, scenario.into()) });
}

#[test]
#[ignore = "launched by owner only"]
fn guardian() {
    let Some((window, pid, scenario)) = request() else {
        return;
    };
    // SAFETY: стенд проверяет PID, класс окна и поколение до изменения состояния.
    let state = |restore| unsafe { fixture_guard(window, pid, restore) };
    let initial = state(false);
    if scenario == 3 {
        assert_eq!(initial, 0);
        return;
    }
    assert_eq!(initial, 1);
    let mut child = Command::new(std::env::current_exe().unwrap())
        .args(["--ignored", "--exact", "controller"])
        .stdin(Stdio::piped())
        .spawn()
        .unwrap();
    let mut input = child.stdin.take().unwrap();
    input.write_all(&window.to_le_bytes()).unwrap();
    input.write_all(&pid.to_le_bytes()).unwrap();
    input.write_all(&[scenario]).unwrap();
    drop(input);
    let code = child.wait().unwrap().code();
    if scenario >= 5 {
        // Контрольный владелец удалит значок сам. Наблюдатель не пишет состояние.
        assert_eq!(code, Some(0));
        return;
    }
    // Возврат нужен и при неожиданном коде завершения.
    let result = state(true);
    assert_eq!(code, Some(if scenario == 0 { 0 } else { 71 }));
    assert_eq!(
        result,
        match scenario {
            0 => 1,
            2 => 3,
            _ => 2,
        }
    );
}

#[test]
#[ignore = "creates one temporary notification icon on a classic Windows tray"]
fn own_icon_lifecycle() {
    assert!(windows::build() >= 19045);
    for scenario in 0..=7 {
        let mut run = Run {
            scenario,
            child: None,
        };
        // SAFETY: все вызовы start завершаются до выхода из fixture_owner.
        let result =
            unsafe { fixture_owner(scenario.into(), std::ptr::from_mut(&mut run).cast(), start) };
        if let Some(mut child) = run.child {
            if result != 0 {
                let _ = child.kill();
            }
            child.wait().unwrap();
        }
        assert_eq!(result, 0, "scenario={scenario}");
    }
}
