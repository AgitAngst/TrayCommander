#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <winternl.h>
#include <oleacc.h>
#include <UIAutomation.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
extern "C" NTSYSAPI NTSTATUS NTAPI RtlGetVersion(PRTL_OSVERSIONINFOW);
using Emit = void (*)(void*, unsigned, int);
using Bounds = void (*)(void*, unsigned, const RECT*);

extern "C" HANDLE probe_job() {
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job) return nullptr;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits)) {
        CloseHandle(job);
        return nullptr;
    }
    return job;
}

extern "C" int probe_assign(HANDLE job, HANDLE process) {
    return AssignProcessToJobObject(job, process);
}

extern "C" unsigned probe_build() {
    RTL_OSVERSIONINFOW version{};
    version.dwOSVersionInfoSize = sizeof version;
    return RtlGetVersion(&version) == 0 ? version.dwBuildNumber : 0;
}

static HWND child(HWND parent, const wchar_t* name) {
    return parent ? FindWindowExW(parent, nullptr, name, nullptr) : nullptr;
}

// В классическом трее интересуют только кнопки приложений в SysPager.
static bool classic(HWND toolbar, void* ctx, Emit emit, Bounds bounds) {
    ComPtr<IAccessible> acc;
    if (FAILED(AccessibleObjectFromWindow(toolbar, static_cast<DWORD>(OBJID_CLIENT), IID_PPV_ARGS(&acc))) || !acc) return false;
    long count = 0;
    if (FAILED(acc->get_accChildCount(&count)) || count <= 0 || count > 4096) return false;
    DWORD_PTR actions = 0;
    for (long i = 0; i < count; ++i) {
        VARIANT item{};
        long got = 0;
        if (AccessibleChildren(acc.Get(), i, 1, &item, &got) == S_OK && got == 1) {
            ComPtr<IAccessible> target;
            VARIANT id{};
            id.vt = VT_I4;
            if (item.vt == VT_I4) {
                target = acc;
                id.lVal = item.lVal;
            } else if (item.vt == VT_DISPATCH && item.pdispVal) {
                item.pdispVal->QueryInterface(IID_PPV_ARGS(&target));
                id.lVal = CHILDID_SELF;
            }
            VARIANT role{};
            if (target && target->get_accRole(id, &role) == S_OK && role.vt == VT_I4 &&
                role.lVal == ROLE_SYSTEM_PUSHBUTTON) {
                BSTR action = nullptr;
                bool supported = target->get_accDefaultAction(id, &action) == S_OK && SysStringLen(action);
                SysFreeString(action);
                long x = 0, y = 0, width = 0, height = 0;
                VARIANT state{};
                bool invisible = target->get_accState(id, &state) == S_OK && state.vt == VT_I4 &&
                    (state.lVal & STATE_SYSTEM_INVISIBLE) != 0;
                VariantClear(&state);
                HRESULT hr = (bounds || invisible) ? target->accLocation(&x, &y, &width, &height, id) : E_FAIL;
                bool zero = invisible && SUCCEEDED(hr) && width == 0 && height == 0;
                if (bounds && hr == S_OK && width > 0 && height > 0 &&
                    x <= LONG_MAX - width && y <= LONG_MAX - height) {
                    RECT rect{x, y, x + width, y + height};
                    bounds(ctx, 2, &rect);
                }
                emit(ctx, 2, (supported ? 1 : 0) | (zero ? 2 : 0));
                if (supported) ++actions;
            }
            VariantClear(&role);
        }
        VariantClear(&item);
    }
    // Если все кнопки уже описаны, не загружаем второй стек доступности.
    DWORD_PTR total = 0;
    return actions == static_cast<DWORD_PTR>(count) &&
        SendMessageTimeoutW(toolbar, TB_BUTTONCOUNT, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK,
                            200, &total) && total == actions;
}

static bool equals(BSTR value, const wchar_t* name) {
    return value && wcscmp(value, name) == 0;
}

// В XAML-дереве Windows 11 не считаем произвольные кнопки панели задач.
extern "C" bool probe_candidate(bool toolbar, bool overflow, bool button,
                                const wchar_t* cls, const wchar_t* id) {
    if (!button) return false;
    if (toolbar) return true;
    if (!cls || wcscmp(cls, L"SystemTray.NormalIconView") != 0) return false;
    return overflow || (id && wcscmp(id, L"NotifyItemIcon") == 0);
}

static void inspect(HWND root, bool toolbar, bool overflow, void* ctx, Emit emit, Bounds bounds) {
    ComPtr<IUIAutomation> api;
    ComPtr<IUIAutomationElement> element;
    ComPtr<IUIAutomationCondition> all;
    ComPtr<IUIAutomationElementArray> items;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&api))) ||
        FAILED(api->ElementFromHandle(root, &element)) || !element ||
        FAILED(api->CreateTrueCondition(&all)) ||
        FAILED(element->FindAll(TreeScope_Descendants, all.Get(), &items)) || !items) return;
    int count = 0;
    if (FAILED(items->get_Length(&count)) || count > 8192) return;
    for (int i = 0; i < count; ++i) {
        ComPtr<IUIAutomationElement> item;
        if (FAILED(items->GetElement(i, &item)) || !item) continue;
        CONTROLTYPEID type = 0;
        BSTR cls = nullptr, id = nullptr;
        item->get_CurrentControlType(&type);
        item->get_CurrentClassName(&cls);
        item->get_CurrentAutomationId(&id);
        if (!overflow && equals(cls, L"SystemTray.NotificationAreaIcons")) emit(ctx, 0, 0);
        if (probe_candidate(toolbar, overflow, type == UIA_ButtonControlTypeId, cls, id)) {
            ComPtr<IUnknown> pattern;
            bool supported = SUCCEEDED(item->GetCurrentPattern(UIA_InvokePatternId, &pattern)) && pattern;
            emit(ctx, 1, supported);
            RECT rect{};
            if (bounds && item->get_CurrentBoundingRectangle(&rect) == S_OK && !IsRectEmpty(&rect))
                bounds(ctx, 1, &rect);
        }
        SysFreeString(cls);
        SysFreeString(id);
    }
}

// Видимость всплывающего окна и доступность его кнопок — разные свойства.
extern "C" unsigned probe_area_rank(bool sameProcess, bool visible, bool toolbar, bool xaml) {
    if (!sameProcess) return 0;
    return (visible ? 3u : 0u) + (toolbar ? 3u : xaml ? 2u : 1u);
}

static HWND overflowArea(DWORD owner) {
    HWND best = nullptr;
    unsigned rank = 0;
    const wchar_t* classes[] = {L"NotifyIconOverflowWindow", L"TopLevelWindowForOverflowXamlIsland"};
    for (const auto* cls : classes) {
        HWND area = nullptr;
        while ((area = FindWindowExW(nullptr, area, cls, nullptr)) != nullptr) {
            DWORD host = 0;
            GetWindowThreadProcessId(area, &host);
            const unsigned score = probe_area_rank(host == owner, IsWindowVisible(area) != FALSE,
                child(area, L"ToolbarWindow32") != nullptr, cls == classes[1]);
            if (score > rank) {
                rank = score;
                best = area;
            }
        }
    }
    return best;
}

extern "C" void probe_scan(int overflow, void* ctx, Emit emit, Bounds bounds) {
    HWND shell = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!shell) return;
    DWORD owner = 0, host = 0;
    GetWindowThreadProcessId(shell, &owner);
    if (!owner) return;
    HWND area = overflow ? overflowArea(owner) : child(shell, L"TrayNotifyWnd");
    if (overflow && !area) return;
    if (overflow && !IsWindowVisible(area)) bounds = nullptr;
    GetWindowThreadProcessId(area ? area : shell, &host);
    if (owner != host) return;
    if (area) emit(ctx, 0, 0);
    HWND toolbar = child(overflow ? area : child(area, L"SysPager"), L"ToolbarWindow32");
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
    if (!toolbar || !classic(toolbar, ctx, emit, bounds)) {
        inspect(toolbar ? toolbar : (overflow ? area : shell), toolbar != nullptr, overflow != 0, ctx, emit, bounds);
    }
    CoUninitialize();
}
