// Только для интеграционного теста. Не экспортируется из программы.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <oleacc.h>
#include <wrl/client.h>
#include <cwchar>
#include <cstdio>
#include <wrl.h>
#include "xaml.h"
#include "tray.h"

extern "C" bool fixture_retry() {
    Tray tray{};
    if (tray.retry()) return false;
    tray.incomplete=true;
    for (unsigned i=0;i<5;++i) if (!tray.retry()) return false;
    if (tray.retry() || tray.retries) return false;
    if (!tray.retry()) return false;
    tray.incomplete=false;
    return !tray.retry() && !tray.retries;
}

static constexpr wchar_t CLASS_NAME[] = L"TrayCommander.TestOwner";
static constexpr UINT CALLBACK_ID = WM_APP + 14;
static constexpr UINT ICON_ID = 901;
static constexpr wchar_t GENERATION[]=L"TrayCommander.Fixture.Generation";
static constexpr wchar_t CHANGED[]=L"TrayCommander.Fixture.Changed";
static constexpr UINT REPLACE=WM_APP+15;
static constexpr UINT KEEP_HIDDEN=WM_APP+16;
static UINT taskbarCreated;
static unsigned events, registrations;
static wchar_t testName[96];

static NOTIFYICONDATAW data(HWND window) {
    NOTIFYICONDATAW icon{};
    icon.cbSize = sizeof icon;
    icon.hWnd = window;
    icon.uID = ICON_ID;
    return icon;
}

static bool add(HWND window) {
    auto icon = data(window);
    icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    icon.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
    icon.uCallbackMessage = CALLBACK_ID;
    wcscpy_s(icon.szTip, testName);
    if (!Shell_NotifyIconW(NIM_ADD, &icon)) return false;
    RemovePropW(window,CHANGED);
    ++registrations;
    return SetPropW(window,GENERATION,reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(registrations)))!=FALSE;
}

static bool hide(HWND window, bool hidden) {
    auto icon = data(window);
    icon.uFlags = NIF_STATE;
    icon.dwStateMask = NIS_HIDDEN;
    icon.dwState = hidden ? NIS_HIDDEN : 0;
    return Shell_NotifyIconW(NIM_MODIFY, &icon) != FALSE;
}

static LRESULT CALLBACK handler(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == taskbarCreated) return add(window);
    if (msg==KEEP_HIDDEN && wp==ICON_ID) return hide(window,true);
    if (msg == REPLACE && wp == ICON_ID) {
        auto icon=data(window);
        return Shell_NotifyIconW(NIM_DELETE,&icon) && add(window) && hide(window,true);
    }
    if (msg == CALLBACK_ID && wp == ICON_ID) {
        switch (lp) {
        case WM_LBUTTONUP: events |= 1; break;
        case WM_LBUTTONDBLCLK: events |= 2; break;
        case WM_RBUTTONUP: events |= 4; break;
        default: return 0;
        }
        return ICON_ID;
    }
    return DefWindowProcW(window, msg, wp, lp);
}

static HWND child(HWND parent, const wchar_t* cls) {
    return parent ? FindWindowExW(parent, nullptr, cls, nullptr) : nullptr;
}

// Количество кнопок на обеих классических панелях, независимо от закрепления.
static int total() {
    auto tray = child(FindWindowW(L"Shell_TrayWnd", nullptr), L"TrayNotifyWnd");
    HWND bars[] = {
        child(child(tray, L"SysPager"), L"ToolbarWindow32"),
        child(FindWindowW(L"NotifyIconOverflowWindow", nullptr), L"ToolbarWindow32")
    };
    int count = 0;
    for (auto bar : bars) {
        DWORD_PTR result = 0;
        if (!bar || !SendMessageTimeoutW(bar, TB_BUTTONCOUNT, 0, 0, SMTO_ABORTIFHUNG, 500, &result))
            return -1;
        count += static_cast<int>(result);
    }
    return count;
}

// У скрытой регистрации кнопка остаётся в панели, но теряет площадь.
static int testIconState() {
    auto tray = child(FindWindowW(L"Shell_TrayWnd", nullptr), L"TrayNotifyWnd");
    HWND bars[] = {
        child(child(tray, L"SysPager"), L"ToolbarWindow32"),
        child(FindWindowW(L"NotifyIconOverflowWindow", nullptr), L"ToolbarWindow32")
    };
    for (auto bar : bars) {
        Microsoft::WRL::ComPtr<IAccessible> a;
        if (!bar || FAILED(AccessibleObjectFromWindow(bar, static_cast<DWORD>(OBJID_CLIENT),
            IID_PPV_ARGS(&a))) || !a) continue;
        long count = 0;
        a->get_accChildCount(&count);
        for (long j = 0; j < count && j < 4096; ++j) {
            VARIANT id{}, state{};
            long got = 0;
            if (AccessibleChildren(a.Get(), j, 1, &id, &got) != S_OK || got != 1 || id.vt != VT_I4) {
                VariantClear(&id);
                continue;
            }
            BSTR name = nullptr;
            bool found = a->get_accName(id, &name) == S_OK && name &&
                wcscmp(name, testName) == 0;
            SysFreeString(name);
            if (!found) continue;
            long x = 0, y = 0, w = 0, h = 0;
            int result = -1;
            if (a->get_accState(id, &state) == S_OK && state.vt == VT_I4) {
                HRESULT hr = a->accLocation(&x, &y, &w, &h, id);
                if ((state.lVal & STATE_SYSTEM_INVISIBLE) && w == 0 && h == 0) result = 0;
                if (hr == S_OK && w > 0 && h > 0) result = 1;
            }
            VariantClear(&state);
            return result;
        }
    }
    return -1;
}

// Оболочка обновляет панели асинхронно. Не блокируем очередь окна владельца.
static bool reached(int expected, int state = -1, DWORD timeout = 1200) {
    ULONGLONG until = GetTickCount64() + timeout;
    do {
        if (total() == expected && (state < 0 || testIconState() == state)) return true;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    } while (GetTickCount64() < until);
    fprintf(stderr,"fixture: expected count=%d state=%d, observed count=%d state=%d\n",
        expected, state, total(), testIconState());
    return false;
}

static unsigned generation(HWND window,DWORD owner) {
    DWORD pid = 0;
    wchar_t cls[80]{};
    GetWindowThreadProcessId(window, &pid);
    if (!pid || pid != owner || !GetClassNameW(window, cls, ARRAYSIZE(cls)) ||
        wcscmp(cls, CLASS_NAME) != 0) return 0;
    return static_cast<unsigned>(reinterpret_cast<UINT_PTR>(GetPropW(window,GENERATION)));
}

// Наблюдатель работает до и после контроллера, но не в процессе владельца.
// Результаты: 0 — скрыт заранее, 1 — видим, 2 — возвращён, 3 — заменён.
extern "C" int fixture_guard(HWND window,DWORD owner,bool restore) {
    swprintf_s(testName,L"Tray Commander test %lu",owner);
    if (FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return -1;
    struct Cleanup { ~Cleanup(){CoUninitialize();} } cleanup;
    auto current=generation(window,owner);
    if (current!=1) return current==2 && restore ? 3 : -1;
    int state=testIconState();
    if (!restore || state!=0) return state;
    int count=total();
    if (count<1 || generation(window,owner)!=1 || !GetPropW(window,CHANGED) || !hide(window,false)) return -1;
    RemovePropW(window,CHANGED);
    return reached(count,1) ? 2 : -1;
}

extern "C" int fixture_control(HWND window, DWORD owner, unsigned scenario) {
    swprintf_s(testName, L"Tray Commander test %lu", owner);
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) || generation(window,owner)!=1) return 10;
    int before = total();
    if (before < 1 || testIconState()!=1 || generation(window,owner)!=1 ||
        !SetPropW(window,CHANGED,reinterpret_cast<HANDLE>(UINT_PTR(1))) || !hide(window, true)) return 11;
    if (!reached(before, 0)) return 12;
    if (scenario>=5) {
        // Без частных свойств владельца сравниваем только доступные внешние признаки.
        NOTIFYICONIDENTIFIER key{sizeof(key),window,ICON_ID,{}};
        RECT first{},second{};
        auto initial=Shell_NotifyIconGetRect(&key,&first);
        if (scenario!=5) {
            DWORD_PTR reply=0;
            if (!SendMessageTimeoutW(window,scenario==6 ? REPLACE : KEEP_HIDDEN,ICON_ID,0,
                SMTO_ABORTIFHUNG,1500,&reply) || !reply) return 16;
        }
        DWORD actual=0;
        GetWindowThreadProcessId(window,&actual);
        if (actual!=owner || !reached(before,0)) return 17;
        auto final=Shell_NotifyIconGetRect(&key,&second);
        if (initial!=final || (SUCCEEDED(initial) && !EqualRect(&first,&second))) return 18;
        // Решение по одному снимку неоднозначно. Оставляем тестовый значок владельцу.
        return 0;
    }
    if (scenario==4) ExitProcess(71);
    const UINT messages[] = {WM_LBUTTONUP, WM_LBUTTONDBLCLK, WM_RBUTTONUP};
    for (auto msg : messages) {
        DWORD_PTR reply = 0;
        if (!SendMessageTimeoutW(window, CALLBACK_ID, ICON_ID, msg, SMTO_ABORTIFHUNG, 1000, &reply)
            || reply != ICON_ID) return 13;
    }
    if (scenario==2) {
        DWORD_PTR reply=0;
        if (!SendMessageTimeoutW(window,REPLACE,ICON_ID,0,SMTO_ABORTIFHUNG,1500,&reply) ||
            !reply || !reached(before,0)) return 15;
    }
    if (scenario) ExitProcess(71);
    if (generation(window,owner)!=1 || !hide(window,false) || !reached(before,1)) return 14;
    RemovePropW(window,CHANGED);
    return 0;
}

static int exercise(HWND window, HANDLE controller, int before, unsigned scenario) {
    const ULONGLONG deadline = GetTickCount64() + 12000;
    for (;;) {
        auto now = GetTickCount64();
        if (now >= deadline) return 20;
        DWORD result = MsgWaitForMultipleObjects(1, &controller, FALSE,
            static_cast<DWORD>(deadline - now), QS_ALLINPUT);
        if (result == WAIT_OBJECT_0) break;
        if (result != WAIT_OBJECT_0 + 1) return 21;
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    DWORD code = 0;
    if (!GetExitCodeProcess(controller, &code) || code != 0)
        return 100 + static_cast<int>(code);
    if (events != (scenario>=3 ? 0u : 7u)) return 22;
    if (scenario>=5 && registrations!=(scenario==6 ? 2u : 1u)) return 28;
    if (scenario==2 || scenario==3 || scenario>=5) return reached(before+1,0) ? 0 : 23;
    if (!reached(before + 1, 1)) return 24;
    // Имитируем утрату только своей регистрации, не перезапуская Explorer.
    auto icon = data(window);
    if (!Shell_NotifyIconW(NIM_DELETE, &icon) || !reached(before)) return 25;
    SendMessageW(window, taskbarCreated, 0, 0);
    return registrations == 2 && reached(before + 1, 1) ? 0 : 26;
}

extern "C" int fixture_owner(unsigned scenario, void* context, HANDLE (*start)(void*, HWND)) {
    swprintf_s(testName, L"Tray Commander test %lu", GetCurrentProcessId());
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 8;
    struct Cleanup { ~Cleanup() { CoUninitialize(); } } cleanup;
    WNDCLASSW cls{};
    cls.lpfnWndProc = handler;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = CLASS_NAME;
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    events = registrations = 0;
    if (!taskbarCreated || !RegisterClassW(&cls)) return 1;
    HWND window = CreateWindowExW(0, CLASS_NAME, L"", 0, 0, 0, 0, 0, nullptr, nullptr, cls.hInstance, nullptr);
    int before = total();
    int result = !window ? 4 : (before < 0 ? 5 : 6);
    if (window && before >= 0 && add(window)) {
        auto icon = data(window);
        result = 7;
        // При первом запуске оболочка может задержать появление новой кнопки.
        if (reached(before + 1, 1, 15000) && (scenario!=3 || (hide(window,true) && reached(before+1,0)))) {
            HANDLE controller = start(context, window);
            result = controller ? exercise(window, controller, before, scenario) : 3;
        }
        if (!Shell_NotifyIconW(NIM_DELETE, &icon) || !reached(before)) {
            if (!result) result = 27;
        }
    }
    if (window) {
        RemovePropW(window,CHANGED);
        RemovePropW(window,GENERATION);
        DestroyWindow(window);
    }
    UnregisterClassW(CLASS_NAME, cls.hInstance);
    return result;
}

// Синтетическая кнопка с настоящим поставщиком UI Automation. Не обращается к трею.
namespace {
class TestProvider final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    Microsoft::WRL::ChainInterfaces<IRawElementProviderSimple2,IRawElementProviderSimple>,IInvokeProvider> {
public:
    HWND window=nullptr;
    LONG invoked=0,menus=0;
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* out) override {
        *out=ProviderOptions_ServerSideProvider;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** out) override {
        return UiaHostProviderFromHwnd(window,out);
    }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID id,IUnknown** out) override {
        *out=nullptr;
        if (id==UIA_InvokePatternId) {
            *out=static_cast<IInvokeProvider*>(this);
            AddRef();
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id,VARIANT* out) override {
        VariantInit(out);
        if (id==UIA_ControlTypePropertyId) {
            out->vt=VT_I4;
            out->lVal=UIA_ButtonControlTypeId;
        } else if (id==UIA_ClassNamePropertyId || id==UIA_AutomationIdPropertyId) {
            out->vt=VT_BSTR;
            out->bstrVal=SysAllocString(id==UIA_ClassNamePropertyId ? L"SystemTray.NormalIconView" : L"NotifyItemIcon");
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke() override { InterlockedIncrement(&invoked); return S_OK; }
    HRESULT STDMETHODCALLTYPE ShowContextMenu() override { InterlockedIncrement(&menus); return S_OK; }
};

LRESULT CALLBACK testButton(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    if (msg==WM_NCCREATE)
        SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
    auto provider=reinterpret_cast<TestProvider*>(GetWindowLongPtrW(w,GWLP_USERDATA));
    if (msg==WM_GETOBJECT && static_cast<LONG>(lp)==UiaRootObjectId && provider) {
        return UiaReturnRawElementProvider(w,wp,lp,provider);
    }
    return DefWindowProcW(w,msg,wp,lp);
}

DWORD WINAPI testClient(void* context) {
    auto& provider=*static_cast<TestProvider*>(context);
    if (FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return 1;
    struct Cleanup { ~Cleanup(){CoUninitialize();} } cleanup;
    xaml::ComPtr<IUIAutomation> api;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation8,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&api)))) return 2;
    HWND root=GetParent(provider.window);
    DWORD pid=GetCurrentProcessId();
    RECT rect{};
    if (!GetWindowRect(provider.window,&rect)) return 3;
    auto first=xaml::find(api.Get(),root,pid,false,rect);
    auto second=xaml::find(api.Get(),root,pid,false,rect);
    if (!first || !second) return 4;
    RECT moved=rect;
    OffsetRect(&moved,1,0);
    if (xaml::find(api.Get(),root,pid+1,false,rect) || xaml::find(api.Get(),root,pid,false,moved) ||
        xaml::dispatch(api.Get(),first,second,pid,false,moved,1) ||
        xaml::dispatch(api.Get(),first,second,pid,false,rect,2)) return 5;
    if (!xaml::dispatch(api.Get(),first,second,pid,false,rect,1)) return 6;
    if (!xaml::dispatch(api.Get(),first,second,pid,false,rect,3)) return 7;
    auto other=reinterpret_cast<HWND>(SendMessageW(root,WM_APP+1,0,0));
    if (!other || xaml::find(api.Get(),root,pid,false,rect)) return 12;
    xaml::Element replacement;
    if (api->ElementFromHandle(other,&replacement)!=S_OK || !replacement ||
        xaml::dispatch(api.Get(),first,replacement,pid,false,rect,1)) return 13;
    return provider.invoked==1 && provider.menus==1 ? 0 : 8;
}

LRESULT CALLBACK testRoot(HWND root,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
    if (msg!=WM_APP+1) return DefSubclassProc(root,msg,wp,lp);
    auto provider=reinterpret_cast<TestProvider*>(data);
    provider->window=CreateWindowExW(0,L"TrayCommander.TestUIA",L"",WS_CHILD|WS_VISIBLE,
        5,5,40,40,root,nullptr,GetModuleHandleW(nullptr),provider);
    return reinterpret_cast<LRESULT>(provider->window);
}
}

extern "C" int fixture_xaml() {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 9;
    auto provider=Microsoft::WRL::Make<TestProvider>();
    auto other=Microsoft::WRL::Make<TestProvider>();
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpszClassName=L"TrayCommander.TestUIA";
    cls.lpfnWndProc=testButton;
    if (!provider || !other || !RegisterClassW(&cls)) {CoUninitialize();return 10;}
    HWND root=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"STATIC",L"",WS_POPUP,
        50,50,100,100,nullptr,nullptr,cls.hInstance,nullptr);
    HWND button=root ? CreateWindowExW(0,cls.lpszClassName,L"",WS_CHILD|WS_VISIBLE,
        5,5,40,40,root,nullptr,cls.hInstance,provider.Get()) : nullptr;
    provider->window=button;
    SetWindowSubclass(root,testRoot,1,reinterpret_cast<DWORD_PTR>(other.Get()));
    ShowWindow(root,SW_SHOWNOACTIVATE);
    HANDLE thread=button ? CreateThread(nullptr,0,testClient,provider.Get(),0,nullptr) : nullptr;
    DWORD result=11;
    if (thread) {
        while (MsgWaitForMultipleObjects(1,&thread,FALSE,INFINITE,QS_ALLINPUT)==WAIT_OBJECT_0+1) {
            MSG m{};
            while (PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&m);
        }
        GetExitCodeThread(thread,&result);
        CloseHandle(thread);
    }
    if (button) UiaDisconnectProvider(provider.Get());
    if (other->window) UiaDisconnectProvider(other.Get());
    if (other->invoked || other->menus) result=14;
    RemoveWindowSubclass(root,testRoot,1);
    DestroyWindow(root);
    UnregisterClassW(cls.lpszClassName,cls.hInstance);
    CoUninitialize();
    return static_cast<int>(result);
}
