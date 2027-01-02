#ifndef slic3r_GUI_OpenPrintHQ_HubSettings_hpp_
#define slic3r_GUI_OpenPrintHQ_HubSettings_hpp_

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "libslic3r/Semver.hpp"

// New filament and printer settings without a new version of the app (libslic3r/OpenPrintHQ/Settings.hpp). This fetches them
// and checks that they are ours, whole and readable. From there on they go OrcaSlicer's own way: they wait in ota/profiles,
// and PresetUpdater puts them in.
namespace Slic3r { namespace GUI { namespace HubSettings {

// What the fetching has to know, read on the UI thread.
struct Ask
{
    std::string                   url;  // of the list
    std::map<std::string, Semver> have; // the vendors in use on this computer, and the version of each
};
Ask ask();

struct Waiting
{
    std::vector<std::string> vendors; // newer settings of these are in ota/profiles
    std::string              news;
};
// On a thread of its own. Nothing new, no network or a file that isn't right: no vendors, and the log says which.
Waiting fetch(const Ask& ask, const std::function<bool()>& stop);

}}} // namespace Slic3r::GUI::HubSettings

#endif
