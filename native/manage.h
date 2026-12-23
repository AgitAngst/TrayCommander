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
            if (action==8) {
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
        notice(result==-2 ? tr(L"Файл изменился. Перезапустите программу.",L"Settings changed on disk. Restart the app.") :
            tr(L"Не удалось сохранить. Проверьте настройки и права записи.",L"Could not save. Check settings and write access."),MB_ICONWARNING);
        return;
    }
    p.page=0;
    p.tray.opened=0;
    refresh(4,0);
    restoreTray();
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
    int count=p.group(p.model,7,0,&buf,1);
    if (count==-2) return;
    KillTimer(p.win,12);
    p.scanning=false;
    p.status[0]=0;
    InvalidateRect(p.win,nullptr,FALSE);
    if (!p.flyout && !p.editing && IsWindowVisible(p.win)) addItem(p,count);
    p.group(p.model,12,0,&buf,1);
}
