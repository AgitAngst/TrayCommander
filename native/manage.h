#pragma once
// Диалоги выбора используют те же меню Windows, что и выбор профиля.
static int pickItem(Panel& p,int action,int count,const wchar_t* title) {
    RECT r{};
    GetWindowRect(child(Options),&r);
    for (int start=0;;) {
        auto m=CreatePopupMenu();
        if (!m) return -1;
        AppendMenuW(m,MF_GRAYED,0,title);
        if (start) AppendMenuW(m,MF_STRING,1,tr(L"← Назад",L"← Back"));
        for (int i=start;i<min(start+12,count);++i) {
            wchar_t value[1025]{},label[2052]{};
            if (p.group(p.model,action,i,value,ARRAYSIZE(value))<0) continue;
            auto name=value;
            if (action==8 || action==14) {
                if (auto slash=wcsrchr(value,L'\\')) name=slash+1;
            }
            if (!*name) wcscpy_s(value,tr(L"Общая панель",L"Main panel"));
            int k=0;
            for (auto s=name;*s;++s) {
                if (*s==L'&') label[k++]=L'&';
                label[k++]=*s;
            }
            AppendMenuW(m,MF_STRING,100+i,label);
        }
        if (start+12<count) AppendMenuW(m,MF_STRING,2,tr(L"Ещё →",L"More →"));
        p.menu=true;
        int n=TrackPopupMenu(m,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTALIGN,r.right,r.bottom,0,p.win,nullptr);
        p.menu=false;
        DestroyMenu(m);
        if (n==1) start-=12;
        else if (n==2) start+=12;
        else return n>=100 ? n-100 : -1;
    }
}
static void savedRule(Panel& p,int result) {
    if (result<0) {
        notice(result==-6 ? tr(L"Выберите доступный локальный EXE без перенаправлений.",L"Choose a local EXE without redirection.") :
            result==-3 ? tr(L"Правило для этого EXE уже есть.",L"This EXE already has a rule.") :
            result==-2 ? tr(L"Файл изменился. Перезапустите программу.",L"Settings changed on disk. Restart the app.") :
            tr(L"Не удалось сохранить. Проверьте настройки и права записи.",L"Could not save. Check settings and write access."),MB_ICONWARNING);
        return;
    }
    p.page=0;
    p.tray.opened=0;
    refresh(4,0);
    restoreTray();
}
static void chooseExe(Panel& p) {
    wchar_t path[1025]{},buf[1]{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize=sizeof(dialog);
    dialog.hwndOwner=p.win;
    dialog.lpstrFile=path;
    dialog.nMaxFile=ARRAYSIZE(path);
    dialog.lpstrFilter=L"EXE (*.exe)\0*.exe\0";
    dialog.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT;
    p.menu=true;
    BOOL chosen=GetOpenFileNameW(&dialog);
    p.menu=false;
    if (!chosen) return;
    if (p.group(p.model,9,0,buf,1)>0) savedRule(p,p.group(p.model,32,0,path,ARRAYSIZE(path)));
    p.group(p.model,12,0,buf,1);
}
static void addItem(Panel& p,int count) {
    if (count<1) {
        notice(count ? tr(L"Не удалось прочитать трей. Повторите позже.",L"Cannot read tray. Try again later.") :
            tr(L"Новых приложений в трее не найдено.",L"No new tray apps found."));
        return;
    }
    int app=pickItem(p,8,count,tr(L"Приложения в трее",L"Tray apps"));
    if (app<0) return;
    wchar_t path[1025]{},group[1025]{},question[2200]{};
    if (p.group(p.model,8,app,path,ARRAYSIZE(path))<0) return;
    int dest=pickItem(p,10,p.group(p.model,9,0,group,ARRAYSIZE(group)),tr(L"Куда добавить",L"Add to"));
    if (dest<0 || dest>65535 || p.group(p.model,10,dest,group,ARRAYSIZE(group))<0) return;
    swprintf_s(question,tr(L"Добавить приложение?\n\n%s\n\nКуда: %s",L"Add this app?\n\n%s\n\nDestination: %s"),
        path,dest ? group : tr(L"Общая панель",L"Main panel"));
    p.menu=true;
    int answer=MessageBoxW(p.win,question,L"Tray Commander",MB_YESNO|MB_DEFBUTTON2);
    p.menu=false;
    if (answer==IDYES) {
        group[0]=static_cast<wchar_t>(dest);
        savedRule(p,p.group(p.model,11,app,group,ARRAYSIZE(group)));
    }
}
static void startScan(Panel& p) {
    wchar_t buf{};
    if (p.scanning || p.demo) return;
    if (p.group(p.model,6,0,&buf,1)<0 || !SetTimer(p.win,12,50,nullptr)) {
        addItem(p,-1);
        return;
    }
    p.scanning=true;
    wcscpy_s(p.status,tr(L"Чтение трея…",L"Reading tray…"));
    InvalidateRect(p.win,nullptr,FALSE);
}
static void finishScan(Panel& p) {
    if (!p.scanning || p.busy || p.menu || p.drag) return;
    wchar_t buf{};
    int count=p.group(p.model,p.diagnosing ? 37 : 7,0,&buf,1);
    if (count==-2) return;
    KillTimer(p.win,12);
    p.scanning=false;
    p.status[0]=0;
    InvalidateRect(p.win,nullptr,FALSE);
    if (!p.flyout && !p.editing && IsWindowVisible(p.win)) {
        if (!p.diagnosing) addItem(p,count);
        else {
            const wchar_t* reasons[]={
                tr(L"Регистрация не найдена. Проверьте, запущено ли приложение и есть ли у него значок.",L"No registration. Check that the app is running and shows a tray icon."),
                tr(L"Найдена одна регистрация. Для щелчка нужна доступная кнопка. В Windows 11 раскройте скрытые значки.",L"One registration. Clicks need an accessible button. On Windows 11 open the overflow first."),
                tr(L"У этого EXE несколько значков. Используйте исходную кнопку, чтобы избежать ошибки.",L"Multiple icons share this EXE. Use the original button to avoid ambiguity."),
                tr(L"Часть владельцев недоступна. Проверить соответствие не удалось.",L"Some owners are inaccessible. Could not verify a match."),
                tr(L"EXE удалён, перемещён или недоступен. Выберите «Изменить путь…».",L"EXE missing, moved or inaccessible. Choose Change path…"),
                tr(L"В трее есть одноимённый EXE по другому пути. Проверьте файл через «Изменить путь…».",L"A different path has the same EXE name in the tray. Verify it via Change path…")};
            notice(count>=0 && count<6 ? reasons[count] : tr(L"Не удалось прочитать трей.",L"Could not read tray."));
        }
    }
    p.diagnosing=false;
    p.group(p.model,12,0,&buf,1);
}

static int managerMenu(Panel& p,HMENU menu) {
    RECT r{};
    GetWindowRect(child(Options),&r);
    p.menu=true;
    int n=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTALIGN,r.right,r.bottom,0,p.win,nullptr);
    DestroyMenu(menu);
    p.menu=false;
    return n;
}
static bool confirmChange(Panel& p,const wchar_t* title,const wchar_t* text) {
    p.menu=true;
    int answer=MessageBoxW(p.win,text,title,MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING);
    p.menu=false;
    return answer==IDYES;
}
static void editGroup(int action,int id);
static void rulesMenu(Panel& p) {
    wchar_t buf[1025]{};
    int count=p.group(p.model,13,0,buf,1);
    if (count<=0) {
        notice(tr(L"Нет правил. Выберите «Добавить из трея…».",L"No rules. Choose Add from tray…"));
        return;
    }
    int i=pickItem(p,14,count,tr(L"Правила приложений",L"App rules"));
    if (i<0 || p.group(p.model,14,i,buf,ARRAYSIZE(buf))<0) return;
    int flags=p.group(p.model,28,i,buf,1);
    auto m=CreatePopupMenu();
    if (!m) return;
    // Амперсанд в имени не должен назначить горячую клавишу.
    wchar_t label[2052]{};
    int k=0;
    for (auto s=buf;*s;++s) {
        if (*s==L'&') label[k++]=L'&';
        label[k++]=*s;
    }
    AppendMenuW(m,MF_GRAYED,0,label);
    AppendMenuW(m,MF_STRING,30,tr(L"Название приложения…",L"App name…"));
    AppendMenuW(m,MF_STRING,31,tr(L"Изменить путь…",L"Change path…"));
    AppendMenuW(m,MF_STRING,36,tr(L"Проверить значок",L"Check icon"));
    AppendMenuW(m,MF_STRING,15,tr(L"Переместить…",L"Move to…"));
    AppendMenuW(m,MF_STRING|((flags&1) ? MF_CHECKED : 0),16,tr(L"Запоминать согласие на запуск",L"Remember launch approval"));
    AppendMenuW(m,MF_STRING|((flags&2) ? MF_CHECKED : 0),18,tr(L"Скрыть…",L"Hide…"));
    AppendMenuW(m,MF_SEPARATOR,0,nullptr);
    AppendMenuW(m,MF_STRING,17,tr(L"Удалить правило…",L"Delete rule…"));
    int n=managerMenu(p,m);
    if (!n) return;
    if (n==30) {
        if (p.searching) notice(tr(L"Закройте поиск клавишей Esc.",L"Close search with Esc."));
        else editGroup(30,i);
        return;
    }
    if (n==36) {
        if (p.group(p.model,n,i,buf,1)<0 || !SetTimer(p.win,12,50,nullptr)) {
            notice(tr(L"Не удалось начать проверку.",L"Could not start the check."));
            return;
        }
        p.diagnosing=p.scanning=true;
        wcscpy_s(p.status,tr(L"Проверка значка…",L"Checking icon…"));
        InvalidateRect(p.win,nullptr,FALSE);
        return;
    }
    if (n==31) {
        wchar_t path[1025]{},question[2304]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize=sizeof(dialog);
        dialog.hwndOwner=p.win;
        dialog.lpstrFile=path;
        dialog.nMaxFile=ARRAYSIZE(path);
        dialog.lpstrFilter=L"EXE (*.exe)\0*.exe\0";
        dialog.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT;
        p.menu=true;
        BOOL chosen=GetOpenFileNameW(&dialog);
        p.menu=false;
        if (!chosen) return;
        swprintf_s(question,tr(L"Было: %s\nСтало: %s\nЗапуск потребует подтверждения.",L"From: %s\nTo: %s\nLaunch will require confirmation."),buf,path);
        if (confirmChange(p,tr(L"Изменить путь?",L"Change path?"),question))
            savedRule(p,p.group(p.model,n,i,path,ARRAYSIZE(path)));
        return;
    }
    if (n==17 && !confirmChange(p,tr(L"Удалить правило?",L"Delete rule?"),buf)) return;
    if (n==18 && !confirmChange(p,tr(L"Убрать плитку из панели?",L"Remove tile from the panel?"),
        tr(L"Обычный значок останется в трее. Для его настройки откройте «Параметры → Персонализация → Панель задач».\n\nСовместимые приложения могут скрыть значок с вашего разрешения. Вернуть плитку можно через «Правила приложений… → Переместить…».",
           L"Standard icons stay in the tray. Manage them in Settings → Personalization → Taskbar.\n\nCompatible apps can hide their icon with your permission. Restore the tile via App rules… → Move to…."))) return;
    buf[0]=0;
    if (n==15) {
        int dest=pickItem(p,10,p.group(p.model,9,0,buf,1),tr(L"Куда переместить",L"Move to"));
        if (dest<0 || dest>65535) return;
        buf[0]=static_cast<wchar_t>(dest);
    }
    int result=p.group(p.model,n,i,buf,ARRAYSIZE(buf));
    p.group(p.model,12,0,buf,1);
    savedRule(p,result);
}
static void profileMode(Panel& p) {
    KillTimer(p.win,2);
    wchar_t buf{};
    p.mode=p.tray.enabled && p.group(p.model,27,0,&buf,1)>0 ? 0 : -1;
    p.allowHide=false;
    p.tray.opened=0;
    p.page=0;
}
static void profilesMenu(Panel& p) {
    if (p.searching) {
        notice(tr(L"Сначала закройте поиск клавишей Esc.",L"Press Esc to close search first."));
        return;
    }
    wchar_t buf[1024]{};
    auto m=CreatePopupMenu();
    if (!m) return;
    AppendMenuW(m,MF_STRING,20,tr(L"Создать профиль…",L"Create profile…"));
    if (p.selected) {
        AppendMenuW(m,MF_STRING,21,tr(L"Переименовать профиль…",L"Rename profile…"));
        AppendMenuW(m,MF_STRING,23,tr(L"Выбрать EXE для автопрофиля…",L"Choose profile trigger EXE…"));
        if (p.group(p.model,29,0,buf,1)>0)
            AppendMenuW(m,MF_STRING,24,tr(L"Убрать условие запуска",L"Remove trigger"));
    }
    AppendMenuW(m,MF_STRING,25,tr(L"При запуске открывать текущий",L"Use current profile on startup"));
    AppendMenuW(m,MF_STRING,26,tr(L"При запуске выбирать автоматически",L"Choose automatically on startup"));
    if (p.selected) {
        AppendMenuW(m,MF_SEPARATOR,0,nullptr);
        AppendMenuW(m,MF_STRING,22,tr(L"Удалить профиль…",L"Delete profile…"));
    }
    int n=managerMenu(p,m);
    if (!n) return;
    if (n==20 || n==21) {editGroup(n,0);return;}
    if (n==22) {
        if (p.group(p.model,19,0,buf,ARRAYSIZE(buf))<0 || !confirmChange(p,
            tr(L"Удалить профиль и все его правила?",L"Delete profile and all its rules?"),buf)) return;
        buf[0]=0;
    }
    if (n==23) {
        OPENFILENAMEW dialog{};
        dialog.lStructSize=sizeof(dialog);
        dialog.hwndOwner=p.win;
        dialog.lpstrFile=buf;
        dialog.nMaxFile=ARRAYSIZE(buf);
        dialog.lpstrFilter=L"EXE (*.exe)\0*.exe\0";
        dialog.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT;
        p.menu=true;
        BOOL chosen=GetOpenFileNameW(&dialog);
        p.menu=false;
        if (!chosen) return;
    }
    int result=p.group(p.model,n,0,buf,ARRAYSIZE(buf));
    if (result>=0 && n<=24) profileMode(p);
    savedRule(p,result);
}
