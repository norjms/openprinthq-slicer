#ifndef slic3r_GUI_OpenPrintHQ_HubFiles_hpp_
#define slic3r_GUI_OpenPrintHQ_HubFiles_hpp_

#include <string>

#include <boost/filesystem/path.hpp>
#include <nlohmann/json.hpp>
#include <wx/arrstr.h>
#include <wx/string.h>

class wxWindow;

// Files that live on the hub. One that is open here is a file in <data folder>/hub, with a note beside it that says
// which project and version it is ("<file>.hub.json"), so the slicer loads and saves it as any other file and the hub
// gets it after each save.
namespace Slic3r { namespace GUI { namespace HubFiles {

enum class Asked { NotAsked, Cancelled, Given };

// Whether opening and saving ask "the hub or this computer": signed in to a hub that keeps projects for this app.
bool offered();

// The three questions. NotAsked: there is no hub to ask about, or the person took this computer, so the usual file
// window follows.
Asked ask_open(wxWindow* parent, wxString& file);
Asked ask_add(wxWindow* parent, wxArrayString& files);
Asked ask_save(wxWindow* parent, const wxString& name, wxString& file);

// What the hub's note beside `file` says, or null for a file of this computer.
nlohmann::json note(const wxString& file);
// The place in the data folder for a hub file, its note written; an existing one is overwritten.
boost::filesystem::path place(const nlohmann::json& note, const std::string& name);

// After `file` was saved here: sends it to the hub when it is one of the hub's. The person goes on working meanwhile.
void saved(const wxString& file);
// Sends what was saved while the hub was away.
void send_waiting();

}}} // namespace Slic3r::GUI::HubFiles

#endif
