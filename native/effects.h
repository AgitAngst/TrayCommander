#pragma once

static COLORREF blend(COLORREF a,COLORREF b,DWORD percent) {
    auto channel=[percent](DWORD x,DWORD y) {return (x*(100-percent)+y*percent)/100;};
    return RGB(channel(GetRValue(a),GetRValue(b)),channel(GetGValue(a),GetGValue(b)),
               channel(GetBValue(a),GetBValue(b)));
}

static void stopEffects(Panel& p) {
    if (p.slideStart) for (int i=0;i<p.used;++i) {
        auto& s=p.slides[i];
        if (s.moving) SetWindowPos(child(First+i),nullptr,s.end.x,s.end.y,0,0,
            SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOSIZE);
        s.moving=false;
    }
    KillTimer(p.win,14);
    p.hoverStart=p.slideStart=0;
    p.pulse=0;
}

static const wchar_t* glassReason(const Panel& p) {
    if (p.contrast) return tr(L"Акрил отключён в контрастной теме.",L"High contrast disables Acrylic.");
    if (!p.transparency) return tr(L"Включите эффекты прозрачности в параметрах Windows.",L"Enable transparency effects in Windows settings.");
    return tr(L"Windows не предоставила акрил. Требуется Windows 11 22H2 или новее.",L"Windows did not provide Acrylic. Requires Windows 11 22H2 or later.");
}
static void backdrop(Panel& p) {
    BOOL night=p.colors.bg==dark.bg;
    DWORD transparency=1,size=sizeof(transparency);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"EnableTransparency",RRF_RT_REG_DWORD,nullptr,&transparency,&size);
    p.transparency=transparency!=0;
    // DWMSBT_TRANSIENTWINDOW требует обычного окна без слоя анимации сетки.
    bool want=p.material && !p.flyout && !p.contrast && p.transparency;
    DwmSetWindowAttribute(p.win,20,&night,sizeof(night));
    int type=want ? 3 : 1;
    MARGINS margins{-1,-1,-1,-1};
    p.glass=want && SUCCEEDED(DwmExtendFrameIntoClientArea(p.win,&margins)) &&
        SUCCEEDED(DwmSetWindowAttribute(p.win,38,&type,sizeof(type)));
    if (!p.glass) {
        type=1;
        margins={};
        DwmSetWindowAttribute(p.win,38,&type,sizeof(type));
        DwmExtendFrameIntoClientArea(p.win,&margins);
    }
}
static void appearance(Panel& p) {
    BOOL animations=FALSE;
    p.motionAllowed=!p.contrast && SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animations,0) && animations;
    if (!p.motionAllowed) stopEffects(p);
    BOOL night=p.colors.bg==dark.bg;
    DWORD argb=0;
    BOOL opaque=FALSE;
    if (p.accent && !p.contrast && SUCCEEDED(DwmGetColorizationColor(&argb,&opaque))) {
        auto color=RGB(argb>>16,argb>>8,argb);
        // Ограничить яркость для светлого и тёмного текста кнопки.
        p.colors.accent=blend(color,night ? RGB(255,255,255) : 0,night ? 58 : 56);
    }
    backdrop(p);
}

static void effectFrame(Panel& p) {
    DWORD now=GetTickCount();
    if (p.hoverStart) {
        if (p.hover) if (auto h=child(p.hover)) InvalidateRect(h,nullptr,FALSE);
        if (!p.hover || now-p.hoverStart>=100) p.hoverStart=0;
    }
    if (p.pulse) {
        if (auto h=child(p.pulse)) InvalidateRect(h,nullptr,FALSE);
        if (now-p.pulseStart>=120) p.pulse=0;
    }
    if (p.slideStart) {
        DWORD elapsed=min(150UL,now-p.slideStart);
        int left=static_cast<int>(150-elapsed);
        for (int i=0;i<p.used;++i) {
            auto& s=p.slides[i];
            if (!s.moving) continue;
            int x=s.end.x+MulDiv(s.start.x-s.end.x,left*left,22500);
            int y=s.end.y+MulDiv(s.start.y-s.end.y,left*left,22500);
            SetWindowPos(child(First+i),nullptr,x,y,0,0,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOSIZE);
            if (!left) s.moving=false;
        }
        if (!left) p.slideStart=0;
    }
    if ((!p.slideStart && !p.pulse && !p.hoverStart) || !SetTimer(p.win,14,16,nullptr))
        stopEffects(p);
}

struct TilePositions {
    POINT pts[Slots]{};
    uint64_t keys[Slots]{};
    static POINT point(Panel& p,int i) {
        RECT r{};
        GetWindowRect(child(First+i),&r);
        POINT pt{r.left,r.top};
        ScreenToClient(p.win,&pt);
        return pt;
    }
    explicit TilePositions(Panel& p) {
        if (!p.motionAllowed) return;
        for (int i=0;i<p.used;++i) if (p.slots[i].kind==3) {
            keys[i]=p.identity[i];
            pts[i]=point(p,i);
        }
    }
    void animate(Panel& p) const {
        if (!p.motionAllowed) return;
        for (int i=0;i<p.used;++i) if (p.slots[i].kind==3) {
            for (int j=0;j<Slots;++j) if (keys[j] && keys[j]==p.identity[i]) {
                auto end=point(p,i);
                if (end.x!=pts[j].x || end.y!=pts[j].y) {
                    p.slides[i]={pts[j],end,true};
                    p.slideStart=GetTickCount();
                }
                break;
            }
        }
        if (p.slideStart) effectFrame(p);
    }
};
