#include "HubApp.hpp"

#include <nlohmann/json.hpp>
#include <wx/base64.h>

#include "HubClient.hpp"
#include "HubDialogs.hpp"
#include "HubFilaments.hpp"
#include "HubFiles.hpp"
#include "HubPrinters.hpp"
#include "HubTabPanel.hpp"
#include "LinuxMenu.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/OpenPrintHQ/HubCode.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r_version.h"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "slic3r/GUI/MainFrame.hpp"
#include "slic3r/GUI/NotificationManager.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/WebViewDialog.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace Slic3r { namespace GUI { namespace HubApp {

using json = nlohmann::json;

namespace {

void to_home(const json& message)
{
    if (WebViewPanel* home = WebViewPanel::if_built())
        home->RunScript("window.postMessage(" + from_u8(message.dump(-1, ' ', false, json::error_handler_t::replace)) + ")");
}

void home_state() { to_home(json{{"command", "ophq_state"}, {"hub", HubClient::get().state()}}); }

void tell(const wxString& message)
{
    if (Plater* plater = wxGetApp().plater())
        plater->get_notification_manager()->push_notification(NotificationType::CustomNotification, NotificationManager::NotificationLevel::RegularNotificationLevel,
                                                              into_u8(message));
}

#ifdef _WIN32
constexpr const wchar_t* SETUP_KEY = L"Software\\OpenPrintHQ";
#endif

// What a person pasted in the installer, once.
std::string from_installer(const wchar_t* name, bool take)
{
#ifdef _WIN32
    DWORD size = 0;
    if (::RegGetValueW(HKEY_CURRENT_USER, SETUP_KEY, name, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS || size > 64 * 1024)
        return {};
    std::wstring text(size / sizeof(wchar_t) + 1, L'\0');
    size = DWORD(text.size() * sizeof(wchar_t));
    if (::RegGetValueW(HKEY_CURRENT_USER, SETUP_KEY, name, RRF_RT_REG_SZ, nullptr, text.data(), &size) != ERROR_SUCCESS)
        return {};
    text.resize(::wcslen(text.c_str()));
    if (take)
        ::RegDeleteKeyValueW(HKEY_CURRENT_USER, SETUP_KEY, name);
    return into_u8(wxString(text));
#else
    (void) name;
    (void) take;
    return {};
#endif
}

std::string installer_text(bool take) { return from_installer(L"SetupText", take); }

} // namespace

std::string take_updates_answer() { return from_installer(L"SetupUpdates", true); }

void show_installer_updates(const std::string& answer)
{
#ifdef _WIN32
    const std::wstring text = from_u8(answer).ToStdWstring();
    ::RegSetKeyValueW(HKEY_CURRENT_USER, SETUP_KEY, L"Updates", REG_SZ, text.c_str(), DWORD((text.size() + 1) * sizeof(wchar_t)));
#else
    (void) answer;
#endif
}

int read_setup_text()
{
    const OpenPrintHQ::HubInvite invite = OpenPrintHQ::read_invite(installer_text(false));
#ifdef _WIN32
    const std::wstring hub = from_u8(invite.hub.substr(invite.hub.find("://") == std::string::npos ? 0 : invite.hub.find("://") + 3)).ToStdWstring();
    ::RegSetKeyValueW(HKEY_CURRENT_USER, SETUP_KEY, L"SetupHub", REG_SZ, hub.c_str(), DWORD((hub.size() + 1) * sizeof(wchar_t)));
#endif
    using Kind = OpenPrintHQ::HubInvite::Kind;
    return invite.kind == Kind::Code ? 10 : invite.kind == Kind::Pairing ? 11 : invite.kind == Kind::Address ? 12 : invite.kind == Kind::Damaged ? 13 : 14;
}

void start()
{
    static bool started = false;
    if (started)
        return;
    started = true;
    wxGetApp().Bind(EVT_HUB_CHANGED, [was = std::string()](wxCommandEvent& event) mutable {
        event.Skip();
        home_state();
        const HubClient&  hub = HubClient::get();
        const std::string now = hub.signed_in() && hub.reachable() ? hub.hub() + "/" + hub.person() + (hub.desktop() ? "+" : "") : std::string();
        if (now != was && !now.empty()) {
            // The printers first: a printer that has filaments of the hub's gets no others of its own.
            HubPrinters::get().refresh([] {
                HubFilaments::get().refresh();
                // Empty plates start with the nozzles the printer has now; a project opened before this keeps its size.
                HubPrinters::get().sync_nozzles(wxGetApp().model().objects.empty() ? HubPrinters::Nozzles::Picked : HubPrinters::Nozzles::ThisSize);
            });
            HubFilaments::get().keep_up();
            HubFiles::send_waiting();
        }
        was = now;
    });
    HubClient::get().refresh();
    LinuxMenu::keep();
    // Installed again with a code, on a computer where the app has run before.
    if (wxGetApp().app_config->get("firstguide", "finish") == "true")
        if (const std::string text = installer_text(true); !text.empty())
            wxGetApp().CallAfter([text] { connect(text); });
}

void first_run()
{
    MainFrame* frame = wxGetApp().mainframe;
    {
        HubConnectDialog dialog(frame, true);
        dialog.prefill(installer_text(true));
        dialog.ShowModal();
    }
    // The window under the first dialog was not laid out while that stood over it.
    frame->SendSizeEvent();
    const auto finish = [] {
        // No hub, or a hub with none of the printers the slicer knows: the person picks one, as in OrcaSlicer.
        if (wxGetApp().preset_bundle->printers.only_default_printers())
            wxGetApp().run_wizard(RunReason::RR_DATA_EMPTY, StartPage::SP_PRINTERS);
        wxGetApp().app_config->set("firstguide", "finish", "true");
        wxGetApp().app_config->save();
    };
    if (HubClient::get().signed_in())
        HubPrinters::get().refresh(finish);
    else
        finish();
}

void connect(const std::string& text)
{
    HubConnectDialog dialog(wxGetApp().mainframe, false);
    dialog.prefill(text);
    dialog.ShowModal();
}

void send(int plate, bool project_only)
{
    wxString sent;
    {
        HubSendDialog dialog(wxGetApp().mainframe, plate, project_only);
        dialog.ShowModal();
        sent = dialog.sent();
    }
    if (sent.empty())
        return;
    wxGetApp().plater()->get_notification_manager()->push_notification(
        NotificationType::CustomNotification, NotificationManager::NotificationLevel::RegularNotificationLevel, into_u8(sent) + "\n", _u8L("Show it on the hub"),
        [](wxEvtHandler*) {
            wxGetApp().mainframe->select_tab(TAB_ID_HUB);
            return true;
        });
}

void refresh_printers()
{
    if (!HubClient::get().signed_in()) {
        connect();
        return;
    }
    HubPrinters::get().refresh([] {
        HubFilaments::get().refresh();
        if (HubClient::get().signed_in() && HubClient::get().reachable())
            tell(_L("Your hub's printers are up to date."));
        else
            tell(_L("Your hub isn't answering."));
    });
}

bool home_command(const std::string& message)
{
    const json payload = json::parse(message, nullptr, false);
    if (!payload.is_object() || !payload.contains("command") || !payload["command"].is_string())
        return false;
    const std::string command = payload["command"].get<std::string>();
    if (command == "ready" || command == "close_page")
        return true;
    if (command.compare(0, 5, "ophq_") != 0)
        return false;
    const std::string path = payload.value("path", json()).is_string() ? payload["path"].get<std::string>() : std::string();
    const json        id   = payload.value("id", json());
    const bool        good = path.size() > 1 && path[0] == '/' && path[1] != '/' && path.find("..") == std::string::npos;
    if (command == "ophq_state")
        home_state();
    else if (command == "ophq_connect")
        wxGetApp().CallAfter([] { connect(); });
    else if (command == "ophq_sign_out")
        HubClient::get().sign_out();
    else if (command == "ophq_wiki")
        wxLaunchDefaultBrowser("https://www.orcaslicer.com/wiki");
    else if (command == "ophq_open")
        wxGetApp().CallAfter([path] {
            wxGetApp().mainframe->select_tab(TAB_ID_HUB);
            if (HubTabPanel* tab = HubTabPanel::ensure(); tab != nullptr && !path.empty() && path[0] == '/' && path.compare(0, 2, "//") != 0)
                tab->go(path);
        });
    else if (command == "ophq_get" && good)
        HubClient::get().request("GET", path, nullptr, [id](const HubReply& reply) {
            json body = reply.json();
            if (body.is_discarded())
                body = nullptr;
            to_home(json{{"command", "ophq_answer"}, {"id", id}, {"status", reply.status}, {"body", body}, {"why", reply.ok() ? std::string() : reply.why()}});
        });
    else if (command == "ophq_picture" && good)
        HubClient::get().request("GET", path, nullptr, [id](const HubReply& reply) {
            const bool png = reply.body.compare(0, 4, "\x89PNG") == 0;
            to_home(json{{"command", "ophq_answer"}, {"id", id},
                         {"picture", reply.ok() ? std::string("data:image/") + (png ? "png" : "jpeg") + ";base64," + into_u8(wxBase64Encode(reply.body.data(), reply.body.size())) : std::string()}});
        });
    return true;
}

bool link(const std::string& url)
{
    // openprinthq://connect?code=OPHQ1... from the hub's "Open in OpenPrintHQ". It only fills the window in: the person
    // goes on from there.
    const std::string scheme = OPHQ_URL_SCHEME "://connect";
    if (url.compare(0, scheme.size(), scheme) != 0)
        return false;
    const size_t      code = url.find("code=");
    const std::string text = code == std::string::npos ? std::string() : url.substr(code + 5, url.find('&', code) == std::string::npos ? std::string::npos : url.find('&', code) - code - 5);
    wxGetApp().CallAfter([text] { connect(text); });
    return true;
}

}}} // namespace Slic3r::GUI::HubApp
