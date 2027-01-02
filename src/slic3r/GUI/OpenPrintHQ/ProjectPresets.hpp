#ifndef slic3r_GUI_OpenPrintHQ_ProjectPresets_hpp_
#define slic3r_GUI_OpenPrintHQ_ProjectPresets_hpp_

#include <vector>

#include "libslic3r/OpenPrintHQ/ProjectSettings.hpp"

class wxWindow;

namespace Slic3r::GUI::ProjectPresets {

// Says which filaments, process or printer a project counts on that this computer doesn't have: a window, and a warning
// that stays over the plate. `silent` leaves the window out.
void warn_about_missing(wxWindow* parent, const std::vector<OpenPrintHQ::MissingPreset>& missing, bool silent);

} // namespace Slic3r::GUI::ProjectPresets

#endif
