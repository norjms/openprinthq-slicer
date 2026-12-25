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
    void on_navigating(wxWebViewEvent& event);
    void on_error(wxWebViewEvent& event);
    void on_message(wxWebViewEvent& event);

    wxWebView*  m_browser{nullptr};
    std::string m_hub;     // the hub the page shown belongs to; empty: the app's own page
    std::string m_path;    // where to go next
    bool        m_loaded{false}, m_failed{false}, m_reset_on_show{false};
    std::shared_ptr<int> m_alive{std::make_shared<int>(0)};
};

}} // namespace Slic3r::GUI

#endif
