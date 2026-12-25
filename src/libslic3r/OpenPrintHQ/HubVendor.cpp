#include "HubVendor.hpp"

#include <algorithm>
#include <set>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

namespace Slic3r { namespace OpenPrintHQ {

namespace fs = boost::filesystem;
using json = nlohmann::json;

namespace {

std::string text(const json& object, const char* key)
{
    const auto it = object.is_object() ? object.find(key) : object.end();
    return object.is_object() && it != object.end() && it->is_string() ? it->get<std::string>() : std::string();
}

// "filament/<a file's name>.json": nothing that leads out of the vendor's own folder.
bool good_path(const std::string& path)
{
    static const std::string folder = "filament/", end = ".json";
    if (path.size() <= folder.size() + end.size() || path.size() > 220 || path.compare(0, folder.size(), folder) != 0 ||
        path.compare(path.size() - end.size(), end.size(), end) != 0)
        return false;
    for (size_t i = folder.size(); i < path.size(); ++i)
        if ((unsigned char) path[i] < 32 || std::string("/\\:*?\"<>|").find(path[i]) != std::string::npos)
            return false;
    return path[folder.size()] != '.';
}

json read(const fs::path& file)
{
    boost::nowide::ifstream in(file.string());
    return in.good() ? json::parse(in, nullptr, false) : json();
}

bool write(const fs::path& file, const json& body)
{
    boost::nowide::ofstream out(file.string(), std::ios::binary | std::ios::trunc);
    out << body.dump(1, ' ', false, json::error_handler_t::replace);
    out.close();
    return out.good();
}

} // namespace

std::string hub_vendor_version(const fs::path& system) { return text(read(system / (std::string(HUB_VENDOR) + ".json")), "version"); }

void keep_in_hub_vendor(const fs::path& system, const std::vector<std::string>& names, json& answer)
{
    const json index = read(system / (std::string(HUB_VENDOR) + ".json"));
    if (!index.is_object() || !index.contains("filament_list") || !index["filament_list"].is_array() || !answer.is_object() || !answer.contains("files") || !answer["files"].is_array())
        return;
    for (const json& entry : index["filament_list"]) {
        const std::string name = text(entry, "name"), path = text(entry, "sub_path");
        if (!good_path(path) || std::find(names.begin(), names.end(), name) == names.end())
            continue;
        json profile = read(system / HUB_VENDOR / path);
        if (text(profile, "name") == name)
            answer["files"].push_back(json{{"sub_path", path}, {"profile", std::move(profile)}});
    }
}

bool write_hub_vendor(const fs::path& system, const json& answer, std::vector<std::string>& names, std::string& error)
{
    names.clear();
    error = "The hub's filaments can't be read.";
    if (text(answer, "version").empty() || !answer.contains("index") || !answer["index"].is_object() || !answer.contains("files") || !answer["files"].is_array())
        return false;
    // Only filaments, each a complete profile of its own: no printer and no process comes this way.
    json                  list = json::array();
    std::set<std::string> paths, presets;
    for (const json& file : answer["files"]) {
        const std::string path = text(file, "sub_path");
        const json        none;
        const json&       profile = file.is_object() && file.contains("profile") ? file["profile"] : none;
        const std::string name    = text(profile, "name");
        if (!good_path(path) || name.empty() || text(profile, "type") != "filament" || profile.contains("inherits") || !paths.insert(path).second || !presets.insert(name).second) {
            names.clear();
            return false;
        }
        list.push_back(json{{"name", name}, {"sub_path", path}});
        names.push_back(name);
    }
    const json index{{"name", HUB_VENDOR},           {"version", text(answer, "version")}, {"force_update", "0"},       {"description", text(answer["index"], "description")},
                     {"machine_model_list", json::array()}, {"process_list", json::array()},      {"filament_list", list}, {"machine_list", json::array()}};

    const fs::path folder = system / HUB_VENDOR, fresh = system / (std::string(HUB_VENDOR) + ".new"), root = system / (std::string(HUB_VENDOR) + ".json");
    boost::system::error_code ec;
    error = "The hub's filaments can't be written.";
    fs::remove_all(fresh, ec);
    if (!names.empty()) {
        fs::create_directories(fresh / "filament", ec);
        bool good = !ec;
        for (const json& file : answer["files"])
            good = good && write(fresh / text(file, "sub_path"), file["profile"]);
        if (!good) {
            fs::remove_all(fresh, ec);
            names.clear();
            return false;
        }
    }
    // The index goes first and comes back last, so an interrupted write leaves no vendor and the next one starts over. The
    // cache beside it is of the old profiles.
    fs::remove(root, ec);
    fs::remove(system / (std::string(HUB_VENDOR) + ".opc"), ec);
    fs::remove_all(folder, ec);
    if (names.empty()) {
        error.clear();
        return true;
    }
    fs::rename(fresh, folder, ec);
    if (ec || !write(root, index)) {
        names.clear();
        return false;
    }
    error.clear();
    return true;
}

}} // namespace Slic3r::OpenPrintHQ
