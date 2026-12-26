#include <catch2/catch_all.hpp>

#include "libslic3r/BuildPlates.hpp"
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
