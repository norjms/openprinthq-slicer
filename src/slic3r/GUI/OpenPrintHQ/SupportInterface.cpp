#include "SupportInterface.hpp"

#include <cmath>
#include <map>
#include <utility>

#include "libslic3r/Model.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "slic3r/GUI/format.hpp"

namespace Slic3r::GUI::SupportInterface {

int part_filament(const std::vector<const ModelVolume*>& volumes, const DynamicPrintConfig& config, int interface_slot)
{
    const PresetBundle& bundle = *wxGetApp().preset_bundle;
    // A part can be made of a support material too; it comes last.
    using Weight = std::pair<bool, double>; // an ordinary filament, mm3 of the parts that are made of it
    std::map<int, Weight> weights;
    for (const ModelVolume* volume : volumes)
        for (const int slot : volume->get_extruders()) // painted ones too
            if (slot > 0 && slot <= int(bundle.filament_presets.size()) && slot != interface_slot && !bundle.is_mixed_filament(slot - 1)) {
                Weight& weight = weights.try_emplace(slot, !is_support_filament(slot - 1) && !is_soluble_filament(slot - 1), 0.).first->second;
                if (slot == volume->extruder_id())
                    weight.second += std::abs(volume->mesh().stats().volume) * volume->get_object()->instances.size();
            }
    if (const int now = config.opt_int("support_filament"); weights.count(now) > 0)
        return now;
    int most = 0;
    for (const auto& [slot, weight] : weights)
        if (most == 0 || weight > weights[most])
            most = slot;
    return most;
}

DynamicPrintConfig settings(int base, int interface_slot)
{
    DynamicPrintConfig wanted;
    wanted.set_key_value("enable_support", new ConfigOptionBool(true));
    wanted.set_key_value("support_type", new ConfigOptionEnum<SupportType>(stNormalAuto));
    wanted.set_key_value("support_style", new ConfigOptionEnum<SupportMaterialStyle>(smsSnug));
    if (base > 0)
        wanted.set_key_value("support_filament", new ConfigOptionInt(base));
    wanted.set_key_value("support_interface_filament", new ConfigOptionInt(interface_slot));
    wanted.set_key_value("support_top_z_distance", new ConfigOptionFloat(0));
    wanted.set_key_value("support_interface_top_layers", new ConfigOptionInt(3));
    wanted.set_key_value("support_interface_spacing", new ConfigOptionFloat(0));
    wanted.set_key_value("support_interface_pattern", new ConfigOptionEnum<SupportMaterialInterfacePattern>(smipConcentric));
    wanted.set_key_value("support_ironing", new ConfigOptionBool(false));
    return wanted;
}

bool already_set(const DynamicPrintConfig& config, const DynamicPrintConfig& wanted)
{
    for (const std::string& key : wanted.keys())
        if (const ConfigOption* now = config.option(key); now == nullptr || *now != *wanted.option(key))
            return false;
    return true;
}

static wxString filament(int slot)
{
    std::string type;
    PresetBundle& bundle = *wxGetApp().preset_bundle;
    if (const Preset* preset = bundle.filaments.find_preset(bundle.filament_presets[slot - 1]); preset != nullptr)
        if (const auto* types = preset->config.option<ConfigOptionStrings>("filament_type"); types != nullptr && !types->values.empty())
            type = types->values.front();
    return type.empty() ? format_wxstr(_L("Filament %1%"), slot) : format_wxstr(_L("Filament %1% (%2%)"), slot, type);
}

wxString question(int base, int interface_slot)
{
    const auto line = [](const wxString& name, const wxString& value) { return "\n" + name + ": " + value; };
    wxString   text = _L("With this filament for the support interface, we recommend the following settings:") + "\n";
    text += line(_L("Enable support"), _L("On"));
    text += line(_L("Type"), _L("Normal (auto)"));
    text += line(_L("Style"), _L("Snug"));
    if (base > 0)
        text += line(_L("Support/raft base"), filament(base));
    text += line(_L("Support/raft interface"), filament(interface_slot));
    text += line(_L("Top Z distance"), _L("0 mm"));
    text += line(_L("Top interface layers"), "3");
    text += line(_L("Top interface spacing"), _L("0 mm (solid)"));
    text += line(_L("Interface pattern"), _L("Concentric"));
    text += line(_L("Ironing Support Interface"), _L("Off"));
    return text + "\n\n" + _L("Change these settings automatically?\nYes - Change these settings automatically.\nNo  - Do not change these settings for me.");
}

} // namespace Slic3r::GUI::SupportInterface
