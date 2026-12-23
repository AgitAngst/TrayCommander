// Отдельный стенд: имитируем координаты без перемещения системного курсора.
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#include <windows.h>
#include <shellapi.h>
#include <cassert>
#pragma comment(lib,"advapi32.lib")
static POINT pointer{510,510};
static BOOL position(POINT* pt) {*pt=pointer;return TRUE;}
static HRESULT anchor(const NOTIFYICONIDENTIFIER*,RECT* r) {*r={500,500,530,530};return S_OK;}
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
    p.dpi=96;
    p.demo=true;
    p.tray.enabled=true;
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
