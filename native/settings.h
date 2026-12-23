#pragma once

// Окно настроек живёт в потоке панели, со своим масштабом и шрифтом.
static int spx(int v) {return MulDiv(v,current->prefsDpi,96);}
static bool selectedOption(const Panel& p,int n) {
    if (n==27 || n==28) return n==(p.overflow ? 27 : 28);
    if (n>=60) return n==60+p.tab;
    if (n<=3) return n==p.theme+1;
    if (n<=5) return n==4+p.en;
    if (n>=7 && n<=9) return n==p.updateMode+6;
    return n>=11 && n<=14 && n==11+p.hoverMode;
}
static const wchar_t* updateText(const Panel& p) {
    if (!p.tray.enabled) return tr(L"Обновления доступны в режиме трея.",L"Updates require tray mode.");
    if (p.downloading) return tr(L"Загрузка и проверка подписи…",L"Downloading and verifying signature…");
    if (p.checking) return tr(L"Проверка обновлений…",L"Checking for updates…");
    switch (p.updateStatus) {
    case -4:return tr(L"Ошибка запуска. Восстановлена предыдущая версия.",L"Startup failed. Previous version restored.");
    case -3:return tr(L"Ошибка записи. Проверьте права на папку программы.",L"Cannot save. Check folder permissions.");
    case -2:return tr(L"Ошибка подписи или версии. Обновление отменено.",L"Invalid signature or version. Update canceled.");
    case -1:return tr(L"Нет связи с GitHub. Повторите позже.",L"Cannot reach GitHub. Try again later.");
    case 1:return tr(L"Установлена актуальная версия.",L"Tray Commander is up to date.");
    default:return tr(L"Проверка обновлений на GitHub",L"Check GitHub for updates");
    }
}
static void syncSettings(Panel& p) {
    HWND w=p.prefs;
    if (!w) return;
    BOOL night=p.colors.bg==dark.bg;
    DwmSetWindowAttribute(w,20,&night,sizeof(night));
    SetWindowTextW(w,tr(L"Настройки — Tray Commander",L"Settings — Tray Commander"));
    bool seen[100]{};
    auto item=[&](int id,int x,int y,int width,int height,const wchar_t* label,bool enabled=true) {
        bool button=id<70;
        int key=100+id;
        HWND h=GetDlgItem(w,key);
        if (!h) h=CreateWindowExW(0,button ? L"BUTTON" : L"STATIC",nullptr,
            WS_CHILD|(button ? WS_TABSTOP|BS_OWNERDRAW : SS_LEFT|SS_NOPREFIX),
            0,0,0,0,w,reinterpret_cast<HMENU>(static_cast<INT_PTR>(key)),GetModuleHandleW(nullptr),nullptr);
        if (!h) return;
        seen[id]=true;
        SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(p.prefsFont),FALSE);
        SetWindowTextW(h,label);
        EnableWindow(h,enabled);
        SetWindowPos(h,nullptr,spx(x),spx(y),spx(x+width)-spx(x),spx(y+height)-spx(y),
            SWP_NOACTIVATE|SWP_NOZORDER|SWP_SHOWWINDOW);
    };
    auto toggle=[&](int id,int y,const wchar_t* label,bool on,int info=0) {
        item(83+(y-148)/43,18,y+7,300,24,label);
        if (info) item(info,330,y,32,32,label);
        wchar_t full[160];
        swprintf_s(full,L"%s: %s",label,on ? tr(L"Вкл.",L"On") : tr(L"Выкл.",L"Off"));
        item(id,370,y,72,32,full);
    };
    wchar_t title[128];
    swprintf_s(title,L"Tray Commander  %s",p.version);
    item(70,18,14,306,22,title);
    wchar_t offer[160];
    swprintf_s(offer,tr(L"Версия %s. После установки программа перезапустится.",L"Version %s. Installation will restart the app."),p.release);
    item(71,18,39,300,53,p.available ? offer : updateText(p));
    // У установки отдельная кнопка: окончание проверки не меняет действие под нажатой мышью.
    if (p.tray.enabled) item(p.available ? 26 : 6,324,12,118,34,p.available ? tr(L"Обновить",L"Update") :
        p.updateStatus<0 ? tr(L"Повторить",L"Retry") : tr(L"Проверить",L"Check"),!p.checking);
    if (p.available) item(25,324,51,118,30,tr(L"Позже",L"Later"));
    const wchar_t* tabs[]={tr(L"Общие",L"General"),tr(L"Группы",L"Groups"),
        tr(L"Уведомления",L"Notifications"),tr(L"Обновления",L"Updates")};
    for (int i=0;i<4;++i) item(60+i,12+i*110,94,106,36,tabs[i]);
    const wchar_t* hint=L"";
    if (!p.tab) {
        item(77,18,155,90,25,tr(L"Тема",L"Theme"));
        item(1,110,148,118,32,tr(L"Системная",L"System"));
        item(2,232,148,100,32,tr(L"Тёмная",L"Dark"));
        item(3,336,148,106,32,tr(L"Светлая",L"Light"));
        item(78,18,198,90,25,tr(L"Язык",L"Language"));
        item(4,110,191,164,32,L"Русский");
        item(5,278,191,164,32,L"English");
        toggle(41,234,tr(L"Акцент Windows",L"Windows accent"),p.accent);
        toggle(42,277,tr(L"Акриловый фон панели",L"Acrylic panel background"),p.material,45);
        if (!p.demo) toggle(44,320,tr(L"Запускать при входе в Windows",L"Start at sign-in"),startup(p)==1);
        if (p.material && !p.glass) hint=glassReason(p);
    } else if (!p.tray.enabled) {
        hint=tr(L"Запустите программу без параметров для доступа к настройкам трея.",L"Run without arguments to enable tray settings.");
    } else if (p.tab==1) {
        item(79,18,153,300,24,tr(L"Открывать группы",L"Open groups"));
        item(15,410,145,32,32,tr(L"О наведении",L"About hover"));
        const wchar_t* delay[]={tr(L"Щелчок",L"Click"),tr(L"250 мс",L"250 ms"),tr(L"500 мс",L"500 ms"),tr(L"900 мс",L"900 ms")};
        for (int i=0;i<4;++i) item(11+i,18+i*107,185,103,32,delay[i]);
        if (!p.demo) {
            toggle(43,234,tr(L"Группы: Ctrl+Alt+Shift+1…9",L"Groups: Ctrl+Alt+Shift+1…9"),p.hotkeys);
            item(27,18,277,210,32,tr(L"Под стрелкой Windows",L"Windows overflow"));
            item(28,232,277,210,32,tr(L"Скрывать полностью",L"Hide completely"));
            if (p.overflow) {
                item(20,18,320,424,32,tr(L"Значки панели задач Windows…",L"Windows taskbar settings…"));
                hint=tr(L"Выберите в Windows, какие значки оставить у часов. Перенос под стрелку выполняется вручную.",L"Choose which icons stay by the clock in Windows. Moving to overflow is manual.");
            } else {
                toggle(30,315,tr(L"Автоскрытие совместимых приложений",L"Auto-hide compatible apps"),p.autoHide);
                toggle(18,352,tr(L"Правила hide и перенос до выхода",L"Hide rules and drops until exit"),p.allowHide,19);
                if (!*p.message) item(20,18,390,424,32,tr(L"Значки панели задач Windows…",L"Windows taskbar settings…"));
                hint=tr(L"Обычные приложения не поддерживают автоскрытие. Уберите их под стрелку в настройках Windows.",L"Standard apps cannot auto-hide. Move their icons to overflow in Windows settings.");
            }
        }
    } else if (p.tab==2) {
        if (p.demo) hint=tr(L"В демо счётчики недоступны.",L"Counters are unavailable in the demo.");
        else {
            toggle(16,148,tr(L"Считать события групп",L"Count group events"),p.watching,17);
            item(80,18,198,424,80,p.unavailable && p.watching ?
                tr(L"Уведомления недоступны. Проверьте разрешения Windows.",L"Notifications unavailable. Check Windows permissions.") :
                tr(L"Откройте группу, чтобы сбросить её счётчик.",L"Open a group to clear its count."));
        }
    } else {
        item(81,18,155,320,24,tr(L"Установка обновлений",L"Update installation"));
        item(10,410,148,32,32,tr(L"Об обновлениях",L"About updates"));
        if (p.demo) hint=tr(L"В демо доступна ручная проверка.",L"Demo supports manual checks only.");
        else {
            item(7,18,194,424,38,tr(L"Спрашивать перед установкой",L"Ask before installing"),!p.checking);
            item(8,18,240,424,38,tr(L"Обновлять автоматически",L"Install automatically"),!p.checking);
            item(9,18,286,424,38,tr(L"Не проверять автоматически",L"Disable automatic checks"),!p.checking);
        }
    }
    bool extra=p.tab==1 && !p.demo && !p.overflow;
    int top=extra ? (*p.message ? 391 : 426) : 370;
    item(82,18,top,424,482-top,*p.message ? p.message : hint);
    for (int i=1;i<100;++i) if (!seen[i]) if (HWND h=GetDlgItem(w,i+100)) ShowWindow(h,SW_HIDE);
    RedrawWindow(w,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
}
static bool infoOption(int n) {return n==10 || n==15 || n==17 || n==19 || n==45;}
static void drawOption(Panel& p,const DRAWITEMSTRUCT& d) {
    int n=static_cast<int>(d.CtlID)-100;
    auto dc=d.hDC;
    auto r=d.rcItem;
    auto c=p.colors;
    bool tab=n>=60, selected=selectedOption(p,n);
    bool highlight=(!tab && (selected || n==6 || n==26)) || (d.itemState&ODS_SELECTED);
    if (d.itemState&ODS_DISABLED) highlight=false;
    fill(dc,r,c.bg);
    if (!tab) {
        auto pen=SelectObject(dc,GetStockObject(NULL_PEN));
        auto brush=SelectObject(dc,GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc,highlight ? c.accent : c.card);
        RoundRect(dc,0,0,r.right+1,r.bottom+1,spx(10),spx(10));
        SelectObject(dc,brush);
        SelectObject(dc,pen);
    }
    if (tab && selected) fill(dc,{0,r.bottom-spx(3),r.right,r.bottom},c.accent);
    wchar_t label[180];
    GetWindowTextW(d.hwndItem,label,ARRAYSIZE(label));
    auto suffix=wcsrchr(label,L':');
    auto fg=highlight && !tab ? (p.contrast ? GetSysColor(COLOR_HIGHLIGHTTEXT) :
        c.bg==dark.bg ? dark.bg : RGB(255,255,255)) : (d.itemState&ODS_DISABLED) ? c.weak : c.text;
    text(dc,r,infoOption(n) ? L"ⓘ" : suffix ? suffix+1 : label,p.prefsFont,fg,DT_CENTER);
    if (d.itemState&ODS_FOCUS) {InflateRect(&r,-3,-3);DrawFocusRect(dc,&r);}
}
static void sizeSettings(Panel& p,RECT anchor,UINT dpi) {
    MONITORINFO mi{};
    mi.cbSize=sizeof(mi);
    if (!GetMonitorInfoW(MonitorFromRect(&anchor,MONITOR_DEFAULTTONEAREST),&mi)) return;
    auto area=mi.rcWork;
    p.prefsDpi=max(1,min(static_cast<int>(dpi),min((area.right-area.left)*96/488,(area.bottom-area.top)*96/552)));
    RECT r{0,0,spx(460),spx(490)};
    AdjustWindowRectExForDpi(&r,WS_CAPTION|WS_SYSMENU,FALSE,0,p.prefsDpi);
    int width=r.right-r.left,height=r.bottom-r.top;
    auto old=p.prefsFont;
    p.prefsFont=CreateFontW(-spx(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    SetWindowPos(p.prefs,nullptr,max(area.left,min(anchor.left,area.right-width)),
        max(area.top,min(anchor.top,area.bottom-height)),width,height,SWP_NOACTIVATE|SWP_NOZORDER);
    syncSettings(p);
    DeleteObject(old);
}
static LRESULT CALLBACK settingsProc(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    auto& p=*current;
    switch (msg) {
    case WM_APP+1: syncSettings(p);return 0;
    case WM_DPICHANGED:
        if (p.prefs) sizeSettings(p,*reinterpret_cast<RECT*>(lp),LOWORD(wp));
        return 0;
    case WM_COMMAND: {
        if (LOWORD(wp)==IDCANCEL) {DestroyWindow(w);return 0;}
        int n=LOWORD(wp)-100;
        HWND h=GetDlgItem(w,LOWORD(wp));
        if (HIWORD(wp)!=BN_CLICKED || !h || !IsWindowVisible(h) || !IsWindowEnabled(h) || n<1 || n>=70) return 0;
        bool hide=infoOption(n) && n==p.help;
        p.message[0]=0;
        p.help=0;
        if (n>=60 && n<=63) p.tab=n-60;
        else if (!hide) {
            applyOption(p,n);
            if (infoOption(n)) p.help=n;
        }
        syncSettings(p);
        if (!IsWindowEnabled(h) || !IsWindowVisible(h)) SetFocus(GetDlgItem(w,160+p.tab));
        return 0;
    }
    case WM_ERASEBKGND: {
        RECT r{};
        GetClientRect(w,&r);
        fill(reinterpret_cast<HDC>(wp),r,p.colors.bg);
        return 1;
    }
    case WM_CTLCOLORSTATIC: {
        auto dc=reinterpret_cast<HDC>(wp);
        SetTextColor(dc,p.colors.text);
        SetBkColor(dc,p.colors.bg);
        SetDCBrushColor(dc,p.colors.bg);
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    }
    case WM_DRAWITEM: drawOption(p,*reinterpret_cast<DRAWITEMSTRUCT*>(lp));return TRUE;
    case WM_DESTROY:
        p.prefs=nullptr;
        p.help=0;
        p.message[0]=0;
        DeleteObject(p.prefsFont);
        p.prefsFont=nullptr;
        if (!IsWindowVisible(p.win) && p.tray.enabled) SetTimer(p.win,11,3000,nullptr);
        return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
static void showSettings(Panel& p) {
    if (p.prefs) {SetForegroundWindow(p.prefs);return;}
    WNDCLASSW cls{};
    cls.lpfnWndProc=settingsProc;
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    cls.hIcon=LoadIconW(cls.hInstance,MAKEINTRESOURCEW(TC_APP_ICON));
    cls.lpszClassName=L"TrayCommanderSettings";
    RegisterClassW(&cls);
    RECT anchor{};
    GetWindowRect(p.win,&anchor);
    p.prefs=CreateWindowExW(0,cls.lpszClassName,L"",WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,
        anchor.left,anchor.top,1,1,p.win,nullptr,cls.hInstance,nullptr);
    if (!p.prefs) {notice(tr(L"Не удалось открыть настройки.",L"Cannot open settings."));return;}
    auto left=anchor.left-MulDiv(490,p.dpi,96);
    if (left>=p.work.left) anchor.left=left;
    else if (anchor.right+MulDiv(490,p.dpi,96)<=p.work.right) anchor.left=anchor.right+px(8);
    anchor.right=anchor.left+1;
    sizeSettings(p,anchor,GetDpiForWindow(p.win));
    ShowWindow(p.prefs,SW_SHOW);
    SetForegroundWindow(p.prefs);
    SetFocus(GetDlgItem(p.prefs,160+p.tab));
}
