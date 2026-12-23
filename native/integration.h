#pragma once

static bool hotkeys(Panel& p,bool enable) {
    if (p.hotkeys==enable) return true;
    for (int i=1;i<=9;++i) {
        if (!enable) UnregisterHotKey(p.win,i);
        else if (!RegisterHotKey(p.win,i,MOD_CONTROL|MOD_SHIFT|MOD_ALT|MOD_NOREPEAT,'0'+i)) {
            while (--i) UnregisterHotKey(p.win,i);
            return false;
        }
    }
    p.hotkeys=enable;
    return true;
}

// Не менять запись другой копии программы (включая переносную).
static int startup(Panel& p,bool toggle=false) {
    constexpr auto key=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    constexpr auto name=L"TrayCommander";
    wchar_t exe[260]{},command[300]{},existing[300]{};
    DWORD n=GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe));
    if (!n || n>=ARRAYSIZE(exe)) return -1;
    swprintf_s(command,L"\"%s\" %s--tray",exe,p.setting(p.model,6,-1)==1 ? L"--portable " : L"");
    DWORD bytes=sizeof(existing);
    auto status=RegGetValueW(HKEY_CURRENT_USER,key,name,RRF_RT_REG_SZ,nullptr,existing,&bytes);
    if (status!=ERROR_FILE_NOT_FOUND && (status!=ERROR_SUCCESS || _wcsicmp(existing,command))) return -1;
    bool active=status==ERROR_SUCCESS;
    if (!toggle) return active;
    if (active) return RegDeleteKeyValueW(HKEY_CURRENT_USER,key,name)==ERROR_SUCCESS ? 0 : -1;
    bytes=static_cast<DWORD>((wcslen(command)+1)*sizeof(wchar_t));
    if (bytes>260*sizeof(wchar_t)) return -1;
    return RegSetKeyValueW(HKEY_CURRENT_USER,key,name,REG_SZ,command,bytes)==ERROR_SUCCESS ? 1 : -1;
}

static void undoRules(Panel& p) {
    if (p.scanning || p.sending || p.drag || p.busy || p.editing || p.flyout) return;
    wchar_t buf{};
    if (p.group(p.model,34,0,&buf,1)!=1) {MessageBeep(MB_OK);return;}
    auto result=p.group(p.model,33,0,&buf,1);
    if (result>0) profileMode(p);
    savedRule(p,result);
}

static void integrationMenu(Panel& p,HMENU m) {
    wchar_t buf{};
    if (!p.demo) AppendMenuW(m,MF_STRING|(p.accepting ? MF_CHECKED : 0)|(p.scanning ? MF_GRAYED : 0),
        46,tr(L"Принять файл из Проводника",L"Accept a file from Explorer"));
    if (!p.demo) AppendMenuW(m,MF_STRING|(!p.scanning && p.group(p.model,34,0,&buf,1)==1 ? 0 : MF_GRAYED),
        40,tr(L"Отменить правку правил\tCtrl+Z",L"Undo rule edit\tCtrl+Z"));
    HMENU sub=CreatePopupMenu();
    if (!sub) return;
    AppendMenuW(sub,MF_STRING|(p.accent ? MF_CHECKED : 0),41,tr(L"Акцент Windows",L"Windows accent"));
    AppendMenuW(sub,MF_STRING|(p.material ? MF_CHECKED : 0),42,tr(L"Акриловый фон панели",L"Acrylic panel background"));
    if (!p.demo) {
        AppendMenuW(sub,MF_SEPARATOR,0,nullptr);
        if (p.tray.enabled) AppendMenuW(sub,MF_STRING|(p.hotkeys ? MF_CHECKED : 0),43,
            tr(L"Группы: Ctrl+Alt+Shift+1…9",L"Groups: Ctrl+Alt+Shift+1…9"));
        int state=startup(p);
        AppendMenuW(sub,MF_STRING|(state==1 ? MF_CHECKED : 0),44,tr(L"Запускать при входе в Windows",L"Start at sign-in"));
    }
    AppendMenuW(sub,MF_STRING,45,tr(L"ⓘ О параметрах Windows",L"ⓘ About Windows options"));
    if (!AppendMenuW(m,MF_POPUP,reinterpret_cast<UINT_PTR>(sub),tr(L"Параметры Windows",L"Windows options")))
        DestroyMenu(sub);
}
static void integrationCommand(Panel& p,int n) {
    if (n==45) {
        notice(tr(L"Акрил доступен с Windows 11 22H2 при включённой прозрачности. Контрастная тема имеет приоритет. Сочетания открывают группы по номеру в текущем профиле. Автозапуск открывает программу в трее.",
            L"Acrylic requires Windows 11 22H2 or later with transparency enabled. Contrast themes take priority. Hotkeys open groups by number in the current profile. Start at sign-in runs in the tray."));
        return;
    }
    if (n==41 || n==42) {
        bool& option=n==41 ? p.accent : p.material;
        if (!p.demo && p.setting(p.model,n==41 ? 4 : 5,!option)<0) {
            notice(tr(L"Не удалось сохранить оформление.",L"Could not save appearance."),MB_ICONWARNING);
            return;
        }
        option=!option;
        theme();
        RedrawWindow(p.win,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
        return;
    }
    if (p.demo) return;
    if (n==46) {
        p.accepting=!p.accepting;
        InvalidateRect(p.win,nullptr,FALSE);
        return;
    }
    if (n==40) undoRules(p);
    if (n==43 && p.tray.enabled) {
        bool old=p.hotkeys;
        if (!hotkeys(p,!old) || p.setting(p.model,3,!old)<0) {
            hotkeys(p,old);
            notice(tr(L"Сочетание занято или настройки недоступны.",L"Hotkey conflict or settings unavailable."),MB_ICONWARNING);
        }
    }
    if (n==44 && startup(p,true)<0)
        notice(tr(L"Проверьте права и запись другой копии программы в автозапуске.",L"Check permissions and other copies in Startup."),MB_ICONWARNING);
}

static bool fixedFile(const wchar_t* path) {
    if (!path[0] || path[1]!=L':' || path[2]!=L'\\') return false;
    wchar_t root[]={path[0],L':',L'\\',0};
    if (GetDriveTypeW(root)!=DRIVE_FIXED) return false;
    DWORD attr=GetFileAttributesW(path);
    return attr!=INVALID_FILE_ATTRIBUTES && !(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}
static bool dropTarget(wchar_t (&path)[1025]) {
    if (!fixedFile(path)) return false;
    auto ext=wcsrchr(path,L'.');
    if (!ext) return false;
    if (!_wcsicmp(ext,L".exe")) return true;
    if (_wcsicmp(ext,L".lnk")) return false;
    // Только читаем путь. Не запускаем ярлык и не ищем отсутствующую цель по сети.
    HRESULT init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    if (FAILED(init) && init!=RPC_E_CHANGED_MODE) return false;
    IShellLinkW* link=nullptr;
    bool ok=false;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link)))) {
        IPersistFile* file=nullptr;
        if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file)))) {
            wchar_t args[1025]{};
            ok=SUCCEEDED(file->Load(path,STGM_READ)) && SUCCEEDED(link->GetArguments(args,ARRAYSIZE(args))) &&
                !args[0] && link->GetPath(path,ARRAYSIZE(path),nullptr,SLGP_RAWPATH)==S_OK;
            file->Release();
        }
        link->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
    ext=wcsrchr(path,L'.');
    return ok && ext && !_wcsicmp(ext,L".exe") && fixedFile(path);
}
static void dropped(Panel& p,HDROP drop) {
    wchar_t path[1025]{};
    UINT count=DragQueryFileW(drop,0xffffffff,nullptr,0);
    if (count==1 && DragQueryFileW(drop,0,nullptr,0)<ARRAYSIZE(path))
        DragQueryFileW(drop,0,path,ARRAYSIZE(path));
    DragFinish(drop);
    if (p.demo || p.busy || p.menu || p.drag || p.sending || p.scanning || p.editing || !IsWindowVisible(p.win)) return;
    p.accepting=false;
    InvalidateRect(p.win,nullptr,FALSE);
    SetForegroundWindow(p.win);
    if (p.flyout) {
        notice(tr(L"Перетащите файл в редактор панели.",L"Drop the file on the panel editor."));
        return;
    }
    p.menu=true;
    bool accepted=dropTarget(path);
    p.menu=false;
    if (!accepted) {
        notice(tr(L"Перетащите один локальный EXE или ярлык без аргументов.",L"Drop one local EXE or a shortcut without arguments."),MB_ICONWARNING);
        return;
    }
    wchar_t group[1025]{},question[2200]{};
    int dest=pickItem(p,10,p.group(p.model,9,0,group,1),tr(L"Куда добавить",L"Add to"));
    if (dest>=0 && p.group(p.model,10,dest,group,ARRAYSIZE(group))>=0) {
        swprintf_s(question,tr(L"Приложение: %s\nКуда: %s",L"App: %s\nDestination: %s"),path,
            dest ? group : tr(L"Общая панель",L"Main panel"));
        if (confirmChange(p,tr(L"Добавить без запуска?",L"Add without launching?"),question))
            savedRule(p,p.group(p.model,32,dest,path,ARRAYSIZE(path)));
    }
    p.group(p.model,12,0,group,1);
}
