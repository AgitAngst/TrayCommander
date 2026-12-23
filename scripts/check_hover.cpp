// Отдельный стенд: имитируем координаты без перемещения системного курсора.
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#include <windows.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <cassert>
#include <cwchar>
#pragma comment(lib,"advapi32.lib")
static POINT pointer{510,510};
static BOOL position(POINT* pt) {*pt=pointer;return TRUE;}
static HRESULT anchor(const NOTIFYICONIDENTIFIER*,RECT* r) {*r={500,500,530,530};return S_OK;}
static UINT testDpi=96;
static bool contrast=false;
static unsigned keys=0;
static int conflict=0;
static BOOL registerKey(HWND,int id,UINT mods,UINT vk) {
    assert(mods==(MOD_CONTROL|MOD_SHIFT|MOD_ALT|MOD_NOREPEAT) && vk==UINT('0'+id));
    if (id==conflict) return FALSE;
    keys|=1u<<id;
    return TRUE;
}
static BOOL unregisterKey(HWND,int id) {keys&=~(1u<<id);return TRUE;}
#define RegisterHotKey registerKey
#define UnregisterHotKey unregisterKey
// Перехватываем только обращения к автозапуску, системную тему читаем как обычно.
static wchar_t runValue[300]{};
static LSTATUS readValue(HKEY root,LPCWSTR key,LPCWSTR name,DWORD flags,LPDWORD type,void* data,LPDWORD bytes) {
    if (wcscmp(name,L"TrayCommander")) return RegGetValueW(root,key,name,flags,type,data,bytes);
    assert(root==HKEY_CURRENT_USER && wcsstr(key,L"\\CurrentVersion\\Run"));
    if (!runValue[0]) return ERROR_FILE_NOT_FOUND;
    assert(*bytes>=sizeof(runValue));
    memcpy(data,runValue,sizeof(runValue));
    return ERROR_SUCCESS;
}
static LSTATUS setValue(HKEY,LPCWSTR,LPCWSTR,DWORD type,const void* data,DWORD bytes) {
    assert(type==REG_SZ && bytes<=sizeof(runValue));
    memcpy(runValue,data,bytes);
    return ERROR_SUCCESS;
}
static LSTATUS removeValue(HKEY,LPCWSTR,LPCWSTR) {runValue[0]=0;return ERROR_SUCCESS;}
#define RegGetValueW readValue
#define RegSetKeyValueW setValue
#define RegDeleteKeyValueW removeValue
static HRESULT monitorDpi(HMONITOR,MONITOR_DPI_TYPE,UINT* x,UINT* y) {
    *x=*y=testDpi;
    return S_OK;
}
static BOOL settings(UINT action,UINT size,void* data,UINT flags) {
    if (action!=SPI_GETHIGHCONTRAST) return SystemParametersInfoW(action,size,data,flags);
    static_cast<HIGHCONTRASTW*>(data)->dwFlags=contrast ? HCF_HIGHCONTRASTON : 0;
    return TRUE;
}
#define GetDpiForMonitor monitorDpi
#define SystemParametersInfoW settings
#define GetCursorPos position
#define Shell_NotifyIconGetRect ::anchor
#include "../native/panel.cpp"

int main() {
    auto exercise=[](){
      for (int n=0;n<=4;++n) {
        GroupImage image;
        for (int i=0;i<n;++i) image.add(Tray::image(i+1));
        auto icon=image.render();
        assert((icon!=nullptr)==(n!=0));
        if (icon) DestroyIcon(icon);
      }
    };
    // Первый вызов создаёт системные объекты GDI процесса.
    exercise();
    DWORD before=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    DWORD handles=GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS);
    for (int i=0;i<100;++i) exercise();
    assert(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)==before);
    assert(GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS)==handles);
    Panel p{};
    current=&p;
    p.win=CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"Test",WS_POPUP,0,0,320,400,
        nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    assert(p.win);
    p.setting=[](void*,int key,int){return key==6 ? 1 : 0;};
    assert(startup(p)==0 && startup(p,true)==1 && startup(p)==1);
    assert(runValue[0]==L'"' && wcsstr(runValue,L"\" --portable --tray"));
    assert(startup(p,true)==0 && !runValue[0]);
    wcscpy_s(runValue,L"other");
    assert(startup(p,true)==-1 && !wcscmp(runValue,L"other"));
    conflict=5;
    assert(!hotkeys(p,true) && !keys && !p.hotkeys);
    conflict=0;
    assert(hotkeys(p,true) && keys==1022 && p.hotkeys);
    assert(hotkeys(p,false) && !keys);
    wchar_t exe[1025]{};
    assert(GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe)) && dropTarget(exe));
    assert(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)));
    IShellLinkW* link=nullptr;
    IPersistFile* file=nullptr;
    assert(SUCCEEDED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link))));
    assert(SUCCEEDED(link->SetPath(exe)));
    assert(SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file))));
    wchar_t shortcut[1025]{},path[1025]{};
    swprintf_s(shortcut,L"%s.%lu.lnk",exe,GetCurrentProcessId());
    assert(GetFileAttributesW(shortcut)==INVALID_FILE_ATTRIBUTES);
    assert(SUCCEEDED(file->Save(shortcut,TRUE)));
    wcscpy_s(path,shortcut);
    assert(dropTarget(path) && !_wcsicmp(path,exe));
    assert(SUCCEEDED(link->SetArguments(L"--demo")));
    assert(SUCCEEDED(file->Save(shortcut,TRUE)));
    wcscpy_s(path,shortcut);
    assert(!dropTarget(path));
    file->Release();
    link->Release();
    CoUninitialize();
    assert(DeleteFileW(shortcut));
    p.dpi=96;
    assert(fitDpi({-1920,0,0,1080},192)==192);
    assert(fitDpi({0,0,800,630},192)==144);
    assert(fitDpi({0,0,450,900},192)==120);
    p.demo=true;
    p.tray.enabled=true;
    p.work={0,0,800,600};
    for (RECT work : {RECT{-1920,0,0,1040},RECT{1920,-540,4480,860},RECT{0,-1080,1920,-40}}) {
        p.work=work;
        for (int dpi:{96,120,144,168,192}) {
            p.dpi=fitDpi(work,dpi);
            for (LONG x:{work.left,work.right-30}) for (LONG y:{work.top,work.bottom-30}) {
                p.anchor={x,y,x+30,y+30};
                for (SIZE size:{SIZE{px(344),px(404)},SIZE{px(208),px(282)}}) {
                    auto pt=popup(p,size.cx,size.cy);
                    assert(pt.x>=work.left && pt.y>=work.top);
                    assert(pt.x+size.cx<=work.right && pt.y+size.cy<=work.bottom);
                }
            }
        }
    }
    p.dpi=96;
    p.work={0,0,800,600};
    for (LONG x:{0L,400L,770L}) for (LONG y:{0L,570L}) {
        p.anchor={x,y,x+30,y+30};
        auto pt=popup(p,208,168);
        RECT box{pt.x,pt.y,pt.x+208,pt.y+168},intersection{};
        assert(box.left>=0 && box.top>=0 && box.right<=800 && box.bottom<=600);
        assert(!IntersectRect(&intersection,&box,&p.anchor));
    }
    p.theme=1;
    contrast=true;
    assert(prepare(p));
    assert(p.contrast && p.colors.bg==GetSysColor(COLOR_WINDOW));
    assert(p.colors.text==GetSysColor(COLOR_WINDOWTEXT) && p.colors.accent==GetSysColor(COLOR_HIGHLIGHT));
    contrast=false;
    theme();
    assert(!p.contrast && p.colors.bg==dark.bg);
    p.editing=1;
    SetWindowTextW(p.edit,L"Sample");
    for (UINT dpi:{144u,120u,96u}) {
        testDpi=dpi;
        scalePanel(p);
        editorLayout(p);
        LOGFONTW lf{};
        assert(GetObjectW(p.font,sizeof(lf),&lf));
        assert(p.dpi==fitDpi(p.work,dpi) && lf.lfHeight==-px(14));
        assert(GetWindowTextLengthW(p.edit)==6);
        RECT field{};
        GetWindowRect(p.edit,&field);
        assert(field.right-field.left==px(320)-px(24));
    }
    p.editing=0;
    p.tray.count=1;
    p.tray.registered[1]=p.tray.version4[1]=true;
    p.update=[](void*,int,size_t,const wchar_t*,size_t,bool,Emit emit){emit(7,0,L"C:\\Demo\\Test.exe");};
    auto move=[](){trayEvent(0,MAKELPARAM(WM_MOUSEMOVE,2));};
    move();
    assert(!p.waiting);
    auto active=GetForegroundWindow();
    for (int mode:{1,2,3}) {
        p.hoverMode=mode;
        move();
        assert(p.waiting==1);
        pointer.x=600;
        hoverTick(p);
        assert(!p.waiting && !IsWindowVisible(p.win));
        pointer.x=510;
        move();
        auto start=p.entered;
        move();
        assert(p.entered==start);
        hoverTick(p);
        assert(!IsWindowVisible(p.win));
        p.entered-=mode==1 ? 250 : mode==2 ? 500 : 900;
        hoverTick(p);
        assert(p.preview && IsWindowVisible(p.win) && GetForegroundWindow()==active);
        pointer.x=700;
        hoverTick(p);
        assert(p.preview);
        p.outside-=410;
        hoverTick(p);
        assert(!p.preview && !IsWindowVisible(p.win));
        pointer.x=510;
    }
    DestroyWindow(p.win);
}
