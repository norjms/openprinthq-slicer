#include "HubFilaments.hpp"

#include <algorithm>
#include <set>

#include <boost/algorithm/string/join.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>

#include "HubClient.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/OpenPrintHQ/HubVendor.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/MainFrame.hpp"
#include "slic3r/GUI/Operations/InstallOps.hpp"
#include "slic3r/GUI/Operations/PresetOps.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/Utils/Http.hpp"

namespace Slic3r { namespace GUI {

using json = nlohmann::json;

namespace {

constexpr const char* SECTION = "openprinthq_filaments"; // "hub": the hub the vendor on this computer came from; "kept": what the hub no longer has, but is used here
constexpr int         EVERY   = 5 * 60 * 1000;

boost::filesystem::path system_dir() { return boost::filesystem::path(data_dir()) / PRESET_SYSTEM_DIR; }

// Taking them over reloads the presets, which would drop changes the person has not saved.
bool busy()
{
    GUI_App& app = wxGetApp();
    return app.plater() == nullptr || app.mainframe == nullptr || app.has_current_preset_changes() || app.plater()->is_background_process_slicing();
}

} // namespace

HubFilaments& HubFilaments::get()
{
    static HubFilaments filaments;
    return filaments;
}

void HubFilaments::keep_up()
{
    if (m_timer.IsRunning())
        return;
    m_timer.Bind(wxEVT_TIMER, [this](wxTimerEvent&) { refresh(); });
    m_timer.Start(EVERY);
}

void HubFilaments::refresh(std::function<void(bool)> then)
{
    // A hub from before the desktop app's own pages has none to give.
    if (m_asking || busy() || !HubClient::get().signed_in() || !HubClient::get().desktop()) {
        if (then)
            then(false);
        return;
    }
    // Another hub's count of versions says nothing about this one's.
    // While something is kept that the hub no longer has, it is asked for all of them, to see when that can go.
    const AppConfig&  config = *wxGetApp().app_config;
    const std::string have   = config.get(SECTION, "hub") == HubClient::get().hub() && config.get(SECTION, "kept").empty() ? OpenPrintHQ::hub_vendor_version(system_dir()) :
                                                                                                                           std::string();
    m_asking = true;
    HubClient::get().request("GET", have.empty() ? "/desktop/filaments" : "/desktop/filaments?have=" + Http::url_encode(have), nullptr, [this, then](const HubReply& reply) {
        m_asking          = false;
        const json answer = reply.json();
        // A hub that doesn't know the question answers 404: nothing changes.
        const bool news = reply.ok() && answer.is_object() && !answer.value("current", false) && !busy() && take(answer);
        if (then)
            then(news);
    });
}

bool HubFilaments::take(json answer)
{
    GUI_App&                       app    = wxGetApp();
    PresetBundle&                  bundle = *app.preset_bundle;
    std::vector<std::string>       before, now;
    for (const Preset& preset : bundle.filaments)
        if (preset.is_system && preset.vendor != nullptr && preset.vendor->id == OpenPrintHQ::HUB_VENDOR)
            before.push_back(preset.name);

    // A plate would go on with another filament in the place of one that is gone, and a preset made from it would not load.
    std::set<std::string> used(bundle.filament_presets.begin(), bundle.filament_presets.end());
    for (const Preset& preset : bundle.filaments)
        if (!preset.is_system)
            used.insert(preset.inherits());
    std::set<std::string> theirs;
    if (answer.contains("files") && answer["files"].is_array())
        for (const json& file : answer["files"])
            if (file.is_object() && file.contains("profile") && file["profile"].is_object() && file["profile"].value("name", json()).is_string())
                theirs.insert(file["profile"]["name"].get<std::string>());
    std::vector<std::string> kept;
    std::copy_if(before.begin(), before.end(), std::back_inserter(kept), [&](const std::string& name) { return used.count(name) != 0 && theirs.count(name) == 0; });
    const std::string stay = boost::algorithm::join(kept, ";");
    if (!stay.empty() && stay == app.app_config->get(SECTION, "kept") && answer.value("version", json()) == json(OpenPrintHQ::hub_vendor_version(system_dir())))
        return false;
    OpenPrintHQ::keep_in_hub_vendor(system_dir(), kept, answer);

    std::string error;
    if (!OpenPrintHQ::write_hub_vendor(system_dir(), answer, now, error)) {
        BOOST_LOG_TRIVIAL(warning) << "HubFilaments: " << error;
        return false;
    }
    app.app_config->set(SECTION, "hub", HubClient::get().hub());
    app.app_config->set(SECTION, "kept", stay);
    if (before.empty() && now.empty()) {
        app.app_config->save();
        return false;
    }

    // Installed, so the selectors offer them; those the hub no longer has go from the list.
    Ops::InstallSet set = Ops::installed_set();
    for (const std::string& name : before)
        set.filaments.erase(name);
    for (const std::string& name : now)
        set.filaments[name] = "true";
    const std::string printer = bundle.printers.get_selected_preset_name();
    // The filaments in the plate's list stay in it across the reload.
    bundle.export_selections(*app.app_config);
    try {
        if (const auto applied = Ops::apply_install_set(set, Ops::PresetChanges::Discard); !applied)
            BOOST_LOG_TRIVIAL(warning) << "HubFilaments: " << applied.refusal().english();
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(error) << "HubFilaments: " << e.what();
    }
    app.load_current_presets();
    app.app_config->save();
    if (bundle.printers.get_selected_preset_name() != printer)
        if (const auto done = Ops::select_preset({Ops::PresetKind::Printer, printer, Ops::PresetChanges::Discard}); !done)
            BOOST_LOG_TRIVIAL(warning) << "HubFilaments: " << done.refusal().english();
    app.plater()->sidebar().update_all_preset_comboboxes();
    BOOST_LOG_TRIVIAL(info) << "HubFilaments: " << now.size() << " filament presets from the hub";
    return true;
}

}} // namespace Slic3r::GUI
