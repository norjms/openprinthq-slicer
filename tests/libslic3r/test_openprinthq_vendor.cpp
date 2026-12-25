#include <catch2/catch_all.hpp>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include "libslic3r/OpenPrintHQ/HubVendor.hpp"
#include "libslic3r/PresetBundle.hpp"

using namespace Slic3r;
using namespace Slic3r::OpenPrintHQ;
using json   = nlohmann::json;
namespace fs = boost::filesystem;

namespace {

struct Folder
{
    fs::path path{fs::temp_directory_path() / fs::unique_path("ophq-vendor-%%%%%%%%")};
    Folder() { fs::create_directories(path); }
    ~Folder()
    {
        boost::system::error_code ec;
        fs::remove_all(path, ec);
    }
};

json filament(const std::string& name, const std::string& path)
{
    return {{"sub_path", path},
            {"profile",
             {{"type", "filament"}, {"name", name}, {"from", "system"}, {"instantiation", "true"}, {"setting_id", "O123456789"}, {"filament_id", "P1234567"},
              {"filament_vendor", {"North Shore"}}, {"filament_type", {"PLA"}}, {"nozzle_temperature", {"215"}}, {"filament_max_volumetric_speed", {"18"}},
              {"compatible_printers", {"Bambu Lab H2C 0.4 nozzle"}}}}};
}

json answer(const std::string& version, const json& files)
{
    return {{"vendor", "OpenPrintHQ"}, {"version", version}, {"current", false}, {"index", {{"description", "Filaments added in your OpenPrintHQ hub"}}}, {"files", files}};
}

const std::string NAME = "North Shore Matte PLA @Bambu Lab H2C";

} // namespace

TEST_CASE("The hub's filaments become a vendor the slicer loads", "[OpenPrintHQ]")
{
    Folder                   system;
    std::vector<std::string> names;
    std::string              error;
    CHECK(hub_vendor_version(system.path).empty());
    REQUIRE(write_hub_vendor(system.path, answer("01.00.00.07", json::array({filament(NAME, "filament/" + NAME + ".json")})), names, error));
    CHECK(names == std::vector<std::string>{NAME});
    CHECK(hub_vendor_version(system.path) == "01.00.00.07");

    PresetBundle bundle;
    bundle.load_vendor_configs_from_json(system.path.string(), HUB_VENDOR, PresetBundle::LoadSystem, ForwardCompatibilitySubstitutionRule::EnableSilent, nullptr, false);
    const Preset* preset = bundle.filaments.find_preset(NAME, false);
    REQUIRE(preset != nullptr);
    CHECK(preset->is_system);
    CHECK(preset->alias == "North Shore Matte PLA");
    CHECK(preset->filament_id == "P1234567");
    REQUIRE(preset->vendor != nullptr);
    CHECK(preset->vendor->id == HUB_VENDOR);
    CHECK(preset->config.option<ConfigOptionStrings>("filament_vendor")->values.front() == "North Shore");
}

TEST_CASE("A newer set takes the old one's place, and none takes it away", "[OpenPrintHQ]")
{
    Folder                   system;
    std::vector<std::string> names;
    std::string              error;
    REQUIRE(write_hub_vendor(system.path, answer("01.00.00.01", json::array({filament(NAME, "filament/a.json"), filament("Other PLA @Bambu Lab H2C", "filament/b.json")})), names, error));
    boost::nowide::ofstream((system.path / "OpenPrintHQ.opc").string()) << "old";
    REQUIRE(write_hub_vendor(system.path, answer("01.00.00.02", json::array({filament(NAME, "filament/a.json")})), names, error));
    CHECK(names.size() == 1);
    CHECK_FALSE(fs::exists(system.path / "OpenPrintHQ" / "filament" / "b.json"));
    CHECK_FALSE(fs::exists(system.path / "OpenPrintHQ.opc"));
    CHECK(hub_vendor_version(system.path) == "01.00.00.02");
    REQUIRE(write_hub_vendor(system.path, answer("01.00.00.03", json::array()), names, error));
    CHECK(names.empty());
    CHECK(fs::is_empty(system.path));
}

TEST_CASE("A filament still in use here outlives its removal on the hub", "[OpenPrintHQ]")
{
    Folder                   system;
    std::vector<std::string> names;
    std::string              error;
    const std::string        other = "Other PLA @Bambu Lab H2C", third = "Third PLA @Bambu Lab H2C";
    REQUIRE(write_hub_vendor(system.path, answer("01.00.00.01", json::array({filament(NAME, "filament/a.json"), filament(other, "filament/b.json"), filament(third, "filament/c.json")})), names, error));
    json next = answer("01.00.00.02", json::array({filament(NAME, "filament/a.json")}));
    keep_in_hub_vendor(system.path, {other, "Never here"}, next);
    REQUIRE(write_hub_vendor(system.path, next, names, error));
    CHECK(names == std::vector<std::string>{NAME, other});
    CHECK(fs::exists(system.path / "OpenPrintHQ" / "filament" / "b.json"));
    CHECK_FALSE(fs::exists(system.path / "OpenPrintHQ" / "filament" / "c.json"));
}

TEST_CASE("An answer that is no set of filaments changes nothing", "[OpenPrintHQ]")
{
    Folder                   system;
    std::vector<std::string> names;
    std::string              error;
    REQUIRE(write_hub_vendor(system.path, answer("01.00.00.01", json::array({filament(NAME, "filament/a.json")})), names, error));
    json printer                = filament("A printer", "filament/p.json");
    printer["profile"]["type"]  = "machine";
    json child                  = filament("A child", "filament/c.json");
    child["profile"]["inherits"] = "fdm_filament_pla";
    for (const json& bad : {json("hello"), json::object(), answer("", json::array()), answer("01.00.00.09", json::array({printer})), answer("01.00.00.09", json::array({child})),
                            answer("01.00.00.09", json::array({filament(NAME, "filament/../../a.json")})), answer("01.00.00.09", json::array({filament(NAME, "/etc/a.json")})),
                            answer("01.00.00.09", json::array({filament(NAME, "filament/a.exe")})), answer("01.00.00.09", json::array({filament(NAME, "filament\\a.json")})),
                            answer("01.00.00.09", json::array({filament(NAME, "filament/a.json"), filament(NAME, "filament/b.json")}))}) {
        CAPTURE(bad.dump());
        CHECK_FALSE(write_hub_vendor(system.path, bad, names, error));
        CHECK(names.empty());
        CHECK_FALSE(error.empty());
        CHECK(hub_vendor_version(system.path) == "01.00.00.01");
    }
}
