#ifndef slic3r_OpenPrintHQ_ProjectSettings_hpp_
#define slic3r_OpenPrintHQ_ProjectSettings_hpp_

// A project file can name a filament, process or printer and leave out its settings, as one does that a script or another
// program wrote. What it leaves out comes from the preset it names. Without this it came from the defaults in the code,
// which have no density, 200 °C at the nozzle and 2 mm³/s for every filament.

#include <set>
#include <string>
#include <vector>

#include "../Preset.hpp"

namespace Slic3r {

class PresetBundle;

namespace OpenPrintHQ {

// Which settings a project's file has itself. Everything else in its config is a default that was put under it.
struct ProjectSettings
{
    std::set<std::string> keys;

    bool has(const std::string& key) const { return keys.count(key) > 0; }
    // The file leaves out settings that no preset of this type goes without, so it counts on the preset it names. A file
    // that an older version saved lacks only the settings that came later.
    bool counts_on_preset(Preset::Type type) const;
};

// Notes what the file has. Call it before the defaults go under `project`. It also gives the file's filaments their
// number where it has none of the lists that say it: every filament after the first lost its name there.
ProjectSettings read_project_settings(DynamicPrintConfig& project);

struct MissingPreset
{
    Preset::Type type;
    size_t       filament; // counted from 0, for a filament
    std::string  name;     // empty when the file doesn't name one
};

// The presets that the project counts on and that are not here, in the order filaments, process, printer. `config` is the
// project over the defaults.
std::vector<MissingPreset> missing_presets(PresetBundle& bundle, const DynamicPrintConfig& config, const ProjectSettings& project);

// Puts the settings that the project leaves out into `config`, from the preset it names, or else from the one that
// inherits from. What the project has stays. `different_keys` are the keys that stay as they are in `config` when the
// project's preset is brought up to date with the system preset under it; `inherits` may get the name of that one.
void fill_from_preset(PresetCollection& presets, DynamicPrintConfig& config, const std::string& name, std::string& inherits,
                      const ProjectSettings& project, std::set<std::string>& different_keys);

}} // namespace Slic3r::OpenPrintHQ

#endif // slic3r_OpenPrintHQ_ProjectSettings_hpp_
