#ifndef slic3r_GUI_OpenPrintHQ_SupportInterface_hpp_
#define slic3r_GUI_OpenPrintHQ_SupportInterface_hpp_

#include <vector>

#include <wx/string.h>

#include "libslic3r/PrintConfig.hpp"

namespace Slic3r {

class ModelVolume;

namespace GUI {

// The settings the app suggests when a filament that lets go of the part is picked for the support interface.
// Filament slots count from 1, as in the settings; 0 is none.
namespace SupportInterface {

// The part filament to print the support base with: the one in `config` if a part uses it, else the one most of the parts'
// volume is made of. Never the interface's own or a mixed filament; 0 when that leaves none.
int part_filament(const std::vector<const ModelVolume*>& volumes, const DynamicPrintConfig& config, int interface_slot);

// `base` 0 leaves the support base out.
DynamicPrintConfig settings(int base, int interface_slot);

bool     already_set(const DynamicPrintConfig& config, const DynamicPrintConfig& wanted);
wxString question(int base, int interface_slot);

} // namespace SupportInterface

} // namespace GUI
} // namespace Slic3r

#endif
