#include <catch2/catch_all.hpp>

#include <boost/filesystem.hpp>

#include "libslic3r/BuildPlates.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/Utils.hpp"

using namespace Slic3r;

namespace {

DynamicPrintConfig config_for(const std::string& plate, BedType type, const std::vector<std::string>& filaments, int bed)
{
    set_resources_dir(std::string(TEST_DATA_DIR) + "/../../resources");
    DynamicPrintConfig config = DynamicPrintConfig::full_print_config();
    config.set_key_value("build_plate", new ConfigOptionString(plate));
    config.set_key_value("curr_bed_type", new ConfigOptionEnum<BedType>(type));
    config.set_key_value("filament_type", new ConfigOptionStrings(filaments));
    config.set_key_value("filament_settings_id", new ConfigOptionStrings(filaments));
    for (const char* key : {"hot_plate_temp", "hot_plate_temp_initial_layer", "textured_plate_temp", "textured_plate_temp_initial_layer"})
        config.set_key_value(key, new ConfigOptionInts(std::vector<int>(filaments.size(), bed)));
    return config;
}

std::vector<int> beds(DynamicPrintConfig config, const char* key)
{
    BuildPlates::apply(config);
    return config.option<ConfigOptionInts>(key)->values;
}

} // namespace

TEST_CASE("A maker's bed temperatures take the place of the filament's own", "[BuildPlates]")
{
    // Inside the range the filament's own stays, outside it the nearest end is taken.
    CHECK(beds(config_for("darkmoon-cfx", btPEI, {"PLA", "PETG-CF", "PA6-CF"}, 62), "hot_plate_temp") == std::vector<int>{62, 75, 100});
    CHECK(beds(config_for("darkmoon-cfx", btPEI, {"PLA"}, 55), "hot_plate_temp_initial_layer") == std::vector<int>{60});
    // The type it prints as gets them, whatever type the maker names.
    CHECK(beds(config_for("darkmoon-cfx", btEP, {"PLA"}, 55), "eng_plate_temp") == std::vector<int>{60});
    // Low temperature plates take the middle; what the maker leaves to the filament keeps its own.
    CHECK(beds(config_for("biqu-cryogrip-pro-glacier", btPEI, {"PLA", "ABS"}, 90), "hot_plate_temp") == std::vector<int>{50, 90});
    // No heat isn't 0, which says that a filament doesn't suit the plate.
    CHECK(beds(config_for("darkmoon-lux", btPEI, {"TPU"}, 35), "hot_plate_temp") == std::vector<int>{25});
    // Nothing recommended, and no other maker's plate.
    CHECK(beds(config_for("biqu-sss", btPEI, {"PLA"}, 55), "hot_plate_temp") == std::vector<int>{55});
    CHECK(beds(config_for("", btPEI, {"PLA"}, 55), "hot_plate_temp") == std::vector<int>{55});
}

TEST_CASE("A plate of a project can have a plate type of its own", "[BuildPlates]")
{
    DynamicPrintConfig project = config_for("darkmoon-cfx", btEP, {"PLA"}, 55), plate;
    project.set_key_value("eng_plate_temp", new ConfigOptionInts{57});
    DynamicPrintConfig config = project;
    BuildPlates::apply(config, plate); // nothing of its own: the project's maker's plate
    CHECK(config.option<ConfigOptionInts>("eng_plate_temp")->values == std::vector<int>{60});
    config = project;
    plate.set_key_value("curr_bed_type", new ConfigOptionEnum<BedType>(btEP)); // a plain engineering plate
    BuildPlates::apply(config, plate);
    CHECK(config.option<ConfigOptionInts>("eng_plate_temp")->values == std::vector<int>{57});
}

TEST_CASE("A plate warns about what its maker rules out", "[BuildPlates]")
{
    CHECK(BuildPlates::warnings(config_for("darkmoon-ice", btPCT, {"PLA", "TPU", "ASA"}, 60), {0, 1, 2}).size() == 2);
    CHECK(BuildPlates::warnings(config_for("darkmoon-ice", btPCT, {"PLA", "TPU"}, 60), {0}).empty());
    CHECK(BuildPlates::warnings(config_for("darkmoon-lux", btPEI, {"PETG"}, 70), {0}).size() == 1); // glue
}

TEST_CASE("Every plate in the list can be read and used", "[BuildPlates]")
{
    config_for("", btPEI, {"PLA"}, 55);
    CHECK(BuildPlates::all().size() == 17);
    for (const BuildPlates::Plate& plate : BuildPlates::all()) {
        INFO(plate.id);
        CHECK(plate.type > btDefault);
        CHECK((!plate.has_numbers() || !plate.page.empty()));
        for (const auto& [filament, advice] : plate.filaments)
            CHECK((advice.bed != BuildPlates::Advice::Bed::Range || (advice.low > 0 && advice.low <= advice.high && advice.high <= 120)));
    }
    CHECK(BuildPlates::printed_as(*BuildPlates::find("darkmoon-satin"), 256) == btPTE);
    CHECK(BuildPlates::printed_as(*BuildPlates::find("darkmoon-satin"), 350) == btPEI);
    CHECK(BuildPlates::printed_as(*BuildPlates::find("darkmoon-cfx"), 350, {"Smooth PEI Plate / High Temp Plate"}) == btEP);
}

namespace {

DynamicPrintConfig with_own(DynamicPrintConfig config, const std::vector<std::string>& texts)
{
    config.set_key_value("build_plate_temp", new ConfigOptionStrings(texts));
    return config;
}

std::string line(const std::string& plate, const std::string& type, int bed, const std::string& own = {})
{
    const DynamicPrintConfig config = with_own(config_for(plate, btPEI, {type}, bed), {own});
    return BuildPlates::source(*BuildPlates::find(plate), config, 0);
}

} // namespace

TEST_CASE("A person's own bed temperature for a plate counts before its maker's", "[BuildPlates]")
{
    const DynamicPrintConfig config = config_for("darkmoon-cfx", btPEI, {"PLA", "PETG", "PLA"}, 55);
    CHECK(beds(with_own(config, {"darkmoon-cfx=70/68", "", ""}), "hot_plate_temp") == std::vector<int>{68, 75, 60});
    CHECK(beds(with_own(config, {"darkmoon-cfx=70/68", "", ""}), "hot_plate_temp_initial_layer") == std::vector<int>{70, 75, 60});
    // One side alone leaves the other to the maker.
    CHECK(beds(with_own(config, {"", "darkmoon-cfx=/82", ""}), "hot_plate_temp") == std::vector<int>{60, 82, 60});
    CHECK(beds(with_own(config, {"", "darkmoon-cfx=/82", ""}), "hot_plate_temp_initial_layer") == std::vector<int>{60, 75, 60});
    // Another plate's numbers, and a filament that has no entry, which isn't to take the first one's.
    CHECK(beds(with_own(config, {"darkmoon-lux=70/68", "", ""}), "hot_plate_temp") == std::vector<int>{60, 75, 60});
    CHECK(beds(with_own(config, {"darkmoon-cfx=70/68"}), "hot_plate_temp") == std::vector<int>{68, 75, 60});
    // Also where the maker gives nothing, and never for the printer's own plates.
    CHECK(beds(with_own(config_for("biqu-sss", btPEI, {"PA11-CF"}, 90), {"biqu-sss=95/110"}), "hot_plate_temp") == std::vector<int>{110});
    CHECK(beds(with_own(config_for("", btPEI, {"PLA"}, 55), {"darkmoon-cfx=70/68"}), "hot_plate_temp") == std::vector<int>{55});
}

TEST_CASE("The text that keeps a person's bed temperatures", "[BuildPlates]")
{
    const std::string text = "a-plate-of-later=/40,biqu-sss=95/,darkmoon-cfx=70/68";
    CHECK(BuildPlates::write_tuned(BuildPlates::read_tuned(text)) == text);
    CHECK(BuildPlates::read_tuned("").empty());
    CHECK(BuildPlates::write_tuned(BuildPlates::read_tuned(" biqu-sss = 95 / 100 , nonsense, =1/2, x=/, y=-5/a, z=900/1")) == "biqu-sss=95/100,z=300/1");
    config_for("", btPEI, {"PLA"}, 55);
    CHECK(BuildPlates::describe_tuned("biqu-sss=95/,darkmoon-cfx=70/68") == "BIQU SSS Super Spring Steel: first layer 95 °C\nDarkmoon CFX: first layer 70 °C, other layers 68 °C");
}

TEST_CASE("The line under a plate says where its numbers come from", "[BuildPlates]")
{
    config_for("", btPEI, {"PLA"}, 55);
    CHECK(line("darkmoon-cfx", "PLA", 62) == "The filament's own numbers. Darkmoon says 60 to 65 °C for PLA.");
    CHECK(line("darkmoon-cfx", "PLA", 55) == "Darkmoon's numbers. Darkmoon says 60 to 65 °C for PLA.");
    CHECK(line("darkmoon-cfx", "PLA", 55, "darkmoon-cfx=70/68") == "Your own numbers. Darkmoon says 60 to 65 °C for PLA.");
    CHECK(line("darkmoon-cfx", "PLA", 55, "darkmoon-cfx=70/") == "Your own number for the first layer. Darkmoon says 60 to 65 °C for PLA.");
    CHECK(line("darkmoon-lux", "ABS", 90) == "Darkmoon's numbers. Darkmoon says 100 °C for ABS.");
    // A material that no maker covers by its name, or at all.
    CHECK(line("biqu-cryogrip-pro-glacier", "PA11-CF", 90) == "The filament's own numbers. BIQU says to use those for PA.");
    CHECK(line("biqu-cryogrip-pro-glacier", "PA11-CF", 90, "biqu-cryogrip-pro-glacier=/95") == "Your own number for the other layers. BIQU says to use the filament's own for PA.");
    CHECK(line("biqu-sss", "PA11-CF", 90) == "The filament's own numbers. BIQU gives none for PA11-CF.");
    CHECK(line("darkmoon-g10-black", "PA11-CF", 90) == "The filament's own numbers. Darkmoon says that this plate isn't made for PA.");
    CHECK(line("darkmoon-lux", "TPU", 35) == "Darkmoon's numbers. Darkmoon says no heat for TPU; 25 °C leaves the bed off.");
}

TEST_CASE("A filament keeps the bed temperatures for plates", "[BuildPlates]")
{
    const auto& keys = Preset::filament_options();
    CHECK(std::find(keys.begin(), keys.end(), "build_plate_temp") != keys.end());
    CHECK(is_edited_as_whole_list(&print_config_def, "build_plate_temp"));
    CHECK(static_cast<const ConfigOptionStrings&>(*FullPrintConfig::defaults().option("build_plate_temp")).values == std::vector<std::string>{""});

    const std::vector<std::string> texts = GENERATE(std::vector<std::string>{""}, std::vector<std::string>{"darkmoon-cfx=70/68,biqu-sss=/40"},
                                                    std::vector<std::string>{"", "darkmoon-cfx=70/", ""});
    DynamicPrintConfig             saved, opened;
    saved.set_key_value("build_plate_temp", new ConfigOptionStrings(texts));
    const boost::filesystem::path file = boost::filesystem::temp_directory_path() / boost::filesystem::unique_path("plates-%%%%%%.json");
    saved.save_to_json(file.string(), "test", "User", "1.0.0.0");
    std::map<std::string, std::string> values;
    std::string                        reason;
    opened.load_from_json(file.string(), ForwardCompatibilitySubstitutionRule::Disable, values, reason);
    boost::filesystem::remove(file);
    CHECK(opened.option<ConfigOptionStrings>("build_plate_temp")->values == texts);
    // As the G-code's settings block and the command line have it.
    DynamicPrintConfig read;
    read.set_deserialize_strict("build_plate_temp", saved.opt_serialize("build_plate_temp"));
    CHECK(read.option<ConfigOptionStrings>("build_plate_temp")->values == texts);
}
