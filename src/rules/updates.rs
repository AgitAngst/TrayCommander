use super::*;
use std::os::windows::fs::OpenOptionsExt;
use std::os::windows::process::CommandExt;
use std::process::{Command, Stdio};
use std::thread::{self, JoinHandle};
use std::time::Duration;

const LIMIT: usize = 16 * 1024 * 1024;
const MODES: [&str; 3] = ["ask", "auto", "off"];
const CURRENT: &str = env!("CARGO_PKG_VERSION");

unsafe extern "C" {
    fn update_fetch(api: bool, path: *const u16, out: *mut u8, limit: u32) -> u32;
    fn update_verify(record: *const u8, len: u32, exe: *const u8, size: u32) -> bool;
}

fn fetch(api: bool, path: &str, limit: usize) -> Result<Vec<u8>> {
    let path: Vec<_> = path.encode_utf16().chain([0]).collect();
    let mut data = vec![0; limit + 1];
    // SAFETY: WinHTTP заполняет не более переданной ёмкости до возврата.
    let n = unsafe { update_fetch(api, path.as_ptr(), data.as_mut_ptr(), data.len() as u32) };
    if n == 0 {
        return Err("network");
    }
    data.truncate(n as usize);
    Ok(data)
}

fn verified(record: &[u8], exe: Option<&[u8]>) -> bool {
    if record.len() > 1024 || exe.is_some_and(|b| b.is_empty() || b.len() > LIMIT) {
        return false;
    }
    let (ptr, size) = exe.map_or((std::ptr::null(), 0), |b| (b.as_ptr(), b.len() as u32));
    // SAFETY: CNG читает только срезы с указанными размерами.
    unsafe { update_verify(record.as_ptr(), record.len() as u32, ptr, size) }
}

fn version<const N: usize>(s: &str) -> Result<[u32; N]> {
    let mut parts = s.split('.');
    let mut result = [0; N];
    for n in &mut result {
        let part = parts.next().ok_or("version")?;
        *n = part.parse().map_err(|_| "version")?;
        if n.to_string() != part {
            return Err("version");
        }
    }
    if parts.next().is_some() {
        return Err("version");
    }
    Ok(result)
}

fn release(json: &str) -> Result<&str> {
    // Из общедоступного ответа берём только числовой тег. URL и команды из него не принимаем.
    let tag = json
        .split_once("\"tag_name\"")
        .and_then(|(_, s)| s.trim_start().strip_prefix(':'))
        .and_then(|s| s.trim_start().strip_prefix("\"v"))
        .and_then(|s| s.split_once('"'))
        .ok_or("version")?
        .0;
    version::<4>(tag)?;
    Ok(tag)
}

fn asset(tag: &str, name: &str, limit: usize) -> Result<Vec<u8>> {
    fetch(
        false,
        &format!("/AgitAngst/TrayCommander/releases/download/v{tag}/{name}"),
        limit,
    )
}

struct Release {
    tag: String,
    record: Vec<u8>,
    image: Option<Vec<u8>>,
}

impl Release {
    fn latest() -> Result<Option<Self>> {
        let data = fetch(
            true,
            "/repos/AgitAngst/TrayCommander/releases?per_page=1",
            512 * 1024,
        )?;
        let tag = release(std::str::from_utf8(&data).map_err(|_| "version")?)?;
        if version::<4>(tag)?[..3] <= version::<3>(CURRENT)?[..] {
            return Ok(None);
        }
        let record = asset(tag, "update.sig", 1024)?;
        let prefix = format!("TrayCommander/windows-x64/v{tag}\n");
        if record.len() != prefix.len() + 32 + 384
            || !record.starts_with(prefix.as_bytes())
            || !verified(&record, None)
        {
            return Err("signature");
        }
        Ok(Some(Self {
            tag: tag.into(),
            record,
            image: None,
        }))
    }

    fn download(mut self) -> Result<Option<Self>> {
        let data = asset(&self.tag, "tray-commander.exe", LIMIT)?;
        if !verified(&self.record, Some(&data)) {
            return Err("signature");
        }
        self.image = Some(data);
        Ok(Some(self))
    }
}

pub(super) struct Updates {
    path: Option<PathBuf>,
    mode: i32,
    job: Option<JoinHandle<Result<Option<Release>>>>,
    release: Option<Release>,
    staged: Option<PathBuf>,
}

impl Updates {
    pub(super) fn new(portable: bool) -> Self {
        let path = location(portable)
            .ok()
            .map(|p| p.with_file_name("tray-commander.update"));
        let mode = match path.as_ref().map(File::open) {
            Some(Ok(file)) => {
                let mut text = String::new();
                if file.take(16).read_to_string(&mut text).is_err() {
                    3
                } else {
                    MODES.iter().position(|m| *m == text.trim()).unwrap_or(2) as i32 + 1
                }
            }
            Some(Err(e)) if e.kind() == std::io::ErrorKind::NotFound => 1,
            _ => 3,
        };
        Self {
            path,
            mode,
            job: None,
            release: None,
            staged: None,
        }
    }
    fn set(&mut self, n: i32) -> Result<i32> {
        let path = self.path.as_ref().ok_or("disk")?;
        fs::create_dir_all(path.parent().ok_or("disk")?).map_err(|_| "disk")?;
        let tmp = path.with_added_extension(format!("{}.tmp", std::process::id()));
        let mut f = File::create_new(&tmp).map_err(|_| "disk")?;
        let result = f
            .write_all(MODES[n as usize - 1].as_bytes())
            .and_then(|_| f.sync_all());
        drop(f);
        if result.and_then(|_| fs::rename(&tmp, path)).is_err() {
            let _ = fs::remove_file(tmp);
            return Err("disk");
        }
        self.mode = n;
        Ok(n)
    }
    fn control(&mut self, action: i32) -> Result<i32> {
        match action {
            0 => Ok(self.mode),
            1..=3 => self.set(action),
            4 | 6 if self.job.is_none() => {
                let release = if action == 6 {
                    Some(self.release.take().ok_or("version")?)
                } else {
                    None
                };
                self.job = Some(
                    thread::Builder::new()
                        .spawn(move || match release {
                            Some(r) => r.download(),
                            None => Release::latest(),
                        })
                        .map_err(|_| "worker")?,
                );
                Ok(0)
            }
            5 => {
                if !self.job.as_ref().is_some_and(|job| job.is_finished()) {
                    return Ok(0);
                }
                self.release = self.job.take().unwrap().join().map_err(|_| "worker")??;
                Ok(match &self.release {
                    None => 1,
                    Some(r) if r.image.is_none() => 2,
                    Some(_) => 3,
                })
            }
            7 => {
                self.release = None;
                Ok(0)
            }
            8 => {
                let release = self.release.as_ref().ok_or("version")?;
                let target = std::env::current_exe().map_err(|_| "disk")?;
                let stage = target.with_added_extension(format!("{}.new", std::process::id()));
                let mut f = File::create_new(&stage).map_err(|_| "disk")?;
                let written = f
                    .write_all(release.image.as_deref().ok_or("version")?)
                    .and_then(|_| f.sync_all());
                drop(f);
                self.staged = Some(stage);
                written.map_err(|_| "disk")?;
                Ok(1)
            }
            _ => Err("worker"),
        }
    }
    pub(super) fn restart(&self, portable: bool, demo: bool) -> Result<()> {
        let exe = std::env::current_exe().map_err(|_| "disk")?;
        let stage = self.staged.as_ref().ok_or("disk")?;
        let release = self.release.as_ref().ok_or("version")?;
        let mut data = Vec::new();
        File::open(stage)
            .and_then(|f| f.take(LIMIT as u64 + 1).read_to_end(&mut data))
            .map_err(|_| "disk")?;
        if !verified(&release.record, Some(&data)) {
            return Err("signature");
        }
        replace(&exe, stage, || {
            // Не позволять менять или подменять проверенный файл до готовности трея.
            let Ok(file) = File::options().read(true).share_mode(1).open(&exe) else {
                return false;
            };
            let mut data = Vec::new();
            let ok = (&file)
                .take(LIMIT as u64 + 1)
                .read_to_end(&mut data)
                .is_ok()
                && verified(&release.record, Some(&data))
                && launch(&exe, portable, demo);
            drop(file);
            ok
        })
    }
}

impl Drop for Updates {
    fn drop(&mut self) {
        if let Some(stage) = self.staged.take() {
            let _ = fs::remove_file(stage);
        }
    }
}

pub(super) extern "C" fn control(ctx: *mut c_void, action: i32, tag: *mut u16) -> i32 {
    // SAFETY: единственный поток окна, буфер версии на 48 символов.
    let state = unsafe { &mut *ctx.cast::<Updates>() };
    match state.control(action) {
        Ok(n) => {
            if action == 5
                && let Some(release) = &state.release
            {
                let value: Vec<_> = release.tag.encode_utf16().chain([0]).collect();
                unsafe { std::ptr::copy_nonoverlapping(value.as_ptr(), tag, value.len()) };
            }
            n
        }
        Err("signature" | "version") => -2,
        Err("disk") => -3,
        Err(_) => -1,
    }
}

fn move_new(from: &Path, to: &Path) -> Result<()> {
    let wide = |p: &Path| p.as_os_str().encode_wide().chain([0]).collect::<Vec<_>>();
    // SAFETY: обе строки действуют до возврата. Не перезаписывать чужие файлы.
    if unsafe { MoveFileW(wide(from).as_ptr(), wide(to).as_ptr()) } == 0 {
        Err("disk")
    } else {
        Ok(())
    }
}

fn replace(exe: &Path, stage: &Path, launch: impl FnOnce() -> bool) -> Result<()> {
    let backup = exe.with_added_extension(format!("{CURRENT}.{}.bak", std::process::id()));
    move_new(exe, &backup)?;
    if move_new(stage, exe).is_err() {
        move_new(&backup, exe).map_err(|_| "restore")?;
        return Err("disk");
    }
    if launch() {
        return Ok(());
    }
    fs::rename(backup, exe).map_err(|_| "restore")?;
    Err("startup")
}

fn launch(exe: &Path, portable: bool, demo: bool) -> bool {
    let mut command = Command::new(exe);
    if portable {
        command.arg("--portable");
    }
    command.arg("--tray");
    if demo {
        command.arg("--demo");
    }
    let Ok(mut child) = command
        .env("TRAY_COMMANDER_RESTART", "1")
        .creation_flags(0x08000000)
        // После FreeConsole стандартные дескрипторы родителя могут быть недействительны.
        .stdin(Stdio::null())
        .stderr(Stdio::null())
        .stdout(Stdio::piped())
        .spawn()
    else {
        return false;
    };
    let mut output = child.stdout.take().unwrap();
    let (tx, rx) = std::sync::mpsc::channel();
    let reader = thread::Builder::new().spawn(move || {
        let mut buf = [0; 5];
        let _ = tx.send(output.read_exact(&mut buf).is_ok() && &buf == b"READY");
    });
    if reader.is_ok()
        && rx.recv_timeout(Duration::from_secs(20)) == Ok(true)
        && matches!(child.try_wait(), Ok(None))
    {
        return true;
    }
    let _ = child.kill();
    let _ = child.wait();
    false
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    #[ignore = "requires a signed local release"]
    fn check_signed_release() {
        let folder = PathBuf::from(std::env::var_os("TRAY_SIGNED_RELEASE").unwrap());
        let mut data = fs::read(folder.join("tray-commander.exe")).unwrap();
        let mut record = fs::read(folder.join("update.sig")).unwrap();
        assert!(verified(&record, None));
        assert!(verified(&record, Some(&data)));
        data[0] ^= 1;
        assert!(!verified(&record, Some(&data)));
        record[0] ^= 1;
        assert!(!verified(&record, None));
    }

    #[test]
    #[ignore = "requires access to GitHub Releases"]
    fn check_feed() {
        assert!(Release::latest().is_ok());
    }

    #[test]
    fn tags_are_numeric_and_bounded() {
        assert_eq!(release(r#"[{"tag_name": "v1.10.2.99"}]"#), Ok("1.10.2.99"));
        assert!(version::<4>("1.10.0.1").unwrap() > version::<4>("1.9.99.2").unwrap());
        for bad in [
            "1.0.0",
            "01.2.3.4",
            "1.0.0.0/evil",
            "1.0.0.4294967296",
            "1.2.3.+4",
        ] {
            assert!(version::<4>(bad).is_err());
        }
        assert!(!verified(&[0; 450], Some(b"fake")));
    }
    #[test]
    fn failed_start_restores_previous_image() {
        let dir = std::env::temp_dir().join(format!("tc-update-{}", std::process::id()));
        fs::create_dir(&dir).unwrap();
        let exe = dir.join("trial.exe");
        let stage = dir.join("next");
        fs::write(&exe, b"old").unwrap();
        fs::write(&stage, b"new").unwrap();
        assert_eq!(replace(&exe, &stage, || false), Err("startup"));
        assert_eq!(fs::read(&exe).unwrap(), b"old");
        assert_eq!(replace(&exe, &stage, || true), Err("disk"));
        assert_eq!(fs::read(&exe).unwrap(), b"old");
        fs::remove_dir_all(dir).unwrap();
    }
}
