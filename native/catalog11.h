#pragma once
#include <cstdio>
// История Windows содержит и давно удалённые значки. Проверяем пару окно/UID
// через оболочку; один лишь путь, GUID или текст подсказки владельца не доказывает.
namespace catalog11 {
struct Candidate {
    DWORD id;
    wchar_t path[1024];
};
struct Lookup {
    Snapshot& snapshot;
    Candidate* items;
    unsigned count;
    unsigned budget=16384;
};
static BOOL CALLBACK visit(HWND window,LPARAM param) {
    auto& scan=*reinterpret_cast<Lookup*>(param);
    if (!scan.budget) return FALSE;
    --scan.budget;
    DWORD pid=windowPid(window);
    if (!pid) return TRUE;
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (!process) return TRUE;
    wchar_t actual[1024];
    DWORD size=ARRAYSIZE(actual);
    BOOL ok=QueryFullProcessImageNameW(process,0,actual,&size);
    CloseHandle(process);
    if (!ok) return TRUE;
    auto& s=scan.snapshot;
    for (unsigned i=0;i<scan.count;++i) {
        const auto& item=scan.items[i];
        if (CompareStringOrdinal(item.path,-1,actual,-1,TRUE)!=CSTR_EQUAL) continue;
        NOTIFYICONIDENTIFIER key{sizeof(key),window,item.id,{}};
        RECT r{};
        HRESULT hr=Shell_NotifyIconGetRect(&key,&r);
        if ((hr!=S_OK && hr!=S_FALSE) || IsRectEmpty(&r) || windowPid(window)!=pid) continue;
        bool known=false;
        for (unsigned j=0;j<s.count;++j) {
            const auto& e=s.entries[j];
            if (e.key.hWnd==window && e.key.uID==item.id) {known=true;break;}
        }
        if (known) continue;
        if (s.count==ARRAYSIZE(s.entries)) {s.full=true;return FALSE;}
        auto& e=s.entries[s.count++];
        e.key=key;
        e.pid=pid;
        e.selected=s.wanted && CompareStringOrdinal(s.wanted,-1,actual,-1,TRUE)==CSTR_EQUAL;
    }
    return TRUE;
}
static bool collect(Snapshot& snapshot,HKEY root) {
    constexpr unsigned limit=1024;
    auto items=static_cast<Candidate*>(VirtualAlloc(nullptr,sizeof(Candidate)*limit,
        MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    if (!items) return false;
    struct Buffer {Candidate* ptr; ~Buffer(){VirtualFree(ptr,0,MEM_RELEASE);}} buffer{items};
    Lookup scan{snapshot,items,0};
    for (DWORD i=0;;++i) {
        wchar_t name[256];
        DWORD n=ARRAYSIZE(name);
        auto status=RegEnumKeyExW(root,i,name,&n,nullptr,nullptr,nullptr,nullptr);
        if (status==ERROR_NO_MORE_ITEMS) break;
        if (status!=ERROR_SUCCESS || i>=limit) return false;
        auto& item=items[scan.count];
        DWORD bytes=sizeof(item.id);
        if (RegGetValueW(root,name,L"UID",RRF_RT_REG_DWORD,nullptr,&item.id,&bytes)!=ERROR_SUCCESS) continue;
        wchar_t path[1024];
        bytes=sizeof(path);
        if (RegGetValueW(root,name,L"ExecutablePath",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,
                         nullptr,path,&bytes)!=ERROR_SUCCESS || !path[0]) continue;
        if (path[0]==L'{' && wcslen(path)>=40 && path[37]==L'}' && path[38]==L'\\') {
            path[38]=0;
            GUID folder{};
            PWSTR dir=nullptr;
            if (FAILED(CLSIDFromString(path,&folder)) ||
                FAILED(SHGetKnownFolderPath(folder,KF_FLAG_DONT_VERIFY,nullptr,&dir))) continue;
            int len=_snwprintf_s(item.path,ARRAYSIZE(item.path),_TRUNCATE,L"%s\\%s",dir,path+39);
            CoTaskMemFree(dir);
            if (len<0) continue;
        } else wcscpy_s(item.path,path);
        ++scan.count;
    }
    if (!scan.count || !EnumWindows(visit,reinterpret_cast<LPARAM>(&scan))) return false;
    HWND w=nullptr;
    while ((w=FindWindowExW(HWND_MESSAGE,w,nullptr,nullptr))!=nullptr)
        if (!visit(w,reinterpret_cast<LPARAM>(&scan))) return false;
    return true;
}
}
