#pragma once
#include <shellapi.h>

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
            if (!index) {
                ink=x>=5 && x<27 && ((y>=6 && y<14) ||
                    (y>=18 && y<26 && (x<15 || x>=19)));
            } else if (y>=6 && y<26) {
                int pos=x-(index<10 ? 10 : 2);
                if (pos>=0 && pos%16<12 && (index>=10 || pos<12)) {
                    UINT digit=index>=10 && pos<16 ? 1 : index%10;
                    ink=(digits[digit][(y-6)/4] & (4>>(pos%16/4)))!=0;
                }
            }
            static_cast<DWORD*>(bits)[32*y+x]=outside ? 0 :
                alert ? (ink ? 0xff06142e : (x<2 || y<2 || x>=30 || y>=30) ? 0xffffffff : 0xff6c9ef8) :
                index ? (ink ? 0xffffffff : 0xff2a5fd0) : (ink ? 0xff06142e : 0xff6c9ef8);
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
    bool retry() {
        if (incomplete && retries<5) {++retries;return true;}
        retries=0;
        return false;
    }
    bool sync(HWND w) {
        incomplete=false;
        for (UINT i=count+1;i<=limit;++i) remove(w,i);
        for (UINT i=0;i<=count;++i) {
            auto d=data(w,i);
            d.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP|NIF_SHOWTIP;
            d.uCallbackMessage=callback;
            if (events[i]) _snwprintf_s(d.szTip,_TRUNCATE,english ? L"Events: %u · %s" : L"События: %u · %s",events[i],names[i]);
            else if (i) _snwprintf_s(d.szTip,_TRUNCATE,L"Tray Commander · %u · %s",i,names[i]);
            else wcscpy_s(d.szTip,L"Tray Commander");
            d.hIcon=events[i] ? image(min(9u,events[i]),true) : i && custom ? custom(i) : nullptr;
            if (!d.hIcon) d.hIcon=image(i);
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
            d.uVersion=NOTIFYICON_VERSION_4;
            version4[i]=Shell_NotifyIconW(NIM_SETVERSION,&d)!=FALSE;
        }
        return true;
    }
};
