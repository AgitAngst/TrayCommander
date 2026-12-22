#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winternl.h>
#include <oleacc.h>
#include <UIAutomation.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
extern "C" NTSYSAPI NTSTATUS NTAPI RtlGetVersion(PRTL_OSVERSIONINFOW);
using Emit = void (*)(void*, unsigned, int);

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
static void classic(HWND toolbar, void* ctx, Emit emit) {
    ComPtr<IAccessible> acc;
    if (FAILED(AccessibleObjectFromWindow(toolbar, static_cast<DWORD>(OBJID_CLIENT), IID_PPV_ARGS(&acc))) || !acc) return;
    long count = 0;
    if (FAILED(acc->get_accChildCount(&count)) || count <= 0 || count > 4096) return;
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
                emit(ctx, 2, supported);
            }
            VariantClear(&role);
        }
        VariantClear(&item);
    }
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

static void inspect(HWND root, bool toolbar, bool overflow, void* ctx, Emit emit) {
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
        }
        SysFreeString(cls);
        SysFreeString(id);
    }
}

extern "C" void probe_scan(int overflow, void* ctx, Emit emit) {
    HWND shell = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!shell) return;
    HWND area = overflow ? FindWindowW(L"NotifyIconOverflowWindow", nullptr)
                         : child(shell, L"TrayNotifyWnd");
    if (overflow && !area) area = FindWindowW(L"TopLevelWindowForOverflowXamlIsland", nullptr);
    if (overflow && (!area || !IsWindowVisible(area))) return;
    DWORD owner = 0, host = 0;
    GetWindowThreadProcessId(shell, &owner);
    GetWindowThreadProcessId(area ? area : shell, &host);
    if (!owner || owner != host) return;
    if (area) emit(ctx, 0, 0);
    HWND toolbar = child(overflow ? area : child(area, L"SysPager"), L"ToolbarWindow32");
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
    if (toolbar) classic(toolbar, ctx, emit);
    inspect(toolbar ? toolbar : (overflow ? area : shell), toolbar != nullptr, overflow != 0, ctx, emit);
    CoUninitialize();
}
