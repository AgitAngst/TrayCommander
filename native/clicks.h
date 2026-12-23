#pragma once
#include <commctrl.h>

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
    for (long i=0;i<count;++i) {
        VARIANT id{},role{};
        long got=0;
        if (AccessibleChildren(acc.Get(),i,1,&id,&got)!=S_OK || got!=1 || id.vt!=VT_I4) {
            VariantClear(&id);
            return false;
        }
        bool push=acc->get_accRole(id,&role)==S_OK && role.vt==VT_I4 && role.lVal==ROLE_SYSTEM_PUSHBUTTON;
        VariantClear(&role);
        if (!push) continue;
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

static bool resolveClick(const wchar_t* path,Target& out,bool checkHot) {
    auto snapshot=capture(path);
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
    HWND main=childOf(childOf(childOf(shell,L"TrayNotifyWnd"),L"SysPager"),L"ToolbarWindow32");
    HWND overflow=childOf(FindWindowW(L"NotifyIconOverflowWindow",nullptr),L"ToolbarWindow32");
    if (out.located && IsWindowVisible(main) && button(main,out,checkHot)) return true;
    return (out.located || !IsWindowVisible(overflow)) && button(overflow,out,checkHot);
}

extern "C" int tray_click(const wchar_t* path,int action) {
    if (action<1 || action>3 || !SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)
        || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 1;
    struct Cleanup { ~Cleanup(){CoUninitialize();} } cleanup;
    Target a{},b{};
    if (!resolveClick(path,a,false)) return 2;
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
    if (!resolveClick(path,b,true) || a.bar!=b.bar || a.shell!=b.shell || a.app.pid!=b.app.pid ||
        a.app.key.hWnd!=b.app.key.hWnd || a.app.key.uID!=b.app.key.uID || a.index!=b.index ||
        !IsEqualGUID(a.app.key.guidItem,b.app.key.guidItem) || !EqualRect(&a.rect,&b.rect) ||
        a.located!=b.located || wcscmp(a.app.tip,b.app.tip) || windowPid(a.bar)!=a.shell ||
        windowPid(a.app.key.hWnd)!=a.app.pid || SendMessageW(a.bar,TB_GETHOTITEM,0,0)!=a.index) return 3;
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
    UINT msg=action==2 ? WM_KEYDOWN : WM_CONTEXTMENU;
    WPARAM key=action==2 ? VK_RETURN : reinterpret_cast<WPARAM>(a.bar);
    LPARAM flags=action==2 ? 0x1c0001 : -1;
    return SendMessageTimeoutW(a.bar,msg,key,flags,SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,1000,&result) ? 0 : 4;
}
