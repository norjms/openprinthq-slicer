#include "HubDialogs.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <set>

#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <wx/base64.h>
#include <wx/filedlg.h>
#include <wx/image.h>
#include <wx/mstream.h>

#include "HubApp.hpp"
#include "HubFiles.hpp"
#include "HubPrinters.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Color.hpp"
#include "libslic3r/Format/bbs_3mf.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r_version.h"
#include "slic3r/GUI/3DScene.hpp"
#include "slic3r/GUI/AboutDialog.hpp"
#include "slic3r/GUI/BuildCommit.hpp"
#include "slic3r/GUI/DeviceCore/DevConfigUtil.h"
#include "slic3r/GUI/DeviceManager.hpp"
#include "slic3r/GUI/FilamentBitmapUtils.hpp"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "slic3r/GUI/MainFrame.hpp"
#include "slic3r/GUI/PartPlate.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/UpdateHelper/ReleaseSignature.hpp"
#include "slic3r/Utils/NetworkAgent.hpp"

namespace Slic3r { namespace GUI {

using json = nlohmann::json;

namespace {

std::string word(const json& object, const char* key)
{
    const auto it = object.is_object() ? object.find(key) : object.end();
    return object.is_object() && it != object.end() && it->is_string() ? it->get<std::string>() : std::string();
}

// A path below the hub's API and nowhere else.
bool api_path(const std::string& path)
{
    return path.size() > 1 && path[0] == '/' && path[1] != '/' && path.find("..") == std::string::npos && path.find('\\') == std::string::npos &&
           path.find('#') == std::string::npos;
}

std::string data_url(const ThumbnailData& picture)
{
    if (!picture.is_valid())
        return {};
    wxImage image(int(picture.width), int(picture.height));
    image.InitAlpha();
    for (unsigned int r = 0; r < picture.height; ++r)
        for (unsigned int c = 0; c < picture.width; ++c) {
            const unsigned char* px = picture.pixels.data() + 4 * ((picture.height - 1 - r) * picture.width + c);
            image.SetRGB(int(c), int(r), px[0], px[1], px[2]);
            image.SetAlpha(int(c), int(r), px[3]);
        }
    if (picture.width > 360)
        image.Rescale(360, int(360 * picture.height / picture.width), wxIMAGE_QUALITY_HIGH);
    wxMemoryOutputStream out;
    if (!image.SaveFile(out, wxBITMAP_TYPE_PNG))
        return {};
    std::vector<char> bytes(size_t(out.GetSize()));
    out.CopyTo(bytes.data(), bytes.size());
    return "data:image/png;base64," + into_u8(wxBase64Encode(bytes.data(), bytes.size()));
}

// A plate's picture with its filaments in other colors, the way OrcaSlicer's sync window shows it (SyncAmsInfoDialog::
// change_default_normal): `flat` is the picture without light, whose alpha says which filament a pixel shows.
ThumbnailData recolored(const ThumbnailData& lit, const ThumbnailData& flat, const std::vector<wxColour>& from, const std::vector<wxColour>& to)
{
    if (!lit.is_valid() || !flat.is_valid() || lit.width != flat.width || lit.height != flat.height)
        return lit;
    using Rgb        = std::array<int, 3>;
    const auto drawn = [](const std::vector<wxColour>& colors) {
        std::vector<Rgb> out;
        for (const wxColour& c : colors) {
            const ColorRGBA shown = adjust_color_for_rendering({c.Red() / 255.f, c.Green() / 255.f, c.Blue() / 255.f, c.Alpha() / 255.f});
            out.push_back({int(shown.r() * 255.f), int(shown.g() * 255.f), int(shown.b() * 255.f)});
        }
        return out;
    };
    const std::vector<Rgb> was = drawn(from), now = drawn(to);
    const int              w = int(lit.width), h = int(lit.height);
    // The filament of a pixel, or -1 where two meet and the picture mixes their colors.
    const auto filament = [&](int x, int y) {
        const unsigned char* px = flat.pixels.data() + 4 * (y * w + x);
        const int            id = 255 - px[3];
        if (px[3] == 0 || id >= int(was.size()) || id >= int(now.size()))
            return -1;
        for (int i = 0; i < 3; ++i)
            if (std::abs(px[i] - was[id][i]) > 3)
                return -1;
        return id;
    };
    ThumbnailData out;
    out.set(lit.width, lit.height);
    out.pixels = lit.pixels;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t at = 4 * (size_t(y) * w + x);
            if (lit.pixels[at + 3] == 0)
                continue;
            int id = filament(x, y);
            for (int beside = 0; id < 0 && beside < 9; ++beside)
                if (const int nx = x + beside % 3 - 1, ny = y + beside / 3 - 1; nx >= 0 && nx < w && ny >= 0 && ny < h)
                    id = filament(nx, ny);
            if (id < 0 || was[id] == now[id])
                continue;
            const unsigned char* px     = lit.pixels.data() + at;
            const int            before = was[id][0] + was[id][1] + was[id][2], light = px[0] + px[1] + px[2];
            for (int i = 0; i < 3; ++i)
                out.pixels[at + i] = (unsigned char) std::clamp(light >= before ? now[id][i] + px[i] - was[id][i] : now[id][i] * light / before, 0, 255);
        }
    return out;
}

// The colors of the project's filaments, a mixed one's from what it is mixed of.
std::vector<wxColour> filament_colors(std::vector<std::string> colors)
{
    std::vector<wxColour> out;
    for (const std::string& color : colors)
        out.emplace_back(from_u8(color));
    recompute_mixed_slot_colors(out, wxGetApp().preset_bundle->project_config);
    return out;
}

std::string file_name(std::string name)
{
    for (char& c : name)
        if (std::string("<>[]:/\\|?*\"").find(c) != std::string::npos || (unsigned char) c < 32)
            c = '_';
    while (!name.empty() && (name.back() == ' ' || name.back() == '.'))
        name.pop_back();
    return name.empty() ? std::string("Project") : name;
}

constexpr const char* PRINT_SETTINGS[] = {"timelapse", "bed_leveling", "flow_cali", "nozzle_offset_cali"};

// What OrcaSlicer's own Send print job window asks for a kind of printer, and the choices it gives: the rules of
// SelectMachineDialog::update_option_opts over the same list of printers. Nothing for a printer that list doesn't have.
json print_settings(const std::string& type, const std::vector<std::string>& filament_ids)
{
    const json can = type.empty() ? json() : DevPrinterConfigUtil::get_value_from_config<json>(type, "print");
    if (!can.is_object() || can.empty())
        return json::object();
    const auto yes   = [&can](const char* key) { const auto it = can.find(key); return it != can.end() && it->is_boolean() && it->get<bool>(); };
    const json three = {"auto", "on", "off"}, two = {"on", "off"};
    json       offers{{"timelapse", two}};
    if (const auto level = can.find("support_bed_leveling"); level != can.end() && level->is_number_integer() && level->get<int>() > 0)
        offers["bed_leveling"] = level->get<int>() == 2 ? three : two;
    if (yes("support_flow_calibration") && !MachineObject::is_series_p(DevPrinterConfigUtil::get_printer_series_str(type))) {
        // Auto needs every filament to allow it, which TPU and the like don't.
        const auto   not_these = DevPrinterConfigUtil::get_unsupport_auto_cali_filaments(type);
        auto* const  agent     = wxGetApp().getAgent();
        const bool   all       = std::none_of(filament_ids.begin(), filament_ids.end(), [&](const std::string& id) {
            return std::find(not_these.begin(), not_these.end(), agent ? agent->from_orca_filament_id(id) : id) != not_these.end();
        });
        offers["flow_cali"] = yes("support_auto_flow_calibration") && all ? three : two;
    }
    if (yes("support_nozzle_offset_calibration"))
        offers["nozzle_offset_cali"] = three;
    return offers;
}

} // namespace

// ---- HubDialog ----

HubDialog::HubDialog(wxWindow* parent, const std::string& page, const wxString& title, const wxSize& size, const wxSize& min_size)
    : WebViewHostDialog(parent, wxID_ANY, title)
{
    create_webview("web/openprinthq/" + page, title, size, min_size);
}

HubDialog::~HubDialog() { m_alive->store(false); }

void HubDialog::close(int code)
{
    // Out of the web view's message callback, whose stack must not lose its window.
    CallAfter([this, code] {
        if (IsModal())
            EndModal(code);
        else
            Close();
    });
}

void HubDialog::answer(const json& id, json result)
{
    result["command"] = "answer";
    result["id"]      = id;
    call_web_handler(result);
}

void HubDialog::answer(const json& id, const HubReply& reply)
{
    json body = reply.json();
    if (body.is_discarded())
        body = nullptr;
    answer(id, json{{"status", reply.status}, {"body", body}, {"why", reply.ok() ? std::string() : reply.why()},
                    {"trouble", reply.trouble() == OpenPrintHQ::HubTrouble::None ? "" : reply.trouble() == OpenPrintHQ::HubTrouble::UnknownCertificate ? "certificate" : "other"}});
}

void HubDialog::on_script_message(const json& payload)
{
    const std::string command = word(payload, "command");
    const json        id      = payload.value("id", json());
    HubClient&        hub     = HubClient::get();
    if (command == "ready") {
        json begin       = start();
        begin["command"] = "start";
        begin["hub"]     = hub.state();
        call_web_handler(begin);
    } else if (command == "close_page")
        close(wxID_CANCEL);
    else if (command == "api") {
        const std::string path = word(payload, "path"), method = word(payload, "method");
        if (!api_path(path) || (method != "GET" && method != "POST" && method != "DELETE")) {
            answer(id, HubReply{400, "", ""});
            return;
        }
        hub.request(method, path, payload.value("body", json()), while_open([this, id](const HubReply& reply) { answer(id, reply); }));
    } else if (command == "picture") {
        const std::string path = word(payload, "path");
        if (!api_path(path)) {
            answer(id, HubReply{400, "", ""});
            return;
        }
        hub.request("GET", path, nullptr, while_open([this, id](const HubReply& reply) {
                        json result{{"status", reply.status}};
                        if (reply.ok()) {
                            const bool png = reply.body.compare(0, 4, "\x89PNG") == 0, webp = reply.body.compare(0, 4, "RIFF") == 0;
                            result["picture"] = std::string("data:image/") + (png ? "png" : webp ? "webp" : "jpeg") + ";base64," +
                                                into_u8(wxBase64Encode(reply.body.data(), reply.body.size()));
                        }
                        answer(id, result);
                    }));
    } else if (command == "open_hub") {
        // A page of the hub, in the person's own browser.
        const std::string path = word(payload, "path");
        if (hub.known() && (path.empty() || (path[0] == '/' && (path.size() == 1 || path[1] != '/'))))
            wxLaunchDefaultBrowser(from_u8(hub.hub() + path));
    } else if (command == "sign_in") {
        CallAfter([this] {
            HubConnectDialog dialog(this, false);
            dialog.ShowModal();
            Raise();
            call_web_handler(json{{"command", "hub"}, {"hub", HubClient::get().state()}});
        });
    } else if (!on_command(command, payload))
        BOOST_LOG_TRIVIAL(debug) << "HubDialog: unknown command " << command;
}

// ---- HubConnectDialog ----

HubConnectDialog::HubConnectDialog(wxWindow* parent, bool first_run)
    : HubDialog(parent, "connect.html", first_run ? wxString("OpenPrintHQ") : _L("Connect to your hub"), wxSize(980, 660), wxSize(760, 560)),
      m_first_run(first_run)
{}

HubConnectDialog::~HubConnectDialog() { HubClient::get().cancel_browser_sign_in(); }

json HubConnectDialog::start() { return json{{"first_run", m_first_run}, {"text", m_text}}; }

bool HubConnectDialog::on_command(const std::string& command, const json& payload)
{
    HubClient& hub  = HubClient::get();
    const json id   = payload.value("id", json());
    const auto kind = [](OpenPrintHQ::HubInvite::Kind k) {
        using Kind = OpenPrintHQ::HubInvite::Kind;
        return k == Kind::Code ? "code" : k == Kind::Pairing ? "link" : k == Kind::Address ? "address" : k == Kind::Damaged ? "damaged" : "none";
    };
    if (command == "read") {
        // What the pasted text is. The secret stays here.
        const OpenPrintHQ::HubInvite invite = OpenPrintHQ::read_invite(word(payload, "text"));
        answer(id, json{{"status", 200}, {"body", {{"kind", kind(invite.kind)}, {"hub", invite.hub}}}});
    } else if (command == "look") {
        const OpenPrintHQ::HubInvite invite = OpenPrintHQ::read_invite(word(payload, "text"));
        auto                         done   = while_open([this, id](const HubReply& reply) { answer(id, reply); });
        if (invite.kind == OpenPrintHQ::HubInvite::Kind::Pairing)
            hub.look_at_link(invite, done);
        else
            hub.look_at_hub(invite.hub, done);
    } else if (command == "sign_in_link" || command == "sign_in_browser") {
        const OpenPrintHQ::HubInvite invite = OpenPrintHQ::read_invite(word(payload, "text"));
        const auto                   done   = while_open([this, id](const std::string& why) {
            Raise();
            answer(id, json{{"status", why.empty() ? 200 : 400}, {"why", why}, {"hub", HubClient::get().state()}});
        });
        if (command == "sign_in_link")
            hub.sign_in_with_link(invite, done);
        else
            hub.sign_in_with_browser(invite.hub, invite.kind == OpenPrintHQ::HubInvite::Kind::Code ? invite.secret : std::string(), done);
    } else if (command == "stop_waiting")
        hub.cancel_browser_sign_in();
    else if (command == "file") {
        CallAfter([this, id] {
            wxFileDialog dialog(this, _L("Choose the setup file from your hub:"), "", "", "OpenPrintHQ (*.txt;*.ophq)|*.txt;*.ophq|*|*", wxFD_OPEN | wxFD_FILE_MUST_EXIST);
            const int    chosen = dialog.ShowModal();
            restore_z_order();
            std::string text;
            if (chosen == wxID_OK) {
                boost::system::error_code ec;
                if (boost::filesystem::file_size(into_path(dialog.GetPath()), ec) < 100000 && !ec)
                    load_string_file(into_path(dialog.GetPath()), text);
            }
            answer(id, json{{"status", chosen == wxID_OK ? 200 : 0}, {"text", text}});
        });
    } else if (command == "finish")
        close(wxID_OK);
    else if (command == "certificate")
        wxLaunchDefaultBrowser(HubApp::CERTIFICATE_URL);
    else
        return false;
    return true;
}

// ---- HubSendDialog ----

HubSendDialog::HubSendDialog(wxWindow* parent, int plate, bool project_only)
    : HubDialog(parent, "send.html", _L("Send to hub"), wxSize(1080, 720), wxSize(860, 600)), m_plate(plate), m_project_only(project_only)
{}

json HubSendDialog::start()
{
    Plater&             plater = *wxGetApp().plater();
    PartPlateList&      list   = plater.get_partplate_list();
    PresetBundle&       bundle = *wxGetApp().preset_bundle;
    const auto&         edited = bundle.printers.get_edited_preset().config;
    const std::string   model  = edited.opt_string("printer_model");
    DynamicPrintConfig  config = bundle.full_config();
    const auto*         types  = config.option<ConfigOptionStrings>("filament_type");
    const auto*         colors = bundle.project_config.option<ConfigOptionStrings>("filament_colour");
    const auto*         size   = edited.option<ConfigOptionFloats>("nozzle_diameter");

    json plates = json::array();
    for (int i = 0; i < list.get_plate_count(); ++i) {
        PartPlate* plate = list.get_plate(i);
        if (plate == nullptr || plate->empty())
            continue;
        json item{{"plate", i}, {"number", i + 1}, {"name", plate->get_plate_name()}, {"sliced", plate->is_slice_result_ready_for_print()}};
        if (!plate->thumbnail_data.is_valid())
            plater.update_all_plate_thumbnails(false);
        item["picture"] = data_url(plate->thumbnail_data);
        if (GCodeProcessorResult* result = plate->get_slice_result(); result != nullptr && item["sliced"].get<bool>()) {
            item["seconds"] = std::lround(result->print_statistics.modes[size_t(PrintEstimatedStatistics::ETimeMode::Normal)].time);
            PlateData data;
            data.parse_filament_info(result);
            double grams     = 0.;
            json   filaments = json::array();
            for (const FilamentInfo& used : data.slice_filaments_info) {
                grams += used.used_g;
                const size_t slot = size_t(used.id);
                filaments.push_back({{"slot", used.id + 1}, {"grams", std::round(used.used_g * 10.) / 10.},
                                     {"type", types != nullptr && slot < types->size() ? types->get_at(slot) : std::string()},
                                     {"color", colors != nullptr && slot < colors->size() ? colors->get_at(slot) : std::string()}});
                // Which nozzle prints it, as the printer counts them (0 right, 1 left); only a printer with two has a choice.
                if (size != nullptr && size->values.size() > 1)
                    if (const int nozzle = plate->get_physical_extruder_by_filament_id(config, used.id + 1); nozzle >= 0)
                        filaments.back()["nozzle"] = nozzle;
                // The nozzle it was sliced for, and which of them where a rack has several alike.
                if (used.nozzle_diameter > 0.) {
                    filaments.back()["size"]  = std::round(used.nozzle_diameter * 100.) / 100.;
                    filaments.back()["flow"]  = used.nozzle_volume_type;
                    filaments.back()["group"] = used.group_id;
                }
            }
            item["grams"]     = std::round(grams * 10.) / 10.;
            item["filaments"] = std::move(filaments);
        }
        plates.push_back(std::move(item));
    }

    // Which of the hub's printers are the kind the plates are sliced for; the page has their live state from the hub.
    json same = json::array();
    for (const json& printer : HubPrinters::get().list())
        if (HubPrinters::is_a(printer, model))
            same.push_back(printer.value("name", ""));
    const json*       selected = HubPrinters::get().selected();
    const std::string project  = into_u8(plater.get_project_name());
    // The settings are kept for each kind of printer, under the names OrcaSlicer keeps them.
    const std::string type = bundle.printers.get_edited_preset().get_printer_type(&bundle);
    m_kind                 = type.empty() ? model : type;
    std::vector<std::string> ids;
    if (const auto* all = config.option<ConfigOptionStrings>("filament_ids"); all != nullptr)
        for (const json& plate : plates)
            for (const json& used : plate.value("filaments", json::array()))
                if (const int slot = used.value("slot", 0); slot > 0 && size_t(slot) <= all->size())
                    ids.push_back(all->get_at(size_t(slot - 1)));
    json saved = json::object();
    for (const char* key : PRINT_SETTINGS)
        if (const std::string value = wxGetApp().app_config->get(m_kind, key); !value.empty())
            saved[key] = value;
    if (!type.empty() && DevPrinterConfigUtil::get_value_from_config<std::string>(type, "printer_arch") == "i3")
        saved["timelapse"] = "off"; // as OrcaSlicer starts it on these every time
    json              kind{{"model", model}, {"nozzle", size != nullptr && !size->values.empty() ? size->values.front() : 0.4}};
    return json{{"plates", plates}, {"asked", m_plate}, {"project_only", m_project_only}, {"project", project}, {"sliced_for", kind},
                {"same", same}, {"selected", selected != nullptr ? selected->value("name", "") : std::string()},
                {"file", HubFiles::note(plater.get_project_filename(".3mf"))}, {"offers", print_settings(type, ids)}, {"saved", saved}};
}

void HubSendDialog::upload(const json& payload)
{
    const json     id     = payload.value("id", json());
    Plater&        plater = *wxGetApp().plater();
    const int      plate  = payload.value("plate", -1);
    const std::string path = word(payload, "path");
    if (!api_path(path))
        return answer(id, HubReply{400, "", ""});

    // The project file as Ctrl+S writes it (plate -1), or one plate's sliced file as a printer gets it.
    boost::filesystem::path& file = m_files[plate];
    if (file.empty()) {
        const boost::filesystem::path folder = boost::filesystem::path(data_dir()) / "hub" / "sending";
        boost::system::error_code     ec;
        boost::filesystem::create_directories(folder, ec);
        file = folder / (boost::filesystem::unique_path("%%%%%%%%").string() + (plate < 0 ? ".3mf" : ".gcode.3mf"));
        const SaveStrategy how = plate < 0 ? SaveStrategy::SplitModel | SaveStrategy::ShareMesh | SaveStrategy::Silence :
                                             SaveStrategy::Silence | SaveStrategy::SkipModel | SaveStrategy::WithGcode | SaveStrategy::SkipAuxiliary;
        if (plater.export_3mf(file, how, plate < 0 ? -1 : plate) < 0 || !boost::filesystem::exists(file)) {
            file.clear();
            answer(id, json{{"status", 500}, {"why", _u8L("The plate's file could not be made on this computer.")}});
            return;
        }
    }
    std::vector<std::pair<std::string, std::string>> fields;
    if (const auto more = payload.find("fields"); more != payload.end() && more->is_object())
        for (const auto& [key, value] : more->items())
            if (value.is_string() || value.is_number())
                fields.emplace_back(key, value.is_string() ? value.get<std::string>() : value.dump());
    const std::string name = file_name(word(payload, "name")) + (plate < 0 ? ".3mf" : ".gcode.3mf");
    HubClient::get().upload(path, file, name, fields,
                            while_open([this, id](int percent) { call_web_handler(json{{"command", "progress"}, {"id", id}, {"percent", percent}}); }),
                            while_open([this, id](const HubReply& reply) { answer(id, reply); }));
}

bool HubSendDialog::on_command(const std::string& command, const json& payload)
{
    if (command == "upload")
        // Making the file draws the plate's pictures, which must not run in the web view's callback.
        CallAfter([this, payload] { upload(payload); });
    else if (command == "remember") {
        const std::string key = word(payload, "key"), value = word(payload, "value");
        const auto        is  = [](const std::string& text, auto& list) { return std::find(std::begin(list), std::end(list), text) != std::end(list); };
        constexpr const char* values[] = {"auto", "on", "off"};
        if (!m_kind.empty() && is(key, PRINT_SETTINGS) && is(value, values))
            wxGetApp().app_config->set(m_kind, key, value);
    } else if (command == "sent") {
        m_sent = from_u8(word(payload, "text"));
        close(wxID_OK);
    } else
        return false;
    return true;
}

// ---- HubSyncDialog ----

HubSyncDialog::HubSyncDialog(wxWindow* parent, const std::string& printer, const json& loaded, const std::map<int, DynamicPrintConfig>& slots)
    : HubDialog(parent, "sync.html", _L("Sync filament"), wxSize(1000, 700), wxSize(860, 600)), m_printer(printer), m_loaded(loaded)
{
    for (const auto& [key, slot] : slots)
        m_order.push_back({{"ams_id", std::atoi(slot.opt_string("ams_id", 0u).c_str())}, {"tray_id", std::atoi(slot.opt_string("slot_id", 0u).c_str())},
                           {"empty", slot.opt_bool("filament_slot_placeholder", 0u)}});
    // Drawn here, since that must not run in the web view's callback.
    wxGetApp().plater()->update_all_plate_thumbnails(true);
}

json HubSyncDialog::start()
{
    Plater&            plater = *wxGetApp().plater();
    PartPlateList&     list   = plater.get_partplate_list();
    PresetBundle&      bundle = *wxGetApp().preset_bundle;
    DynamicPrintConfig config = bundle.full_config();
    const auto*        types  = config.option<ConfigOptionStrings>("filament_type");
    const auto&        colors = bundle.project_config.option<ConfigOptionStrings>("filament_colour")->values;

    json          plates = json::array();
    std::set<int> used;
    for (int i = 0; i < list.get_plate_count(); ++i) {
        PartPlate* plate = list.get_plate(i);
        if (plate == nullptr || plate->empty())
            continue;
        for (const int id : plate->get_extruders(true))
            used.insert(id);
        plates.push_back({{"plate", i}, {"number", i + 1}, {"name", plate->get_plate_name()}, {"current", i == list.get_curr_plate_index()},
                          {"picture", data_url(plate->thumbnail_data)}});
    }
    json filaments = json::array();
    for (size_t i = 0; i < bundle.filament_presets.size(); ++i) {
        const Preset* preset = bundle.filaments.find_preset(bundle.filament_presets[i]);
        filaments.push_back({{"slot", i + 1}, {"type", types != nullptr && i < types->size() ? types->get_at(i) : std::string()},
                             {"color", i < colors.size() ? colors[i] : std::string()}, {"name", preset != nullptr ? preset->label(false) : std::string()},
                             {"mixed", bundle.is_mixed_filament(i)}, {"used", used.count(int(i) + 1) > 0}});
    }
    const AppConfig& settings = *wxGetApp().app_config;
    return json{{"printer", m_printer}, {"loaded", m_loaded}, {"order", m_order}, {"filaments", filaments}, {"plates", plates},
                {"append", settings.get_bool("enable_append_color_by_sync_ams")}, {"merge", settings.get_bool("enable_merge_color_by_sync_ams")},
                {"colors_only", settings.get("sync_ams_filament_mode") == "1"}};
}

bool HubSyncDialog::on_command(const std::string& command, const json& payload)
{
    PresetBundle& bundle = *wxGetApp().preset_bundle;
    if (command == "after") {
        // A plate's picture in the colors the choice gives.
        const auto&              colors = bundle.project_config.option<ConfigOptionStrings>("filament_colour")->values;
        std::vector<std::string> after  = colors;
        if (const auto given = payload.find("colors"); given != payload.end() && given->is_array())
            for (size_t i = 0; i < given->size() && i < after.size(); ++i)
                if ((*given)[i].is_string())
                    after[i] = (*given)[i].get<std::string>();
        const PartPlate* plate = wxGetApp().plater()->get_partplate_list().get_plate(payload.value("plate", -1));
        answer(payload.value("id", json()),
               json{{"status", 200}, {"picture", plate == nullptr ? std::string() : data_url(recolored(plate->thumbnail_data, plate->no_light_thumbnail_data, filament_colors(colors), filament_colors(after)))}});
    } else if (command == "remember") {
        // Kept where OrcaSlicer's own window keeps them, and read by the sync itself.
        const std::string key = word(payload, "key");
        if (key == "append" || key == "merge")
            wxGetApp().app_config->set_bool("enable_" + key + "_color_by_sync_ams", payload.value("value", json()) == true);
    } else if (command == "sync") {
        m_overwrite = word(payload, "how") == "overwrite";
        m_picked.clear();
        const auto slots = payload.find("slots");
        for (size_t i = 0; !m_overwrite && i < bundle.filament_presets.size(); ++i)
            if (!bundle.is_mixed_filament(i)) {
                AMSMapInfo& to = m_picked[int(i)];
                if (slots == payload.end() || !slots->is_array() || i >= slots->size() || !(*slots)[i].is_object())
                    continue;
                for (const json& slot : m_order)
                    if (!slot["empty"].get<bool>() && slot["ams_id"] == (*slots)[i].value("ams_id", json()) && slot["tray_id"] == (*slots)[i].value("tray_id", json()))
                        to = {std::to_string(slot["ams_id"].get<int>()), std::to_string(slot["tray_id"].get<int>())};
            }
        close(wxID_OK);
    } else
        return false;
    return true;
}

// ---- HubFilesDialog ----

HubFilesDialog::HubFilesDialog(wxWindow* parent, Mode mode, const std::string& name)
    : HubDialog(parent, "files.html", mode == Mode::Open ? _L("Open a project") : mode == Mode::Add ? _L("Add models") : _L("Save project"),
                mode == Mode::Save ? wxSize(820, 600) : wxSize(1040, 680), wxSize(720, 520)),
      m_mode(mode), m_name(name)
{}

json HubFilesDialog::start()
{
    return json{{"mode", m_mode == Mode::Open ? "open" : m_mode == Mode::Add ? "add" : "save"}, {"name", m_name}};
}

void HubFilesDialog::fetch(std::vector<json> wanted, const json& id)
{
    if (wanted.empty()) {
        close(wxID_OK);
        return;
    }
    const json file = wanted.front();
    wanted.erase(wanted.begin());
    const int fid = file.value("file_id", 0);
    if (fid <= 0)
        return answer(id, HubReply{400, "", ""});
    // A project remembers where it came from; a model is only added.
    const json                    note = m_mode == Mode::Open ? file : json();
    const boost::filesystem::path to   = HubFiles::place(note, word(file, "filename"));
    HubClient::get().download("/desktop/files/" + std::to_string(fid) + "/download", to,
                              while_open([this, id](int percent) { call_web_handler(json{{"command", "progress"}, {"id", id}, {"percent", percent}}); }),
                              while_open([this, id, to, wanted](const HubReply& reply) {
                                  if (!reply.ok()) {
                                      answer(id, reply);
                                      return;
                                  }
                                  m_files.push_back(to);
                                  fetch(wanted, id);
                              }));
}

bool HubFilesDialog::on_command(const std::string& command, const json& payload)
{
    if (command == "computer") {
        m_computer = true;
        close(wxID_OK);
    } else if (command == "take") {
        const auto files = payload.find("files");
        if (files != payload.end() && files->is_array())
            fetch(files->get<std::vector<json>>(), payload.value("id", json()));
    } else if (command == "save_there") {
        m_place = payload.value("place", json::object());
        close(wxID_OK);
    } else
        return false;
    return true;
}

// ---- HubAboutDialog ----

HubAboutDialog::HubAboutDialog(wxWindow* parent) : HubDialog(parent, "about.html", _L("About OpenPrintHQ"), wxSize(760, 560), wxSize(680, 520)) {}

json HubAboutDialog::start() { return json{{"version", OPHQ_VERSION}, {"orca", SoftFever_VERSION}, {"build", build_commit_hash}, {"certificate", Updater::certificate_fingerprint(OPHQ_CERTIFICATE)}}; }

bool HubAboutDialog::on_command(const std::string& command, const json& payload)
{
    if (command == "license")
        CallAfter([this] {
            CopyrightsDialog dialog;
            dialog.ShowModal();
            Raise();
        });
    else if (command == "link") {
        const std::string to = word(payload, "to");
        wxLaunchDefaultBrowser(to == "source"      ? "https://github.com/" OPHQ_REPOSITORY :
                                to == "certificate" ? "https://github.com/" OPHQ_REPOSITORY "/blob/main/CODE_SIGNING.md" :
                                                      "https://www.orcaslicer.com");
    } else
        return false;
    return true;
}

}} // namespace Slic3r::GUI
