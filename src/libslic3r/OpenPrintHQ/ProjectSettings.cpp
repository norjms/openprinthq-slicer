#include "ProjectSettings.hpp"

#include <algorithm>
#include <memory>

#include "../PresetBundle.hpp"

namespace Slic3r { namespace OpenPrintHQ {

// What says which preset it is and where it fits, no settings of it. The project keeps these in lists of its own.
static bool is_about_the_preset(const std::string& key)
{
    static const std::set<std::string> keys{"inherits", "print_settings_id", "filament_settings_id", "printer_settings_id",
                                            "compatible_printers", "compatible_printers_condition", "compatible_prints", "compatible_prints_condition"};
    return keys.count(key) > 0;
}

static const Preset* find(PresetCollection& presets, const std::string& name)
{
    const Preset* preset = name.empty() ? nullptr : presets.find_preset(name, false, true);
    return preset == nullptr || preset->is_default ? nullptr : preset;
}

bool ProjectSettings::counts_on_preset(Preset::Type type) const
{
    switch (type) {
    case Preset::TYPE_FILAMENT: return !has("filament_density") || !has("nozzle_temperature") || !has("filament_max_volumetric_speed");
    case Preset::TYPE_PRINT:    return !has("layer_height") || !has("outer_wall_speed");
    case Preset::TYPE_PRINTER:  return !has("machine_start_gcode") || !has("printable_height");
    default:                    return false;
    }
}

ProjectSettings read_project_settings(DynamicPrintConfig& project)
{
    ProjectSettings out;
    for (const std::string& key : project.keys())
        out.keys.insert(key);

    const auto*  names   = project.option<ConfigOptionStrings>("filament_settings_id");
    const auto*  colours = project.option<ConfigOptionStrings>("filament_colour");
    const size_t count   = colours ? colours->values.size() : names ? names->values.size() : 0;
    if (count > 0) {
        const FullPrintConfig& defaults = FullPrintConfig::defaults();
        // OrcaSlicer counts a project's filaments by their colors, and cuts the list of names to the number of diameters.
        if (!colours)
            project.set_key_value("filament_colour", new ConfigOptionStrings(count, defaults.filament_colour.get_at(0)));
        if (!out.has("filament_diameter"))
            project.set_key_value("filament_diameter", new ConfigOptionFloats(count, defaults.filament_diameter.get_at(0)));
    }
    return out;
}

std::vector<MissingPreset> missing_presets(PresetBundle& bundle, const DynamicPrintConfig& config, const ProjectSettings& project)
{
    std::vector<MissingPreset> out;
    if (Preset::printer_technology(config) != ptFFF)
        return out;

    auto entry = [&config](const char* key, size_t idx) {
        const auto* list = config.option<ConfigOptionStrings>(key);
        return list && idx < list->values.size() ? list->values[idx] : std::string();
    };
    auto look = [&](PresetCollection& presets, Preset::Type type, size_t filament, const std::string& name, const std::string& inherits) {
        if (project.counts_on_preset(type) && find(presets, name) == nullptr && find(presets, inherits) == nullptr)
            out.push_back({type, filament, name});
    };
    const auto*       colours = config.option<ConfigOptionStrings>("filament_colour");
    const size_t      count   = colours ? colours->values.size() : 0;
    const auto*       printer = config.option<ConfigOptionString>("printer_settings_id");
    const auto*       process = config.option<ConfigOptionString>("print_settings_id");
    const std::string printer_name = printer ? printer->value : std::string();
    for (size_t i = 0; i < count; ++i) {
        std::string name = entry("filament_settings_id", i), inherits = entry("inherits_group", i + 1);
        PresetBundle::convert_filament_preset_name(printer_name, inherits.empty() ? name : inherits);
        look(bundle.filaments, Preset::TYPE_FILAMENT, i, name, inherits);
    }
    look(bundle.prints, Preset::TYPE_PRINT, 0, process ? process->value : std::string(), entry("inherits_group", 0));
    look(bundle.printers, Preset::TYPE_PRINTER, 0, printer_name, entry("inherits_group", count + 1));
    return out;
}

// The file has `key` once, or once for each of fewer nozzle variants than the preset has: every variant gets it.
static void repeat_for_variants(DynamicPrintConfig& config, const std::string& key, size_t size)
{
    auto* values = dynamic_cast<ConfigOptionVectorBase*>(config.option(key));
    if (values == nullptr || values->empty() || values->size() >= size)
        return;
    const size_t                        had = values->size();
    const std::unique_ptr<ConfigOption> old(values->clone());
    values->resize(size);
    for (size_t i = had; i < size; ++i)
        values->set_at(old.get(), i, i % had);
}

void fill_from_preset(PresetCollection& presets, DynamicPrintConfig& config, const std::string& name, std::string& inherits,
                      const ProjectSettings& project, std::set<std::string>& different_keys)
{
    const Preset* named  = find(presets, name);
    const Preset* parent = find(presets, inherits);
    const Preset* from   = named ? named : parent;
    if (from == nullptr)
        return;

    const bool counts_on_it = project.counts_on_preset(presets.type());
    if (counts_on_it && inherits.empty() && !named->is_system && find(presets, named->inherits()) != nullptr) {
        inherits = named->inherits();
        parent   = find(presets, inherits);
    }
    // PresetCollection::load_external_preset takes every key that is not in different_keys from here.
    const Preset* base = parent ? parent : named->is_system ? named : nullptr;
    // A file without the list doesn't say what was changed. The app writes none when nothing was, so there its values give
    // way to the system preset's own; in a file that leaves out its settings the ones it has are there on purpose.
    const bool keep_what_it_has = counts_on_it && !project.has("different_settings_to_system");

    std::string            id_name, variant_name;
    std::set<std::string>* once_each  = nullptr;
    std::set<std::string>* twice_each = nullptr;
    Preset::get_extruder_names_and_keysets(presets.type(), id_name, variant_name, &once_each, &twice_each);
    const auto*  layout   = from->config.option<ConfigOptionStrings>(variant_name);
    const size_t variants = layout && !project.has(variant_name) ? layout->values.size() : 0;

    for (const std::string& key : from->config.keys()) {
        if (is_about_the_preset(key))
            continue;
        const bool has = project.has(key);
        if (!has)
            config.set_key_value(key, from->config.option(key)->clone());
        else if (variants > 0 && once_each->count(key) > 0)
            repeat_for_variants(config, key, variants);
        else if (variants > 0 && twice_each->count(key) > 0)
            repeat_for_variants(config, key, variants * 2);
        if (base == nullptr || (has && !keep_what_it_has))
            continue;
        const ConfigOption* value = config.option(key);
        const ConfigOption* under = base->config.option(key);
        if (value != nullptr && under != nullptr && *value != *under)
            different_keys.insert(key);
    }
}

}} // namespace Slic3r::OpenPrintHQ
