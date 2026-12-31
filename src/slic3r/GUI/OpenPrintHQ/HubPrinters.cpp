#include "HubPrinters.hpp"

#include <algorithm>
#include <fstream>
#include <map>
#include <regex>
#include <set>

#include <boost/algorithm/string.hpp>
#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>

#include "HubClient.hpp"
#include "HubDialogs.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "slic3r/GUI/format.hpp"
#include "slic3r/GUI/MainFrame.hpp"
#include "slic3r/GUI/MsgDialog.hpp"
#include "slic3r/GUI/NotificationManager.hpp"
#include "slic3r/GUI/Operations/InstallOps.hpp"
#include "slic3r/GUI/Operations/PresetOps.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/Tab.hpp"
#include "slic3r/Utils/BBLPrinterAgent.hpp"
#include "slic3r/Utils/Http.hpp"
#include "slic3r/Utils/SnapmakerPrinterAgent.hpp"

namespace Slic3r { namespace GUI {

using json = nlohmann::json;

namespace {

constexpr const char* SECTION = "openprinthq_printers"; // preset name = the hub printer's id
constexpr const char* PICKED  = "openprinthq_printer";  // the id of the printer picked last, for a hub that has several of one model

std::string text(const json& object, const char* key)
{
    const auto it = object.is_object() ? object.find(key) : object.end();
    return object.is_object() && it != object.end() && it->is_string() ? it->get<std::string>() : std::string();
}

// "#RRGGBB" of a color with or without its "#" and alpha, or empty.
std::string rgb(std::string color)
{
    boost::trim_left_if(color, boost::is_any_of("#"));
    return color.size() >= 6 && color.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos ? "#" + boost::to_upper_copy(color.substr(0, 6)) : std::string();
}

// Whether the spool the hub wrote down for a slot can be the one the printer reports there: the same material, and a color
// as close as a tag's is to its spool's.
bool same_spool(const std::string& type, const std::string& color, const std::string& other_type, const std::string& other_color)
{
    const auto starts = [](const std::string& a, const std::string& b) { return boost::iequals(a, b) || boost::istarts_with(a, b + " "); };
    if (type.empty() || other_type.empty() || !(starts(type, other_type) || starts(other_type, type)) || color.empty() || other_color.empty())
        return false;
    int off = 0;
    for (size_t i = 1; i < 7; i += 2) {
        const int by = std::stoi(color.substr(i, 2), nullptr, 16) - std::stoi(other_color.substr(i, 2), nullptr, 16);
        off += by * by;
    }
    return off <= 48 * 48;
}

std::string id_of(const json& printer)
{
    const auto it = printer.is_object() ? printer.find("id") : printer.end();
    if (!printer.is_object() || it == printer.end())
        return {};
    return it->is_string() ? it->get<std::string>() : it->dump();
}

// A name every file system and the preset files take.
std::string preset_name(std::string name)
{
    for (char& c : name)
        if (std::string("<>[]:/\\|?*\"@;").find(c) != std::string::npos || (unsigned char) c < 32)
            c = ' ';
    boost::trim(name);
    return name;
}

// The vendor whose shipped profiles have `model`, and the nozzles they have for it.
bool shipped_model(const std::string& model, Ops::PrinterModel& out)
{
    static const std::vector<std::pair<const char*, const char*>> vendors{{"Bambu Lab ", "BBL"}, {"Prusa ", "Prusa"}, {"Voron ", "Voron"},
                                                                         {"Snapmaker ", "Snapmaker"}};
    for (const auto& vendor : vendors) {
        if (!boost::starts_with(model, vendor.first))
            continue;
        const boost::filesystem::path profiles = boost::filesystem::path(resources_dir()) / "profiles";
        std::ifstream                 index((profiles / (std::string(vendor.second) + ".json")).string());
        const json                    listed = json::parse(index, nullptr, false);
        if (!listed.is_object() || !listed.contains("machine_model_list"))
            return false;
        for (const json& entry : listed["machine_model_list"]) {
            if (text(entry, "name") != model)
                continue;
            std::ifstream file((profiles / vendor.second / text(entry, "sub_path")).string());
            const json    machine = json::parse(file, nullptr, false);
            out                   = {vendor.second, model, {}, {}};
            boost::split(out.nozzles, text(machine, "nozzle_diameter"), boost::is_any_of(";"));
            out.nozzles.erase(std::remove(out.nozzles.begin(), out.nozzles.end(), std::string()), out.nozzles.end());
            return !out.nozzles.empty();
        }
        return false;
    }
    return false;
}

void tell(const wxString& message, bool warning = false)
{
    if (Plater* plater = wxGetApp().plater())
        plater->get_notification_manager()->push_notification(NotificationType::CustomNotification,
                                                              warning ? NotificationManager::NotificationLevel::WarningNotificationLevel :
                                                                        NotificationManager::NotificationLevel::RegularNotificationLevel,
                                                              into_u8(message));
}

} // namespace

HubPrinters& HubPrinters::get()
{
    static HubPrinters printers;
    return printers;
}

std::string HubPrinters::slicer_model(const json& printer)
{
    static const std::map<std::string, std::string> bambu{
        {"H2D", "Bambu Lab H2D"},   {"H2DPRO", "Bambu Lab H2D Pro"}, {"H2C", "Bambu Lab H2C"}, {"H2S", "Bambu Lab H2S"},
        {"X1C", "Bambu Lab X1 Carbon"}, {"X1CARBON", "Bambu Lab X1 Carbon"}, {"X1E", "Bambu Lab X1E"}, {"X1", "Bambu Lab X1"},
        {"P1S", "Bambu Lab P1S"},   {"P1P", "Bambu Lab P1P"},        {"P2S", "Bambu Lab P2S"}, {"A1", "Bambu Lab A1"},
        {"A1MINI", "Bambu Lab A1 mini"}, {"H3C", "Bambu Lab H3C"},   {"P3C", "Bambu Lab P3C"}, {"A2L", "Bambu Lab A2L"}, {"X2D", "Bambu Lab X2D"},
        // The codes the printers report for themselves.
        {"O1D", "Bambu Lab H2D"},   {"O1E", "Bambu Lab H2D Pro"},    {"O2D", "Bambu Lab H2D Pro"}, {"O1C", "Bambu Lab H2C"},
        {"O1C2", "Bambu Lab H2C"},  {"O1S", "Bambu Lab H2S"},        {"C11", "Bambu Lab P1P"}, {"C12", "Bambu Lab P1S"},
        {"C13", "Bambu Lab X1E"},   {"BLP001", "Bambu Lab X1 Carbon"}, {"BLP002", "Bambu Lab X1"}, {"N6", "Bambu Lab X2D"},
        {"N7", "Bambu Lab P2S"},    {"N9", "Bambu Lab A2L"},         {"N10", "Bambu Lab H3C"},  {"N11", "Bambu Lab P3C"}, {"A11", "Bambu Lab A1"}, {"A12", "Bambu Lab A1 mini"},
        {"N1", "Bambu Lab A1 mini"}, {"N2S", "Bambu Lab A1"},        {"A04", "Bambu Lab A1 mini"}};
    const std::string model = text(printer, "model"), name = text(printer, "name");
    std::string       family = boost::to_lower_copy(text(printer, "family"));
    if (family == "bambu" || text(printer, "brand") == "Bambu Lab") {
        std::string code;
        for (char c : std::regex_replace(boost::to_upper_copy(model), std::regex(R"(^\s*BAMBU\s*LAB\s*)"), ""))
            if (std::isalnum((unsigned char) c))
                code += c;
        if (const auto it = bambu.find(code); it != bambu.end())
            return it->second;
    }
    static const std::vector<std::pair<std::regex, std::string>> others{
        {std::regex(R"(\bMK4S\b)", std::regex::icase), "Prusa MK4S"},
        {std::regex(R"(\bMK4\b)", std::regex::icase), "Prusa MK4"},
        {std::regex(R"(\bMK3\.5\b)", std::regex::icase), "Prusa MK3.5"},
        {std::regex(R"(\bMK3S\b)", std::regex::icase), "Prusa MK3S"},
        {std::regex(R"(\bcore\s*one\b)", std::regex::icase), "Prusa CORE One"},
        {std::regex(R"(\bsnapmaker\s*u1\b|^\s*U1\s*$)", std::regex::icase), "Snapmaker U1"}};
    for (const std::string& words : {model, name}) {
        std::smatch m;
        if (std::regex_search(words, m, std::regex(R"(\bvoron\s*2\.4\s*(?:r2\s*)?(250|300|350)\b)", std::regex::icase)))
            return "Voron 2.4 " + m[1].str();
        for (const auto& other : others)
            if (std::regex_search(words, other.first))
                return other.second;
    }
    return {};
}

bool HubPrinters::is_a(const json& printer, const std::string& model)
{
    if (model.empty())
        return false;
    if (const std::string known = slicer_model(printer); !known.empty())
        return known == model;
    const std::string maker = model.substr(0, model.find(' '));
    return text(printer, "family") != "bambu" && (boost::icontains(text(printer, "model"), maker) || boost::icontains(text(printer, "name"), maker));
}

bool HubPrinters::some_unknown() const
{
    return std::any_of(m_list.begin(), m_list.end(), [](const json& printer) { return slicer_model(printer).empty(); });
}

bool HubPrinters::picked_by_hand(const std::string& model) const
{
    return std::any_of(m_list.begin(), m_list.end(), [&](const json& printer) { return slicer_model(printer).empty() && is_a(printer, model); });
}

bool HubPrinters::is_hub_preset(const std::string& preset) const { return !wxGetApp().app_config->get(SECTION, preset).empty(); }

std::string HubPrinters::id_of_preset(const Preset& preset)
{
    const GUI_App& app = wxGetApp();
    if (const std::string id = app.app_config->get(SECTION, preset.name); !id.empty())
        return id;
    if (!app.app_config->has_section(SECTION))
        return {};
    const std::string     model = preset.config.opt_string("printer_model");
    std::set<std::string> ids;
    for (const auto& [name, id] : app.app_config->get_section(SECTION))
        if (const Preset* there = app.preset_bundle->printers.find_preset(name, false); there != nullptr && !model.empty() && there->config.opt_string("printer_model") == model)
            ids.insert(id);
    const std::string picked = app.app_config->get(PICKED);
    return ids.size() == 1 ? *ids.begin() : ids.count(picked) != 0 ? picked : std::string();
}

bool HubPrinters::in_charge() const
{
    if (!HubClient::get().known())
        return false;
    const PresetCollection& printers = wxGetApp().preset_bundle->printers;
    return std::any_of(printers.begin(), printers.end(), [this](const Preset& preset) { return !preset.is_system && is_hub_preset(preset.name); });
}

const json* HubPrinters::selected() const
{
    const PresetCollection& printers = wxGetApp().preset_bundle->printers;
    const Preset&           preset   = printers.get_selected_preset();
    const std::string       id       = wxGetApp().app_config->get(SECTION, preset.name);
    const std::string       model    = printers.get_edited_preset().config.opt_string("printer_model");
    const json*             same     = nullptr;
    const json*             picked   = nullptr;
    int                     count    = 0;
    for (const json& printer : m_list) {
        if (!id.empty() && id_of(printer) == id)
            return &printer;
        if (is_a(printer, model)) {
            same = &printer;
            ++count;
            if (id_of(printer) == wxGetApp().app_config->get(PICKED))
                picked = &printer;
        }
    }
    // A printer of another nozzle size, or picked by its model: which one it is, is plain where the hub has just one.
    // Of several, the one picked last: a nozzle of another size takes the slicer's own preset for it.
    return count == 1 ? same : picked;
}

std::string HubPrinters::own_preset_stands_for() const
{
    const PresetCollection& printers = wxGetApp().preset_bundle->printers;
    const Preset&           preset   = printers.get_selected_preset();
    const json*             printer  = preset.is_system ? selected() : nullptr;
    return printer != nullptr ? preset_of(id_of(*printer), preset.name, preset.config.opt_string("printer_model")) : std::string();
}

void HubPrinters::refresh(std::function<void()> then)
{
    if (!HubClient::get().signed_in()) {
        if (then)
            then();
        return;
    }
    HubClient::get().request("GET", "/printers", nullptr, [this, then](const HubReply& reply) {
        const json answer = reply.json();
        if (reply.ok() && answer.is_object() && answer.contains("printers") && answer["printers"].is_array()) {
            const bool first = m_list.empty();
            m_list           = answer["printers"];
            make_presets();
            if (first && !own_preset_stands_for().empty()) // the selector could not tell whose it was before
                wxGetApp().plater()->sidebar().update_all_preset_comboboxes();
        }
        if (then)
            then();
    });
}

std::string HubPrinters::preset_of(const std::string& id, const std::string& name, const std::string& model) const
{
    const GUI_App& app = wxGetApp();
    if (!app.app_config->has_section(SECTION))
        return {};
    for (const auto& [preset, printer] : app.app_config->get_section(SECTION)) {
        const Preset* there = printer != id || preset == name ? nullptr : app.preset_bundle->printers.find_preset(preset, false);
        if (there != nullptr && !there->is_system && there->config.opt_string("printer_model") == model)
            return preset;
    }
    return {};
}

bool HubPrinters::rename_presets(const std::vector<std::pair<std::string, std::string>>& renamed, std::string& selected)
{
    GUI_App&          app      = wxGetApp();
    PresetCollection& printers = app.preset_bundle->printers;
    bool              done     = false;
    for (const auto& [before, name] : renamed) {
        const Preset* old = printers.find_preset(before, false);
        if (old == nullptr)
            continue;
        const Preset copy = *old;
        if (const Preset* there = printers.find_preset(name, false); there == nullptr) {
            Preset moved = copy;
            printers.save_current_preset(name, false, false, &moved);
            if (printers.find_preset(name, false) == nullptr)
                continue;
        } else {
            // Both are here, as after an app from before this one saw the new name, which may not have kept that it made the
            // new one. The old one goes unless they differ: then either was changed, or the new name is the person's own.
            t_config_option_keys differ = there->config.diff(copy.config);
            differ.erase(std::remove(differ.begin(), differ.end(), "printer_settings_id"), differ.end());
            if (!differ.empty())
                continue;
        }
        std::map<std::string, std::string> ours = app.app_config->get_section(SECTION);
        ours[name] = ours[before];
        ours.erase(before);
        app.app_config->set_section(SECTION, ours);
        for (const char* key : {"filament", "filament_colors", "process", "curr_bed_type"}) // what was last used with it
            if (app.app_config->has_printer_setting(before, key))
                app.app_config->set_printer_setting(name, key, app.app_config->get_printer_setting(before, key));
        app.app_config->clear_printer_settings(before);
        // The old one can only be deleted while another is selected.
        printers.select_preset_by_name(name, true);
        app.delete_preset_from_cloud(copy);
        printers.delete_preset(before);
        if (selected == before)
            selected = name;
        BOOST_LOG_TRIVIAL(info) << "HubPrinters: the hub calls " << before << " " << name << " now";
        done = true;
    }
    if (done)
        printers.select_preset_by_name(selected, true);
    return done;
}

void HubPrinters::make_presets()
{
    GUI_App& app = wxGetApp();
    if (m_making || app.plater() == nullptr || app.mainframe == nullptr)
        return;
    PresetCollection& printers = app.preset_bundle->printers;

    std::vector<std::pair<std::string, const json*>> wanted;  // preset name, printer
    std::vector<std::pair<std::string, std::string>> renamed; // the preset's name so far, the hub's name for that printer now
    Ops::InstallPrintersArgs                         install;
    install.changes = Ops::PresetChanges::Discard;
    for (const json& printer : m_list) {
        const std::string model = slicer_model(printer), name = preset_name(text(printer, "name")), id = id_of(printer);
        if (model.empty() || name.empty() || id.empty())
            continue;
        const Preset* there = printers.find_preset(name, false);
        // The hub calls this printer something else now: its preset goes on under the new name. The model has to agree,
        // since another hub counts its printers from one too.
        const std::string before = preset_of(id, name, model);
        if (!before.empty() && (there == nullptr || !there->is_system)) {
            renamed.emplace_back(before, name);
            continue;
        }
        if (there != nullptr) {
            // One the person made themselves under this name stays theirs.
            if (!there->is_system && is_hub_preset(name) && app.app_config->get(SECTION, name) != id)
                app.app_config->set(SECTION, name, id);
            continue;
        }
        Ops::PrinterModel shipped;
        if (!shipped_model(model, shipped)) {
            BOOST_LOG_TRIVIAL(info) << "HubPrinters: no profiles for " << model;
            continue;
        }
        wanted.emplace_back(name, &printer);
        if (std::none_of(install.known.begin(), install.known.end(), [&](const Ops::PrinterModel& known) { return known.model == model; })) {
            install.known.push_back(shipped);
            install.models.push_back({shipped.vendor, shipped.model, shipped.nozzles});
        }
    }
    // Reloading the presets would drop changes the person has not saved: the next refresh after that makes them.
    if ((wanted.empty() && renamed.empty()) || app.has_current_preset_changes() || app.plater()->is_background_process_slicing())
        return;

    m_making                   = true;
    std::string       selected = printers.get_selected_preset_name();
    const bool        first    = !in_charge();
    if (rename_presets(renamed, selected) && wanted.empty()) {
        app.app_config->save();
        if (const auto done = Ops::select_preset({Ops::PresetKind::Printer, selected, Ops::PresetChanges::Discard}); !done)
            BOOST_LOG_TRIVIAL(warning) << "HubPrinters: " << done.refusal().english();
        app.plater()->sidebar().update_all_preset_comboboxes();
    }
    if (wanted.empty()) {
        m_making = false;
        return;
    }
    if (const auto installed = Ops::install_printers(install); !installed) {
        BOOST_LOG_TRIVIAL(warning) << "HubPrinters: " << installed.refusal().english();
        m_making = false;
        return;
    }
    std::string made;
    const std::string before = printers.get_selected_preset_name();
    for (const auto& [name, printer] : wanted) {
        const std::string model = slicer_model(*printer);
        const Preset*     base  = nullptr;
        for (const Preset& preset : printers)
            if (preset.is_system && preset.config.opt_string("printer_model") == model &&
                (base == nullptr || preset.config.opt_string("printer_variant") == "0.4"))
                base = &preset;
        if (base == nullptr)
            continue;
        Preset copy = *base;
        printers.save_current_preset(name, false, false, &copy);
        if (printers.find_preset(name, false) == nullptr)
            continue;
        app.app_config->set(SECTION, name, id_of(*printer));
        if (made.empty())
            made = name;
    }
    printers.select_preset_by_name(before, true);
    app.app_config->save();
    // The first time, the hub's first printer; later, what was selected stays so.
    const std::string next = first && !made.empty() ? made : selected;
    if (const auto done = Ops::select_preset({Ops::PresetKind::Printer, next, Ops::PresetChanges::Discard}); !done)
        BOOST_LOG_TRIVIAL(warning) << "HubPrinters: " << done.refusal().english();
    app.plater()->sidebar().update_all_preset_comboboxes();
    m_making = false;
}

void HubPrinters::sync_nozzles(Nozzles why)
{
    const bool asked = why == Nozzles::Asked;
    if (!HubClient::get().signed_in()) {
        if (asked)
            tell(_L("Sign in to your hub to get the printer's nozzles."), true);
        return;
    }
    const json* printer = selected();
    if (printer == nullptr) {
        if (asked)
            tell(_L("Pick one of your hub's printers first."), true);
        return;
    }
    wxGetApp().app_config->set(PICKED, id_of(*printer));
    const std::string name = text(*printer, "name");
    HubClient::get().request("GET", "/printers/" + Http::url_encode(name) + "/nozzles", nullptr, [this, name, why, asked](const HubReply& reply) {
        if (reply.ok())
            apply_nozzles(reply.json(), name, why);
        else if (asked)
            tell(from_u8(reply.why()), true);
    });
}

void HubPrinters::apply_nozzles(const json& held, const std::string& printer, Nozzles why)
{
    if (const json* now = selected(); now == nullptr || text(*now, "name") != printer || wxGetApp().plater()->is_background_process_slicing())
        return; // the person went on

    static const std::map<std::string, NozzleVolumeType> flows{{"Standard", nvtStandard}, {"High Flow", nvtHighFlow}, {"TPU High Flow", nvtTPUHighFlow},
                                                               {"TPU285", nvtTPU285}, {"E3D High Flow", nvtE3DHighFlow}};
    std::vector<Sidebar::InstalledNozzle> nozzles;
    const auto add = [&nozzles](const json& entry, int side, int place) {
        const auto size = entry.find("diameter_mm");
        const auto flow = flows.find(text(entry, "volume_type"));
        if (size != entry.end() && size->is_number() && flow != flows.end())
            nozzles.push_back({side, size->get<double>(), flow->second, place});
    };
    const auto number = [](const json& entry, const char* key) {
        const auto it = entry.find(key);
        return it != entry.end() && it->is_number_integer() ? it->get<int>() : -1;
    };
    bool told = held.is_object();
    if (told && held.contains("nozzles") && held["nozzles"].is_array())
        for (const json& entry : held["nozzles"])
            if (entry.is_object()) {
                told = told && text(entry, "source") != "default"; // the hub's guess for a printer that tells none
                add(entry, number(entry, "extruder_index"), -1);
            }
    if (!told || nozzles.empty()) {
        if (why == Nozzles::Asked)
            tell(format_wxstr(_L("%1% doesn't tell the hub which nozzles it has. Set the size and flow type here yourself."), from_u8(printer)), true);
        return;
    }
    constexpr int RACK = 16; // the printers count a rack's positions from here
    if (held.contains("rack") && held["rack"].is_array())
        for (const json& entry : held["rack"])
            if (entry.is_object() && number(entry, "id") >= RACK)
                add(entry, 0, number(entry, "id") - RACK);

    const Sidebar::NozzleFit fit = wxGetApp().sidebar().fit_nozzles(nozzles, why == Nozzles::ThisSize);
    if (fit.sizes.empty()) {
        if (why == Nozzles::Asked)
            tell(format_wxstr(_L("The slicer has no profile for the nozzles %1% has."), from_u8(printer)), true);
        return;
    }
    const auto size = [](double value) { return wxString::Format("%g mm", value); };
    const auto flow = [](NozzleVolumeType type) { return type == nvtHybrid ? _L("standard and high flow") : type == nvtStandard ? _L("standard") : type == nvtHighFlow ? _L("high flow") : from_u8(get_nozzle_volume_type_string(type)); };
    const bool two  = fit.sizes.size() == 2, alike = !two || std::abs(fit.sizes[0] - fit.sizes[1]) < 0.05;
    if (!fit.fits) {
        const wxString wanted = alike ? size(fit.sizes[0]) : size(fit.sizes[0]) + " / " + size(fit.sizes[1]);
        tell(format_wxstr(_L("%1% has no %2% nozzle for this. Press the sync button beside Printer to set up the nozzles it has."), from_u8(printer), wanted), true);
        return;
    }
    // Said too where the person can choose between sizes, since a side may have none of this one.
    const bool all = std::find(fit.usable.begin(), fit.usable.end(), false) == fit.usable.end();
    if (!fit.changed && all && why != Nozzles::Asked && (why != Nozzles::Picked || fit.other_sizes.empty()))
        return;
    wxString what;
    if (!two)
        what = size(fit.sizes[0]) + " " + flow(fit.flows[0]);
    else
        for (size_t i = 0; i < 2; ++i)
            what += (i == 0 ? _L("left") : ", " + _L("right")) + " " + (fit.usable[i] ? size(fit.sizes[i]) + " " + flow(fit.flows[i]) : _L("none of this size"));
    wxString message = format_wxstr(_L("Set up for the nozzles in %1%: %2%."), from_u8(printer), what);
    if (!fit.other_sizes.empty())
        message += "\n" + format_wxstr(_L("It also has %1% mm: pick that size on the nozzle card to use it."), from_u8(boost::join(fit.other_sizes, ", ")));
    tell(message);
}

void HubPrinters::sync_filaments()
{
    if (!HubClient::get().signed_in()) {
        tell(_L("Sign in to your hub to get the filament that's loaded."), true);
        return;
    }
    const json* printer = selected();
    if (printer == nullptr && m_list.empty()) {
        refresh([this] {
            if (selected() != nullptr)
                sync_filaments();
            else
                tell(_L("Pick one of your hub's printers first."), true);
        });
        return;
    }
    if (printer == nullptr) {
        tell(_L("Pick one of your hub's printers first."), true);
        return;
    }
    const std::string name = text(*printer, "name");
    HubClient::get().request("GET", "/printers/" + Http::url_encode(name) + "/loaded", nullptr, [this, name](const HubReply& reply) {
        if (!reply.ok()) {
            tell(from_u8(reply.why()), true);
            return;
        }
        apply_loaded(reply.json(), name);
    });
}

void HubPrinters::apply_loaded(const json& loaded, const std::string& printer)
{
    GUI_App&      app    = wxGetApp();
    PresetBundle& bundle = *app.preset_bundle;
    if (const json* now = selected(); now == nullptr || text(*now, "name") != printer)
        return; // the person went on to another printer

    // The keys of the slicer's own list of slots: the main (right) toolhead's slots first, each by unit and place. A printer
    // with a spool on each toolhead has them in the order of its toolheads.
    std::map<int, DynamicPrintConfig> slots;
    std::set<int>                     bare; // toolheads with nothing in them
    const auto                        items = loaded.is_object() ? loaded.find("slots") : loaded.end();
    if (loaded.is_object() && items != loaded.end() && items->is_array())
        for (const json& slot : *items) {
            const json  none     = json::object();
            const json& assigned = slot.contains("assignment") && slot["assignment"].is_object() ? slot["assignment"] : none;
            const bool  told     = slot.contains("live") && slot["live"].is_object();
            const json& live     = told ? slot["live"] : none;
            const int   ams      = slot.value("ams_id", json()).is_number_integer() ? slot["ams_id"].get<int>() : 0;
            const int   tray     = slot.value("tray_id", json()).is_number_integer() ? slot["tray_id"].get<int>() : 0;
            const int   side     = slot.value("extruder_index", json()).is_number_integer() ? slot["extruder_index"].get<int>() : 0;
            const bool  head     = text(slot, "ams_type") == "Toolhead";
            // What the printer reports counts, an empty slot too. The spool the hub wrote down for the slot fills in only where
            // the printer says nothing about its filament: that spool may have been taken out long ago.
            const std::string type = text(told ? live : assigned, told ? "tray_type" : "material");
            if (type.empty()) {
                if (head)
                    bare.insert(tray);
                continue;
            }
            const std::string written = rgb(text(assigned, "color"));
            const std::string seen    = told ? rgb(text(live, "tray_color")) : written;
            const std::string color   = seen.empty() ? "#CECECE" : seen;
            const bool        spool   = !told || same_spool(type, color, text(assigned, "material"), written);

            // The slicer's id of the filament: what the printer read or was told, else what the hub's spool is set to, both the
            // printer's own ids where the profiles here go by OrcaSlicer's. Else the profile of the spool's brand and kind, and
            // unknown takes the generic preset of the material.
            std::string filament = text(live, "tray_info_idx");
            if (const std::string own = text(assigned, "slicer_preset"); filament.empty() && spool && own.size() <= 10 && own.find(' ') == std::string::npos)
                filament = own;
            if (!filament.empty())
                filament = BBLPrinterAgent::orca_filament_id(filament);
            else {
                std::string brand = text(live, "tray_vendor"), kind = text(live, "tray_subtype");
                if (brand.empty() && spool)
                    brand = text(assigned, "brand");
                if (kind.empty() && boost::istarts_with(text(live, "tray_sub_brands"), type + " "))
                    kind = text(live, "tray_sub_brands").substr(type.size() + 1);
                filament = SnapmakerPrinterAgent::find_closest_color_preset_by_vendor_and_type(bundle.filaments, brand, type, kind, color.substr(1) + "FF");
                if (filament.empty())
                    filament = UNKNOWN_FILAMENT_ID;
            }
            const auto info = bundle.get_filament_by_filament_id(filament);

            DynamicPrintConfig config;
            config.set_key_value("filament_id", new ConfigOptionStrings{filament});
            config.set_key_value("tag_uid", new ConfigOptionStrings{""});
            config.set_key_value("ams_id", new ConfigOptionStrings{std::to_string(ams)});
            config.set_key_value("slot_id", new ConfigOptionStrings{std::to_string(tray)});
            config.set_key_value("filament_type", new ConfigOptionStrings{type});
            config.set_key_value("tray_name", new ConfigOptionStrings{text(slot, "label").empty() ? type : text(slot, "label")});
            config.set_key_value("filament_colour", new ConfigOptionStrings{color});
            config.set_key_value("filament_multi_colour", new ConfigOptionStrings{color});
            config.set_key_value("filament_colour_type", new ConfigOptionStrings{"1"});
            config.set_key_value("filament_exist", new ConfigOptionBools{true});
            config.set_key_value("filament_slot_placeholder", new ConfigOptionBools{false});
            config.set_key_value("filament_is_support", new ConfigOptionBools{info.has_value() && info->is_support});
            slots.emplace((side == 1 && !head ? 0 : 0x10000) + ams * 4 + tray, std::move(config));
        }
    // Filament N is toolhead N, so an empty toolhead before a loaded one keeps its place with the project's own filament, as
    // OrcaSlicer's sync with the printer itself has it. Empty ones after the last loaded one are left off the list.
    const int last = slots.empty() ? -1 : slots.rbegin()->first;
    for (const int tray : bare)
        if (const int key = 0x10000 + 255 * 4 + tray; key < last) {
            DynamicPrintConfig config;
            for (const char* name : {"filament_id", "tag_uid", "filament_type", "filament_colour", "filament_multi_colour", "filament_colour_type"})
                config.set_key_value(name, new ConfigOptionStrings{""});
            config.set_key_value("ams_id", new ConfigOptionStrings{"255"});
            config.set_key_value("slot_id", new ConfigOptionStrings{std::to_string(tray)});
            config.set_key_value("tray_name", new ConfigOptionStrings{"T" + std::to_string(tray + 1)});
            config.set_key_value("filament_exist", new ConfigOptionBools{false});
            config.set_key_value("filament_slot_placeholder", new ConfigOptionBools{true});
            config.set_key_value("filament_is_support", new ConfigOptionBools{false});
            slots.emplace(key, std::move(config));
        }
    std::vector<std::string> empty_heads;
    for (const int tray : bare)
        empty_heads.push_back("T" + std::to_string(tray + 1));
    if (slots.empty()) {
        tell(format_wxstr(_L("%1% has no filament loaded that the hub knows of."), from_u8(printer)), true);
        return;
    }

    // A project with parts on its plates is asked which loaded filament each of its own takes. An empty one takes the list.
    bool                      overwrite = true;
    std::map<int, AMSMapInfo> picked;
    if (!app.model().objects.empty()) {
        if (m_asking)
            return; // the button was pressed twice before the hub answered
        m_asking = true;
        HubSyncDialog dialog(app.mainframe, printer, loaded, slots);
        const bool    yes = dialog.ShowModal() == wxID_OK;
        m_asking          = false;
        if (!yes)
            return;
        overwrite = dialog.overwrite();
        picked    = dialog.picked();
        // With nothing matched and nothing to add, there is nothing to sync.
        const bool adds = app.app_config->get_bool("enable_append_color_by_sync_ams") && app.app_config->get("sync_ams_filament_mode") != "1";
        if (!overwrite && !adds && std::all_of(picked.begin(), picked.end(), [](const auto& to) { return to.second.slot_id.empty(); })) {
            tell(_L("The filament list stays as it is."));
            return;
        }
    }
    bundle.filament_ams_list              = std::move(slots);
    const Sidebar::AmsSyncApplied applied = app.plater()->sidebar().apply_ams_sync(overwrite, picked, true, {});
    if (applied.filaments == 0)
        tell(format_wxstr(_L("Nothing that %1% has loaded fits its printer preset."), from_u8(printer)), true);
    else {
        wxString message = overwrite ? format_wxstr(_L("Filament list filled with what %1% has loaded."), from_u8(printer)) :
                                       format_wxstr(_L("The project's filaments are matched to what %1% has loaded."), from_u8(printer));
        if (!empty_heads.empty())
            message += "\n" + format_wxstr(_L("Nothing is loaded in %1%."), from_u8(boost::join(empty_heads, ", ")));
        tell(message);
    }
}

}} // namespace Slic3r::GUI
