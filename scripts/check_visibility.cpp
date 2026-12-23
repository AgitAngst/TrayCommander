// Тестовый владелец значка. Состояние проверяется в трее через MSAA.
#include "../native/fixture.cpp"
#include "../native/owner_visibility.h"

int wmain(int argc,wchar_t** argv) {
    if (argc!=2 || FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return 1;
    swprintf_s(testName,L"Tray Commander test %lu",GetCurrentProcessId());
    WNDCLASSW cls{};
    cls.lpfnWndProc=handler;
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpszClassName=CLASS_NAME;
    taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    if (!taskbarCreated || !RegisterClassW(&cls)) return 2;
    HWND window=CreateWindowExW(0,CLASS_NAME,L"",0,0,0,0,0,nullptr,nullptr,cls.hInstance,nullptr);
    if (!window || !add(window)) return 3;
    tray_commander::Visibility original(window,ICON_ID);
    if (!original.enableTransfer()) return 6;
    tray_commander::Visibility replacement(window,ICON_ID);
    bool replaced=false,quit=false;
    ULONGLONG deadline=GetTickCount64()+60000;
    int last=-2;
    while (!quit && GetTickCount64()<deadline) {
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if (msg.message==WM_QUIT) quit=true;
            else if (msg.message==REPLACE) {
                if (!DispatchMessageW(&msg)) return 4;
                replaced=true;
                if (!replacement.enableTransfer()) return 7;
                last=-2;
            } else DispatchMessageW(&msg);
        }
        if (replaced) replacement.tick(argv[1],false);
        else original.tick(argv[1],true);
        int state=testIconState();
        if (state>=0 && state!=last) {
            printf("%s %d\n",replaced ? "replacement" : "original",state);
            fflush(stdout);
            last=state;
        }
        MsgWaitForMultipleObjects(0,nullptr,FALSE,250,QS_ALLINPUT);
    }
    auto icon=data(window);
    Shell_NotifyIconW(NIM_DELETE,&icon);
    DestroyWindow(window);
    CoUninitialize();
    return quit ? 0 : 5;
}
