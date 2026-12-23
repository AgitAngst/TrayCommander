#pragma once
#include <windows.h>
#include <shellapi.h>
#include <cwchar>

// Встраивается в приложение-владелец. Один объект на одну регистрацию HWND/uID.
// Вызывать tick из таймера потока окна раз в секунду. Регистрацией управляет
// только этот поток. При замене регистрации создать новый объект.
namespace tray_commander {
inline constexpr wchar_t queryName[]=L"TrayCommander.OwnerVisibility.v1";
inline constexpr LRESULT permission=0x544301;
inline constexpr wchar_t transferQuery[]=L"TrayCommander.Transfer.v1";
inline constexpr wchar_t transferToken[]=L"TrayCommander.Transfer.Token";

class Visibility {
    HWND window;
    UINT id;
    bool suppressed=false;
    bool busy=false;
    UINT_PTR token=0;

    bool permitted(const wchar_t* manager,bool transfer=false) const {
        if (!manager || !*manager) return false;
        auto query=RegisterWindowMessageW(transfer ? transferQuery : queryName);
        if (!query) return false;
        HWND panel=nullptr;
        while ((panel=FindWindowExW(nullptr,panel,L"TrayCommanderPanel",nullptr))) {
            DWORD pid=0;
            GetWindowThreadProcessId(panel,&pid);
            if (!pid || pid==GetCurrentProcessId()) continue;
            auto process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid);
            if (!process) continue;
            wchar_t path[1024];
            DWORD len=ARRAYSIZE(path);
            bool match=QueryFullProcessImageNameW(process,0,path,&len) &&
                CompareStringOrdinal(path,-1,manager,-1,TRUE)==CSTR_EQUAL;
            DWORD_PTR reply=0;
            bool granted=match && SendMessageTimeoutW(panel,query,reinterpret_cast<WPARAM>(window),transfer ? static_cast<LPARAM>(token) : 0,
                SMTO_ABORTIFHUNG|SMTO_BLOCK|SMTO_ERRORONEXIT,250,&reply) &&
                reply==permission && WaitForSingleObject(process,0)==WAIT_TIMEOUT;
            DWORD after=0;
            GetWindowThreadProcessId(panel,&after);
            CloseHandle(process);
            if (granted && pid==after) return true;
        }
        return false;
    }
public:
    Visibility(HWND owner,UINT icon):window(owner),id(icon){}
    // Для владельца с одной кнопкой на окне. Новый объект получает новое поколение.
    bool enableTransfer() {
        LARGE_INTEGER stamp{};
        if (token || !QueryPerformanceCounter(&stamp) || !stamp.QuadPart) return false;
        auto value=static_cast<UINT_PTR>(stamp.QuadPart);
        if (!value || !SetPropW(window,transferToken,reinterpret_cast<HANDLE>(value))) return false;
        token=value;
        return true;
    }
    ~Visibility() {
        if (token && GetPropW(window,transferToken)==reinterpret_cast<HANDLE>(token))
            RemovePropW(window,transferToken);
    }
    Visibility(const Visibility&)=delete;
    Visibility& operator=(const Visibility&)=delete;

    // visible — собственное желание приложения, без учёта политики менеджера.
    // При false приложение уже скрыло значок самостоятельно.
    bool tick(const wchar_t* manager,bool visible) {
        DWORD pid=0;
        if (busy || GetWindowThreadProcessId(window,&pid)!=GetCurrentThreadId() ||
            pid!=GetCurrentProcessId()) return false;
        if (!visible) {suppressed=false;return true;}
        busy=true;
        bool hide=permitted(manager) || (token && GetPropW(window,transferToken)==reinterpret_cast<HANDLE>(token) && permitted(manager,true));
        if (hide!=suppressed) {
            NOTIFYICONDATAW data{};
            data.cbSize=sizeof(data);
            data.hWnd=window;
            data.uID=id;
            data.uFlags=NIF_STATE;
            data.dwStateMask=NIS_HIDDEN;
            data.dwState=hide ? NIS_HIDDEN : 0;
            if (Shell_NotifyIconW(NIM_MODIFY,&data)) suppressed=hide;
        }
        busy=false;
        return hide==suppressed;
    }
};
}
