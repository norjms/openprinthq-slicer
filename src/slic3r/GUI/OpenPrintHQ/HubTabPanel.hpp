#ifndef slic3r_GUI_OpenPrintHQ_HubTabPanel_hpp_
#define slic3r_GUI_OpenPrintHQ_HubTabPanel_hpp_

#include <memory>
#include <string>

#include <wx/panel.h>
#include <wx/string.h>

#include "slic3r/GUI/Lazy.hpp"

class wxWebView;
class wxWebViewEvent;

namespace Slic3r { namespace GUI {

// The Hub tab: the hub's own pages, or a page that offers to connect to one.
class HubTabPanel : public wxPanel, public LazyInstance<HubTabPanel>
{
public:
    explicit HubTabPanel(wxWindow* parent);
    ~HubTabPanel() override;

    // Opens one of the hub's own pages ("/queue"), now or when the tab is next shown.
    void go(const std::string& path);
    bool Show(bool show = true) override;

private:
    void create_browser();
    void load();
    // Opens the page of the printer selected in Prepare, once for each printer picked there.
    void follow_printer();
    void own_page(const std::string& query);
    void sign_in(const std::string& page, const wxString& instead);
    void on_navigating(wxWebViewEvent& event);
    void on_error(wxWebViewEvent& event);
    void on_message(wxWebViewEvent& event);

    wxWebView*  m_browser{nullptr};
    std::string m_hub;     // the hub the page shown belongs to; empty: the app's own page
    std::string m_path;    // where to go next
    std::string m_printer, m_printer_preset;    // the printer whose page this tab opened last, and the preset that was selected then
    bool        m_loaded{false}, m_failed{false}, m_reset_on_show{false};
    bool        m_in{false};           // the app was signed in when this page was loaded
    bool        m_ask_hub{false};      // let the hub ask for the password: it can't do without, or somebody signed out here
    // Three sign-ins in half a minute at the most: a page that goes on asking after that gets its way.
    long long   m_since{0};
    int         m_tries{0}, m_turn{0};
    std::shared_ptr<int> m_alive{std::make_shared<int>(0)};
};

}} // namespace Slic3r::GUI

#endif
