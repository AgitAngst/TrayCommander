"""Перенос тестового значка. Мышь пользователя не перемещается."""
from check_visibility import ct, wt, sp, shutil, tempfile, Path, sys, time, user, owner, find, CREATE, wait_for

class Icon(ct.Structure):
    _fields_=[("size", wt.DWORD), ("window", wt.HWND), ("id", wt.UINT), ("guid", ct.c_byte*16)]

def point(window, number, panel):
    icon=Icon(ct.sizeof(Icon),window,number)
    rect=wt.RECT()
    hr=ct.windll.shell32.Shell_NotifyIconGetRect(ct.byref(icon),ct.byref(rect))
    if hr:
        raise RuntimeError(f"Test icon {number} is not visible: {hr}")
    pt=wt.POINT((rect.left+rect.right)//2,(rect.top+rect.bottom)//2)
    user.ScreenToClient(panel,ct.byref(pt))
    return (pt.x & 65535) | ((pt.y & 65535)<<16)

def run(folder, binary, fixture):
    user.SetThreadDpiAwarenessContext.argtypes=[wt.HANDLE]
    user.SetThreadDpiAwarenessContext(-4)
    app=folder/f"Manager{folder.name}.exe"
    test=folder/f"Owner{folder.name}.exe"
    shutil.copyfile(binary,app)
    shutil.copyfile(fixture,test)
    (folder/"tray-commander.update").write_text("off")
    (folder/"tray-commander.collect-hide").write_text("off")
    rules=folder/"tray-commander.tsv"
    rules.write_text("tray-commander:1\nselect\tbase\nprofile\tbase\t-\ngroup\tInbox\n")
    before=rules.read_bytes()
    panel=sp.Popen([app,"--portable"],creationflags=CREATE)
    child=None
    try:
        wait_for(lambda:find(panel.pid))
        win=find(panel.pid)
        child=sp.Popen([test,app],creationflags=CREATE,stdout=sp.DEVNULL)
        def source():
            h=user.FindWindowExW(None,None,"TrayCommander.TestOwner",None)
            return h if h and owner(h)==child.pid else None
        wait_for(source)
        time.sleep(.45)
        def post(msg,key=0,data=0):
            assert owner(win)==panel.pid and user.PostMessageW(win,msg,key,data)
            time.sleep(.08)
        def start():
            post(0x111,2)
            def popup():
                h=user.FindWindowExW(None,None,"#32768",None)
                return h if h and owner(h)==panel.pid else None
            wait_for(popup)
            menu=user.SendMessageW(popup(),0x1e1,0,0)
            for _ in range(4):
                if user.GetMenuState(menu,29,0)&128:
                    post(0x100,13)
                    break
                post(0x100,40)
            wait_for(lambda:not popup())
            post(0x201,1,point(source(),901,win))
        start()
        post(0x100,27)
        assert rules.read_bytes()==before
        start()
        dest=wt.POINT(10,10)
        user.ClientToScreen.argtypes=[wt.HWND,ct.POINTER(wt.POINT)]
        user.ClientToScreen(user.GetDlgItem(win,10),ct.byref(dest))
        user.ScreenToClient(win,ct.byref(dest))
        xy=(dest.y<<16)|dest.x
        post(0x200,1,xy)
        post(0x202,0,xy)
        def done():
            if user.IsWindowVisible(user.GetDlgItem(win,90)):
                raise RuntimeError("Transfer rejected")
            return rules.read_bytes()!=before
        wait_for(done)
        assert (test.name.lower()+"\tgroup:inbox").encode() in rules.read_bytes().lower()
        saved=rules.read_bytes()
        start()
        pt=point(win,1,win)
        post(0x200,1,pt)
        post(0x202,0,pt)
        wait_for(lambda:user.IsWindowVisible(user.GetDlgItem(win,90)))
        buf=ct.create_unicode_buffer(512)
        user.GetWindowTextW(user.GetDlgItem(win,90),buf,len(buf))
        assert ("в панели" in buf.value or "App in panel" in buf.value) and rules.read_bytes()==saved
        print("transfer=ok escape=ok group=ok manager=ok original=preserved")
    finally:
        for proc in (child,panel):
            if proc and proc.poll() is None:
                proc.kill()
                proc.wait(timeout=5)

if __name__=="__main__":
    binary,fixture=[Path(s).resolve() for s in sys.argv[1:]]
    with tempfile.TemporaryDirectory(dir=binary.parent) as folder:
        run(Path(folder),binary,fixture)
