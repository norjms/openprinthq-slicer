#ifndef slic3r_OpenPrintHQ_HubVendor_hpp_
#define slic3r_OpenPrintHQ_HubVendor_hpp_

#include <string>
#include <vector>

#include <boost/filesystem/path.hpp>
#include <nlohmann/json.hpp>

namespace Slic3r { namespace OpenPrintHQ {

// The filaments of the hub's Filament page, kept among the slicer's system profiles as a vendor of their own:
// <system>/OpenPrintHQ.json and <system>/OpenPrintHQ/filament/*.json.
constexpr const char* HUB_VENDOR = "OpenPrintHQ";

// The version of the vendor in `system`, or empty where there is none that can be read.
std::string hub_vendor_version(const boost::filesystem::path& system);

// Writes what the hub answered, {version, index, files: [{sub_path, profile}]}, in place of the vendor in `system`, and
// removes the vendor where the hub has no filaments. `names`: the presets it holds afterwards. False, with `error` and
// the old vendor as it was, for an answer that is not a vendor of filaments or cannot be written.
bool write_hub_vendor(const boost::filesystem::path& system, const nlohmann::json& answer, std::vector<std::string>& names, std::string& error);

// Puts the presets `names` of the vendor in `system` back into the hub's answer, which has them no more: a plate or a
// preset of the person's own still uses them.
void keep_in_hub_vendor(const boost::filesystem::path& system, const std::vector<std::string>& names, nlohmann::json& answer);

}} // namespace Slic3r::OpenPrintHQ

#endif
