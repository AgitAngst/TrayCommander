#pragma once
#include <commdlg.h>
#pragma comment(lib,"comdlg32.lib")

// Значки живут только до передачи результата оболочке.
struct GroupImage {
    UINT mode=0, count=0;
    HICON parts[4]{};
    ~GroupImage() {for (auto icon:parts) if (icon) DestroyIcon(icon);}
    static HICON load(const wchar_t* path,bool ico) {
        wchar_t drive[]={path[0],L':',L'\\',0};
        if (GetDriveTypeW(drive)!=DRIVE_FIXED) return nullptr;
        if (ico) return static_cast<HICON>(LoadImageW(nullptr,path,IMAGE_ICON,32,32,LR_LOADFROMFILE));
        HICON icon=nullptr;
        ExtractIconExW(path,0,&icon,nullptr,1);
        return icon;
    }
    void add(HICON icon) {
        if (icon && count<4) parts[count++]=icon;
        else if (icon) DestroyIcon(icon);
    }
    HICON render() const {
        if (!count) return nullptr;
        if (count==1) return CopyIcon(parts[0]);
        BITMAPINFO info{};
        auto& h=info.bmiHeader;
        h.biSize=sizeof(h);h.biWidth=32;h.biHeight=-32;
        h.biPlanes=1;h.biBitCount=32;h.biCompression=BI_RGB;
        void* pixels=nullptr;
        auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
        auto dc=CreateCompatibleDC(nullptr);
        HICON result=nullptr;
        if (bitmap && dc) {
            auto old=SelectObject(dc,bitmap);
            auto data=static_cast<DWORD*>(pixels);
            for (int i=0;i<1024;++i) data[i]=0xff26282c;
            for (UINT i=0;i<count;++i) {
                int x=count==3 && i==2 ? 9 : 1+16*static_cast<int>(i%2);
                int y=count==2 ? 9 : 1+16*static_cast<int>(i/2);
                DrawIconEx(dc,x,y,parts[i],14,14,0,nullptr,DI_NORMAL);
            }
            GdiFlush();
            for (int i=0;i<1024;++i) data[i]|=0xff000000;
            SelectObject(dc,old);
            DWORD mask[32]{};
            ICONINFO icon{};
            icon.fIcon=TRUE;
            icon.hbmColor=bitmap;
            icon.hbmMask=CreateBitmap(32,32,1,1,mask);
            if (icon.hbmMask) {result=CreateIconIndirect(&icon);DeleteObject(icon.hbmMask);}
        }
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        return result;
    }
};
