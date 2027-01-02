#include "HubTabPanel.hpp"

#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <nlohmann/json.hpp>
#include <wx/sizer.h>
#include <wx/time.h>
#include <wx/webview.h>

#ifdef __linux__
#include <webkit2/webkit2.h>
#endif

#include "HubClient.hpp"
#include "HubDialogs.hpp"
#include "HubPrinters.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/MainFrame.hpp"
#include "slic3r/GUI/Widgets/WebView.hpp"
#include "slic3r/Utils/Http.hpp"

namespace Slic3r { namespace GUI {

// The page of the hub's own that `url` wants somebody to sign in for, or nothing when it is no such address. A step that
// asks for the password again (again=1) is the person's to answer.
static std::string page_behind_sign_in(const std::string& hub, const std::string& url)
{
    if (hub.empty() || url.compare(0, hub.size() + 1, hub + "/") != 0)
        return {};
    const std::string own   = url.substr(hub.size(), url.find('#', hub.size()) - hub.size());
    const size_t      mark  = own.find('?');
    const std::string path  = own.substr(0, mark), query = mark == std::string::npos ? std::string() : "&" + own.substr(mark + 1);
    const bool        login = path == "/auth/login";
    if ((!login && path != "/authelia/" && path != "/authelia") || query.find("&again=1") != std::string::npos || query.find("&flow") != std::string::npos)
        return {};
    const std::string name = login ? "&next=" : "&rd=";
    const size_t      at   = query.find(name);
    if (at == std::string::npos)
        return login ? "/" : "";
    std::string page = Http::url_decode(query.substr(at + name.size(), query.find('&', at + 1) - at - name.size()));
    if (page.compare(0, hub.size(), hub) == 0)
        page.erase(0, hub.size());
    return !page.empty() && page[0] == '/' && page.compare(0, 2, "//") != 0 ? page : "/";
}

HubTabPanel::HubTabPanel(wxWindow* parent) : wxPanel(parent)
{
    SetBackgroundColour(wxColour("#25323D"));
    SetSizer(new wxBoxSizer(wxVERTICAL));
    create_browser();
    m_reset_on_show = WebView::NeedsRecreateOnShow();
    // The tab follows who is signed in: another hub, or none any more.
    wxGetApp().Bind(EVT_HUB_CHANGED, [this, alive = std::weak_ptr<int>(m_alive)](wxCommandEvent& event) {
        event.Skip();
        if (alive.expired())
            return;
        if (HubClient::get().hub() != m_hub || HubClient::get().signed_in() != m_in)
            m_loaded = false;
        if (IsShownOnScreen())
            load();
    });
}

HubTabPanel::~HubTabPanel()
{
    SetEvtHandlerEnabled(false);
    m_alive.reset();
}

void HubTabPanel::create_browser()
{
    m_browser = WebView::CreateWebView(this, "");
    if (m_browser == nullptr)
        return;
#ifdef __linux__
    // The hub's sign-in outlives the app, as it does on the other systems.
    const boost::filesystem::path folder = boost::filesystem::path(data_dir()) / "cache";
    boost::system::error_code     ec;
    boost::filesystem::create_directories(folder, ec);
    auto* view = static_cast<WebKitWebView*>(m_browser->GetNativeBackend());
    webkit_cookie_manager_set_persistent_storage(webkit_web_context_get_cookie_manager(webkit_web_view_get_context(view)),
                                                 (folder / "cookies.db").c_str(), WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
#endif
    m_browser->Bind(wxEVT_WEBVIEW_NAVIGATING, &HubTabPanel::on_navigating, this);
    m_browser->Bind(wxEVT_WEBVIEW_ERROR, &HubTabPanel::on_error, this);
    m_browser->Bind(wxEVT_WEBVIEW_SCRIPT_MESSAGE_RECEIVED, &HubTabPanel::on_message, this);
    m_browser->Bind(wxEVT_WEBVIEW_NEWWINDOW, [](wxWebViewEvent& event) {
        const wxString url = event.GetURL();
        if (url.Lower().StartsWith("https://") || url.Lower().StartsWith("http://"))
            wxLaunchDefaultBrowser(url);
        event.Veto();
    });
    GetSizer()->Add(m_browser, 1, wxEXPAND);
    Layout();
}

void HubTabPanel::go(const std::string& path)
{
    m_path    = path;
    m_loaded  = false;
    m_ask_hub = false;
    m_tries   = 0;
    if (IsShownOnScreen())
        load();
}

bool HubTabPanel::Show(bool show)
{
    if (show && m_reset_on_show) {
        m_reset_on_show = false;
        if (m_browser != nullptr)
            m_browser->Destroy();
        create_browser();
        m_loaded = false;
    }
    const bool changed = wxPanel::Show(show);
    if (show) {
        // Left at a sign-in page, by signing out there or by a hub that didn't answer: opening the tab again starts over.
        m_ask_hub = false;
        if (m_browser != nullptr && m_in && m_browser->GetCurrentURL().Lower().StartsWith(from_u8(m_hub + "/auth"))) {
            m_loaded = false;
            m_tries  = 0;
        }
        follow_printer();
        load();
    }
    return changed;
}

// The page somebody went to here stays while the printer in Prepare does. A printer that isn't one of the hub's changes nothing.
void HubTabPanel::follow_printer()
{
    if (!HubClient::get().signed_in() || wxGetApp().preset_bundle == nullptr)
        return;
    const Preset&     preset = wxGetApp().preset_bundle->printers.get_selected_preset();
    const std::string id     = HubPrinters::id_of_preset(preset);
    // The same preset can turn out to be a hub printer later, when the hub's list has come: that is not another printer.
    const bool another = id != m_printer && preset.name != m_printer_preset;
    m_printer_preset   = preset.name;
    if (!another || id.empty() || id.find_first_not_of("0123456789") != std::string::npos)
        return;
    m_printer = id;
    if (m_path.empty()) {
        m_path   = "/apps/farm/app/printers/" + id;
        m_loaded = false;
        m_tries  = 0;
    }
}

void HubTabPanel::load()
{
    if (m_browser == nullptr)
        return;
    const HubClient& hub = HubClient::get();
    if (m_loaded && !(m_failed && hub.reachable()))
        return;
    m_loaded = true;
    m_failed = false;
    ++m_turn;
    m_hub    = hub.hub();
    m_in     = hub.signed_in();
    if (m_in)
        m_browser->LoadURL(from_u8(m_hub + (m_path.empty() ? "/" : m_path)));
    else
        own_page(hub.known() ? "?again=" + hub.host() : "");
    m_path.clear();
}

void HubTabPanel::own_page(const std::string& query)
{
    WebView::LoadUrl(m_browser, file_url_from_path(boost::filesystem::path(resources_dir()) / "web/openprinthq/hub.html") + from_u8(query));
}

// Connecting the computer covers this tab too: the app trades its key for a one-time address that signs its window in.
void HubTabPanel::sign_in(const std::string& page, const wxString& instead)
{
    const int turn = ++m_turn;
    HubClient::get().request("POST", "/desktop/web", nlohmann::json::object(), [this, page, instead, turn, alive = std::weak_ptr<int>(m_alive)](const HubReply& reply) {
        if (alive.expired() || m_browser == nullptr || turn != m_turn)
            return;
        const nlohmann::json answer = reply.json();
        if (reply.ok() && answer.is_object() && answer.value("path", "").compare(0, 1, "/") == 0)
            m_browser->LoadURL(from_u8(m_hub + answer.value("path", "") + "&next=" + Http::url_encode(page)));
        else if (reply.status == 409) {
            m_failed = true;    // opening the tab again asks the hub again
            own_page("?again=" + HubClient::get().host());
        }
        else {
            // A hub from before it could do this, or one that didn't answer: its own page asks.
            m_ask_hub = true;
            m_browser->LoadURL(instead);
        }
    });
}

void HubTabPanel::on_navigating(wxWebViewEvent& event)
{
    const wxString url = event.GetURL().Lower();
#ifdef __linux__
    const bool whole_page = true;
#else
    const bool whole_page = event.IsTargetMainFrame();
#endif
    if (whole_page && HubClient::get().known() && url.StartsWith(from_u8(HubClient::get().hub() + "/auth/logout")))
        m_ask_hub = true;    // somebody signed out on the hub's page: it stays so until the tab is opened again
    const long long now = wxGetUTCTimeMillis().GetValue();
    if (now - m_since > 30000) {
        m_since = now;
        m_tries = 0;
    }
    if (whole_page && !m_ask_hub && HubClient::get().signed_in() && m_tries < 3) {
        const std::string page = page_behind_sign_in(HubClient::get().hub(), into_u8(event.GetURL()));
        if (!page.empty()) {
            event.Veto();
            ++m_tries;
            CallAfter([this, page, instead = event.GetURL()] { sign_in(page, instead); });
            return;
        }
    }
    // The hub's pages and the sign-in pages they send people to. A file dropped on the page doesn't replace it.
    if (url.StartsWith("https://") || url.StartsWith("http://") || url.StartsWith("about:") || url.StartsWith("blob:") || url.StartsWith("data:") ||
        (url.StartsWith("file:") && url.Contains("/web/openprinthq/")))
        return;
    event.Veto();
    if (url.StartsWith(OPHQ_URL_SCHEME ":"))
        wxGetApp().CallAfter([link = event.GetURL()] { wxGetApp().start_download(into_u8(link)); });
}

void HubTabPanel::on_error(wxWebViewEvent& event)
{
    if (event.GetInt() == wxWEBVIEW_NAV_ERR_USER_CANCELLED || event.GetURL().Lower().StartsWith("file:"))
        return;
    // Only when the hub itself did not come up: a picture or a part of the page that failed is the page's own business.
    // WebKit on Linux reports a certificate that it doesn't accept as any other error.
    const bool certificate = event.GetInt() == wxWEBVIEW_NAV_ERR_CERTIFICATE ||
                             (event.GetInt() == wxWEBVIEW_NAV_ERR_OTHER && (HubClient::get().trouble() != OpenPrintHQ::HubTrouble::None || event.GetString().Lower().Contains("certificate")));
    if (HubClient::get().known() && event.GetURL().StartsWith(from_u8(HubClient::get().hub())) &&
        (certificate || event.GetInt() == wxWEBVIEW_NAV_ERR_CONNECTION || event.GetInt() == wxWEBVIEW_NAV_ERR_NOT_FOUND)) {
        m_failed = true;
        // The web view has no word for what is wrong with a certificate; the app's own requests have.
        CallAfter([this, certificate] {
            auto trouble = HubClient::get().trouble();
            if (certificate && trouble == OpenPrintHQ::HubTrouble::None)
                trouble = OpenPrintHQ::HubTrouble::UnknownCertificate;
            own_page("?away=" + HubClient::get().host() +
                     (trouble == OpenPrintHQ::HubTrouble::None ? std::string() : "&why=" + Http::url_encode(hub_trouble_text(trouble))));
        });
    }
}

void HubTabPanel::on_message(wxWebViewEvent& event)
{
    // Only the app's own page may ask for anything here; the hub's pages, and what they show, may not.
    if (!m_browser->GetCurrentURL().Lower().StartsWith("file:"))
        return;
    const nlohmann::json message = nlohmann::json::parse(event.GetString().utf8_string(), nullptr, false);
    const std::string    command = message.is_object() ? message.value("command", "") : "";
    if (command == "connect")
        CallAfter([this, alive = std::weak_ptr<int>(m_alive)] {
            const bool in = HubClient::get().signed_in();    // connecting once more: nothing else changes that would load the tab again
            HubConnectDialog(wxGetApp().mainframe, false).ShowModal();
            if (!alive.expired() && in && HubClient::get().signed_in()) {
                m_loaded = false;
                m_tries  = 0;
                load();
            }
        });
    else if (command == "again")
        CallAfter([this] {
            m_loaded = false;
            load();
        });
}

}} // namespace Slic3r::GUI
