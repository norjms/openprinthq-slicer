#include "HubTabPanel.hpp"

#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <nlohmann/json.hpp>
#include <wx/sizer.h>
#include <wx/webview.h>

#ifdef __linux__
#include <webkit2/webkit2.h>
#endif

#include "HubClient.hpp"
#include "HubDialogs.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/MainFrame.hpp"
#include "slic3r/GUI/Widgets/WebView.hpp"

namespace Slic3r { namespace GUI {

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
        if (HubClient::get().hub() != m_hub)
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
    m_path   = path;
    m_loaded = false;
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
    if (show)
        load();
    return changed;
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
    m_hub    = hub.hub();
    if (hub.known())
        m_browser->LoadURL(from_u8(m_hub + (m_path.empty() ? "/" : m_path)));
    else
        WebView::LoadUrl(m_browser, file_url_from_path(boost::filesystem::path(resources_dir()) / "web/openprinthq/hub.html"));
    m_path.clear();
}

void HubTabPanel::on_navigating(wxWebViewEvent& event)
{
    const wxString url = event.GetURL().Lower();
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
    if (HubClient::get().known() && event.GetURL().StartsWith(from_u8(HubClient::get().hub())) &&
        (event.GetInt() == wxWEBVIEW_NAV_ERR_CONNECTION || event.GetInt() == wxWEBVIEW_NAV_ERR_NOT_FOUND || event.GetInt() == wxWEBVIEW_NAV_ERR_CERTIFICATE)) {
        m_failed = true;
        CallAfter([this] {
            WebView::LoadUrl(m_browser, file_url_from_path(boost::filesystem::path(resources_dir()) / "web/openprinthq/hub.html") + "?away=" +
                                            from_u8(HubClient::get().host()));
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
        CallAfter([this] { HubConnectDialog(wxGetApp().mainframe, false).ShowModal(); });
    else if (command == "again")
        CallAfter([this] {
            m_loaded = false;
            load();
        });
}

}} // namespace Slic3r::GUI
