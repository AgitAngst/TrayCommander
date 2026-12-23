#define WIN32_LEAN_AND_MEAN
#define UNICODE
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <shobjidl.h>
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"uuid.lib")
#pragma comment(lib,"shcore.lib")
#undef small
#include <cwchar>
#include <cstdlib>
#include <initializer_list>
#include <stdint.h>
#include "tray.h"
#include "group_icon.h"
#include "owner_visibility.h"

using Emit = void (*)(int, size_t, const wchar_t*);
using Update = void (*)(void*, int, size_t, const wchar_t*, size_t, bool, Emit);
using Reorder = int (*)(void*,size_t,size_t,int);
using EditGroup = int (*)(void*,int,size_t,wchar_t*,size_t);
using Detect = int (*)(void*);
using Click = int (*)(void*,size_t,int,bool);
using Setting = int (*)(void*,int,int);
using States = void (*)(void*,bool,const size_t*,BYTE*,size_t);
using Launch = int (*)(void*,size_t,bool,int,wchar_t*,size_t);
using Service = int (*)(void*,int,wchar_t*);
constexpr int automatic=1000000;
constexpr int columns=5, capacity=columns*6;
enum { Mode=1, Options, Search, Profile, Prev, Next, Add, Save, Cancel, First=10, Slots=36 };
struct Colors { COLORREF bg, face, card, raised, text, weak, accent, edge; };
constexpr Colors dark = {0x110f0f,0x181616,0x1f1c1c,0x292525,0xeeecec,0xa8a0a0,0xf89e6c,0x443d3d};
constexpr Colors light = {0xf4f3f3,0xfafafa,0xffffff,0xf2f0f0,0x1a1717,0x5d5555,0xd05f2a,0xd0cbcb};
struct Slot { size_t index; int kind, section; };
struct Panel {
    void* updates;
    Service service;
    int updateMode;
    bool checking, manualCheck, failedUpdate, installing, available, downloading;
    int updateStatus;
    HWND prefs;
    int tab, help, prefsDpi;
    HFONT prefsFont;
    wchar_t message[768];
    wchar_t release[48];
    Tray tray;
    GroupImage* building;
    HWND win, edit;
    HFONT font, bold, small;
    HBRUSH field;
    HMENU profiles;
    Colors colors;
    void* model;
    Update update;
    Reorder reorder;
    EditGroup group;
    int editing, zone, section, sourceSection;
    size_t editingRow, sourceRow;
    wchar_t original[257];
    Detect detect;
    Click click;
    Setting setting;
    int hoverMode;
    UINT waiting;
    DWORD entered, outside;
    bool preview;
    bool watching,changed,unavailable;
    UINT visibilityQuery;
    bool allowHide,scanning;
    bool overflow,collecting;
    bool autoHide;
    int transfer;
    bool transferIcon;
    UINT transferQuery;
    size_t transferRow;
    POINT transferStart;
    wchar_t catalogStatus;
    States states;
    Launch launch;
    int pending, pressed;
    POINT origin, first;
    DWORD firstTime;
    bool moved, right, sending;
    int mode, selected;
    int drag, drop;
    const wchar_t* version;
    bool demo, en, folders, busy, menu, searching;
    int dpi, theme, page, lines, column, used, hover;
    Slot slots[Slots];
    bool flyout;
    RECT work, anchor;
    bool contrast, accent, material, glass, transparency, hotkeys, diagnosing, motionAllowed, accepting;
    DWORD hoverStart, pulseStart, slideStart;
    int pulse;
    struct Slide { POINT start,end; bool moving; } slides[Slots];
    uint64_t identity[Slots];
    HICON icons[Slots];
    BYTE closed[Slots];
    size_t nameLength[Slots];
    wchar_t labels[Slots][320];
    HWND tips;
    POINT destination;
    DWORD started;
    bool animating;
    wchar_t query[257], status[512];
};
// Единственный цикл сообщений процесса панели; данные не переживают show_panel.
static thread_local Panel* current;
static int px(int n) { return MulDiv(n,current->dpi,96); }
static const wchar_t* tr(const wchar_t* ru,const wchar_t* en) { return current->en ? en : ru; }
static HWND child(int id) { return GetDlgItem(current->win,id); }
static void syncSettings(Panel& p);
static void showSettings(Panel& p);
static void notice(const wchar_t* message,UINT icon=MB_ICONINFORMATION);
#include "effects.h"
static Colors systemColors() {
    auto bg=GetSysColor(COLOR_WINDOW), fg=GetSysColor(COLOR_WINDOWTEXT);
    return {bg,bg,bg,bg,fg,fg,GetSysColor(COLOR_HIGHLIGHT),fg};
}
static void theme() {
    auto& p=*current;
    DWORD value=1, size=sizeof(value);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&value,&size);
    p.colors=(p.theme==1 || (!p.theme && !value)) ? dark : light;
    HIGHCONTRASTW hc{};
    hc.cbSize=sizeof(hc);
    p.contrast=SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0) &&
        (hc.dwFlags&HCF_HIGHCONTRASTON);
    if (p.contrast) p.colors=systemColors();
    appearance(p);
    if (p.field) DeleteObject(p.field);
    p.field=CreateSolidBrush(p.colors.face);
}
static int fitDpi(const RECT& work,int dpi) {
    return max(1,min(dpi,min((work.right-work.left)*96/360,(work.bottom-work.top)*96/420)));
}
static void screen(Panel& p) {
    NOTIFYICONIDENTIFIER key{};
    key.cbSize=sizeof(key);
    key.hWnd=p.win;
    key.uID=p.tray.opened+1;
    RECT anchor{};
    if (!p.tray.enabled || FAILED(Shell_NotifyIconGetRect(&key,&anchor)) || IsRectEmpty(&anchor)) {
        POINT pt{};
        if (p.tray.enabled) GetCursorPos(&pt);
        else GetWindowRect(p.win,&anchor);
        if (IsRectEmpty(&anchor)) anchor={pt.x,pt.y,pt.x+1,pt.y+1};
    }
    auto monitor=MonitorFromRect(&anchor,MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize=sizeof(info);
    if (GetMonitorInfoW(monitor,&info)) p.work=info.rcWork;
    p.anchor=anchor;
}
static POINT popup(const Panel& p,int width,int height) {
    auto work=p.work, exclude=p.anchor;
    POINT pt{(exclude.left+exclude.right)/2,exclude.top};
    SIZE size{width,height};
    RECT result{};
    if (!p.tray.enabled) return {work.right-width-px(8),work.bottom-height-px(8)};
    InflateRect(&exclude,px(8),px(8));
    pt.y=exclude.top;
    if (!CalculatePopupWindowPosition(&pt,&size,TPM_VERTICAL|TPM_BOTTOMALIGN|TPM_CENTERALIGN|
            TPM_WORKAREA,&exclude,&result)) {
        result.left=pt.x-width/2;
        result.top=pt.y-height>=work.top ? pt.y-height : exclude.bottom;
    }
    return {max(work.left,min(result.left,work.right-width)),
            max(work.top,min(result.top,work.bottom-height))};
}
static void place(HWND h,int x,int y,int w,int height) {
    MoveWindow(h,px(x),px(y),px(x+w)-px(x),px(y+height)-px(y),FALSE);
}
static void appIcon(Panel& p,int row,const wchar_t* path) {
    // Ключ только для сопоставления кадров анимации.
    uint64_t key=1;
    for (auto s=path;*s;++s) key=key*131+*s;
    p.identity[row]=key;
    auto name=wcsrchr(path,L'\\')+1;
    wcsncpy_s(p.labels[row],name,_TRUNCATE);
    p.nameLength[row]=wcslen(p.labels[row]);
    p.closed[row]=0;
    SetWindowTextW(child(First+row),name);
    if (!p.demo) {
        wchar_t drive[]={path[0],L':',L'\\',0};
        if (GetDriveTypeW(drive)==DRIVE_FIXED)
            ExtractIconExW(path,0,nullptr,&p.icons[row],1);
    }
}
static void updateApps(Panel& p) {
    if (p.demo || !p.used) return;
    size_t indices[Slots]{};
    BYTE states[Slots]{};
    for (int i=0;i<p.used;++i)
        indices[i]=p.slots[i].kind==(p.flyout ? 7 : 3) ? p.slots[i].index : SIZE_MAX;
    p.states(p.model,p.flyout,indices,states,p.used);
    for (int i=0;i<p.used;++i) {
        if (indices[i]==SIZE_MAX || states[i]==p.closed[i]) continue;
        p.closed[i]=states[i];
        HWND h=child(First+i);
        p.labels[i][p.nameLength[i]]=0;
        if (states[i]) wcsncat_s(p.labels[i],tr(L" · Закрыто — запустить",L" · Closed — launch"),_TRUNCATE);
        SetWindowTextW(h,p.labels[i]);
        if (p.flyout && p.tips) {
            TOOLINFOW ti{};
            ti.cbSize=sizeof(ti);
            ti.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
            ti.hwnd=p.win;
            ti.uId=reinterpret_cast<UINT_PTR>(h);
            ti.lpszText=p.labels[i];
            SendMessageW(p.tips,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&ti));
        }
        InvalidateRect(h,nullptr,FALSE);
        InvalidateRect(p.win,nullptr,FALSE);
    }
}
static HWND tile(Panel& p,int row) {
    if (auto h=child(First+row)) return h;
    auto h=CreateWindowExW(0,L"BUTTON",L"",WS_CHILD|WS_TABSTOP|BS_OWNERDRAW|BS_NOTIFY,
        0,0,0,0,p.win,reinterpret_cast<HMENU>(static_cast<INT_PTR>(First+row)),GetModuleHandleW(nullptr),nullptr);
    if (h) SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(p.font),FALSE);
    else PostQuitMessage(1);
    return h;
}
static void emit(int kind,size_t index,const wchar_t* text) {
    auto& p=*current;
    if (kind==9) {
        int row=p.used-1;
        if (row>=0 && p.slots[row].index==index) {
            wcsncpy_s(p.labels[row],text,_TRUNCATE);
            p.nameLength[row]=wcslen(p.labels[row]);
            SetWindowTextW(child(First+row),p.labels[row]);
        }
        return;
    }
    if (kind==116) {
        if (p.unavailable!=(index!=0)) {
            p.unavailable=index!=0;
            if (p.prefs) PostMessageW(p.prefs,WM_APP+1,0,0);
        }
        return;
    }
    if (kind>=100 && kind<116) {
        auto& count=p.tray.events[kind-99];
        if (count!=index) p.changed=true;
        count=static_cast<UINT>(index);
        return;
    }
    if (kind==7) {
        if (p.lines++/capacity!=p.page) return;
        int row=p.used++;
        HWND h=tile(p,row);
        if (!h) return;
        p.slots[row]={index,7,0};
        place(h,6+(row%columns)*40,6+(row/columns)*40,36,36);
        appIcon(p,row,text);
        if (p.tips) {
            TOOLINFOW ti{};
            ti.cbSize=sizeof(ti);
            ti.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
            ti.hwnd=p.win;
            ti.uId=reinterpret_cast<UINT_PTR>(h);
            ti.lpszText=p.labels[row];
            SendMessageW(p.tips,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&ti));
        }
        EnableWindow(h,TRUE);
        ShowWindow(h,SW_SHOWNA);
        return;
    }
    if (kind==5) {
        if (index<=Tray::limit) {
            p.tray.count=static_cast<UINT>(index);
            wcscpy_s(p.tray.names[index],text);
        }
        return;
    }
    if (kind<2) {
        if (kind) p.selected=static_cast<int>(index);
        if (!p.edit) return;
        wchar_t escaped[520]{};
        int n=0;
        for (auto s=text; *s && n<518; ++s) {
            if (*s==L'&') escaped[n++]=L'&';
            escaped[n++]=*s;
        }
        AppendMenuW(p.profiles,MF_STRING | (kind && p.mode!=1 ? MF_CHECKED : 0),index+1,escaped);
        if (kind) {
            wchar_t title[300];
            swprintf_s(title,L"%s%s  ▾",p.mode==1 ? tr(L"Авто · ",L"Auto · ") : L"",text);
            SetWindowTextW(child(Profile),title);
        }
        return;
    }
    if (!p.edit) return;
    bool app=kind==3;
    if (!app) ++p.section;
    if (!app || !p.column) ++p.lines;
    int line=p.lines-1, col=p.column;
    p.column=app ? (col+1)%6 : 0;
    if (line/6!=p.page || p.used>=Slots) return;
    HWND h=tile(p,p.used);
    if (!h) return;
    p.slots[p.used++]={index,kind,p.section};
    place(h,12+(app ? col*54 : 0),(p.searching ? 88 : 60)+line%6*40,app ? 50 : 320,36);
    if (app) appIcon(p,p.used-1,text);
    else SetWindowTextW(h,text);
    EnableWindow(h,kind!=4);
    ShowWindow(h,SW_SHOWNA);
}
static void clearIcons(Panel& p) {
    if (p.tips) DestroyWindow(p.tips);
    p.tips=nullptr;
    for (auto& icon:p.icons) {
        if (icon) DestroyIcon(icon);
        icon=nullptr;
    }
}
static void finishMotion(Panel& p) {
    if (!p.animating) return;
    KillTimer(p.win,3);
    p.animating=false;
    SetWindowPos(p.win,nullptr,p.destination.x,p.destination.y,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER);
    SetLayeredWindowAttributes(p.win,0,255,LWA_ALPHA);
}
static void motion(Panel& p) {
    if (!p.animating) return;
    DWORD elapsed=GetTickCount()-p.started;
    if (elapsed>=170) {finishMotion(p);return;}
    // Кубическое замедление, конечная точка не зависит от частоты таймера.
    double t=1.0-elapsed/170.0;
    double remaining=t*t*t;
    int dy=static_cast<int>(px(14)*remaining+0.5);
    SetWindowPos(p.win,nullptr,p.destination.x,p.destination.y+dy,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER);
    SetLayeredWindowAttributes(p.win,0,static_cast<BYTE>(255-240*remaining),LWA_ALPHA);
}
static void startMotion(Panel& p) {
    BOOL enabled=FALSE;
    if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0) || !enabled) return;
    auto style=GetWindowLongPtrW(p.win,GWL_EXSTYLE);
    if (!SetWindowLongPtrW(p.win,GWL_EXSTYLE,style|WS_EX_LAYERED)) return;
    p.animating=true;
    p.started=GetTickCount();
    if (!SetTimer(p.win,3,15,nullptr)) {finishMotion(p);return;}
    motion(p);
}
static void listGroup(Panel& p) {
    finishMotion(p);
    clearIcons(p);
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_WIN95_CLASSES};
    InitCommonControlsEx(&init);
    p.tips=CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE,TOOLTIPS_CLASSW,nullptr,
        WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,
        p.win,nullptr,GetModuleHandleW(nullptr),nullptr);
    p.lines=p.used=p.hover=0;
    for (int i=1;i<First+Slots;++i) ShowWindow(child(i),SW_HIDE);
    p.update(p.model,6,p.tray.opened,L"",0,p.en,emit);
    updateApps(p);
    int rows=max(1,(min(capacity,p.lines)+columns-1)/columns);
    int bottom=8+rows*40;
    if (!p.used) {
        place(child(Mode),6,40,196,30);
        SetWindowTextW(child(Mode),tr(L"Открыть группу",L"Open group"));
        ShowWindow(child(Mode),SW_SHOWNA);
        bottom=76;
    } else if (p.lines>capacity) {
        place(child(Prev),6,bottom,36,28);
        place(child(Next),166,bottom,36,28);
        if (p.page) ShowWindow(child(Prev),SW_SHOWNA);
        if (p.lines>capacity*(p.page+1)) ShowWindow(child(Next),SW_SHOWNA);
        bottom+=34;
    }
    int width=px(8+40*(p.used ? min(columns,p.lines) : columns)), height=px(bottom);
    p.destination=popup(p,width,height);
    SetWindowPos(p.win,nullptr,p.destination.x,p.destination.y,width,height,SWP_NOACTIVATE|SWP_NOZORDER);
    auto region=CreateRoundRectRgn(0,0,width+1,height+1,px(16),px(16));
    if (region && !SetWindowRgn(p.win,region,FALSE)) DeleteObject(region);
    RedrawWindow(p.win,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
}
static void cancelClick(Panel& p) {
    KillTimer(p.win,6);
    p.pending=0;
}
static void stopHover(Panel& p) {
    KillTimer(p.win,9);
    p.waiting=p.outside=0;
    p.preview=false;
}
static void releaseControls(Panel& p) {
    KillTimer(p.win,11);
    if (!p.edit || p.prefs || IsWindowVisible(p.win) || p.busy || p.menu || p.editing || p.sending) return;
    p.busy=true;
    clearIcons(p);
    for (int i=1;i<First+Slots;++i) DestroyWindow(child(i));
    if (p.profiles) DestroyMenu(p.profiles);
    p.profiles=nullptr;
    DeleteObject(p.field); DeleteObject(p.font); DeleteObject(p.bold); DeleteObject(p.small);
    p.field=nullptr;
    p.font=p.bold=p.small=nullptr;
    p.edit=nullptr;
    p.used=p.hover=0;
    p.searching=false;
    p.update(p.model,11,0,L"",0,p.en,emit);
    // Вернуть Windows незанятые страницы кучи, не вытесняя рабочую память окна.
    HEAP_OPTIMIZE_RESOURCES_INFORMATION compact{HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION,0};
    HeapSetInformation(nullptr,HeapOptimizeResources,&compact,sizeof(compact));
    p.busy=false;
}
static void hideTray(Panel& p) {
    if (p.prefs) DestroyWindow(p.prefs);
    KillTimer(p.win,15);
    if (auto bar=child(90)) DestroyWindow(bar);
    p.accepting=false;
    stopEffects(p);
    stopHover(p);
    KillTimer(p.win,8);
    cancelClick(p);
    if (GetCapture()==p.win) ReleaseCapture();
    // WM_SHOWWINDOW приходит до скрытия. Дождаться возврата из ShowWindow,
    // прежде чем менять слой, область окна и дочерние элементы.
    if (IsWindowVisible(p.win)) {
        bool busy=p.busy;
        p.busy=true;
        ShowWindow(p.win,SW_HIDE);
        p.busy=busy;
    }
    clearIcons(p);
    if (p.edit) SetTimer(p.win,11,3000,nullptr);
    if (!p.flyout) return;
    KillTimer(p.win,3);
    p.animating=false;
    p.flyout=false;
    p.page=0;
    auto style=GetWindowLongPtrW(p.win,GWL_EXSTYLE);
    if (style&WS_EX_LAYERED) SetWindowLongPtrW(p.win,GWL_EXSTYLE,style&~static_cast<LONG_PTR>(WS_EX_LAYERED));
    SetWindowRgn(p.win,nullptr,FALSE);
}
static void editorLayout(Panel& p) {
    place(child(Mode),218,9,78,30);
    place(child(Options),300,9,32,30);
    if (p.editing) place(p.edit,24,165,296,22);
    else place(p.edit,20,58,304,21);
    place(child(Profile),12,362,118,30);
    place(child(Add),134,362,78,30);
    place(child(Save),208,246,120,30);
    place(child(Cancel),84,246,116,30);
    place(child(Prev),256,362,36,30);
    place(child(Next),296,362,36,30);
}
static void restoreEditor(Panel& p) {
    auto pt=popup(p,px(344),px(404));
    SetWindowPos(p.win,nullptr,pt.x,pt.y,px(344),px(404),SWP_NOACTIVATE|SWP_NOZORDER);
    editorLayout(p);
    if (!p.editing) for (int id:{Mode,Options,Profile}) ShowWindow(child(id),SW_SHOWNA);
}
static void refresh(int action=0,size_t index=0,bool paging=false) {
    auto& p=*current;
    if (p.busy || p.editing) return;
    stopEffects(p);
    cancelClick(p);
    if (p.pressed) ReleaseCapture();
    if (p.drag && !paging) ReleaseCapture();
    p.busy=true;
    if (p.flyout) {
        listGroup(p);
        p.busy=false;
        return;
    }
    if (!p.edit) {
        p.tray.count=0;
        p.update(p.model,action==1 ? 1 : 5,index,L"",0,p.en,emit);
        p.busy=false;
        return;
    }
    if (action==1 || action==2 || action==4) {
        SetWindowTextW(p.edit,L"");
        p.searching=false;
    }
    ShowWindow(p.edit,p.searching ? SW_SHOWNA : SW_HIDE);
    ShowWindow(child(Add),p.searching ? SW_HIDE : SW_SHOWNA);
    SetWindowTextW(child(Add),tr(L"+ Группа",L"+ Group"));
    int len=GetWindowTextW(p.edit,p.query,257);
    if (p.profiles) DestroyMenu(p.profiles);
    p.profiles=CreatePopupMenu();
    clearIcons(p);
    p.lines=p.column=p.used=p.section=0;
    p.hover=0;
    p.status[0]=0;
    SetWindowTextW(child(Mode),p.folders ? tr(L"Секции",L"Sections") : tr(L"Папки",L"Folders"));
    p.tray.count=0;
    p.update(p.model,action,index,p.query,len,p.en,emit);
    if (!p.demo && !p.searching) {
        place(child(Save),p.used ? 216 : 84,p.used ? 362 : 211,p.used ? (p.lines>6 ? 36 : 116) : 176,30);
        SetWindowTextW(child(Save),p.used && p.lines>6 ? L"EXE" : tr(L"+ Добавить EXE",L"+ Add EXE"));
        ShowWindow(child(Save),SW_SHOWNA);
    } else ShowWindow(child(Save),SW_HIDE);
    updateApps(p);
    if (p.mode>=0) {
        AppendMenuW(p.profiles,MF_SEPARATOR,0,nullptr);
        AppendMenuW(p.profiles,MF_STRING|(p.mode==1 ? MF_CHECKED : 0),automatic,
            tr(L"Автоматически",L"Automatic"));
    }
    for (int i=p.used;i<Slots;++i) ShowWindow(child(First+i),SW_HIDE);
    if (p.page && !p.used) {
        p.page=0;
        p.busy=false;
        refresh();
        return;
    }
    ShowWindow(child(Prev),p.page ? SW_SHOWNA : SW_HIDE);
    ShowWindow(child(Next),p.lines>6*(p.page+1) ? SW_SHOWNA : SW_HIDE);
    if (!paging && (!IsWindowVisible(GetFocus()) || !IsWindowEnabled(GetFocus())))
        SetFocus(p.searching ? p.edit : child(Mode));
    p.busy=false;
    RedrawWindow(p.win,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
}
static void collectTray(Panel& p) {
    if (p.demo || p.transfer || p.busy || p.editing || p.menu || p.drag || p.sending || p.pending ||
        p.pressed || p.scanning || p.flyout || p.prefs) return;
    wchar_t status=0;
    if (!p.collecting) {
        p.collecting=p.group(p.model,38,0,&status,1)==1;
        if (p.collecting) {SetTimer(p.win,16,200,nullptr);return;}
        status=5;
    }
    int changed=p.collecting ? p.group(p.model,39,0,&status,1) : 0;
    if (changed==-2) return;
    p.collecting=false;
    SetTimer(p.win,16,5000,nullptr);
    if (changed>0 || status!=p.catalogStatus) {
        p.catalogStatus=status;
        if (p.edit && IsWindowVisible(p.win)) refresh();
    }
}
static const wchar_t* catalogHint(const Panel& p) {
    switch(p.catalogStatus) {
    case 1:return tr(L"Нет подтверждённых значков",L"No verified tray icons");
    case 2:return tr(L"Часть приложений недоступна",L"Some apps are unavailable");
    case 3:return tr(L"Нет сторонних значков",L"No third-party icons");
    case 4:return tr(L"Пропущены EXE с несколькими значками",L"Skipped apps with multiple icons");
    case 5:return tr(L"Не удалось прочитать трей",L"Could not read the tray");
    default:return tr(L"Нет приложений",L"No apps");
    }
}
static RECT rect(int x,int y,int w,int h) { return {px(x),px(y),px(x+w),px(y+h)}; }
static void fill(HDC dc,RECT r,COLORREF color) {
    SetDCBrushColor(dc,color);
    FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}
static void text(HDC dc,RECT r,const wchar_t* s,HFONT font,COLORREF color,UINT align=DT_LEFT) {
    auto old=SelectObject(dc,font);
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,color);
    DrawTextW(dc,s,-1,&r,align|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
    SelectObject(dc,old);
}
static constexpr COLORREF glassKey=RGB(1,2,3);
static void paintContent(HDC dc,bool transparent) {
    auto& p=*current;
    auto c=p.colors;
    if (p.flyout) {
        fill(dc,rect(0,0,344,404),p.contrast ? c.bg : c.bg==dark.bg ? RGB(38,40,44) : RGB(226,234,238));
        if (p.lines>capacity) {
            wchar_t count[32];
            swprintf_s(count,L"%d / %d",p.page+1,(p.lines+capacity-1)/capacity);
            text(dc,rect(44,248,120,28),count,p.small,c.weak,DT_CENTER);
        }
        if (!p.used) text(dc,rect(4,2,200,36),tr(L"В группе нет приложений",L"No apps in this group"),p.font,c.weak,DT_CENTER);
        return;
    }
    fill(dc,rect(0,0,344,404),transparent ? glassKey : c.bg);
    // Текст GDI рисуется на непрозрачных областях даже при включённом акриле.
    if (transparent) {
        if (p.editing) fill(dc,rect(8,58,328,232),c.bg);
        else {
            fill(dc,rect(0,322,344,28),c.bg);
            if (!p.used) fill(dc,rect(12,171,320,36),c.bg);
        }
    }
    fill(dc,rect(0,0,344,48),c.face);
    if (!p.editing) {
        fill(dc,rect(0,350,344,54),c.face);
        fill(dc,rect(0,349,344,1),c.edge);
    }
    int mark=p.contrast ? Tray::contrastInk(c.face) : TC_APP_ICON;
    // Общий ресурс класса окна остаётся в системе до завершения процесса.
    HICON logo=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(mark));
    if (logo) DrawIconEx(dc,px(11),px(14),logo,px(20),px(20),0,nullptr,DI_NORMAL);
    text(dc,rect(38,0,133,48),L"Tray Commander",p.bold,c.text);
    text(dc,rect(172,0,46,48),p.version,p.small,c.weak);
    if (p.editing) {
        auto title=p.editing==30 ? tr(L"Название приложения",L"App name") :
            p.editing==20 ? tr(L"Новый профиль",L"New profile") :
            p.editing==21 ? tr(L"Переименовать профиль",L"Rename profile") :
            p.editing==4 ? tr(L"Удалить группу?",L"Delete group?") :
            p.editing==3 ? tr(L"Переименовать группу",L"Rename group") :
            p.editing==2 ? tr(L"Новая подгруппа",L"New subgroup") : tr(L"Новая группа",L"New group");
        text(dc,rect(16,72,312,28),title,p.bold,c.text);
        if (p.editing==4 || p.editing==2)
            text(dc,rect(16,102,312,26),p.original,p.font,c.weak);
        if (p.editing==4) {
            text(dc,rect(16,140,312,24),tr(L"Приложения и подгруппы перейдут",L"Apps and subgroups will move"),p.font,c.text);
            text(dc,rect(16,164,312,24),tr(L"на уровень выше.",L"up one level."),p.font,c.text);
        } else {
            text(dc,rect(16,132,312,24),p.editing==30 ? tr(L"Пусто — имя EXE",L"Leave blank for EXE name") : tr(L"Название",L"Name"),p.small,c.weak);
            fill(dc,rect(16,160,312,32),GetFocus()==p.edit ? c.accent : c.edge);
            fill(dc,rect(17,161,310,30),c.face);
        }
        text(dc,rect(16,202,312,26),p.status,p.small,c.text);
        return;
    }
    if (p.drag && p.drop==-1) fill(dc,rect(8,44,202,3),c.accent);
    if (p.searching) {
        fill(dc,rect(12,54,320,28),GetFocus()==p.edit ? c.accent : c.edge);
        fill(dc,rect(13,55,318,26),c.face);
    }
    if (!p.used) {
        text(dc,rect(12,171,320,36),*p.query ? tr(L"Совпадений нет",L"No matches") :
            catalogHint(p),p.font,c.weak,DT_CENTER);
    }
    wchar_t name[512]{};
    int id=p.hover ? p.hover : GetDlgCtrlID(GetFocus());
    if (id>=First && id<First+p.used && p.slots[id-First].kind==3)
        GetWindowTextW(child(id),name,512);
    auto hint=tr(L"На плитку или группу · Esc — отмена",L"Drop on a tile or group · Esc to cancel");
    if (p.drop==-1) hint=tr(L"На общую панель",L"Move to panel");
    if (p.drop>=First && p.drop<First+p.used) {
        auto target=p.slots[p.drop-First];
        if (target.kind==6) hint=tr(L"На уровень выше",L"Move up one level");
        else if (target.kind==2) hint=tr(L"В конец группы",L"Append to group");
        else if (p.sourceRow!=target.index) {
            if (target.section!=p.sourceSection)
                hint=p.zone>0 ? tr(L"В раздел цели · после плитки",L"Move to target section · after tile") :
                    tr(L"В раздел цели · перед плиткой",L"Move to target section · before tile");
            else hint=p.zone<0 ? tr(L"Вставить перед",L"Insert before") :
                p.zone>0 ? tr(L"Вставить после",L"Insert after") :
                tr(L"Поменять местами",L"Swap positions");
        }
    }
    text(dc,rect(12,326,p.lines>6 && IsWindowVisible(child(Save)) ? 248 : 320,22),
        p.transfer==3 ? tr(L"Проверка значка…",L"Verifying icon…") :
        p.transfer ? tr(L"Тяните значок от часов · Esc — отмена",L"Drag from the tray · Esc to cancel") :
        p.accepting ? tr(L"Перетащите EXE или ярлык · Esc — отмена",L"Drop an EXE or shortcut · Esc to cancel") :
        p.drag ? hint : *name ? name : *p.status ? p.status :
        p.available ? tr(L"Доступно обновление · ••• → Настройки",L"Update available · ••• → Settings") :
        p.updateStatus<0 ? tr(L"Ошибка обновления · ••• → Настройки",L"Update failed · ••• → Settings") :
        p.used && p.catalogStatus>=2 && p.catalogStatus!=3 ? catalogHint(p) :
        (p.demo ? tr(L"Демо · вымышленные приложения",L"Demo · fictional apps") :
        tr(L"Серый значок — запустить приложение",L"Click a gray icon to launch the app")),p.small,c.weak);
    wchar_t info[64];
    if (p.lines>6) swprintf_s(info,L"%d / %d",p.page+1,(p.lines+5)/6);
    else wcscpy_s(info,tr(L"Ввод для поиска",L"Type to search"));
    if (!IsWindowVisible(child(Save))) text(dc,rect(214,350,p.lines>6 ? 36 : 118,54),info,p.small,c.weak,DT_RIGHT);
    else if (p.lines>6) text(dc,rect(264,326,68,22),info,p.small,c.weak,DT_RIGHT);
}
// GDI не задаёт альфа-канал текста. DWM получает прозрачные промежутки и непрозрачные подписи.
static void glassPixels(DWORD* bits,size_t count) {
    for (size_t i=0;i<count;++i) {
        DWORD rgb=bits[i]&0xffffff;
        bits[i]=rgb==0x010203 ? 0 : rgb|0xff000000;
    }
}
static void paint(HDC dc) {
    auto& p=*current;
    if (!p.glass || p.flyout) {paintContent(dc,false);return;}
    RECT clip{};
    if (GetClipBox(dc,&clip)<=NULLREGION) return;
    int width=clip.right-clip.left,height=clip.bottom-clip.top;
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};
    void* pixels=nullptr;
    auto mem=CreateCompatibleDC(dc);
    auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if (mem && bitmap) {
        auto old=SelectObject(mem,bitmap);
        SetViewportOrgEx(mem,-clip.left,-clip.top,nullptr);
        paintContent(mem,true);
        GdiFlush();
        glassPixels(static_cast<DWORD*>(pixels),static_cast<size_t>(width)*height);
        BitBlt(dc,clip.left,clip.top,width,height,mem,clip.left,clip.top,SRCCOPY);
        SelectObject(mem,old);
    } else paintContent(dc,false);
    if (bitmap) DeleteObject(bitmap);
    if (mem) DeleteDC(mem);
}
// Пиктограммы деморежима не требуют загрузки ресурсов из сторонних EXE.
static const wchar_t* symbol(const wchar_t* name) {
    struct Example { const wchar_t* name; const wchar_t* glyph; };
    static constexpr Example examples[]={
        {L"wireleaf.exe",L"\ue8bd"},{L"postbox.exe",L"\ue715"},{L"relay.exe",L"\ue724"},
        {L"wave.exe",L"\ue7f6"},{L"lens.exe",L"\ue722"},{L"screen.exe",L"\ue7f4"},
        {L"pocket.exe",L"\ue8ea"},{L"nimbus.exe",L"\ue753"},{L"pulse.exe",L"\ue9d9"},
        {L"tile.exe",L"\ue8a9"},{L"mixer.exe",L"\ue9e9"}
    };
    for (auto& item:examples) if (!wcscmp(name,item.name)) return item.glyph;
    return nullptr;
}
// Преобразуем только пиксели значка, оставляя фон и рамку фокуса в цвете темы.
static void drawAppIcon(HDC dc,int x,int y,HICON icon,bool closed,COLORREF bg) {
    int size=px(16);
    if (!closed) {DrawIconEx(dc,x,y,icon,size,size,0,nullptr,DI_NORMAL);return;}
    BITMAPINFO info{};
    auto& h=info.bmiHeader;
    h.biSize=sizeof(h);h.biWidth=size;h.biHeight=-size;
    h.biPlanes=1;h.biBitCount=32;h.biCompression=BI_RGB;
    void* bits=nullptr;
    HDC mem=CreateCompatibleDC(dc);
    HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if (mem && bitmap && bits) {
        auto old=SelectObject(mem,bitmap);
        RECT area{0,0,size,size};
        fill(mem,area,bg);
        DrawIconEx(mem,0,0,icon,size,size,0,nullptr,DI_NORMAL);
        GdiFlush();
        auto pixels=static_cast<DWORD*>(bits);
        DWORD base=RGB(GetBValue(bg),GetGValue(bg),GetRValue(bg));
        for (int i=0;i<size*size;++i) {
            DWORD color=pixels[i]&0xffffff;
            if (color==base) continue;
            int gray=(54*GetBValue(color)+183*GetGValue(color)+19*GetRValue(color))/256;
            gray=48+gray*5/8;
            pixels[i]=RGB(gray,gray,gray);
        }
        BitBlt(dc,x,y,size,size,mem,0,0,SRCCOPY);
        SelectObject(mem,old);
    }
    if (bitmap) DeleteObject(bitmap);
    if (mem) DeleteDC(mem);
}
static void draw(const DRAWITEMSTRUCT& d) {
    auto& p=*current;
    auto c=p.colors;
    bool slot=d.CtlID>=First, app=slot && p.slots[d.CtlID-First].kind==3;
    bool focus=GetFocus()==d.hwndItem || static_cast<int>(d.CtlID)==p.drop;
    auto dc=d.hDC;
    RECT r=d.rcItem;
    if (p.flyout && !p.contrast) {
        c.bg=c.face=c.bg==dark.bg ? RGB(38,40,44) : RGB(226,234,238);
    }
    fill(dc,r,slot || p.editing ? c.bg : c.face);
    auto bg=(d.itemState&ODS_SELECTED) ? c.edge : p.hover==static_cast<int>(d.CtlID) ? c.raised : app ? c.card : slot ? c.bg : c.raised;
    bool primary=d.CtlID==Save && p.editing!=4;
    if (p.motionAllowed && p.hover==static_cast<int>(d.CtlID) && p.hoverStart && !(d.itemState&ODS_SELECTED))
        bg=blend(app ? c.card : slot ? c.bg : c.face,bg,min(100UL,GetTickCount()-p.hoverStart));
    if (p.pulse==static_cast<int>(d.CtlID))
        bg=blend(c.edge,bg,min(120UL,GetTickCount()-p.pulseStart)*100/120);
    if (primary) bg=c.accent;
    if (p.contrast) {
        bool highlighted=primary || (d.itemState&ODS_SELECTED) || p.hover==static_cast<int>(d.CtlID);
        bg=highlighted ? GetSysColor(COLOR_HIGHLIGHT) : c.bg;
        c.text=c.weak=c.accent=highlighted ? GetSysColor(COLOR_HIGHLIGHTTEXT) : c.text;
    }
    auto pen=SelectObject(dc,GetStockObject(DC_PEN));
    auto brush=SelectObject(dc,GetStockObject(DC_BRUSH));
    SetDCPenColor(dc,focus ? (primary ? c.text : c.accent) : bg);
    SetDCBrushColor(dc,bg);
    RoundRect(dc,0,0,r.right,r.bottom,px(12),px(12));
    SelectObject(dc,pen);
    SelectObject(dc,brush);
    if (p.contrast && focus) {
        RECT inner=r;
        InflateRect(&inner,-px(3),-px(3));
        FrameRect(dc,&inner,GetSysColorBrush(bg==c.bg ? COLOR_WINDOWTEXT : COLOR_HIGHLIGHTTEXT));
    }
    if (app && p.zone && static_cast<int>(d.CtlID)==p.drop) {
        RECT mark=r;
        if (p.zone<0) mark.right=px(3); else mark.left=r.right-px(3);
        fill(dc,mark,c.accent);
    }
    wchar_t title[1024];
    GetWindowTextW(d.hwndItem,title,1024);
    bool closed=slot && (app || p.flyout) && p.closed[d.CtlID-First];
    if ((app || (slot && p.flyout)) && p.icons[d.CtlID-First]) {
        drawAppIcon(dc,(r.right-px(16))/2,(r.bottom-px(16))/2,p.icons[d.CtlID-First],closed,bg);
        return;
    }
    if (p.flyout && slot && d.CtlID<First+capacity && p.slots[d.CtlID-First].kind==7) {
        auto glyph=p.demo ? symbol(title) : nullptr;
        wchar_t initial[]={title[0],0};
        CharUpperBuffW(initial,1);
        auto face=glyph ? CreateFontW(-px(18),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,
            0,0,CLEARTYPE_QUALITY,0,L"Segoe MDL2 Assets") : nullptr;
        text(dc,r,glyph ? glyph : initial,face ? face : p.bold,closed ? c.weak : c.accent,DT_CENTER);
        if (face) DeleteObject(face);
        return;
    }
    if (app && p.demo) {
        if (auto glyph=symbol(title)) {
            auto face=CreateFontW(-px(19),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,
                0,0,CLEARTYPE_QUALITY,0,L"Segoe MDL2 Assets");
            text(dc,r,glyph,face,focus || d.CtlID%3==2 ? c.accent : c.text,DT_CENTER);
            DeleteObject(face);
            return;
        }
    }
    if (app) {
        title[2]=0;
        CharUpperBuffW(title,1);
    }
    InflateRect(&r,-px(5),0);
    auto fg=closed ? c.weak : primary ? (c.bg==dark.bg ? RGB(6,20,46) : RGB(255,255,255)) : app ? c.accent : c.text;
    text(dc,r,title,slot ? p.bold : p.font,p.contrast ? c.text : fg,slot && !app ? DT_LEFT : DT_CENTER);
}
static void collectImage(int kind,size_t index,const wchar_t* path) {
    auto& p=*current;
    auto& image=*p.building;
    if (kind==8) {
        image.mode=static_cast<UINT>(index);
        if (index==2) image.add(GroupImage::load(path,true));
    } else if (kind==7 && image.count<4) {
        image.add(p.demo ? Tray::image(image.count+1) : GroupImage::load(path,false));
    }
}
static HICON groupImage(UINT index) {
    auto& p=*current;
    GroupImage image;
    p.building=&image;
    p.update(p.model,7,index,L"",0,p.en,collectImage);
    p.building=nullptr;
    p.tray.style[index]=image.mode;
    return image.render();
}
static void restoreTray(bool retry=false) {
    auto& p=*current;
    if (!p.tray.enabled) return;
    if (p.waiting) stopHover(p);
    KillTimer(p.win,1);
    if (!retry) p.tray.retries=0;
    p.tray.english=p.en;
    bool mainReady=p.tray.sync(p.win);
    if (p.tray.retry() && SetTimer(p.win,1,1000,nullptr)) return;
    if (!mainReady) PostQuitMessage(1);
}
static void follow(bool requested) {
    auto& p=*current;
    if (!p.tray.enabled || p.busy || p.menu || p.drag) return;
    if (!requested && (p.mode!=1 || IsWindowVisible(p.win))) return;
    int next=p.detect(p.model);
    if (next<0) {
        if (requested) notice(tr(L"Не удалось проверить приложения. Повторите выбор.",
                L"Could not check running apps. Try again."),MB_ICONWARNING);
        return;
    }
    if (!requested && next==p.selected) return;
    if (requested && !SetTimer(p.win,2,5000,nullptr)) {
        notice(tr(L"Не удалось включить автоматический выбор.",L"Could not enable automatic selection."),MB_ICONWARNING);
        return;
    }
    p.mode=1;
    p.page=0;
    p.tray.opened=0;
    refresh(1,next);
    restoreTray();
}
static void showMessage(Panel& p) {
    if (p.prefs || p.flyout || !*p.message || !IsWindowVisible(p.win)) return;
    auto h=child(90);
    if (!h) h=CreateWindowExW(0,L"STATIC",nullptr,WS_CHILD|SS_CENTER|SS_NOTIFY|SS_NOPREFIX,
        0,0,0,0,p.win,reinterpret_cast<HMENU>(90),GetModuleHandleW(nullptr),nullptr);
    if (!h) return;
    SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(p.font),FALSE);
    SetWindowTextW(h,p.message);
    SetWindowPos(h,HWND_TOP,px(12),px(230),px(320),px(118),SWP_SHOWWINDOW|SWP_NOACTIVATE);
    SetTimer(p.win,15,8000,nullptr);
}
static void clearMessage(Panel& p) {
    KillTimer(p.win,15);
    if (auto h=child(90)) DestroyWindow(h);
    if (!p.prefs) p.message[0]=0;
}
static void notice(const wchar_t* message,UINT) {
    auto& p=*current;
    wcsncpy_s(p.message,message,_TRUNCATE);
    p.help=0;
    if (p.prefs) syncSettings(p);
    else showMessage(p);
    InvalidateRect(p.win,nullptr,FALSE);
}
static void updateState(Panel& p,int status) {
    p.updateStatus=status;
    InvalidateRect(p.win,nullptr,FALSE);
    if (p.prefs) syncSettings(p);
}
static void finishUpdate(Panel& p,int status) {
    KillTimer(p.win,5);
    p.checking=p.downloading=false;
    p.available=status==2;
    if (!p.available) p.service(p.updates,7,p.release);
    updateState(p,status);
}
static void downloadUpdate(Panel& p) {
    if (!p.available || p.checking) return;
    int result=SetTimer(p.win,5,300,nullptr) ? p.service(p.updates,6,p.release) : -1;
    if (result<0) {finishUpdate(p,result);return;}
    p.available=false;
    p.downloading=p.checking=true;
    updateState(p,0);
}
static void checkUpdates(bool manual) {
    auto& p=*current;
    if (p.checking || p.available || (!manual && (p.demo || p.updateMode==3))) return;
    p.manualCheck=manual;
    if (!SetTimer(p.win,5,300,nullptr) || p.service(p.updates,4,p.release)<0) {
        finishUpdate(p,-1);
        return;
    }
    p.checking=true;
    updateState(p,0);
}
static void updateResult() {
    auto& p=*current;
    if (!p.checking || p.menu || p.busy || p.drag || p.editing) return;
    int result=p.service(p.updates,5,p.release);
    if (!result) return;
    if (result==2) {
        finishUpdate(p,2);
        if (!p.manualCheck && p.updateMode==2) downloadUpdate(p);
        return;
    } else if (result==3) {
        result=p.service(p.updates,8,p.release);
        if (result==1) {
            p.installing=true;
            DestroyWindow(p.win);
            return;
        }
    }
    finishUpdate(p,result);
}
static void readEvents(Panel& p,int action,UINT seen) {
    p.changed=false;
    p.update(p.model,action,seen,L"",0,p.en,emit);
    if (p.changed) restoreTray();
}
static bool watchEvents(Panel& p,bool enabled) {
    if (enabled && !SetTimer(p.win,10,5000,nullptr)) return false;
    if (!enabled) KillTimer(p.win,10);
    p.watching=enabled;
    readEvents(p,enabled ? 8 : 9,0);
    return true;
}
#include "manage.h"
#include "integration.h"
#include "transfer.h"
static void choose(bool options) {
    auto& p=*current;
    HMENU m=options ? CreatePopupMenu() : p.profiles;
    if (options) {
        if (!p.demo) {
            AppendMenuW(m,MF_STRING|(p.scanning ? MF_GRAYED : 0),21,p.scanning ?
                tr(L"Чтение трея…",L"Reading tray…") : tr(L"Добавить из трея…",L"Add from tray…"));
            AppendMenuW(m,MF_STRING|(p.scanning || p.searching ? MF_GRAYED : 0),29,
                tr(L"Перетащить из трея\tCtrl+T",L"Drag from tray\tCtrl+T"));
            AppendMenuW(m,MF_STRING|(p.scanning ? MF_GRAYED : 0),22,tr(L"Правила приложений…",L"App rules…"));
            AppendMenuW(m,MF_STRING|(p.scanning ? MF_GRAYED : 0),23,tr(L"Управление профилями…",L"Manage profiles…"));
        }
        integrationMenu(p,m);
        if (!p.demo) AppendMenuW(m,MF_SEPARATOR,0,nullptr);
        AppendMenuW(m,MF_STRING,24,tr(L"Настройки…",L"Settings…"));
    }
    RECT r{};
    GetWindowRect(child(options ? Options : Profile),&r);
    p.menu=true;
    int n=TrackPopupMenu(m,TPM_RETURNCMD|TPM_NONOTIFY|(options ? TPM_RIGHTALIGN : TPM_BOTTOMALIGN),
        options ? r.right : r.left,options ? r.bottom : r.top,0,p.win,nullptr);
    p.menu=false;
    if (options) DestroyMenu(m);
    if (!n) return;
    if (options) {
        if (n>=40) {integrationCommand(p,n);return;}
        if (n==21) {startScan(p);return;}
        if (n==22) {rulesMenu(p);return;}
        if (n==23) {profilesMenu(p);return;}
        if (n==24) {clearMessage(p);showSettings(p);}
        if (n==29) beginTransfer(p);
    } else if (n==automatic) {
        follow(true);
    } else {
        if (p.mode==1) {KillTimer(p.win,2); p.mode=0;}
        p.page=0; p.tray.opened=0; refresh(1,n-1);
        restoreTray();
    }
}
static void applyOption(Panel& p,int n) {
        if (n==30) {
            if (p.setting(p.model,8,p.autoHide)<0) notice(tr(L"Не удалось сохранить выбор.",L"Could not save placement."));
            else {p.autoHide=!p.autoHide;clearTransfers(p);}
            return;
        }
        if (n==27 || n==28) {
            if (p.setting(p.model,7,n==27)<0) notice(tr(L"Не удалось сохранить выбор.",L"Could not save placement."));
            else {
                p.overflow=n==27;
                if (p.overflow) {p.allowHide=false;clearTransfers(p);}
            }
            return;
        }
        if (n>=40) {integrationCommand(p,n);return;}
        if (n==18 && !p.overflow) {
            if (!p.visibilityQuery) notice(tr(L"Скрытие недоступно. Перезапустите программу.",L"Hiding unavailable. Restart the app."),MB_ICONWARNING);
            else p.allowHide=!p.allowHide;
            if (!p.allowHide) clearTransfers(p);
            return;
        }
        if (n==19) {
            notice(tr(L"Совместимые приложения скрывают значки по правилу hide или при переносе на Tray Commander. Отключите разрешение или выйдите для возврата. Остальные значки настраиваются в Windows.",
                L"Supported apps can hide their icons via a hide rule or a drop on Tray Commander. Turn this off or exit to restore them. Manage other icons in Windows settings."));
            return;
        }
        if (n==20) {
            if (reinterpret_cast<INT_PTR>(ShellExecuteW(p.win,L"open",L"ms-settings:taskbar",nullptr,nullptr,SW_SHOWNORMAL))<=32)
                notice(tr(L"Откройте «Параметры → Персонализация → Панель задач».",L"Open Settings → Personalization → Taskbar."),MB_ICONWARNING);
            return;
        }
        if (n==16) {
            bool enable=!p.watching;
            if (p.setting(p.model,1,enable)<0 || !watchEvents(p,enable))
                notice(tr(L"Не удалось изменить счётчики. Проверьте доступ к настройкам.",
                    L"Cannot change counters. Check access to settings."),MB_ICONWARNING);
            return;
        }
        if (n==17) {
            notice(tr(L"Считаются запуски и завершения приложений. Для уведомлений Windows добавьте правило notify с идентификатором приложения. Текст не читается. Откройте группу, чтобы сбросить счётчик. Если доступ запрещён, проверьте разрешения Windows.",
                L"Counts app starts and exits. For Windows notifications add a notify rule with the app ID. Text is not read. Open the group to clear its count. If access is denied, check Windows permissions."));
            return;
        }
        if (n>=11 && n<=14) {
            int mode=p.setting(p.model,0,n-11);
            if (mode<0) notice(tr(L"Не удалось сохранить задержку. Проверьте права на папку настроек.",
                L"Cannot save the delay. Check access to the settings folder."),MB_ICONWARNING);
            else p.hoverMode=mode;
            return;
        }
        if (n==15) {
            notice(tr(L"Задержите указатель на кнопке группы. Сетка закроется, когда вы отведёте указатель. Щелчок открывает группу сразу.",
                L"Rest the pointer on a group button. Move away to close the grid. Click to open immediately."));
            return;
        }
        if (n==6) {checkUpdates(true);return;}
        if (n==26) {downloadUpdate(p);return;}
        if (n==25 && p.available) {finishUpdate(p,0);return;}
        if (n==10) {
            notice(p.demo ? tr(L"В демо доступна только ручная проверка. Установка заменит EXE и перезапустит демо.",
                L"Demo checks are manual. Installing an update replaces the EXE and restarts the demo.") :
                tr(L"Проверка GitHub Releases при запуске и раз в сутки, включая предварительные версии. После проверки подписи программа перезапустится. При ошибке запуска вернётся предыдущая версия.",
                L"Checks GitHub Releases at startup and daily, including previews. Installation verifies the signature and restarts the app. A failed start restores the previous version."));
            return;
        }
        if (n>=7 && n<=9) {
            int mode=p.service(p.updates,n-6,p.release);
            if (mode<0) notice(tr(L"Не удалось сохранить режим обновления.",L"Could not save update mode."));
            else {
                p.updateMode=mode;
                if (mode==3) KillTimer(p.win,4);
                else SetTimer(p.win,4,86400000,nullptr);
            }
            return;
        }
        if (n<1 || n>5) return;
        if (n<=3) { p.theme=n-1; theme(); }
        else p.en=n==5;
        refresh();
        if (n>=4) restoreTray();
}
#include "settings.h"
static bool heading(int id) {
    auto& p=*current;
    return id>=First && id<First+p.used && p.slots[id-First].kind==2;
}
static void editGroup(int action,int id=0) {
    auto& p=*current;
    if (!p.edit || p.editing || p.busy || p.searching || p.drag) return;
    p.original[0]=0;
    if (action==30) {
        if (p.group(p.model,35,id,p.original,257)<0) return;
        p.editingRow=id;
    } else if (action>=20) {
        if (action==21 && p.group(p.model,19,0,p.original,257)<0) return;
        p.editingRow=0;
    } else if (action!=1) {
        if (!heading(id)) return;
        p.editingRow=p.slots[id-First].index;
        if (p.group(p.model,0,p.editingRow,p.original,257)<0) return;
    }
    p.editing=action;
    place(child(Save),208,246,120,30);
    p.status[0]=0;
    for (int i=1;i<First+Slots;++i) ShowWindow(child(i),SW_HIDE);
    if (action!=4) {
        place(p.edit,24,165,296,22);
        SetWindowTextW(p.edit,action==3 || action==21 || action==30 ? p.original : L"");
        ShowWindow(p.edit,SW_SHOWNA);
        SendMessageW(p.edit,EM_SETSEL,0,-1);
    }
    SetWindowTextW(child(Save),action==4 ? tr(L"Удалить",L"Delete") :
        action==3 || action==21 || action==30 ? tr(L"Сохранить",L"Save") : tr(L"Создать",L"Create"));
    SetWindowTextW(child(Cancel),tr(L"Отмена",L"Cancel"));
    ShowWindow(child(Save),SW_SHOWNA);
    ShowWindow(child(Cancel),SW_SHOWNA);
    SetFocus(action==4 ? child(Cancel) : p.edit);
    InvalidateRect(p.win,nullptr,FALSE);
}
static void endEdit(bool save) {
    auto& p=*current;
    if (!p.editing || p.busy) return;
    p.busy=true;
    if (save) {
        wchar_t buf[257]{};
        GetWindowTextW(p.edit,buf,257);
        int result=p.group(p.model,p.editing,p.editingRow,buf,257);
        if (result<0) {
            auto reason=result==-2 ? tr(L"Файл изменён. Перезапустите программу.",L"File changed. Restart Tray Commander.") :
                p.editing>=20 && p.editing!=30 && result==-4 ? tr(L"Введите другое имя профиля.",L"Choose a different profile name.") :
                result==-3 ? tr(L"Группа с таким именем уже есть.",L"A group with this name already exists.") :
                result==-4 ? tr(L"Введите имя без / и \\ (до 256 байт).",L"Use a name without / or \\ (up to 256 bytes).") :
                result==-5 ? tr(L"Допустимо до трёх уровней.",L"Only three levels are allowed.") :
                tr(L"Ошибка записи. Проверьте доступ к файлу.",L"Save failed. Check file access.");
            wcscpy_s(p.status,reason);
            p.busy=false;
            InvalidateRect(p.win,nullptr,FALSE);
            return;
        }
    }
    if (save && (p.editing==20 || p.editing==21)) profileMode(p);
    p.editing=0;
    ShowWindow(child(Save),SW_HIDE);
    ShowWindow(child(Cancel),SW_HIDE);
    for (int id:{Mode,Options,Profile}) ShowWindow(child(id),SW_SHOWNA);
    SetWindowTextW(p.edit,L"");
    place(p.edit,20,58,304,21);
    p.busy=false;
    refresh();
    SetFocus(child(Add));
    if (save) restoreTray();
}
static void groupMenu(int id) {
    auto& p=*current;
    if (!heading(id) || p.searching || p.editing || p.menu || p.busy || p.drag) return;
    HMENU menu=CreatePopupMenu();
    if (!menu) return;
    wchar_t name[257]{};
    int depth=p.group(p.model,0,p.slots[id-First].index,name,257);
    AppendMenuW(menu,MF_STRING|(depth>=3 ? MF_GRAYED : 0),2,tr(L"Создать подгруппу",L"New subgroup"));
    AppendMenuW(menu,MF_STRING,3,tr(L"Переименовать\tF2",L"Rename\tF2"));
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING,4,tr(L"Удалить…\tDel",L"Delete…\tDel"));
    RECT r{};
    GetWindowRect(child(id),&r);
    p.menu=true;
    int action=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,r.left,r.bottom,0,p.win,nullptr);
    p.menu=false;
    DestroyMenu(menu);
    if (action) editGroup(action,id);
}
static void openTray(UINT index,bool list=false,bool preview=false);
static bool appButton(int id) {
    auto& p=*current;
    return !p.demo && id>=First && id<First+p.used &&
        p.slots[id-First].kind==(p.flyout ? 7 : 3);
}
static void launchApp(int id) {
    auto& p=*current;
    wchar_t path[1024]{},question[1280]{};
    auto index=p.slots[id-First].index;
    int result=p.launch(p.model,index,p.flyout,0,path,ARRAYSIZE(path));
    if (result==0 || result==1) {
        swprintf_s(question,L"%s\n\n%s\n\n%s",tr(L"Запустить приложение?",L"Launch this app?"),path,
            result==1 ? tr(L"До выхода из Tray Commander повторно спрашивать не будем.",
                           L"Tray Commander won't ask again for this app in this profile until you exit.") :
                        tr(L"Запуск только один раз.",L"Launch once."));
        p.menu=true;
        int answer=MessageBoxW(p.win,question,L"Tray Commander",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION);
        p.menu=false;
        if (answer!=IDYES || !IsWindowVisible(p.win)) return;
        result=1;
    }
    if (result>0) result=p.launch(p.model,index,p.flyout,result,path,ARRAYSIZE(path));
    updateApps(p);
    if (result<0) {
        notice(result==-1 ? tr(L"Приложение уже работает или его состояние неизвестно.",L"The app is running or its status is unknown.") :
            result==-2 ? tr(L"Проверьте путь к EXE на локальном диске.",L"Check the EXE path on the local drive.") :
            result==-3 ? tr(L"Настройки изменились. Перезапустите Tray Commander.",L"Settings changed. Restart Tray Commander.") :
                         tr(L"Не удалось запустить приложение.",L"Could not launch the app."),MB_ICONWARNING);
    }
}
static void dispatchClick(int id,int action) {
    auto& p=*current;
    cancelClick(p);
    if (!appButton(id) || p.sending || p.busy || p.menu || p.editing || !IsWindowVisible(p.win)) return;
    if (p.closed[id-First]) {
        if (action!=3) launchApp(id);
        return;
    }
    auto index=p.slots[id-First].index;
    wchar_t buf{};
    if ((p.allowHide || p.autoHide) && p.group(p.model,p.flyout ? 48 : 47,index,&buf,1)==1) {
        notice(tr(L"Запрошен возврат значка. Используйте его в трее.",L"Requested icon restoration. Use the original in the tray."));
        return;
    }
    if (SetTimer(p.win,7,50,nullptr) && p.click(p.model,index,action,p.flyout)==0)
        p.sending=true;
    else {KillTimer(p.win,7);MessageBeep(MB_ICONWARNING);}
}
static void leftClick(int id,POINT pt,DWORD time) {
    auto& p=*current;
    if (p.pending==id && time-p.firstTime<=GetDoubleClickTime() &&
        abs(pt.x-p.first.x)<=GetSystemMetrics(SM_CXDOUBLECLK)/2 &&
        abs(pt.y-p.first.y)<=GetSystemMetrics(SM_CYDOUBLECLK)/2) {
        dispatchClick(id,2);
        return;
    }
    p.first=pt;
    p.firstTime=time;
    p.pending=id;
    if (!SetTimer(p.win,6,GetDoubleClickTime(),nullptr)) cancelClick(p);
}
static void command(int id) {
    auto& p=*current;
    if (appButton(id)) {dispatchClick(id,1);return;}
    if (p.flyout) {
        if (id==Mode || (id>=First && id<First+p.used)) openTray(p.tray.opened);
        else {
            if (id==Prev && p.page) --p.page;
            else if (id==Next && p.lines>capacity*(p.page+1)) ++p.page;
            else return;
            refresh();
            SetFocus(child(First));
        }
        return;
    }
    if (p.editing) {
        if (id==Save || id==Cancel) endEdit(id==Save);
        return;
    }
    if (id==Save && !p.demo && !p.searching && !p.menu && !p.scanning && !p.drag && !p.sending) {chooseExe(p);return;}
    if (id==Add) {editGroup(1);return;}
    if (id==Options || id==Profile) choose(id==Options);
    else if (id==Mode) { p.folders=!p.folders; p.page=0; p.tray.opened=0; refresh(2); }
    else if (id==Prev || id==Next) {
        if (id==Prev && p.page) --p.page;
        else if (id==Next && p.lines>6*(p.page+1)) ++p.page;
        else return;
        refresh();
    } else if (id>=First && id<First+p.used) {
        auto slot=p.slots[id-First];
        if (slot.kind==2 || slot.kind==6) {
            p.tray.opened=Tray::limit+1;
            refresh(3,slot.index);
        }
        if (slot.kind==3) {
            GetWindowTextW(child(id),p.status,512);
            InvalidateRect(p.win,nullptr,FALSE);
        }
    }
}
static bool tile(int id) {
    auto& p=*current;
    return id>=First && id<First+p.used && p.slots[id-First].kind==3;
}
static void moveTile(size_t from,int to,int zone=0) {
    auto& p=*current;
    if (p.busy || p.searching || p.editing || (to!=-1 && (to<First || to>=First+p.used))) return;
    p.busy=true;
    int result=p.reorder(p.model,from,to==-1 ? SIZE_MAX : p.slots[to-First].index,zone);
    p.busy=false;
    if (result<0) {
        notice(result==-2 ?
            tr(L"Правила изменились. Перезапустите программу, чтобы загрузить их.",
               L"Rules changed. Restart the program to reload them.") :
            tr(L"Не удалось сохранить порядок. Проверьте доступ к файлу правил.",
               L"Could not save the order. Check access to the rules file."),
            MB_ICONWARNING);
    } else if (result) {
        TilePositions before(p);
        refresh();
        before.animate(p);
        if (tile(to)) SetFocus(child(to));
        restoreTray();
    }
}
static bool dragMessage(const MSG& m) {
    auto& p=*current;
    if (p.pending && (m.message==WM_KEYDOWN || m.message==WM_MOUSEWHEEL ||
        m.message==WM_RBUTTONDOWN || (m.message==WM_LBUTTONDOWN && m.hwnd!=child(p.pending)))) cancelClick(p);
    if (p.pressed) {
        if (m.message==WM_KEYDOWN || m.message==WM_MOUSEWHEEL) {
            ReleaseCapture(); cancelClick(p); return true;
        }
        if (m.message!=WM_MOUSEMOVE && m.message!=UINT(p.right ? WM_RBUTTONUP : WM_LBUTTONUP)) return false;
        POINT pt{static_cast<short>(LOWORD(m.lParam)),static_cast<short>(HIWORD(m.lParam))};
        if (abs(pt.x-p.origin.x)>GetSystemMetrics(SM_CXDRAG) ||
            abs(pt.y-p.origin.y)>GetSystemMetrics(SM_CYDRAG)) {
            p.moved=true;
            cancelClick(p);
        }
        if (m.message!=WM_MOUSEMOVE) {
            int id=p.pressed;
            bool valid=!p.moved && ChildWindowFromPoint(p.win,pt)==child(id);
            ReleaseCapture();
            if (valid && p.right) dispatchClick(id,3);
            else if (valid) leftClick(id,pt,m.time);
        }
        return true;
    }
    if (!p.drag) {
        bool right=m.message==WM_RBUTTONDOWN;
        if ((!right && m.message!=WM_LBUTTONDOWN && m.message!=WM_LBUTTONDBLCLK) ||
            p.busy || p.editing || GetParent(m.hwnd)!=p.win) return false;
        int id=GetDlgCtrlID(m.hwnd);
        bool simple=right || p.searching || p.flyout;
        if (simple ? !appButton(id) : !tile(id)) return false;
        p.origin={static_cast<short>(LOWORD(m.lParam)),static_cast<short>(HIWORD(m.lParam))};
        MapWindowPoints(m.hwnd,p.win,&p.origin,1);
        p.moved=false;
        p.right=right;
        SetFocus(m.hwnd);
        SetCapture(p.win);
        if (GetCapture()!=p.win) return true;
        if (simple) {p.pressed=id;return true;}
        p.drag=id;
        p.sourceRow=p.slots[id-First].index;
        p.sourceSection=p.slots[id-First].section;
        InvalidateRect(p.win,nullptr,FALSE);
        return true;
    }
    if (m.message==WM_MOUSEWHEEL) {
        p.moved=true;
        int next=p.page+(GET_WHEEL_DELTA_WPARAM(m.wParam)>0 ? -1 : 1);
        if (next>=0 && next*6<p.lines) {
            p.page=next;
            p.drop=p.zone=0;
            refresh(0,0,true);
        }
        return true;
    }
    if (m.message==WM_KEYDOWN || m.message==WM_SYSKEYDOWN || m.message==WM_RBUTTONDOWN) {
        cancelClick(p);
        ReleaseCapture();
        return true;
    }
    if (m.message!=WM_MOUSEMOVE && m.message!=WM_LBUTTONUP) return false;
    POINT pt{static_cast<short>(LOWORD(m.lParam)),static_cast<short>(HIWORD(m.lParam))};
    if (abs(pt.x-p.origin.x)>GetSystemMetrics(SM_CXDRAG) ||
        abs(pt.y-p.origin.y)>GetSystemMetrics(SM_CYDRAG)) {
        p.moved=true;
        cancelClick(p);
    }
    int id=pt.y>=0 && pt.y<px(48) && pt.x>=0 && pt.x<px(210) ? -1 : 0;
    int zone=0;
    for (int i=First;i<First+p.used;++i) {
        RECT r{};
        GetWindowRect(child(i),&r);
        MapWindowPoints(nullptr,p.win,reinterpret_cast<POINT*>(&r),2);
        RECT hit=r;
        InflateRect(&hit,px(2),px(2));
        bool rowEnd=i+1==First+p.used || !tile(i+1) || r.right>=px(330);
        if (tile(i) && rowEnd) hit.right=px(332);
        if (!PtInRect(&hit,pt)) continue;
        id=i;
        if (tile(i)) {
            int edge=(r.right-r.left)/4;
            zone=pt.x<r.left+edge ? -1 : pt.x>=r.right-edge ? 1 : 0;
        }
        break;
    }
    if (m.message==WM_LBUTTONUP) {
        size_t from=p.sourceRow;
        ReleaseCapture();
        if (tile(id) && p.slots[id-First].index==from) {
            if (p.demo) command(id);
            else if (!p.moved && ChildWindowFromPoint(p.win,pt)==child(id)) leftClick(id,pt,m.time);
        }
        else if (id) moveTile(from,id,zone);
    } else {
        if (p.drop!=id || p.zone!=zone) {
            if (p.drop>0) InvalidateRect(child(p.drop),nullptr,FALSE);
            p.drop=id;
            p.zone=zone;
            if (id>0) InvalidateRect(child(id),nullptr,FALSE);
            InvalidateRect(p.win,nullptr,FALSE);
        }
        SetCursor(LoadCursorW(nullptr,id ? IDC_HAND : IDC_NO));
    }
    return true;
}
static bool prepare(Panel& p);
static HFONT font(int size,bool bold=false);
static void scalePanel(Panel& p) {
    screen(p);
    UINT x=0,y=0;
    auto monitor=MonitorFromRect(&p.anchor,MONITOR_DEFAULTTONEAREST);
    if (FAILED(GetDpiForMonitor(monitor,MDT_EFFECTIVE_DPI,&x,&y)) || !x) x=GetDpiForWindow(p.win);
    int dpi=fitDpi(p.work,static_cast<int>(x));
    if (p.dpi==dpi) return;
    int old=p.dpi;
    p.dpi=dpi;
    if (!p.edit) return;
    auto regular=font(14),bold=font(14,true),caption=font(12);
    if (!regular || !bold || !caption) {
        DeleteObject(regular); DeleteObject(bold); DeleteObject(caption);
        p.dpi=old;
        return;
    }
    for (int id=1;id<First+Slots;++id)
        SendMessageW(child(id),WM_SETFONT,reinterpret_cast<WPARAM>(regular),FALSE);
    DeleteObject(p.font); DeleteObject(p.bold); DeleteObject(p.small);
    p.font=regular; p.bold=bold; p.small=caption;
}
static void openTray(UINT index,bool list,bool preview) {
    auto& p=*current;
    hideTray(p);
    KillTimer(p.win,11);
    p.tray.opened=index;
    scalePanel(p);
    if (!p.edit && !prepare(p)) { PostQuitMessage(1); return; }
    if (list && index) {
        p.flyout=true;
        p.searching=false;
    } else restoreEditor(p);
    if (p.material) backdrop(p);
    p.page=0;
    p.tray.recent=false;
    if (p.watching && index) readEvents(p,10,index);
    refresh(4,index);
    if (p.flyout) startMotion(p);
    p.preview=preview;
    if (preview && !SetTimer(p.win,9,60,nullptr)) {hideTray(p);return;}
    ShowWindow(p.win,preview ? SW_SHOWNOACTIVATE : SW_SHOW);
    showMessage(p);
    if (!p.demo) SetTimer(p.win,8,2000,nullptr);
    if (preview) return;
    SetForegroundWindow(p.win);
    SetFocus(p.flyout && p.used ? p.win : child(Mode));
}
static void hoverTick(Panel& p) {
    if (!p.waiting && !p.preview) return;
    if (p.menu || p.busy || p.editing || p.pressed || p.drag || p.pending || p.sending) {
        if (p.waiting) stopHover(p);
        return;
    }
    NOTIFYICONIDENTIFIER key{};
    key.cbSize=sizeof(key);
    key.hWnd=p.win;
    key.uID=1+(p.waiting ? p.waiting : p.tray.opened);
    RECT box{};
    POINT pt{};
    bool cursor=GetCursorPos(&pt)!=FALSE;
    bool over=cursor && Shell_NotifyIconGetRect(&key,&box)==S_OK && PtInRect(&box,pt);
    DWORD now=GetTickCount();
    if (p.waiting) {
        static constexpr DWORD delays[]={0,250,500,900};
        if (!over || IsWindowVisible(p.win) || (GetAsyncKeyState(VK_LBUTTON)&0x8000) ||
            (GetAsyncKeyState(VK_RBUTTON)&0x8000)) stopHover(p);
        else if (now-p.entered>=delays[p.hoverMode]) openTray(p.waiting,true,true);
    } else if (over || (cursor && GetWindowRect(p.win,&box) && PtInRect(&box,pt))) p.outside=0;
    else if (!p.outside) p.outside=now;
    else if (now-p.outside>=400) hideTray(p);
}
static void chooseIcon(UINT index,int mode) {
    auto& p=*current;
    wchar_t path[1024]{};
    if (mode==1) wcscpy_s(path,L"collage");
    if (mode==2) {
        OPENFILENAMEW dialog{};
        dialog.lStructSize=sizeof(dialog);
        dialog.hwndOwner=p.win;
        dialog.lpstrFile=path;
        dialog.nMaxFile=ARRAYSIZE(path);
        dialog.lpstrFilter=L"ICO (*.ico)\0*.ico\0";
        dialog.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT;
        p.menu=true;
        BOOL chosen=GetOpenFileNameW(&dialog);
        p.menu=false;
        if (!chosen && !CommDlgExtendedError()) return;
        HICON icon=chosen ? GroupImage::load(path,true) : nullptr;
        if (!icon) {
            notice(tr(L"Выберите файл ICO на локальном диске.",L"Choose an ICO file on a local drive."),MB_ICONWARNING);
            return;
        }
        DestroyIcon(icon);
    }
    if (p.group(p.model,5,index,path,ARRAYSIZE(path))<0) {
        notice(tr(L"Не удалось сохранить значок. Проверьте файл правил.",L"Could not save the icon. Check the rules file."),MB_ICONWARNING);
        return;
    }
    if (p.watching) readEvents(p,10,0);
    if (IsWindowVisible(p.win)) refresh();
    restoreTray();
}
static void trayEvent(WPARAM wp,LPARAM lp) {
    auto& p=*current;
    auto& tray=p.tray;
    if (!tray.enabled || p.busy || p.menu || p.editing) return;
    UINT id=HIWORD(lp) ? HIWORD(lp) : static_cast<UINT>(wp);
    if (!id || id>tray.count+1 || !tray.registered[id-1]) return;
    UINT index=id-1, event=LOWORD(lp);
    bool modern=tray.version4[index];
    if (event==WM_MOUSEMOVE || event==NIN_POPUPOPEN) {
        if (index && p.hoverMode>0 && p.waiting!=index && !IsWindowVisible(p.win) &&
            !(tray.recent && GetTickCount()-tray.dismissed<500) && SetTimer(p.win,9,60,nullptr)) {
            p.waiting=index;
            p.entered=GetTickCount();
        }
        return;
    }
    if (modern ? (event==NIN_SELECT || event==NIN_KEYSELECT) : event==WM_LBUTTONUP) {
        if (p.waiting) stopHover(p);
        // Щелчок в трее может деактивировать панель ещё до сообщения оболочки.
        if (tray.opened==index && (IsWindowVisible(p.win) ||
            (tray.recent && GetTickCount()-tray.dismissed<300))) {
            tray.recent=false;
            hideTray(p);
        } else openTray(index,true);
    } else if (modern ? event==WM_CONTEXTMENU : event==WM_RBUTTONUP) {
        if (p.preview) hideTray(p);
        else stopHover(p);
        HMENU m=CreatePopupMenu();
        if (!m) return;
        AppendMenuW(m,MF_STRING,1,index ? tr(L"Открыть группу",L"Open group") : tr(L"Открыть панель",L"Open panel"));
        if (index) {
            if (p.watching) {
                wchar_t summary[64]{};
                swprintf_s(summary,tr(L"События: %u",L"Events: %u"),tray.events[index]);
                AppendMenuW(m,MF_STRING|MF_GRAYED,0,summary);
            }
            AppendMenuW(m,MF_SEPARATOR,0,nullptr);
            const wchar_t* items[]={tr(L"Номер группы",L"Group number"),tr(L"Коллаж приложений",L"App collage"),
                tr(L"Выбрать значок ICO…",L"Choose ICO file…")};
            for (UINT i=0;i<3;++i) AppendMenuW(m,MF_STRING|(tray.style[index]==i ? MF_CHECKED : 0),3+i,items[i]);
        }
        AppendMenuW(m,MF_SEPARATOR,0,nullptr);
        AppendMenuW(m,MF_STRING,2,tr(L"Выход",L"Exit"));
        POINT pt{};
        GetCursorPos(&pt);
        p.menu=true;
        SetForegroundWindow(p.win);
        int n=TrackPopupMenu(m,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON|TPM_NOANIMATION,
            pt.x,pt.y,0,p.win,nullptr);
        DestroyMenu(m);
        p.menu=false;
        PostMessageW(p.win,WM_NULL,0,0);
        if (n==1) openTray(index);
        if (index && n>=3 && n<=5) chooseIcon(index,n-3);
        if (n==2) DestroyWindow(p.win);
    }
}
static constexpr wchar_t residentReady[]=L"TrayCommander.Resident.Ready";
static constexpr UINT showResident=WM_APP+74;
static LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    auto& p=*current;
    if (p.transferQuery && msg==p.transferQuery) {
        if (!lp || (!p.allowHide && !p.autoHide) || p.overflow || p.busy || p.installing || !p.tray.registered[0] ||
            GetPropW(reinterpret_cast<HWND>(wp),tray_commander::transferToken)!=reinterpret_cast<HANDLE>(lp)) return 0;
        DWORD pid=0;
        GetWindowThreadProcessId(reinterpret_cast<HWND>(wp),&pid);
        if (!pid || pid==GetCurrentProcessId()) return 0;
        wchar_t buf[6]{};
        memcpy(buf,&lp,sizeof(lp));
        memcpy(buf+4,&pid,sizeof(pid));
        return p.group(p.model,p.autoHide ? 49 : 45,wp,buf,6)==1 ? tray_commander::permission : 0;
    }
    if (p.visibilityQuery && msg==p.visibilityQuery) {
        if (!p.allowHide || !p.tray.enabled || p.demo || p.busy || p.installing || !p.tray.registered[0]) return 0;
        DWORD pid=0;
        GetWindowThreadProcessId(reinterpret_cast<HWND>(wp),&pid);
        if (!pid || pid==GetCurrentProcessId() || pid>INT_MAX) return 0;
        return p.setting(p.model,2,static_cast<int>(pid))==1 ? tray_commander::permission : 0;
    }
    if (p.tray.enabled && p.tray.created && msg==p.tray.created) {
        PostMessageW(w,WM_APP+72,0,0);
        return 0;
    }
    switch (msg) {
    case showResident:
        if (!p.tray.enabled || p.installing || p.busy) return 0;
        if (p.menu || p.editing || p.drag || p.sending || (IsWindowVisible(w) && !p.flyout))
            SetForegroundWindow(GetLastActivePopup(w));
        else openTray(0);
        return 1;
    case WM_DROPFILES:
        dropped(p,reinterpret_cast<HDROP>(wp));
        return 0;
    case WM_HOTKEY:
        if (p.hotkeys && wp>=1 && wp<=9 && wp<=p.tray.count && !p.busy && !p.menu &&
            !p.drag && !p.editing && !p.sending && !p.scanning)
            openTray(static_cast<UINT>(wp),true);
        return 0;
    case WM_POWERBROADCAST:
        if (wp==PBT_APMRESUMEAUTOMATIC && p.tray.enabled) PostMessageW(w,WM_APP+72,0,0);
        return TRUE;
    case WM_CONTEXTMENU:
        if (reinterpret_cast<HWND>(wp)!=w && heading(GetDlgCtrlID(reinterpret_cast<HWND>(wp)))) {
            groupMenu(GetDlgCtrlID(reinterpret_cast<HWND>(wp)));
            return 0;
        }
        break;
    case WM_CAPTURECHANGED:
        if (p.transfer==1 || p.transfer==2) cancelTransfer(p);
        if (p.drag || p.pressed) {
            if (p.moved) cancelClick(p);
        }
        p.pressed=0;
        if (p.drop>0) InvalidateRect(child(p.drop),nullptr,FALSE);
        p.drag=p.drop=p.zone=0;
        InvalidateRect(w,nullptr,FALSE);
        return 0;
    case Tray::callback: trayEvent(wp,lp); return 0;
    case WM_APP+72:
    case WM_TIMER:
        if (msg==WM_TIMER && wp==17) {transferTimer(p);return 0;}
        if (msg==WM_TIMER && wp==16) {collectTray(p);return 0;}
        if (msg==WM_TIMER && wp==15) {clearMessage(p);return 0;}
        if (msg==WM_TIMER && wp==14) {effectFrame(p);return 0;}
        if (msg==WM_TIMER && wp==12) {finishScan(p);return 0;}
        if (msg==WM_TIMER && wp==11) {releaseControls(p);return 0;}
        if (msg==WM_TIMER && wp==10) {
            if (p.watching && !p.menu && !p.busy && !p.editing && !p.drag)
                readEvents(p,8,p.flyout && IsWindowVisible(w) ? p.tray.opened : 0);
            return 0;
        }
        if (msg==WM_TIMER && wp==9) {hoverTick(p);return 0;}
        if (msg==WM_TIMER && wp==8) {
            if (IsWindowVisible(w) && !p.busy && !p.menu && !p.editing && !p.pending &&
                !p.pressed && !p.drag && !p.sending) updateApps(p);
            return 0;
        }
        if (msg==WM_TIMER && wp==6) {
            if (p.pending && !p.drag && !p.pressed && GetTickCount()-p.firstTime>=GetDoubleClickTime())
                dispatchClick(p.pending,1);
            return 0;
        }
        if (msg==WM_TIMER && wp==7 && p.sending && !p.busy) {
            int result=p.click(p.model,0,0,false);
            if (!result) return 0;
            KillTimer(w,7);
            p.sending=false;
            if (result<0 && IsWindowVisible(w)) {
                MessageBeep(MB_ICONWARNING);
                wcscpy_s(p.status,tr(L"Используйте исходный значок в трее.",L"Use the original tray icon."));
                InvalidateRect(w,nullptr,FALSE);
            }
            return 0;
        }
        if (msg==WM_TIMER && wp==4) {checkUpdates(false);return 0;}
        if (msg==WM_TIMER && wp==5) {updateResult();return 0;}
        if (msg==WM_TIMER && wp==3) {motion(p);return 0;}
        if (msg==WM_TIMER && wp==2) {follow(false); return 0;}
        if (msg!=WM_TIMER || wp==1) restoreTray(msg==WM_TIMER);
        return 0;
    case WM_CLOSE:
        if (p.editing) endEdit(false);
        if (p.tray.enabled) { hideTray(p); return 0; }
        break;
    case WM_ACTIVATE:
        if (LOWORD(wp)==WA_INACTIVE && p.menu) {
            GUITHREADINFO info{sizeof(info)};
            if (GetGUIThreadInfo(GetCurrentThreadId(),&info) && info.hwndMenuOwner==w) EndMenu();
        }
        if (LOWORD(wp)==WA_INACTIVE && p.transfer) cancelTransfer(p);
        if (LOWORD(wp)!=WA_INACTIVE && p.material && p.edit && !p.flyout) {
            backdrop(p);
            InvalidateRect(w,nullptr,FALSE);
        }
        if (LOWORD(wp)!=WA_INACTIVE && p.preview) stopHover(p);
        if (LOWORD(wp)==WA_INACTIVE && !p.prefs && !p.accepting && !p.menu && !p.busy && IsWindowVisible(w)) {
            if (p.editing) endEdit(false);
            if (p.tray.enabled) {
                p.tray.recent=true;
                p.tray.dismissed=GetTickCount();
                hideTray(p);
            } else PostMessageW(w,WM_CLOSE,0,0);
        }
        break;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        paint(BeginPaint(w,&ps));
        EndPaint(w,&ps);
        return 0;
    }
    case WM_DRAWITEM: draw(*reinterpret_cast<DRAWITEMSTRUCT*>(lp)); return TRUE;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT: {
        auto dc=reinterpret_cast<HDC>(wp);
        SetTextColor(dc,p.colors.text);
        SetBkColor(dc,p.colors.face);
        return reinterpret_cast<LRESULT>(p.field);
    }
    case WM_SYSCOLORCHANGE:
    case WM_DWMCOLORIZATIONCOLORCHANGED:
    case WM_DWMCOMPOSITIONCHANGED:
    case WM_THEMECHANGED:
    case WM_SETTINGCHANGE:
        // Кнопка остаётся в трее и после выгрузки скрытого редактора.
        p.tray.refreshInk(w);
        if (p.edit) {
            theme();
            if (p.prefs) syncSettings(p);
            if (!p.motionAllowed) finishMotion(p);
            RedrawWindow(w,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
        }
        if (msg!=WM_SETTINGCHANGE || wp!=SPI_SETWORKAREA) break;
        [[fallthrough]];
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
        // Переразметить после завершения перемещения и системной обработки дочерних окон.
        if (p.edit && IsWindowVisible(w)) PostMessageW(w,WM_APP+73,0,0);
        return 0;
    case WM_APP+73:
        if (p.edit && !p.busy && IsWindowVisible(w)) {
            finishMotion(p);
            scalePanel(p);
            if (!p.flyout) restoreEditor(p);
            if (p.material) backdrop(p);
            showMessage(p);
            refresh();
            RedrawWindow(w,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
        }
        return 0;
    case WM_MOUSEWHEEL: command(GET_WHEEL_DELTA_WPARAM(wp)>0 ? Prev : Next); return 0;
    case WM_COMMAND:
        if (LOWORD(wp)==90) {clearMessage(p);return 0;}
        if (p.busy) return 0;
        if (LOWORD(wp)==Search) {
            if (p.editing) {p.status[0]=0;InvalidateRect(w,nullptr,FALSE);}
            else if (HIWORD(wp)==EN_CHANGE) { p.page=0; p.searching=true; refresh(); }
            else InvalidateRect(w,nullptr,FALSE);
        } else if (HIWORD(wp)==BN_CLICKED) command(LOWORD(wp));
        else if (HIWORD(wp)==BN_SETFOCUS || HIWORD(wp)==BN_KILLFOCUS)
            InvalidateRect(w,nullptr,FALSE);
        return 0;
    case WM_DESTROY:
        RemovePropW(w,residentReady);
        if (p.hotkeys) hotkeys(p,false);
        clearIcons(p);
        p.tray.enabled=false;
        p.tray.clear(w);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
static HFONT font(int size,bool bold) {
    return CreateFontW(-px(size),0,0,0,bold ? FW_SEMIBOLD : FW_NORMAL,0,0,0,DEFAULT_CHARSET,
        0,0,CLEARTYPE_QUALITY,0,bold ? L"Segoe UI Semibold" : L"Segoe UI");
}
static bool controls(Panel& p) {
    for (int id=1;id<First;++id) {
        bool edit=id==Search;
        HWND h=CreateWindowExW(0,edit ? L"EDIT" : L"BUTTON",L"",
            WS_CHILD|WS_TABSTOP|(id<=Next ? WS_VISIBLE : 0)|(edit ? ES_AUTOHSCROLL : BS_OWNERDRAW|BS_NOTIFY),
            0,0,0,0,p.win,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
        if (!h) return false;
        SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(p.font),FALSE);
        if (edit) p.edit=h;
    }
    SendMessageW(p.edit,EM_SETLIMITTEXT,256,0);
    editorLayout(p);
    SetWindowTextW(child(Options),L"•••");
    SetWindowTextW(child(Prev),L"‹");
    SetWindowTextW(child(Next),L"›");
    return true;
}
static bool prepare(Panel& p) {
    p.busy=true;
    p.font=font(14); p.bold=font(14,true); p.small=font(12);
    theme();
    bool ok=controls(p);
    p.busy=false;
    return ok;
}
static bool run(Panel& p,bool visible) {
    WNDCLASSW cls{};
    cls.lpfnWndProc=proc;
    cls.style=CS_DROPSHADOW;
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.hIcon=LoadIconW(cls.hInstance,MAKEINTRESOURCEW(TC_APP_ICON));
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    cls.lpszClassName=L"TrayCommanderPanel";
    if (!RegisterClassW(&cls)) return false;
    RECT work{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0)) return false;
    p.work=work;
    p.dpi=fitDpi(work,static_cast<int>(GetDpiForSystem()));
    p.busy=true;
    p.win=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST,cls.lpszClassName,L"Tray Commander",
        WS_POPUP|WS_CLIPCHILDREN,work.right-px(352),work.bottom-px(412),px(344),px(404),
        nullptr,nullptr,cls.hInstance,nullptr);
    if (!p.win) return false;
    if (!p.demo) {
        DragAcceptFiles(p.win,TRUE);
        p.accent=p.setting(p.model,4,-1)==1;
        p.material=p.setting(p.model,5,-1)==1;
        p.overflow=p.setting(p.model,7,-1)==1;
        p.autoHide=p.setting(p.model,8,-1)==0;
    }
    if (!p.tray.enabled) {
        scalePanel(p);
        if (!prepare(p)) return false;
        restoreEditor(p);
    }
    if (p.tray.enabled) {
        // Собственная анимация группы не должна накладываться на переходы DWM.
        BOOL disable=TRUE;
        DwmSetWindowAttribute(p.win,DWMWA_TRANSITIONS_FORCEDISABLED,&disable,sizeof(disable));
    }
    p.busy=false;
    refresh();
    if (p.tray.enabled) {
        // Учесть STARTF_USESHOWWINDOW до первого пользовательского открытия.
        ShowWindow(p.win,SW_HIDE);
        if (IsWindowVisible(p.win)) ShowWindow(p.win,SW_HIDE);
        p.tray.created=RegisterWindowMessageW(L"TaskbarCreated");
        if (!p.demo) p.visibilityQuery=RegisterWindowMessageW(tray_commander::queryName);
        if (!p.demo) p.transferQuery=RegisterWindowMessageW(tray_commander::transferQuery);
        if (!p.tray.created || !p.tray.sync(p.win)) return false;
        if (p.tray.retry()) SetTimer(p.win,1,1000,nullptr);
        if (p.mode==1 && !SetTimer(p.win,2,5000,nullptr)) return false;
        p.updateMode=p.service(p.updates,0,p.release);
        p.hoverMode=p.setting(p.model,0,-1);
        if (!p.demo && p.setting(p.model,3,-1)==1 && !hotkeys(p,true))
            notice(tr(L"Сочетания групп заняты. Закройте конфликтующее приложение и включите их снова.",
                L"Group hotkeys are busy. Close the conflicting app and enable them again."),MB_ICONWARNING);
        if (!p.demo && p.setting(p.model,1,-1)==1 && !watchEvents(p,true))
            notice(tr(L"Не удалось включить счётчики.",L"Could not start counters."),MB_ICONWARNING);
        if (!SetPropW(p.win,residentReady,reinterpret_cast<HANDLE>(UINT_PTR(1)))) return false;
        wchar_t restart[2]{};
        bool restarted=GetEnvironmentVariableW(L"TRAY_COMMANDER_RESTART",restart,2)==1 && restart[0]==L'1';
        if (restarted) {
            DWORD written=0;
            WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),"READY",5,&written,nullptr);
        }
        FreeConsole();
        if (visible) openTray(0);
        if (p.failedUpdate) updateState(p,-4);
        if (!p.demo && p.updateMode!=3) {
            SetTimer(p.win,4,86400000,nullptr);
            if (!restarted && !p.failedUpdate) checkUpdates(false);
        }
    } else {
        ShowWindow(p.win,SW_SHOW);
        if (!p.demo) SetTimer(p.win,8,2000,nullptr);
        SetForegroundWindow(p.win);
        SetFocus(child(Mode));
    }
    if (!p.demo) {
        SetTimer(p.win,16,5000,nullptr);
        collectTray(p);
    }
    MSG m{};
    int result;
    while ((result=GetMessageW(&m,nullptr,0,0))>0) {
        if (p.transfer && transferMessage(p,m)) continue;
        if (!p.prefs && m.message==WM_KEYDOWN && m.wParam=='T' && GetKeyState(VK_CONTROL)<0) {
            beginTransfer(p);
            continue;
        }
        if (p.prefs && (m.hwnd==p.prefs || IsChild(p.prefs,m.hwnd))) {
            if (m.message==WM_KEYDOWN && m.wParam==VK_ESCAPE) DestroyWindow(p.prefs);
            else if (m.message==WM_KEYDOWN && m.wParam==VK_TAB)
                SetFocus(GetNextDlgTabItem(p.prefs,GetFocus(),GetKeyState(VK_SHIFT)<0));
            else if (m.message==WM_KEYDOWN && m.wParam==VK_RETURN && IsChild(p.prefs,GetFocus()))
                SendMessageW(GetFocus(),BM_CLICK,0,0);
            else {TranslateMessage(&m);DispatchMessageW(&m);}
            continue;
        }
        if (child(90) && (m.message==WM_LBUTTONDOWN || m.message==WM_KEYDOWN) && m.hwnd!=child(90))
            clearMessage(p);
        if (p.motionAllowed && GetParent(m.hwnd)==p.win && m.hwnd!=p.edit &&
                (m.message==WM_LBUTTONDOWN || (m.message==WM_KEYDOWN && m.wParam==VK_SPACE))) {
            p.pulse=GetDlgCtrlID(m.hwnd);
            p.pulseStart=GetTickCount();
            effectFrame(p);
        }
        if (dragMessage(m)) continue;
        if (m.message==WM_SYSKEYDOWN && (m.lParam&(1L<<29)) &&
                (m.wParam==VK_UP || m.wParam==VK_DOWN)) {
            int id=GetDlgCtrlID(GetFocus());
            int target=id+(m.wParam==VK_UP ? -1 : 1);
            if (tile(id) && tile(target)) moveTile(p.slots[id-First].index,target);
            continue;
        }
        if (m.message==WM_MOUSEMOVE || m.message==WM_MOUSELEAVE || m.message==WM_KEYDOWN) {
            int id=m.message==WM_MOUSEMOVE && m.hwnd!=p.win ? GetDlgCtrlID(m.hwnd) : 0;
            if (m.message==WM_MOUSELEAVE && GetDlgCtrlID(m.hwnd)!=p.hover) continue;
            if (id!=p.hover) {
                if (p.hover) InvalidateRect(child(p.hover),nullptr,FALSE);
                p.hover=id;
                p.hoverStart=id && p.motionAllowed ? GetTickCount() : 0;
                if (p.hoverStart) effectFrame(p);
                if (id) {
                    TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,m.hwnd,0};
                    TrackMouseEvent(&t);
                    InvalidateRect(m.hwnd,nullptr,FALSE);
                }
                InvalidateRect(p.win,nullptr,FALSE);
            }
        }
        if (m.message==WM_KEYDOWN) {
            if (p.accepting && m.wParam==VK_ESCAPE) {
                p.accepting=false;
                InvalidateRect(p.win,nullptr,FALSE);
                continue;
            }
            if (p.flyout) {
                if (p.used && (m.wParam==VK_UP || m.wParam==VK_DOWN || m.wParam==VK_LEFT || m.wParam==VK_RIGHT)) {
                    int i=GetDlgCtrlID(GetFocus())-First;
                    int delta=m.wParam==VK_UP ? -columns : m.wParam==VK_DOWN ? columns : m.wParam==VK_LEFT ? -1 : 1;
                    SetFocus(child(First+(i<0 ? 0 : max(0,min(p.used-1,i+delta)))));
                    continue;
                }
                if (m.wParam==VK_PRIOR || m.wParam==VK_NEXT) {
                    command(m.wParam==VK_PRIOR ? Prev : Next);
                    continue;
                }
                if (m.wParam!=VK_ESCAPE && m.wParam!=VK_TAB && m.wParam!=VK_RETURN && m.wParam!=VK_SPACE)
                    continue;
            }
            if (p.editing && (m.wParam==VK_ESCAPE || m.wParam==VK_RETURN)) {
                endEdit(m.wParam==VK_RETURN && GetFocus()!=child(Cancel));
                continue;
            }
            if (!p.editing && !p.searching) {
                int id=GetDlgCtrlID(GetFocus());
                if (GetKeyState(VK_CONTROL)<0 && m.wParam=='Z' && !p.demo) {
                    if (!(m.lParam&(1L<<30))) undoRules(p);
                    continue;
                }
                if (GetKeyState(VK_CONTROL)<0 && m.wParam=='N') {editGroup(1);continue;}
                if (heading(id) && (m.wParam==VK_F2 || m.wParam==VK_DELETE)) {
                    editGroup(m.wParam==VK_F2 ? 3 : 4,id);
                    continue;
                }
            }
            if (m.wParam==VK_ESCAPE) {
                if (p.searching) {
                    p.busy=true;
                    SetWindowTextW(p.edit,L"");
                    p.busy=p.searching=false;
                    p.page=0;
                    refresh();
                }
                else SendMessageW(p.win,WM_CLOSE,0,0);
                continue;
            }
            if (m.wParam==VK_TAB) {
                SetFocus(GetNextDlgTabItem(p.win,GetFocus()==p.win ? nullptr : GetFocus(),GetKeyState(VK_SHIFT)<0));
                continue;
            }
            if (m.wParam==VK_RETURN) {
                if (GetFocus()!=p.edit) command(GetDlgCtrlID(GetFocus()));
                else for (int i=0;i<p.used;++i) if (p.slots[i].kind==3) { command(First+i); break; }
                continue;
            }
            if (!p.editing && GetKeyState(VK_CONTROL)<0 && (m.wParam=='F' || m.wParam=='K')) {
                p.searching=true;
                refresh();
                SetFocus(p.edit);
                SendMessageW(p.edit,EM_SETSEL,0,-1);
                continue;
            }
        }
        if (!p.flyout && !p.editing && m.message==WM_CHAR && m.hwnd!=p.edit && m.wParam>32) {
            p.searching=true;
            refresh();
            SetFocus(p.edit);
            m.hwnd=p.edit;
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return result==0 && m.wParam==0;
}
extern "C" void startup_error(const wchar_t* reason) {
    bool en=PRIMARYLANGID(GetUserDefaultUILanguage())!=LANG_RUSSIAN;
    wchar_t message[512]{};
    if (!wcscmp(reason,L"already running"))
        wcscpy_s(message,en ? L"Tray Commander is already running. Open its tray icon or exit the earlier copy." :
            L"Tray Commander уже запущен. Откройте его значок в трее или завершите прежнюю копию.");
    else swprintf_s(message,en ? L"Could not open Tray Commander. Check the settings file and the Windows taskbar.\n\nError: %s" :
        L"Не удалось открыть Tray Commander. Проверьте файл настроек и панель задач Windows.\n\nОшибка: %s",reason);
    MessageBoxW(nullptr,message,L"Tray Commander",MB_OK|MB_ICONERROR|MB_SETFOREGROUND);
}
static bool activateResident() {
    // При двух быстрых запусках мьютекс может появиться раньше окна.
    const auto until=GetTickCount64()+2000;
    do {
        HWND w=nullptr;
        while ((w=FindWindowExW(nullptr,w,L"TrayCommanderPanel",nullptr))) {
            if (!GetPropW(w,residentReady)) continue;
            DWORD pid=0;
            GetWindowThreadProcessId(w,&pid);
            if (!pid) continue;
            AllowSetForegroundWindow(pid);
            return PostMessageW(w,showResident,0,0)!=FALSE;
        }
        Sleep(40);
    } while (GetTickCount64()<until);
    return false;
}
extern "C" int show_panel(void* ctx,void* updates,Service service,bool failed,Update update,Reorder reorder,EditGroup group,Detect detect,Click click,Setting setting,States states,Launch launch,int mode,const wchar_t* version,bool demo,bool tray,bool visible) {
    HANDLE single=nullptr;
    if (tray) {
        single=CreateMutexW(nullptr,FALSE,L"Local\\TrayCommander.Resident");
        if (!single) return 0;
        if (GetLastError()==ERROR_ALREADY_EXISTS) {
            CloseHandle(single);
            if (visible && activateResident()) return 1;
            return 2;
        }
    }
    auto previous=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!previous) previous=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE);
    Panel p{};
    p.updates=updates; p.service=service; p.failedUpdate=failed;
    p.tray.enabled=tray;
    p.tray.custom=groupImage;
    current=&p;
    p.model=ctx; p.update=update; p.version=version; p.demo=demo;
    p.reorder=reorder;
    p.group=group;
    p.detect=detect; p.click=click; p.mode=mode;
    p.states=states;p.launch=launch;
    p.setting=setting;
    p.en=PRIMARYLANGID(GetUserDefaultUILanguage())!=LANG_RUSSIAN;
    bool ok=run(p,visible);
    if (IsWindow(p.win)) DestroyWindow(p.win);
    if (p.profiles) DestroyMenu(p.profiles);
    DeleteObject(p.field); DeleteObject(p.font); DeleteObject(p.bold); DeleteObject(p.small);
    UnregisterClassW(L"TrayCommanderPanel",GetModuleHandleW(nullptr));
    current=nullptr;
    if (previous) SetThreadDpiAwarenessContext(previous);
    if (single) CloseHandle(single);
    return ok && p.installing ? 3 : ok;
}
