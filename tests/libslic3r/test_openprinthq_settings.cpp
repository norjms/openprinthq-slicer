#include <catch2/catch_all.hpp>

#include <boost/filesystem.hpp>
#include <nlohmann/json.hpp>

#include "libslic3r/OpenPrintHQ/Settings.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Utils.hpp"

using namespace Slic3r;
using namespace Slic3r::OpenPrintHQ;
using nlohmann::json;
namespace fs = boost::filesystem;

namespace {

json file(const std::string& vendor, const std::string& version)
{
    return {{"vendor", vendor}, {"version", version}, {"name", vendor + "_" + version + ".zip"}, {"sha256", std::string(64, 'a')}, {"size", 10}};
}
json entry(const std::string& from, json files) { return {{"from", from}, {"news", "For " + from}, {"files", std::move(files)}}; }
std::string list(json settings) { return json{{"format", 1}, {"settings", std::move(settings)}}.dump(); }

std::string taken(const std::string& text, const std::string& app)
{
    const auto settings = settings_for(text, app);
    return settings ? settings->from : "none";
}

struct Folder
{
    fs::path path = fs::temp_directory_path() / fs::unique_path("ophq-settings-%%%%%%%%");
    Folder() { fs::create_directories(path); }
    ~Folder()
    {
        boost::system::error_code ec;
        fs::remove_all(path, ec);
    }
};

// A vendor with one filament, whose temperature is `temperature`.
void write_vendor(const fs::path& folder, const std::string& vendor, const std::string& version, const std::string& temperature, const std::string& key = "nozzle_temperature")
{
    const std::string name = "Test PLA @" + vendor;
    fs::create_directories(folder / vendor / "filament");
    save_string_file(folder / (vendor + ".json"), json{{"name", vendor}, {"version", version}, {"force_update", "0"}, {"description", "test"}, {"machine_model_list", json::array()},
                                                       {"process_list", json::array()}, {"machine_list", json::array()},
                                                       {"filament_list", {{{"name", name}, {"sub_path", "filament/test.json"}}}}}.dump());
    save_string_file(folder / vendor / "filament" / "test.json", json{{"type", "filament"}, {"name", name}, {"from", "system"}, {"instantiation", "true"}, {"setting_id", "O12345678"},
                                                                      {"filament_id", "P1234567"}, {"filament_type", {"PLA"}}, {key, {temperature}}}.dump());
}

} // namespace

TEST_CASE("The app takes the newest settings that were tried with a version as old as it is", "[OpenPrintHQ][Settings]")
{
    const std::string text = list({entry("0.2.2", json::array({file("BBL", "02.08.00.26")})), entry("0.3.0", json::array({file("BBL", "02.08.00.30")})), entry("0.2.9", json::array())});
    CHECK(taken(text, "0.2.1") == "none");
    CHECK(taken(text, "0.2.2") == "0.2.2");
    CHECK(taken(text, "0.2.8") == "0.2.2");
    CHECK(taken(text, "0.2.10") == "0.2.9");
    CHECK(taken(text, "0.3.0") == "0.3.0");
    CHECK(taken(text, "1.0.0") == "0.3.0");
    CHECK(settings_for(text, "0.2.2")->news == "For 0.2.2");
    CHECK(settings_for(text, "0.2.2")->files.at(0).name == "BBL_02.08.00.26.zip");
}

TEST_CASE("A list of settings that isn't as it should be is not taken", "[OpenPrintHQ][Settings]")
{
    CHECK(taken("", "0.3.0") == "none");
    CHECK(taken("<html>", "0.3.0") == "none");
    CHECK(taken("[]", "0.3.0") == "none");
    CHECK(taken(json{{"format", 2}, {"settings", json::array({entry("0.2.2", json::array())})}}.dump(), "0.3.0") == "none");
    const json good = file("BBL", "02.08.00.26");
    REQUIRE(taken(list({entry("0.2.2", json::array({good}))}), "0.3.0") == "0.2.2");
    for (const json& bad : {json{{"vendor", "../BBL"}}, json{{"vendor", ""}}, json{{"name", "a/b.zip"}}, json{{"name", ".zip"}}, json{{"sha256", "abc"}}, json{{"version", "new"}},
                            json{{"size", 0}}, json{{"size", SETTINGS_FILE_MAX + 1}}, json{{"size", "10"}}}) {
        json wrong = good;
        wrong.update(bad);
        INFO(wrong.dump());
        CHECK(taken(list({entry("0.2.2", json::array({wrong}))}), "0.3.0") == "none");
    }
}

TEST_CASE("Only newer settings of a vendor in use are fetched", "[OpenPrintHQ][Settings]")
{
    const auto settings = settings_for(list({entry("0.2.2", json::array({file("BBL", "02.08.00.26"), file("Prusa", "02.04.00.31"), file("Snapmaker", "02.04.00.32"), file("Voron", "09.00.00.00")}))}), "0.2.2");
    REQUIRE(settings);
    const auto newer = newer_settings(*settings, {{"BBL", *Semver::parse("02.08.00.25")}, {"Prusa", *Semver::parse("02.04.00.31")}, {"Snapmaker", *Semver::parse("02.04.00.40")}});
    REQUIRE(newer.size() == 1);
    CHECK(newer[0].vendor == "BBL");
}

TEST_CASE("Settings the app can't read are found before they go in", "[OpenPrintHQ][Settings]")
{
    Folder            installed, fresh;
    const std::string library = PresetBundle::ORCA_FILAMENT_LIBRARY;
    write_vendor(installed.path, library, "01.00.00.01", "210");
    write_vendor(installed.path, "Acme", "01.00.00.01", "210");
    const auto with = [](const std::string& vendor, const std::string& version) { return std::vector<SettingsFile>{{vendor, version, vendor + ".zip", "", 1}}; };

    write_vendor(fresh.path, "Acme", "01.00.00.02", "220");
    CHECK(settings_fault(fresh.path, with("Acme", "01.00.00.02"), installed.path) == "");
    // Another version than the list says, and a vendor that isn't in the file.
    CHECK(settings_fault(fresh.path, with("Acme", "01.00.00.03"), installed.path) != "");
    CHECK(settings_fault(fresh.path, with("Other", "01.00.00.02"), installed.path) != "");
    // A new library is read with what is installed.
    write_vendor(fresh.path, library, "01.00.00.02", "220");
    CHECK(settings_fault(fresh.path, with(library, "01.00.00.02"), installed.path) == "");

    SECTION("a file that the vendor names is missing") { fs::remove(fresh.path / "Acme" / "filament" / "test.json"); }
    SECTION("a file is cut off") { save_string_file(fresh.path / "Acme" / "filament" / "test.json", "{\"type\": \"filament\", \"na"); }
    SECTION("the folder is missing") { fs::remove_all(fresh.path / "Acme"); }
    SECTION("the vendor's own file is cut off") { save_string_file(fresh.path / "Acme.json", "{\"name\": \"Acme\", "); }
    CHECK(settings_fault(fresh.path, with("Acme", "01.00.00.02"), installed.path) != "");
}
