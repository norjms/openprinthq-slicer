#ifndef slic3r_OpenPrintHQ_Settings_hpp_
#define slic3r_OpenPrintHQ_Settings_hpp_

// Filament, process and printer settings that come without a new version of the app. A release on GitHub holds a signed
// list of them and the files it names: one for each vendor folder of resources/profiles that has changed.
// scripts/openprinthq/settings.py writes them, HubSettings.cpp fetches them, and OrcaSlicer's PresetUpdater puts them in.

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <boost/filesystem/path.hpp>

#include "libslic3r/Semver.hpp"

namespace Slic3r { namespace OpenPrintHQ {

// <vendor>.json and the folder <vendor>, zipped.
struct SettingsFile
{
    std::string vendor;
    std::string version; // the one in <vendor>.json
    std::string name;
    std::string sha256;  // lower-case hex
    int64_t     size = 0;
};

struct Settings
{
    std::string               from; // the oldest version of the app they were tried with
    std::vector<SettingsFile> files;
    std::string               news; // what is new, for people
};

constexpr int64_t SETTINGS_LIST_MAX = 256 * 1024;
constexpr int64_t SETTINGS_FILE_MAX = 64 * 1024 * 1024;

// The newest settings on the list that this version of the app can use. Nothing when there are none, and when any part of
// the list is not as it should be.
std::optional<Settings> settings_for(const std::string& list, const std::string& app_version);

// Those of `files` that are newer than what `have` says of their vendor. A vendor that isn't in `have` is not in use here.
std::vector<SettingsFile> newer_settings(const Settings& settings, const std::map<std::string, Semver>& have);

// Reads the unpacked `files` in `folder` the way the app does at its start, together with the rest from `installed`. Empty
// when that went well, otherwise what is wrong with them. Takes a second or two, on any thread.
std::string settings_fault(const boost::filesystem::path& folder, const std::vector<SettingsFile>& files, const boost::filesystem::path& installed);

}} // namespace Slic3r::OpenPrintHQ

#endif // slic3r_OpenPrintHQ_Settings_hpp_
