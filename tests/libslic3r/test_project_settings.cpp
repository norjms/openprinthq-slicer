#include <catch2/catch_all.hpp>

#include <functional>
#include <string>
#include <vector>

#include "libslic3r/OpenPrintHQ/ProjectSettings.hpp"
#include "libslic3r/PresetBundle.hpp"

using namespace Slic3r;
using OpenPrintHQ::MissingPreset;

namespace {

const std::vector<std::string> Variants{"Direct Drive Standard", "Direct Drive High Flow", "Direct Drive TPU High Flow"};

Preset& add(PresetCollection& presets, const std::string& name, bool system, const std::string& inherits, const std::function<void(DynamicPrintConfig&)>& change)
{
    const Preset*      parent = inherits.empty() ? nullptr : presets.find_preset(inherits, false, true);
    DynamicPrintConfig config(parent ? parent->config : presets.default_preset().config);
    config.option<ConfigOptionString>("inherits", true)->value = inherits;
    change(config);
    Preset& preset   = presets.load_preset(std::string(), name, config, false);
    preset.is_system = system;
    return preset;
}

// A printer, a process and filaments as they are after a start: ASA is the system's, My ASA a person's own version of it.
void fill(PresetBundle& bundle)
{
    add(bundle.printers, "Maker H3C", true, "", [](DynamicPrintConfig& c) {
        c.opt_string("machine_start_gcode")            = "G28 ; maker";
        c.option<ConfigOptionFloat>("printable_height")->value = 325;
    });
    add(bundle.printers, "Workshop H3C", false, "Maker H3C", [](DynamicPrintConfig& c) { c.opt_string("machine_start_gcode") = "G28 ; workshop"; });
    add(bundle.prints, "0.20 Standard", true, "", [](DynamicPrintConfig& c) { c.option<ConfigOptionInt>("wall_loops")->value = 3; });
    add(bundle.prints, "0.20 Strong", false, "0.20 Standard", [](DynamicPrintConfig& c) { c.option<ConfigOptionInt>("wall_loops")->value = 6; });
    add(bundle.filaments, "ASA", true, "", [](DynamicPrintConfig& c) {
        c.option<ConfigOptionStrings>("filament_extruder_variant")->values = Variants;
        c.option<ConfigOptionFloats>("filament_density")->values           = {1.04};
        c.option<ConfigOptionStrings>("filament_type")->values             = {"ASA"};
        c.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values = {12, 18, 12};
        c.option<ConfigOptionInts>("nozzle_temperature")->values           = {260, 265, 260};
        c.option<ConfigOptionInts>("hot_plate_temp")->values               = {90};
    });
    add(bundle.filaments, "My ASA", false, "ASA", [](DynamicPrintConfig& c) { c.option<ConfigOptionInts>("nozzle_temperature")->values = {250, 255, 250}; });
}

// What a file has that a script wrote: names and colors, no settings.
DynamicPrintConfig named(std::vector<std::string> filaments, const std::string& process = "0.20 Standard", const std::string& printer = "Maker H3C")
{
    DynamicPrintConfig file;
    file.set_key_value("filament_colour", new ConfigOptionStrings(filaments.size(), "#212121"));
    file.set_key_value("filament_settings_id", new ConfigOptionStrings(std::move(filaments)));
    file.set_key_value("print_settings_id", new ConfigOptionString(process));
    file.set_key_value("printer_settings_id", new ConfigOptionString(printer));
    return file;
}

// Opens a file as Plater does.
std::vector<MissingPreset> open(PresetBundle& bundle, DynamicPrintConfig file, bool as_before = false)
{
    const auto         project = OpenPrintHQ::read_project_settings(file);
    DynamicPrintConfig config;
    config.apply(static_cast<const ConfigBase&>(FullPrintConfig::defaults()));
    config += std::move(file);
    Preset::normalize(config);
    auto missing = OpenPrintHQ::missing_presets(bundle, config, project);
    bundle.load_config_model("project.3mf", std::move(config), Semver(), nullptr, as_before ? nullptr : &project);
    return missing;
}

const DynamicPrintConfig& filament(PresetBundle& bundle, size_t slot)
{
    const std::string& name = bundle.filament_presets.at(slot);
    if (bundle.filaments.get_edited_preset().name == name)
        return bundle.filaments.get_edited_preset().config;
    const Preset* preset = bundle.filaments.find_preset(name, false, true);
    REQUIRE(preset != nullptr);
    return preset->config;
}
std::string text(const DynamicPrintConfig& config, const std::string& key) { return config.opt_serialize(key); }

} // namespace

TEST_CASE("A project that only names its filaments opens with their settings", "[ProjectSettings]")
{
    PresetBundle bundle;
    fill(bundle);
    const size_t presets = bundle.filaments.size();

    const auto names = GENERATE(std::vector<std::string>{"ASA"}, std::vector<std::string>{"ASA", "ASA"}, std::vector<std::string>{"ASA", "My ASA", "ASA"},
                                std::vector<std::string>{"My ASA", "ASA"}, std::vector<std::string>{"My ASA"});
    CAPTURE(names);
    CHECK(open(bundle, named(names)).empty());

    // No copy of a preset is made, and none counts as changed.
    CHECK(bundle.filament_presets == names);
    CHECK(bundle.filaments.size() == presets);
    CHECK_FALSE(bundle.filaments.get_edited_preset().is_dirty);
    for (size_t i = 0; i < names.size(); ++i) {
        CAPTURE(i);
        const DynamicPrintConfig& config = filament(bundle, i);
        CHECK(text(config, "filament_density") == "1.04");
        CHECK(text(config, "filament_max_volumetric_speed") == "12,18,12");
        CHECK(text(config, "hot_plate_temp") == "90");
        CHECK(text(config, "nozzle_temperature") == (names[i] == "ASA" ? "260,265,260" : "250,255,250"));
    }
    CHECK(bundle.project_config.option<ConfigOptionStrings>("filament_colour")->values.size() == names.size());
}

TEST_CASE("A project without colors keeps every filament it names", "[ProjectSettings]")
{
    PresetBundle bundle;
    fill(bundle);
    DynamicPrintConfig file = named({"ASA", "My ASA"});
    file.erase("filament_colour");
    CHECK(open(bundle, std::move(file)).empty());
    CHECK(bundle.filament_presets == std::vector<std::string>{"ASA", "My ASA"});
}

TEST_CASE("What a project has of a filament's settings stays, the rest comes from the filament", "[ProjectSettings]")
{
    PresetBundle bundle;
    fill(bundle);
    const std::string second = GENERATE("ASA", "My ASA");
    CAPTURE(second);
    DynamicPrintConfig file = named({"ASA", second});
    SECTION("one value for each filament goes to all its nozzle variants")
    {
        file.set_key_value("nozzle_temperature", new ConfigOptionInts({245, 248}));
        CHECK(open(bundle, std::move(file)).empty());
        REQUIRE(bundle.filament_presets.size() == 2);
        CHECK(text(filament(bundle, 0), "nozzle_temperature") == "245,245,245");
        CHECK(text(filament(bundle, 1), "nozzle_temperature") == "248,248,248");
    }
    SECTION("a value that has no variants")
    {
        file.set_key_value("filament_density", new ConfigOptionFloats({1.04, 1.1}));
        CHECK(open(bundle, std::move(file)).empty());
        REQUIRE(bundle.filament_presets.size() == 2);
        CHECK(text(filament(bundle, 0), "filament_density") == "1.04");
        CHECK(text(filament(bundle, 1), "filament_density") == "1.1");
        CHECK(text(filament(bundle, 1), "nozzle_temperature") == (second == "ASA" ? "260,265,260" : "250,255,250"));
    }
    CHECK(text(filament(bundle, 1), "filament_max_volumetric_speed") == "12,18,12");
}

TEST_CASE("A project that only names its process and printer opens with their settings", "[ProjectSettings]")
{
    PresetBundle bundle;
    fill(bundle);
    const bool own = GENERATE(false, true);
    CAPTURE(own);
    CHECK(open(bundle, named({"ASA", "ASA"}, own ? "0.20 Strong" : "0.20 Standard", own ? "Workshop H3C" : "Maker H3C")).empty());
    CHECK(bundle.prints.get_edited_preset().name == (own ? "0.20 Strong" : "0.20 Standard"));
    CHECK(bundle.prints.get_edited_preset().config.opt_int("wall_loops") == (own ? 6 : 3));
    CHECK_FALSE(bundle.prints.get_edited_preset().is_dirty);
    CHECK(bundle.printers.get_edited_preset().name == (own ? "Workshop H3C" : "Maker H3C"));
    CHECK(bundle.printers.get_edited_preset().config.opt_string("machine_start_gcode") == (own ? "G28 ; workshop" : "G28 ; maker"));
    CHECK(bundle.printers.get_edited_preset().config.opt_float("printable_height") == 325);
    CHECK_FALSE(bundle.printers.get_edited_preset().is_dirty);
}

TEST_CASE("A process setting that a project has stays over the named process", "[ProjectSettings]")
{
    PresetBundle bundle;
    fill(bundle);
    const std::string process = GENERATE("0.20 Standard", "0.20 Strong");
    CAPTURE(process);
    DynamicPrintConfig file = named({"ASA"}, process);
    file.set_key_value("layer_height", new ConfigOptionFloat(0.12));
    CHECK(open(bundle, std::move(file)).empty());
    CHECK(bundle.prints.get_edited_preset().name == process);
    CHECK(bundle.prints.get_edited_preset().config.opt_float("layer_height") == 0.12);
    CHECK(bundle.prints.get_edited_preset().config.opt_int("wall_loops") == (process == "0.20 Strong" ? 6 : 3));
}

TEST_CASE("A project that counts on presets that are not here says which", "[ProjectSettings]")
{
    PresetBundle bundle;
    fill(bundle);
    SECTION("a filament")
    {
        const auto missing = open(bundle, named({"ASA", "Their ASA", ""}));
        REQUIRE(missing.size() == 2);
        CHECK(missing[0].type == Preset::TYPE_FILAMENT);
        CHECK(missing[0].filament == 1);
        CHECK(missing[0].name == "Their ASA");
        CHECK(missing[1].filament == 2);
        CHECK(missing[1].name.empty());
        CHECK(bundle.filament_presets.front() == "ASA");
        CHECK(text(filament(bundle, 0), "filament_density") == "1.04");
    }
    SECTION("the process and the printer")
    {
        const auto missing = open(bundle, named({"ASA"}, "Their process", "Their printer"));
        REQUIRE(missing.size() == 2);
        CHECK(missing[0].type == Preset::TYPE_PRINT);
        CHECK(missing[1].type == Preset::TYPE_PRINTER);
        CHECK(missing[1].name == "Their printer");
    }
    SECTION("not one whose system preset is here")
    {
        DynamicPrintConfig file = named({"ASA", "Their ASA"});
        file.set_key_value("inherits_group", new ConfigOptionStrings({"", "", "ASA", ""}));
        CHECK(open(bundle, std::move(file)).empty());
        CHECK(text(filament(bundle, 1), "nozzle_temperature") == "260,265,260");
        CHECK(text(filament(bundle, 1), "filament_density") == "1.04");
    }
    SECTION("not one whose settings the project has")
    {
        DynamicPrintConfig file = named({"Their ASA"});
        file.set_key_value("filament_density", new ConfigOptionFloats({1.07}));
        file.set_key_value("nozzle_temperature", new ConfigOptionInts({255}));
        file.set_key_value("filament_max_volumetric_speed", new ConfigOptionFloats({9}));
        CHECK(open(bundle, std::move(file)).empty());
        CHECK(text(filament(bundle, 0), "filament_density") == "1.07");
    }
}

TEST_CASE("A project with all its settings opens as it did", "[ProjectSettings]")
{
    const bool listed = GENERATE(false, true); // what was changed
    const auto names  = GENERATE(std::vector<std::string>{"ASA"}, std::vector<std::string>{"ASA", "ASA"});
    CAPTURE(listed, names);
    std::vector<std::string> opened[2];
    for (const bool as_before : {true, false}) {
        PresetBundle bundle;
        fill(bundle);
        DynamicPrintConfig file;
        file.apply(static_cast<const ConfigBase&>(FullPrintConfig::defaults()));
        file.apply(bundle.printers.find_preset("Maker H3C", false, true)->config);
        file.apply(bundle.prints.find_preset("0.20 Standard", false, true)->config);
        file.apply(bundle.filaments.find_preset("ASA", false, true)->config);
        file += named(names);
        // As the app saves them: every filament's variants one after the other.
        std::vector<std::string> variants;
        std::vector<int>         of, temperatures;
        std::vector<double>      flows;
        for (size_t i = 0; i < names.size(); ++i)
            for (size_t v = 0; v < Variants.size(); ++v) {
                variants.push_back(Variants[v]);
                of.push_back(int(i) + 1);
                temperatures.push_back(listed ? 240 + int(i) : v == 1 ? 265 : 260);
                flows.push_back(v == 1 ? 18 : 12);
            }
        file.set_key_value("filament_extruder_variant", new ConfigOptionStrings(variants));
        file.set_key_value("filament_self_index", new ConfigOptionInts(of));
        file.set_key_value("nozzle_temperature", new ConfigOptionInts(temperatures));
        file.set_key_value("filament_max_volumetric_speed", new ConfigOptionFloats(flows));
        file.set_key_value("filament_diameter", new ConfigOptionFloats(names.size(), 1.75));
        file.erase("inherits_group");
        file.erase("different_settings_to_system");
        if (listed) {
            std::vector<std::string> changed(names.size() + 2);
            for (size_t i = 0; i < names.size(); ++i)
                changed[i + 1] = "nozzle_temperature";
            file.set_key_value("different_settings_to_system", new ConfigOptionStrings(changed));
            file.set_key_value("inherits_group", new ConfigOptionStrings(names.size() + 2, ""));
        }
        CHECK(open(bundle, std::move(file), as_before).empty());
        std::vector<std::string>& out = opened[as_before ? 0 : 1];
        for (size_t i = 0; i < names.size(); ++i) {
            out.push_back(bundle.filament_presets.at(i));
            for (const std::string& key : filament(bundle, i).keys())
                out.push_back(key + "=" + text(filament(bundle, i), key));
        }
        for (const std::string& key : bundle.prints.get_edited_preset().config.keys())
            out.push_back(key + "=" + text(bundle.prints.get_edited_preset().config, key));
        for (const std::string& key : bundle.printers.get_edited_preset().config.keys())
            out.push_back(key + "=" + text(bundle.printers.get_edited_preset().config, key));
        CHECK(text(filament(bundle, names.size() - 1), "nozzle_temperature") == (listed ? (names.size() == 1 ? "240,240,240" : "241,241,241") : "260,265,260"));
    }
    CHECK(opened[0] == opened[1]);
}
