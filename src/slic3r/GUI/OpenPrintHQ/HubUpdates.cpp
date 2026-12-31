#include "HubUpdates.hpp"

#include <boost/log/trivial.hpp>

#include "OpenWork.hpp"
#include "libslic3r_version.h"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "slic3r/GUI/NotificationManager.hpp"
#include "slic3r/GUI/Plater.hpp"

namespace Slic3r { namespace GUI { namespace HubUpdates {

bool bring_back()
{
    const auto back = OpenWork::bring_back();
    if (!back)
        return false;
    NotificationManager& notes = *wxGetApp().plater()->get_notification_manager();
    if (!back->failed.empty()) {
        const wxString folder = from_u8(back->failed);
        notes.push_notification(NotificationType::CustomNotification, NotificationManager::NotificationLevel::WarningNotificationLevel,
                                _u8L("What you had open before the restart did not open again. A copy of it is kept on this computer.") + "\n",
                                _u8L("Show the copy"), [folder](wxEvtHandler*) {
                                    desktop_open_any_folder(into_u8(folder));
                                    return false;
                                });
        return false;
    }
    if (back->project)
        notes.push_notification(NotificationType::CustomNotification, NotificationManager::NotificationLevel::RegularNotificationLevel,
                                back->unsaved ? _u8L("Your unsaved project is back as you left it. Slice it again before you print.") :
                                                _u8L("Your project is back as you left it. Slice it again before you print."));
    return true;
}

}}} // namespace Slic3r::GUI::HubUpdates
