#pragma once
extern "C" uint64_t transfer_token(uintptr_t window,DWORD pid) {
    DWORD actual=0;
    HWND h=reinterpret_cast<HWND>(window);
    GetWindowThreadProcessId(h,&actual);
    return actual && (!pid || actual==pid) ? reinterpret_cast<uint64_t>(GetPropW(h,tray_commander::transferToken)) : 0;
}
static void clearTransfers(Panel& p) {
    wchar_t buf{};
    if (p.group) p.group(p.model,46,0,&buf,1);
}
// Одно явное действие в активной панели. Никаких перехватчиков в оболочке.
static void cancelTransfer(Panel& p) {
    KillTimer(p.win,17);
    p.transfer=0;
    if (GetCapture()==p.win) ReleaseCapture();
    wchar_t buf{};
    p.group(p.model,41,0,&buf,1);
    InvalidateRect(p.win,nullptr,FALSE);
}
static void beginTransfer(Panel& p) {
    if (p.demo || p.transfer || p.drag || p.pressed || p.busy || p.menu || p.scanning ||
        p.editing || p.searching || p.flyout || p.sending || GetForegroundWindow()!=p.win) return;
    clearMessage(p);
    cancelClick(p);
    p.accepting=false;
    SetCapture(p.win);
    if (GetCapture()!=p.win) return;
    p.transfer=1;
    if (!SetTimer(p.win,17,15000,nullptr)) cancelTransfer(p);
    InvalidateRect(p.win,nullptr,FALSE);
}
static bool onTaskbar(POINT pt) {
    auto shell=FindWindowW(L"Shell_TrayWnd",nullptr);
    return shell && GetAncestor(WindowFromPoint(pt),GA_ROOT)==shell;
}
static bool onManager(Panel& p,POINT pt) {
    NOTIFYICONIDENTIFIER key{sizeof(key),p.win,1,{}};
    RECT r{};
    return p.tray.registered[0] && onTaskbar(pt) &&
        Shell_NotifyIconGetRect(&key,&r)==S_OK && PtInRect(&r,pt);
}
static void transferTimer(Panel& p) {
    if (!p.transfer) return;
    if (p.transfer!=3 || !IsWindowVisible(p.win) || p.flyout || GetForegroundWindow()!=p.win ||
        !onTaskbar(p.transferStart)) {cancelTransfer(p);return;}
    wchar_t buf{};
    int result=p.group(p.model,p.transferIcon ? ((p.allowHide || p.autoHide) && !p.overflow && p.transferQuery ? 44 : 43) : 42,p.transferRow,&buf,1);
    if (result==-7) return;
    cancelTransfer(p);
    if (result==-8) {
        notice(tr(L"Не удалось подтвердить значок. Выберите EXE.",L"Cannot verify this icon. Choose an EXE."));
        return;
    }
    savedRule(p,result);
    if (result>=0 && p.transferIcon) {
        notice(result==2 ? tr(L"Скрытие запрошено. Щёлкните плитку для возврата.",L"Hiding requested. Click the tile to restore the icon.") :
            p.overflow ? tr(L"Приложение в панели. Перенесите оригинал под стрелку в настройках Windows.",
                               L"App in panel. Use Windows settings to move the original to overflow.") :
            tr(L"Приложение в панели. Без подтверждения возврата оригинал остаётся у часов.",
               L"App in panel. The original stays visible until safe recovery is confirmed."));
    }
}
static bool transferMessage(Panel& p,const MSG& m) {
    if (m.message==WM_KEYDOWN || m.message==WM_SYSKEYDOWN || m.message==WM_RBUTTONDOWN) {
        cancelTransfer(p);
        return true;
    }
    if (m.message<WM_MOUSEFIRST || m.message>WM_MOUSELAST) return false;
    if (p.transfer==3) return true;
    POINT pt{static_cast<short>(LOWORD(m.lParam)),static_cast<short>(HIWORD(m.lParam))};
    if (m.hwnd!=p.win || GetCapture()!=p.win || !ClientToScreen(p.win,&pt)) {
        cancelTransfer(p);
        return true;
    }
    if (m.message==WM_LBUTTONDOWN && p.transfer==1) {
        p.transferStart=pt;
        wchar_t buf[4]{};
        memcpy(buf,&pt,sizeof(pt));
        if (!onTaskbar(pt) || onManager(p,pt) || p.group(p.model,40,0,buf,4)!=1) cancelTransfer(p);
        else p.transfer=2;
    } else if (m.message==WM_LBUTTONUP && p.transfer==2) {
        p.transferIcon=onManager(p,pt);
        auto target=WindowFromPoint(pt);
        if ((!p.transferIcon && target!=p.win && !IsChild(p.win,target)) ||
            (abs(pt.x-p.transferStart.x)<=GetSystemMetrics(SM_CXDRAG) &&
             abs(pt.y-p.transferStart.y)<=GetSystemMetrics(SM_CYDRAG))) {
            cancelTransfer(p);
            return true;
        }
        int id=GetDlgCtrlID(target);
        p.transferRow=!p.transferIcon && id>=First && id<First+p.used && p.slots[id-First].kind==2 ?
            p.slots[id-First].index : SIZE_MAX;
        p.transfer=3;
        ReleaseCapture();
        if (!SetTimer(p.win,17,100,nullptr)) cancelTransfer(p);
        InvalidateRect(p.win,nullptr,FALSE);
    } else if (m.message==WM_MOUSEMOVE) SetCursor(LoadCursorW(nullptr,IDC_HAND));
    return true;
}
