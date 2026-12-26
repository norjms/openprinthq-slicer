#ifndef slic3r_OpenPrintHQ_FilamentBrands_hpp_
#define slic3r_OpenPrintHQ_FilamentBrands_hpp_

#include <string>

namespace Slic3r::OpenPrintHQ {

// The name on the spool, where the presets' filament_vendor has the company's. The presets keep theirs: filament ids are made from it.
inline std::string filament_brand(const std::string& vendor) { return vendor == "Prusa Polymers" ? "Prusament" : vendor; }

} // namespace Slic3r::OpenPrintHQ

#endif
