#pragma once
#include <UIAutomation.h>
#include <wrl/client.h>

extern "C" bool probe_candidate(bool,bool,bool,const wchar_t*,const wchar_t*);

namespace xaml {
using Microsoft::WRL::ComPtr;
using Element=ComPtr<IUIAutomationElement>;

// Проверяем элемент у самого поставщика, не используя имя или порядок кнопок.
inline bool eligible(IUIAutomationElement* item,DWORD shell,bool overflow,const RECT& known) {
    int pid=0;
    BOOL enabled=FALSE,offscreen=TRUE;
    CONTROLTYPEID type=0;
    RECT rect{};
    if (!item || !shell || IsRectEmpty(&known) ||
        item->get_CurrentProcessId(&pid)!=S_OK || static_cast<DWORD>(pid)!=shell ||
        item->get_CurrentControlType(&type)!=S_OK || type!=UIA_ButtonControlTypeId ||
        item->get_CurrentIsEnabled(&enabled)!=S_OK || !enabled ||
        item->get_CurrentIsOffscreen(&offscreen)!=S_OK || offscreen ||
        item->get_CurrentBoundingRectangle(&rect)!=S_OK || !EqualRect(&known,&rect)) return false;
    BSTR cls=nullptr,id=nullptr;
    bool ok=item->get_CurrentClassName(&cls)==S_OK &&
        (overflow || item->get_CurrentAutomationId(&id)==S_OK) &&
        probe_candidate(false,overflow,true,cls,id);
    SysFreeString(cls);
    SysFreeString(id);
    return ok;
}

inline Element find(IUIAutomation* api,HWND root,DWORD shell,bool overflow,const RECT& known) {
    DWORD host=0;
    RECT area{};
    if (!root || !GetWindowThreadProcessId(root,&host) || host!=shell || !IsWindowVisible(root) ||
        !GetWindowRect(root,&area) || known.left<area.left || known.right>area.right ||
        known.top<area.top || known.bottom>area.bottom || IsRectEmpty(&known)) return {};
    Element parent,found;
    ComPtr<IUIAutomationCondition> condition;
    ComPtr<IUIAutomationElementArray> items;
    VARIANT type{};
    type.vt=VT_I4;
    type.lVal=UIA_ButtonControlTypeId;
    int count=0;
    if (api->ElementFromHandle(root,&parent)!=S_OK || !parent ||
        api->CreatePropertyCondition(UIA_ControlTypePropertyId,type,&condition)!=S_OK || !condition ||
        parent->FindAll(TreeScope_Descendants,condition.Get(),&items)!=S_OK || !items ||
        items->get_Length(&count)!=S_OK || count<=0 || count>4096) return {};
    for (int i=0;i<count;++i) {
        Element item;
        RECT rect{};
        if (items->GetElement(i,&item)!=S_OK || !item ||
            item->get_CurrentBoundingRectangle(&rect)!=S_OK) return {};
        if (!EqualRect(&rect,&known)) continue;
        if (found || !eligible(item.Get(),shell,overflow,known)) return {};
        found=item;
    }
    return found;
}

inline bool dispatch(IUIAutomation* api,const Element& first,const Element& second,
                     DWORD shell,bool overflow,const RECT& known,int action) {
    BOOL same=FALSE;
    if (!first || !second || api->CompareElements(first.Get(),second.Get(),&same)!=S_OK || !same ||
        !eligible(second.Get(),shell,overflow,known)) return false;
    if (action==1) {
        ComPtr<IUIAutomationInvokePattern> invoke;
        return second->GetCurrentPatternAs(UIA_InvokePatternId,IID_PPV_ARGS(&invoke))==S_OK &&
            invoke && invoke->Invoke()==S_OK;
    }
    if (action==3) {
        ComPtr<IUIAutomationElement3> menu;
        return second.As(&menu)==S_OK && menu && menu->ShowContextMenu()==S_OK;
    }
    // Два вызова Invoke не эквивалентны двойному щелчку.
    return false;
}
}
