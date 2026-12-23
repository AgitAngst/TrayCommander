#pragma once
#include <shellapi.h>
#include "icons.h"

// Нулевой индекс — общая кнопка. Номера остальных совпадают с порядком групп.
struct Tray {
    static constexpr UINT callback=WM_APP+71;
    static constexpr UINT limit=16;
    UINT created=0, count=0, opened=0, retries=0;
    bool enabled=false, registered[limit+1]{}, version4[limit+1]{};
    bool incomplete=false;
    wchar_t names[limit+1][257]{};
    DWORD dismissed=0;
    bool recent=false;
    HICON (*custom)(UINT)=nullptr;
    UINT style[limit+1]{};
    UINT events[limit+1]{};
    bool english=false;
    int mainInk=0;

    static int contrastInk(COLORREF bg) {
        int brightness=299*GetRValue(bg)+587*GetGValue(bg)+114*GetBValue(bg);
        return brightness>=128000 ? TC_DARK_INK : TC_WHITE_INK;
    }
    static int taskbarInk() {
        HIGHCONTRASTW hc{};
        hc.cbSize=sizeof(hc);
        if (SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0) && (hc.dwFlags&HCF_HIGHCONTRASTON))
            return contrastInk(GetSysColor(COLOR_BTNFACE));
        // Панель задач может быть тёмной при светлой теме приложений и наоборот.
        DWORD lightTaskbar=0,size=sizeof(lightTaskbar);
        LSTATUS result=RegGetValueW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            L"SystemUsesLightTheme",RRF_RT_REG_DWORD,nullptr,&lightTaskbar,&size);
        return result==ERROR_SUCCESS && lightTaskbar ? TC_DARK_INK : TC_WHITE_INK;
    }
    static HICON mainIcon(int ink) {
        int size=GetSystemMetrics(SM_CXSMICON);
        return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(ink),
            IMAGE_ICON,size,size,0));
    }

    static HICON image(UINT index,bool alert=false) {
        // Прямой ARGB без шрифтов и внешних файлов, рисунок на сетке 16×16.
        BITMAPINFO info{};
        auto& h=info.bmiHeader;
        h.biSize=sizeof(h); h.biWidth=32; h.biHeight=-32;
        h.biPlanes=1; h.biBitCount=32; h.biCompression=BI_RGB;
        void* bits=nullptr;
        HBITMAP color=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if (!color) return nullptr;
        static constexpr BYTE digits[][5]={
            {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
            {7,4,7,1,7},{7,4,7,5,7},{7,1,2,2,2},{7,5,7,5,7},{7,5,7,1,7}
        };
        DWORD mask[32]{};
        for (int y=0;y<32;++y) for (int x=0;x<32;++x) {
            bool outside=(x<4 || x>=28) && (y<4 || y>=28);
            bool ink=false;
            if (y>=6 && y<26) {
                int pos=x-(index<10 ? 10 : 2);
                if (pos>=0 && pos%16<12 && (index>=10 || pos<12)) {
                    UINT digit=index>=10 && pos<16 ? 1 : index%10;
                    ink=(digits[digit][(y-6)/4] & (4>>(pos%16/4)))!=0;
                }
            }
            static_cast<DWORD*>(bits)[32*y+x]=outside ? 0 :
                alert ? (ink ? 0xff06142e : (x<2 || y<2 || x>=30 || y>=30) ? 0xffffffff : 0xff6c9ef8) :
                (ink ? 0xffffffff : 0xff2a5fd0);
        }
        ICONINFO icon{};
        icon.fIcon=TRUE;
        icon.hbmColor=color;
        icon.hbmMask=CreateBitmap(32,32,1,1,mask);
        HICON result=icon.hbmMask ? CreateIconIndirect(&icon) : nullptr;
        DeleteObject(icon.hbmMask);
        DeleteObject(color);
        return result;
    }

    static NOTIFYICONDATAW data(HWND w,UINT index) {
        NOTIFYICONDATAW d{};
        d.cbSize=sizeof(d);
        d.hWnd=w;
        d.uID=index+1;
        return d;
    }
    void remove(HWND w,UINT index) {
        if (!registered[index]) return;
        auto d=data(w,index);
        Shell_NotifyIconW(NIM_DELETE,&d);
        registered[index]=version4[index]=false;
    }
    void clear(HWND w) {
        for (UINT i=0;i<=limit;++i) remove(w,i);
    }
    void refreshInk(HWND w) {
        if (!registered[0]) return;
        int ink=taskbarInk();
        if (ink==mainInk) return;
        auto d=data(w,0);
        d.uFlags=NIF_ICON;
        d.hIcon=mainIcon(ink);
        if (!d.hIcon) return;
        if (Shell_NotifyIconW(NIM_MODIFY,&d)) mainInk=ink;
        DestroyIcon(d.hIcon);
    }
    bool retry() {
        if (incomplete && retries<5) {++retries;return true;}
        retries=0;
        return false;
    }
    bool sync(HWND w) {
        incomplete=false;
        int ink=taskbarInk();
        for (UINT i=count+1;i<=limit;++i) remove(w,i);
        for (UINT i=0;i<=count;++i) {
            auto d=data(w,i);
            d.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP|NIF_SHOWTIP;
            d.uCallbackMessage=callback;
            if (events[i]) _snwprintf_s(d.szTip,_TRUNCATE,english ? L"Events: %u · %s" : L"События: %u · %s",events[i],names[i]);
            else if (i) _snwprintf_s(d.szTip,_TRUNCATE,L"Tray Commander · %u · %s",i,names[i]);
            else wcscpy_s(d.szTip,L"Tray Commander");
            d.hIcon=events[i] ? image(min(9u,events[i]),true) : i && custom ? custom(i) : nullptr;
            if (!d.hIcon) d.hIcon=i ? image(i) : mainIcon(ink);
            if (!d.hIcon) {
                incomplete=true;
                if (!i) return false;
                continue;
            }
            // После TaskbarCreated прежние записи могут ещё существовать при смене DPI.
            bool ok=Shell_NotifyIconW(NIM_MODIFY,&d) || Shell_NotifyIconW(NIM_ADD,&d);
            DestroyIcon(d.hIcon);
            if (!ok) {
                // При временном отказе не удаляем ещё работающую кнопку.
                incomplete=true;
                if (!i) return false;
                continue;
            }
            registered[i]=true;
            if (!i) mainInk=ink;
            d.uVersion=NOTIFYICON_VERSION_4;
            version4[i]=Shell_NotifyIconW(NIM_SETVERSION,&d)!=FALSE;
        }
        return true;
    }
};
