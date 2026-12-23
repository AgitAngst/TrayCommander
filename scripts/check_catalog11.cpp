// Только тестовая ветка реестра и собственная регистрация.
#include "../native/owners.cpp"
#include <cassert>
#include <cstdio>
int main() {
    assert(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)));
    wchar_t path[1024],name[128];
    assert(GetModuleFileNameW(nullptr,path,ARRAYSIZE(path))<ARRAYSIZE(path));
    swprintf_s(name,L"Software\\TrayCommanderTest%lu",GetCurrentProcessId());
    HKEY root=nullptr;
    DWORD state=0;
    assert(!RegCreateKeyExW(HKEY_CURRENT_USER,name,0,nullptr,REG_OPTION_VOLATILE,
        KEY_ALL_ACCESS,nullptr,&root,&state) && state==REG_CREATED_NEW_KEY);
    HWND window=CreateWindowW(L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    assert(window);
    NOTIFYICONDATAW icon{sizeof(icon)};
    icon.hWnd=window;
    icon.uID=57;
    icon.uFlags=NIF_ICON;
    icon.hIcon=LoadIconW(nullptr,MAKEINTRESOURCEW(32512));
    for (unsigned i=0;i<3;++i) {
        HKEY k=nullptr;
        assert(!RegCreateKeyExW(root,i==0 ? L"A" : i==1 ? L"B" : L"C",0,nullptr,REG_OPTION_VOLATILE,
                                KEY_ALL_ACCESS,nullptr,&k,nullptr));
        DWORD id=i==1 ? 58 : 57;
        assert(!RegSetValueExW(k,L"UID",0,REG_DWORD,reinterpret_cast<BYTE*>(&id),sizeof(id)));
        assert(!RegSetValueExW(k,L"ExecutablePath",0,REG_SZ,reinterpret_cast<BYTE*>(path),
                               static_cast<DWORD>((wcslen(path)+1)*sizeof(wchar_t))));
        RegCloseKey(k);
    }
    auto check=[&](unsigned expected){
        auto s=Make<Snapshot>();
        s->wanted=path;
        assert(catalog11::collect(*s.Get(),root));
        printf("live=%u expected=%u\n",s->count,expected);
        assert(s->count==expected);
        if (expected) assert(s->entries[0].selected && s->entries[0].key.hWnd==window &&
            s->entries[0].key.uID==57 && s->entries[0].pid==GetCurrentProcessId());
    };
    check(0);
    assert(Shell_NotifyIconW(NIM_ADD,&icon));
    Sleep(250);
    check(1);
    assert(Shell_NotifyIconW(NIM_DELETE,&icon));
    check(0);
    RegCloseKey(root);
    assert(!RegDeleteTreeW(HKEY_CURRENT_USER,name));
    DestroyWindow(window);
    CoUninitialize();
}
