#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <winternl.h>
#include <wrl.h>
#include <oleacc.h>

// Недокументированный интерфейс: только чтение в отдельном процессе.
struct Item {
    const wchar_t* path;
    const wchar_t* tip;
    HICON icon;
    HWND window;
    DWORD preference;
    UINT id;
    GUID guid;
};

struct __declspec(uuid("D782CCBA-AFB0-43F1-94DB-FDA3779EACCB")) Callback : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Notify(DWORD, const Item*) = 0;
};
struct __declspec(uuid("D133CE13-3537-48BA-93A7-AFCD5D2053B4")) Tray : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE RegisterCallback(Callback*, ULONG*) = 0;
    virtual HRESULT STDMETHODCALLTYPE UnregisterCallback(ULONG) = 0;
};

struct Entry {
    NOTIFYICONIDENTIFIER key;
    DWORD pid;
    bool selected;
    wchar_t tip[128];
};

static DWORD windowPid(HWND window) {
    DWORD pid = 0;
    if (window) GetWindowThreadProcessId(window, &pid);
    return pid;
}

// Explorer заменяет начало пути идентификатором известной папки.
static bool matchesPath(const wchar_t* path, const wchar_t* actual) {
    if (CompareStringOrdinal(actual, -1, path, -1, TRUE) == CSTR_EQUAL) return true;
    if (*path != L'{' || wcslen(path) < 40 || path[37] != L'}' || path[38] != L'\\') return false;
    wchar_t prefix[39]{};
    CopyMemory(prefix, path, 38 * sizeof(wchar_t));
    GUID folder{};
    PWSTR root = nullptr;
    if (FAILED(CLSIDFromString(prefix, &folder))) return false;
    bool matches = false;
    if (SUCCEEDED(SHGetKnownFolderPath(folder, KF_FLAG_DONT_VERIFY, nullptr, &root))) {
        const auto n = wcslen(root);
        matches = wcslen(actual) > n &&
            CompareStringOrdinal(actual, static_cast<int>(n), root, -1, TRUE) == CSTR_EQUAL &&
            CompareStringOrdinal(actual + n, -1, path + 38, -1, TRUE) == CSTR_EQUAL;
    }
    CoTaskMemFree(root);
    return matches;
}

using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;
using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;
class Snapshot final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, Callback> {
public:
    const wchar_t* wanted=nullptr;
    Entry entries[1024]{};
    unsigned count = 0;
    bool full = false;
    bool watching = false, changed = false;

    HRESULT STDMETHODCALLTYPE Notify(DWORD event, const Item* item) override {
        if (watching) {
            changed=true;
            return S_OK;
        }
        if (event == NIM_DELETE || !item || !item->path || !*item->path) return S_OK;
        DWORD pid = windowPid(item->window);
        if (!pid) return S_OK;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) return S_OK;
        wchar_t actual[32768];
        DWORD size = ARRAYSIZE(actual);
        bool matches = QueryFullProcessImageNameW(process, 0, actual, &size) &&
            matchesPath(item->path, actual);
        CloseHandle(process);
        if (!matches || pid != windowPid(item->window)) return S_OK;
        if (count == ARRAYSIZE(entries)) {
            full = true;
            return S_OK;
        }
        auto& entry=entries[count++];
        entry.key={sizeof(NOTIFYICONIDENTIFIER), item->window, item->id, item->guid};
        entry.pid=pid;
        if (wanted) {
            entry.selected=CompareStringOrdinal(actual,-1,wanted,-1,TRUE)==CSTR_EQUAL;
            if (item->tip && wcsnlen(item->tip,128)<128) wcscpy_s(entry.tip,item->tip);
        }
        return S_OK;
    }
};

#include "catalog11.h"
extern "C" unsigned probe_build();
using Emit = void (*)(void*, HWND, UINT, const GUID*, const RECT*, DWORD);
struct Subscription {
    ComPtr<Tray> tray;
    ComPtr<Snapshot> snapshot;
    ULONG cookie=0;
    bool active=false;
    bool start(const wchar_t* wanted) {
        const CLSID cls = {0x25DEAD04,0x1EAC,0x4911,{0x9E,0x3A,0xAD,0x0A,0x4A,0xB5,0x60,0xFD}};
        if (FAILED(CoCreateInstance(cls,nullptr,CLSCTX_LOCAL_SERVER,IID_PPV_ARGS(&tray)))) return false;
        snapshot=Make<Snapshot>();
        if (!snapshot) return false;
        snapshot->wanted=wanted;
        if (FAILED(tray->RegisterCallback(snapshot.Get(),&cookie))) return false;
        active=true;
        return !snapshot->full;
    }
    bool close() {
        if (!active) return false;
        active=false;
        return SUCCEEDED(tray->UnregisterCallback(cookie)) && !snapshot->full && !snapshot->changed;
    }
    ~Subscription(){if (active) close();}
};
static ComPtr<Snapshot> captureCom(const wchar_t* wanted) {
    Subscription sub;
    if (!sub.start(wanted) || !sub.close()) return {};
    return sub.snapshot;
}
static ComPtr<Snapshot> capture(const wchar_t* wanted) {
    auto base=captureCom(wanted);
    if (probe_build()<22000) return base;
    HKEY root=nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,L"Control Panel\\NotifyIconSettings",0,KEY_READ,&root)!=ERROR_SUCCESS)
        return base;
    auto result=base ? base : Make<Snapshot>();
    if (!result) {RegCloseKey(root);return {};}
    unsigned before=result->count;
    result->wanted=wanted;
    bool ok=catalog11::collect(*result.Get(),root);
    RegCloseKey(root);
    if (!ok) {
        result->count=before;
        return base;
    }
    return result;
}
static bool readOwners(void* ctx, Emit emit) {
    auto snapshot=capture(nullptr);
    if (!snapshot) return false;
    // Не вызываем оболочку рекурсивно из обработчика уведомления.
    for (unsigned i = 0; i < snapshot->count; ++i) {
        auto entry = snapshot->entries[i];
        RECT rect{};
        bool located = Shell_NotifyIconGetRect(&entry.key, &rect) == S_OK && !IsRectEmpty(&rect);
        if (entry.pid == windowPid(entry.key.hWnd))
            emit(ctx, entry.key.hWnd, entry.key.uID, &entry.key.guidItem, located ? &rect : nullptr, entry.pid);
    }
    return true;
}

using AppVisitor=void (*)(void*,DWORD,const wchar_t*,unsigned,bool);
// Не оставлять в стеке потока окна 64 КиБ для редких длинных путей.
static void visitApp(void* ctx,AppVisitor emit,DWORD pid,const wchar_t* name,unsigned len) {
    auto process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    wchar_t local[512];
    DWORD size=ARRAYSIZE(local);
    auto path=local;
    bool ok=process && QueryFullProcessImageNameW(process,0,path,&size);
    if (!ok && process && GetLastError()==ERROR_INSUFFICIENT_BUFFER) {
        size=32768;
        path=static_cast<wchar_t*>(VirtualAlloc(nullptr,size*sizeof(wchar_t),MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
        ok=path && QueryFullProcessImageNameW(process,0,path,&size);
    }
    if (process) CloseHandle(process);
    if (ok) emit(ctx,pid,path,size,true);
    else emit(ctx,pid,name,len,false);
    if (path && path!=local) VirtualFree(path,0,MEM_RELEASE);
}

// В частых проверках читаем имена одним запросом, без Process32Next для каждого PID.
// При несовместимой структуре или нехватке памяти остаётся обычный Toolhelp.
static bool filteredApps(void* ctx,void (*emit)(void*,DWORD,const wchar_t*,unsigned,bool),
                         bool (*candidate)(void*,const wchar_t*,unsigned)) {
    ULONG size=0;
    constexpr NTSTATUS mismatch=static_cast<NTSTATUS>(0xc0000004L);
    if (NtQuerySystemInformation(SystemProcessInformation,nullptr,0,&size)!=mismatch ||
        !size || size>16*1024*1024) return false;
    size+=65536;
    auto base=static_cast<BYTE*>(VirtualAlloc(nullptr,size,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    if (!base) return false;
    struct Buffer {BYTE* ptr;~Buffer(){VirtualFree(ptr,0,MEM_RELEASE);}} buffer{base};
    ULONG used=0;
    if (NtQuerySystemInformation(SystemProcessInformation,base,size,&used)!=0 || used>size) return false;
    // Валидируем весь снимок до передачи первого совпадения.
    for (int pass=0;pass<2;++pass) {
        ULONG offset=0;
        for (;;) {
            if (used-offset<sizeof(SYSTEM_PROCESS_INFORMATION)) return false;
            auto item=reinterpret_cast<const SYSTEM_PROCESS_INFORMATION*>(base+offset);
            auto name=item->ImageName;
            auto pid=HandleToULong(item->UniqueProcessId);
            auto len=name.Length/sizeof(wchar_t);
            if (pid && (!len || name.Length%2 || name.Length>used ||
                reinterpret_cast<UINT_PTR>(name.Buffer)-reinterpret_cast<UINT_PTR>(base)>used-name.Length ||
                reinterpret_cast<UINT_PTR>(name.Buffer)%2)) return false;
            if (pass && pid && candidate(ctx,name.Buffer,static_cast<unsigned>(len))) {
                visitApp(ctx,emit,pid,name.Buffer,static_cast<unsigned>(len));
            }
            auto step=item->NextEntryOffset;
            if (!step) break;
            if (step<sizeof(*item) || step>used-offset || step%alignof(SYSTEM_PROCESS_INFORMATION)) return false;
            offset+=step;
        }
    }
    return true;
}

// Снимок процессов даёт имена даже при отказе в чтении полного пути.
extern "C" bool running_apps(void* ctx, void (*emit)(void*, DWORD, const wchar_t*, unsigned, bool),
    bool (*candidate)(void*,const wchar_t*,unsigned)) {
    if (candidate && filteredApps(ctx,emit,candidate)) return true;
    HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (list == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W item{};
    item.dwSize = sizeof item;
    BOOL ok = Process32FirstW(list, &item);
    while (ok) {
        if (candidate && !candidate(ctx,item.szExeFile,static_cast<unsigned>(wcslen(item.szExeFile)))) {
            ok=Process32NextW(list,&item);
            continue;
        }
        visitApp(ctx,emit,item.th32ProcessID,item.szExeFile,static_cast<unsigned>(wcslen(item.szExeFile)));
        ok = Process32NextW(list, &item);
    }
    bool complete = GetLastError() == ERROR_NO_MORE_FILES;
    CloseHandle(list);
    return complete;
}

extern "C" bool probe_owners(void* ctx, Emit emit) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return false;
    bool result = readOwners(ctx, emit);
    CoUninitialize();
    return result;
}

#include "clicks.h"
