#pragma once
#include <commctrl.h>
#include "xaml.h"
extern "C" unsigned probe_build();

// Выбор кнопки по MSAA. Оболочка сама формирует сообщения владельцу.
struct Target {
    Entry app{};
    HWND bar=nullptr;
    DWORD shell=0;
    long index=-1;
    RECT rect{};
    bool located=false;
};

static HWND childOf(HWND parent,const wchar_t* name) {
    return parent ? FindWindowExW(parent,nullptr,name,nullptr) : nullptr;
}

static bool button(HWND bar,Target& out,bool checkHot) {
    ComPtr<IAccessible> acc;
    long count=0;
    if (!bar || windowPid(bar)!=out.shell ||
        AccessibleObjectFromWindow(bar,static_cast<DWORD>(OBJID_CLIENT),IID_PPV_ARGS(&acc))!=S_OK ||
        !acc || acc->get_accChildCount(&count)!=S_OK || count<=0 || count>4096 ||
        SendMessageW(bar,TB_BUTTONCOUNT,0,0)!=count) return false;
    long found=-1;
    RECT bounds{};
    // Перечисляем за один вызов MSAA, роль запрашиваем только у совпавших кнопок.
    struct Children {
        VARIANT* ids;
        long size;
        ~Children() {
            if (!ids) return;
            for (long i=0;i<size;++i) VariantClear(ids+i);
            HeapFree(GetProcessHeap(),0,ids);
        }
    } children{static_cast<VARIANT*>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(VARIANT)*count)),count};
    long got=0;
    if (!children.ids || AccessibleChildren(acc.Get(),0,count,children.ids,&got)!=S_OK || got!=count) return false;
    for (long i=0;i<count;++i) {
        VARIANT id=children.ids[i],role{};
        if (id.vt!=VT_I4) return false;
        long x=0,y=0,w=0,h=0;
        if (acc->accLocation(&x,&y,&w,&h,id)!=S_OK || w<=0 || h<=0 ||
            x>LONG_MAX-w || y>LONG_MAX-h) continue;
        RECT r{x,y,x+w,y+h};
        if (out.located) {
            if (!EqualRect(&out.rect,&r)) continue;
        } else {
            BSTR name=nullptr;
            bool same=acc->get_accName(id,&name)==S_OK && name &&
                SysStringLen(name)==wcslen(out.app.tip) && !wcscmp(out.app.tip,name);
            SysFreeString(name);
            if (!same) continue;
        }
        bool push=acc->get_accRole(id,&role)==S_OK && role.vt==VT_I4 && role.lVal==ROLE_SYSTEM_PUSHBUTTON;
        VariantClear(&role);
        if (!push) continue;
        if (found!=-1 || id.lVal!=i+1) return false;
        if (checkHot) {
            VARIANT state{};
            bool hot=acc->get_accState(id,&state)==S_OK && state.vt==VT_I4 &&
                (state.lVal&STATE_SYSTEM_HOTTRACKED) && !(state.lVal&STATE_SYSTEM_UNAVAILABLE);
            VariantClear(&state);
            if (!hot) return false;
        }
        found=i;
        bounds=r;
    }
    if (found<0) return false;
    out.index=found;
    out.bar=bar;
    out.rect=bounds;
    return true;
}

static bool registration(const wchar_t* path,Target& out,Snapshot* live=nullptr) {
    ComPtr<Snapshot> snapshot;
    if (live) snapshot=live;
    else snapshot=capture(path);
    if (!snapshot) return false;
    const Entry* app=nullptr;
    for (unsigned i=0;i<snapshot->count;++i) {
        auto& e=snapshot->entries[i];
        if (!e.selected) continue;
        if (app) return false;
        app=&e;
    }
    if (!app || windowPid(app->key.hWnd)!=app->pid) return false;
    out.app=*app;
    HWND shell=FindWindowW(L"Shell_TrayWnd",nullptr);
    out.shell=windowPid(GetShellWindow());
    if (!out.shell || windowPid(shell)!=out.shell || app->pid==out.shell) return false;
    out.located=Shell_NotifyIconGetRect(&app->key,&out.rect)==S_OK && !IsRectEmpty(&out.rect);
    if (!out.located && !*app->tip) return false;
    for (unsigned i=0;i<snapshot->count;++i) {
        auto& e=snapshot->entries[i];
        if (app==&e) continue;
        if (!IsEqualGUID(app->key.guidItem,GUID_NULL) && IsEqualGUID(e.key.guidItem,app->key.guidItem)) return false;
        if (!out.located && !wcscmp(app->tip,e.tip)) return false;
        RECT other{};
        if (out.located && Shell_NotifyIconGetRect(&e.key,&other)==S_OK && EqualRect(&out.rect,&other)) return false;
    }
    return true;
}

static HWND classicMain(HWND shell) {
    return childOf(childOf(childOf(shell,L"TrayNotifyWnd"),L"SysPager"),L"ToolbarWindow32");
}

static bool resolveClick(const wchar_t* path,Target& out,bool checkHot,Snapshot* live) {
    if (!registration(path,out,live)) return false;
    HWND main=classicMain(FindWindowW(L"Shell_TrayWnd",nullptr));
    HWND overflow=childOf(FindWindowW(L"NotifyIconOverflowWindow",nullptr),L"ToolbarWindow32");
    if (out.located && IsWindowVisible(main) && button(main,out,checkHot)) return true;
    return (out.located || !IsWindowVisible(overflow)) && button(overflow,out,checkHot);
}

static bool unchanged(const Target& a,const Target& b) {
    return a.bar==b.bar && a.shell==b.shell && a.app.pid==b.app.pid &&
        a.app.key.hWnd==b.app.key.hWnd && a.app.key.uID==b.app.key.uID && a.index==b.index &&
        IsEqualGUID(a.app.key.guidItem,b.app.key.guidItem) && EqualRect(&a.rect,&b.rect) &&
        a.located==b.located && !wcscmp(a.app.tip,b.app.tip) && windowPid(a.bar)==a.shell &&
        windowPid(a.app.key.hWnd)==a.app.pid;
}

static xaml::Element resolveXaml(IUIAutomation* api,const wchar_t* path,Target& target) {
    if (!registration(path,target) || !target.located) return {};
    // Центр нужен лишь для выбора окна оболочки. Ввод по координатам не отправляем.
    const auto& r=target.rect;
    POINT center{static_cast<LONG>((LONGLONG(r.left)+r.right)/2),
                 static_cast<LONG>((LONGLONG(r.top)+r.bottom)/2)};
    HWND root=GetAncestor(WindowFromPoint(center),GA_ROOT);
    if (!root || windowPid(root)!=target.shell) return {};
    if (root==FindWindowW(L"Shell_TrayWnd",nullptr)) target.index=0;
    else {
        wchar_t cls[96]{};
        if (!GetClassNameW(root,cls,ARRAYSIZE(cls)) || wcscmp(cls,L"TopLevelWindowForOverflowXamlIsland")) return {};
        target.index=1;
    }
    target.bar=root;
    return xaml::find(api,root,target.shell,target.index==1,target.rect);
}

static int xamlClick(const wchar_t* path,int action) {
    ComPtr<IUIAutomation> api;
    if (action==2 || CoCreateInstance(CLSID_CUIAutomation8,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&api))!=S_OK || !api)
        return 2;
    Target a{},b{};
    auto first=resolveXaml(api.Get(),path,a);
    if (!first) return 2;
    auto second=resolveXaml(api.Get(),path,b);
    if (!second || !unchanged(a,b)) return 3;
    if (action==3) AllowSetForegroundWindow(b.app.pid);
    return xaml::dispatch(api.Get(),first,second,b.shell,b.index==1,b.rect,action) ? 0 : 4;
}

extern "C" int tray_click(const wchar_t* path,int action) {
    if (action<1 || action>3 || !SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)
        || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 1;
    struct Cleanup { ~Cleanup(){CoUninitialize();} } cleanup;
    if (probe_build()>=22000 && !IsWindowVisible(classicMain(FindWindowW(L"Shell_TrayWnd",nullptr))))
        return xamlClick(path,action);
    Target a{},b{};
    // Для ПКМ оставляем подписку открытой между двумя проверками кнопки:
    // повторная загрузка всей истории трея задерживала появление меню.
    Subscription sub;
    if (action==3 && probe_build()<22000) {
        if (!sub.start(path)) return 2;
        sub.snapshot->watching=true;
    }
    if (!resolveClick(path,a,false,sub.snapshot.Get())) return 2;
    // Временно выбираем кнопку без перемещения курсора и без захвата фокуса.
    auto old=SendMessageW(a.bar,TB_SETHOTITEM,a.index,0);
    struct Restore {
        Target& target;
        LRESULT previous;
        ~Restore() {
            if (windowPid(target.bar)==target.shell &&
                SendMessageW(target.bar,TB_GETHOTITEM,0,0)==target.index)
                SendMessageW(target.bar,TB_SETHOTITEM,previous,0);
        }
    } restore{a,old};
    if (!resolveClick(path,b,true,sub.snapshot.Get()) || (sub.active && !sub.close()) ||
        !unchanged(a,b) || SendMessageW(a.bar,TB_GETHOTITEM,0,0)!=a.index) return 3;
    DWORD_PTR result{};
    // Пробел — одиночное действие, Enter — полный двойной щелчок.
    if (action==1) {
        SendMessageW(a.bar,WM_KEYDOWN,VK_SPACE,0x390001);
        if (SendMessageW(a.bar,TB_GETHOTITEM,0,0)!=a.index) return 4;
        SendMessageW(a.bar,WM_CHAR,VK_SPACE,0x390001);
        if (SendMessageW(a.bar,TB_GETHOTITEM,0,0)!=a.index) return 4;
        SendMessageW(a.bar,WM_KEYUP,VK_SPACE,0xc0390001);
        return 0;
    }
    // Владелец меню должен получить Esc и уведомление о щелчке мимо.
    if (action==3) AllowSetForegroundWindow(b.app.pid);
    UINT msg=action==2 ? WM_KEYDOWN : WM_CONTEXTMENU;
    WPARAM key=action==2 ? VK_RETURN : reinterpret_cast<WPARAM>(a.bar);
    LPARAM flags=action==2 ? 0x1c0001 : -1;
    return SendMessageTimeoutW(a.bar,msg,key,flags,SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,1000,&result) ? 0 : 4;
}
