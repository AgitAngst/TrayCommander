#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.UI.Notifications.Management.h>
#include <chrono>
#pragma comment(lib,"windowsapp.lib")

// Выполняется только в отдельном потоке. Не запрашиваем новых разрешений.
extern "C" bool tray_notifications(void* ctx,void (*emit)(void*,const wchar_t*,unsigned,unsigned)) noexcept {
    using namespace winrt;
    using namespace Windows::UI::Notifications;
    using namespace Windows::UI::Notifications::Management;
    try {
        init_apartment();
        struct Apartment {~Apartment(){uninit_apartment();}} cleanup;
        auto listener=UserNotificationListener::Current();
        if (listener.GetAccessStatus()!=UserNotificationListenerAccessStatus::Allowed) return false;
        auto request=listener.GetNotificationsAsync(NotificationKinds::Toast);
        if (request.wait_for(std::chrono::seconds(3))!=Windows::Foundation::AsyncStatus::Completed) {
            request.Cancel();
            return false;
        }
        for (auto const& item:request.GetResults()) {
            auto app=item.AppInfo();
            if (!app) continue;
            auto name=app.AppUserModelId();
            emit(ctx,name.c_str(),name.size(),item.Id());
        }
        return listener.GetAccessStatus()==UserNotificationListenerAccessStatus::Allowed;
    } catch (...) {return false;}
}
