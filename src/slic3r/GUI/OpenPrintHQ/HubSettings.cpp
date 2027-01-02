#include "HubSettings.hpp"

#include <algorithm>
#include <ctime>

#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <boost/nowide/fstream.hpp>
#include <openssl/evp.h>

#include "libslic3r/AppConfig.hpp"
#include "libslic3r/OpenPrintHQ/Settings.hpp"
#include "libslic3r/OpenPrintHQ/Updates.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Semver.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r/miniz_extension.hpp"
#include "libslic3r_version.h"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/UpdateHelper/ReleaseSignature.hpp"
#include "slic3r/Utils/Http.hpp"

namespace fs = boost::filesystem;

namespace Slic3r { namespace GUI { namespace HubSettings {

namespace {

std::string sha256(const std::string& content)
{
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int  size = 0;
    std::string   text;
    if (EVP_Digest(content.data(), content.size(), digest, &size, EVP_sha256(), nullptr) == 1)
        for (unsigned int i = 0; i < size; ++i) {
            text += "0123456789abcdef"[digest[i] >> 4];
            text += "0123456789abcdef"[digest[i] & 15];
        }
    return text;
}

// The file at `url`, or empty with the reason in `why`.
std::string get(const std::string& url, int64_t max, const std::function<bool()>& stop, std::string& why)
{
    std::string content;
    why = "no answer";
    Http::get(url)
        .tls_verify(true)
        .timeout_connect(10)
        .timeout_max(300)
        .size_limit(size_t(max))
        .on_progress([&stop](Http::Progress, bool& cancel) { cancel = stop(); })
        .on_error([&why](std::string, std::string error, unsigned status) { why = status != 0 ? "HTTP " + std::to_string(status) : error; })
        .on_complete([&content, &why](std::string body, unsigned) {
            content = std::move(body);
            why.clear();
        })
        .perform_sync();
    return content;
}

} // namespace

Ask ask()
{
    const AppConfig& config = *wxGetApp().app_config;
    Ask              ask{config.profile_update_url(), {}};
    const auto       add = [&ask](const std::string& vendor) {
        if (const Semver version = installed_vendor_version(vendor); version.valid())
            ask.have[vendor] = version;
    };
    // The library is always in use, a vendor once one of its printers was picked. Another one's settings come when it is.
    add(PresetBundle::ORCA_FILAMENT_LIBRARY);
    add(PresetBundle::ORCA_DEFAULT_BUNDLE);
    for (const auto& [vendor, models] : config.vendors())
        add(vendor);
    return ask;
}

Waiting fetch(const Ask& ask, const std::function<bool()>& stop)
{
    std::string       why;
    const std::string list = get(ask.url, OpenPrintHQ::SETTINGS_LIST_MAX, stop, why);
    if (list.empty()) {
        BOOST_LOG_TRIVIAL(info) << "Settings: no list: " << why;
        return {};
    }
    // The same question as for the app's own updates: a nightly takes the nightly key too, a Beta and a Release want the
    // certificate's signature as well.
    const std::string certificate = OpenPrintHQ::update_certificate(OPHQ_VERSION);
    const std::string signature   = get(ask.url + ".sig", 200, stop, why);
    const std::string by_certificate = certificate.empty() ? std::string() : get(ask.url + ".p7s", Updater::CERTIFICATE_SIGNATURE_MAX, stop, why);
    if (!Updater::made_by_us(list, signature, OpenPrintHQ::update_keys(OPHQ_VERSION), by_certificate, certificate)) {
        BOOST_LOG_TRIVIAL(warning) << "Settings: the list is not signed by " OPHQ_APP_NAME;
        return {};
    }
    const auto settings = OpenPrintHQ::settings_for(list, OPHQ_VERSION);
    if (!settings) {
        BOOST_LOG_TRIVIAL(info) << "Settings: nothing on the list for " OPHQ_VERSION;
        return {};
    }
    const auto files = OpenPrintHQ::newer_settings(*settings, ask.have);
    if (files.empty()) {
        BOOST_LOG_TRIVIAL(info) << "Settings: nothing newer than what is here";
        return {};
    }
    Waiting waiting;
    waiting.news = settings->news;
    for (const auto& file : files)
        waiting.vendors.push_back(file.vendor);

    // ota/profiles holds only what has passed every check here; until then it is in a folder of its own.
    const fs::path ota = fs::path(data_dir()) / "ota", ready = ota / "profiles";
    const auto     waits_already = [&ready](const OpenPrintHQ::SettingsFile& file) {
        const fs::path profile = ready / (file.vendor + ".json");
        const auto     version = Semver::parse(file.version);
        return fs::exists(profile) && fs::is_directory(ready / file.vendor) && version && get_version_from_json(profile.string()) == *version;
    };
    if (std::all_of(files.begin(), files.end(), waits_already))
        return waiting;
    const fs::path            fresh = ota / ("settings-" + std::to_string(get_current_pid()));
    boost::system::error_code ec;
    const auto                no = [&fresh, &ec](const std::string& text) {
        BOOST_LOG_TRIVIAL(warning) << "Settings: not taken: " << text;
        fs::remove_all(fresh, ec);
        return Waiting();
    };
    // One that an app left when it was ended goes too.
    for (const fs::directory_entry& entry : fs::directory_iterator(ota, ec))
        if (const std::string name = entry.path().filename().string(); name.compare(0, 9, "settings-") == 0 && std::time(nullptr) - fs::last_write_time(entry.path(), ec) > 24 * 3600)
            fs::remove_all(entry.path(), ec);
    fs::remove_all(fresh, ec);
    fs::create_directories(fresh);
    const std::string folder = ask.url.substr(0, ask.url.rfind('/') + 1);
    for (const auto& file : files) {
        const std::string content = get(folder + Http::url_encode(file.name), file.size, stop, why);
        if (content.empty())
            return no(file.name + ": " + why);
        if (int64_t(content.size()) != file.size || sha256(content) != file.sha256)
            return no(file.name + " is damaged");
        const fs::path zip = fresh / file.name;
        save_string_file(zip, content);
        if (!extract_archive_confined(zip.string(), fresh.string()))
            return no(file.name + " could not be unpacked");
        fs::remove(zip, ec);
    }
    if (stop())
        return no("the app closes");
    if (const std::string fault = OpenPrintHQ::settings_fault(fresh, files, fs::path(data_dir()) / PRESET_SYSTEM_DIR); !fault.empty())
        return no(fault);
    fs::create_directories(ready);
    for (const auto& file : files) {
        // The .json last: without it PresetUpdater sees nothing there.
        fs::remove(ready / (file.vendor + ".json"));
        fs::remove(ready / (file.vendor + ".opc"), ec);
        fs::remove_all(ready / file.vendor);
        fs::rename(fresh / file.vendor, ready / file.vendor);
        fs::rename(fresh / (file.vendor + ".json"), ready / (file.vendor + ".json"));
        BOOST_LOG_TRIVIAL(info) << "Settings: " << file.vendor << " " << file.version << " is here and its signature is good";
    }
    fs::remove_all(fresh, ec);
    return waiting;
}

}}} // namespace Slic3r::GUI::HubSettings
