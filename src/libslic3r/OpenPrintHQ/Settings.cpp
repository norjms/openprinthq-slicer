#include "Settings.hpp"

#include <algorithm>
#include <regex>
#include <set>

#include <boost/filesystem/operations.hpp>
#include <nlohmann/json.hpp>

#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Semver.hpp"
#include "libslic3r/Utils.hpp"

namespace fs = boost::filesystem;

namespace Slic3r { namespace OpenPrintHQ {

using json = nlohmann::json;

std::optional<Settings> settings_for(const std::string& list, const std::string& app_version)
{
    // They become names of files and folders here.
    static const std::regex plain_name("[A-Za-z0-9][A-Za-z0-9 _.-]*"), digest("[0-9a-f]{64}");
    const auto              app = Semver::parse(app_version);
    if (!app)
        return std::nullopt;
    std::optional<Settings> best;
    Semver                  best_from;
    try {
        const json all = json::parse(list);
        if (all.at("format").get<int>() != 1)
            return std::nullopt;
        for (const json& one : all.at("settings")) {
            Settings settings;
            settings.from   = one.at("from").get<std::string>();
            const auto from = Semver::parse(settings.from);
            if (!from)
                return std::nullopt;
            settings.news = one.value("news", std::string());
            for (const json& entry : one.at("files")) {
                SettingsFile file{entry.at("vendor").get<std::string>(), entry.at("version").get<std::string>(), entry.at("name").get<std::string>(),
                                  entry.at("sha256").get<std::string>(), entry.at("size").get<int64_t>()};
                if (!std::regex_match(file.vendor, plain_name) || !std::regex_match(file.name, plain_name) || !std::regex_match(file.sha256, digest) ||
                    !Semver::parse(file.version) || file.size <= 0 || file.size > SETTINGS_FILE_MAX)
                    return std::nullopt;
                settings.files.push_back(std::move(file));
            }
            if (*from <= *app && (!best || best_from < *from)) {
                best      = std::move(settings);
                best_from = *from;
            }
        }
    } catch (const std::exception&) {
        return std::nullopt;
    }
    return best;
}

std::vector<SettingsFile> newer_settings(const Settings& settings, const std::map<std::string, Semver>& have)
{
    std::vector<SettingsFile> newer;
    for (const SettingsFile& file : settings.files) {
        const auto it = have.find(file.vendor);
        if (it == have.end())
            continue;
        if (const auto version = Semver::parse(file.version); version && it->second < *version)
            newer.push_back(file);
    }
    return newer;
}

std::string settings_fault(const fs::path& folder, const std::vector<SettingsFile>& files, const fs::path& installed)
{
    boost::system::error_code ec;
    std::set<std::string>     fresh;
    for (const SettingsFile& file : files) {
        const fs::path profile = folder / (file.vendor + ".json");
        if (!fs::is_regular_file(profile, ec) || !fs::is_directory(folder / file.vendor, ec) || fs::is_empty(folder / file.vendor, ec))
            return file.name + " does not hold " + file.vendor;
        const auto version = Semver::parse(file.version);
        if (!version || get_version_from_json(profile.string()) != *version)
            return file.name + " is not " + file.vendor + " " + file.version;
        fresh.insert(file.vendor);
    }
    // Every vendor inherits from the library, so a changed library is read with all that is installed.
    const std::string                       library = PresetBundle::ORCA_FILAMENT_LIBRARY;
    std::vector<PresetBundle::VendorSource> vendors;
    std::set<std::string>                   names = fresh;
    names.insert(library);
    if (fresh.count(library) > 0 && fs::is_directory(installed, ec))
        for (const std::string& name : vendor_names_in(installed))
            names.insert(name);
    for (const std::string& name : names)
        vendors.push_back({name, fresh.count(name) > 0 ? folder : installed});
    try {
        PresetBundle             bundle;
        std::vector<std::string> failed;
        const std::string        errors = bundle.load_vendors(vendors, ForwardCompatibilitySubstitutionRule::Disable, /*allow_cache=*/true, nullptr, &failed).second;
        if (!errors.empty())
            return errors;
        for (const std::string& name : fresh)
            if (bundle.vendors.count(name) == 0)
                return name + " could not be read";
    } catch (const std::exception& ex) {
        return ex.what();
    }
    return {};
}

}} // namespace Slic3r::OpenPrintHQ
