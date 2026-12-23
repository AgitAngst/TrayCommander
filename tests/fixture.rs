use std::io::{Read, Write};
use std::os::windows::io::{AsRawHandle, RawHandle};
use std::process::{Child, Command, Stdio};

// Подключает архив SDK из основной библиотеки.
use tray_commander::windows;

unsafe extern "C" {
    fn fixture_xaml() -> i32;
    fn fixture_owner(
        crash: bool,
        ctx: RawHandle,
        start: extern "C" fn(RawHandle, usize) -> RawHandle,
    ) -> i32;
    fn fixture_control(window: usize, owner: u32, crash: bool) -> i32;
}

#[test]
#[ignore = "requires an interactive Windows desktop for a temporary UI Automation provider"]
fn xaml_provider() {
    // SAFETY: стенд создаёт и уничтожает только собственное тестовое окно.
    assert_eq!(unsafe { fixture_xaml() }, 0);
}

struct Run {
    crash: bool,
    child: Option<Child>,
}

impl Run {
    fn start(&mut self, window: usize) -> std::io::Result<RawHandle> {
        let mut child = Command::new(std::env::current_exe()?)
            .args(["--ignored", "--exact", "controller"])
            .stdin(Stdio::piped())
            .spawn()?;
        let handle = child.as_raw_handle();
        if let Some(mut input) = child.stdin.take() {
            input.write_all(&window.to_le_bytes())?;
            input.write_all(&std::process::id().to_le_bytes())?;
            input.write_all(&[self.crash.into()])?;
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

#[test]
#[ignore = "launched by owner only"]
fn controller() {
    use std::os::windows::io::AsRawHandle;
    unsafe extern "system" {
        fn GetFileType(handle: RawHandle) -> u32;
    }
    // SAFETY: проверяем только тип открытого стандартного ввода.
    if unsafe { GetFileType(std::io::stdin().as_raw_handle()) } != 3 {
        return;
    }
    let mut buf = [0; 13];
    if std::io::stdin().read_exact(&mut buf).is_err() {
        return;
    }
    let window = usize::from_le_bytes(buf[0..8].try_into().unwrap());
    let pid = u32::from_le_bytes(buf[8..12].try_into().unwrap());
    // SAFETY: стенд проверит класс и PID перед использованием дескриптора.
    std::process::exit(unsafe { fixture_control(window, pid, buf[12] != 0) });
}

#[test]
#[ignore = "creates one temporary notification icon on a classic Windows tray"]
fn own_icon_lifecycle() {
    assert!(windows::build() >= 19045);
    for crash in [false, true] {
        let mut run = Run { crash, child: None };
        // SAFETY: все вызовы start завершаются до выхода из fixture_owner.
        let result = unsafe { fixture_owner(crash, std::ptr::from_mut(&mut run).cast(), start) };
        if let Some(mut child) = run.child {
            if result != 0 {
                let _ = child.kill();
            }
            child.wait().unwrap();
        }
        assert_eq!(result, 0, "crash={crash}");
    }
}
