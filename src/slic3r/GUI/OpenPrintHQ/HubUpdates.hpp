#ifndef slic3r_GUI_OpenPrintHQ_HubUpdates_hpp_
#define slic3r_GUI_OpenPrintHQ_HubUpdates_hpp_

#include <functional>
#include <string>

#include <nlohmann/json.hpp>

class wxBoxSizer;
class wxWindow;

namespace Slic3r { struct UpdateHandoff; }

// New versions of the app: when it looks for one, when it installs it, and what it says about it. With "Update by itself"
// on, it looks about every hour and installs once nobody has used the app for a while: what is open is kept, the app
// restarts, and it is open again (OpenWork). With it off, it looks at the start and asks. UI thread.
namespace Slic3r { namespace GUI { namespace HubUpdates {

// The settings, in the app's own section of its configuration.
constexpr const char* BY_ITSELF = "update_by_itself"; // "true", "false", and empty until somebody has answered
constexpr const char* BRANCH    = "update_branch";    // branch_key()

// At the start: what was open before an update restarted the app is opened again. False when nothing waited or it didn't
// open.
bool bring_back();
// Once the main window is there: says what became of an update, asks the question on a computer that hasn't answered it,
// and looks for a new version.
void start();
// Looks now. `by_user`: somebody asked, so the answer is shown even when there is nothing new.
void look(bool by_user);
// The block in Preferences: the two settings, this version and "Look now".
wxBoxSizer* settings(wxWindow* parent, int margin);
// A setting was changed.
void settings_changed();
// "Last looked at 7:05 AM. No newer beta."
std::string last_look();
// Calls `changed` whenever last_look() has changed, for as long as `window` is there.
void watch(wxWindow* window, std::function<void()> changed);
// For the tests: installs what is ready without waiting for the app to be idle. False with the reason in `error`.
bool install_now(std::string& error);
// For the tests: new filament and printer settings that wait go in now. False when none wait or a preset has unsaved changes.
bool install_settings();
// Windows: what the helper needs to put this version back when the new one does not start.
void way_back(UpdateHandoff& handoff);
// For the tests: where things stand.
nlohmann::json state();

// An assistant works in the app, which counts as somebody using it. From any thread.
void used();

// True while the app installs a version with nobody there. No window may open then: a message goes to the log instead.
bool nobody_is_there();

}}} // namespace Slic3r::GUI::HubUpdates

#endif
