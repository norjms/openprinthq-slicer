#ifndef slic3r_GUI_OpenPrintHQ_HubDialogs_hpp_
#define slic3r_GUI_OpenPrintHQ_HubDialogs_hpp_

#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <boost/filesystem/path.hpp>
#include <nlohmann/json.hpp>
#include <wx/arrstr.h>

#include "HubClient.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "slic3r/GUI/Widgets/WebViewHostDialog.hpp"

namespace Slic3r { namespace GUI {

// A window whose page is one of resources/web/openprinthq. Its page asks the hub through the app, which adds the key:
// {command: "api", id, method, path, body} is answered with {command: "answer", id, status, body, why}, and
// {command: "picture", id, path} with {command: "answer", id, status, picture}.
class HubDialog : public WebViewHostDialog
{
public:
    HubDialog(wxWindow* parent, const std::string& page, const wxString& title, const wxSize& size, const wxSize& min_size);
    ~HubDialog() override;

protected:
    void on_script_message(const nlohmann::json& payload) final;
    // The page's own commands. True when it knew the command.
    virtual bool on_command(const std::string& command, const nlohmann::json& payload) { return false; }
    // What the page starts with, sent once it is ready beside the sign-in's state: {command: "start", hub, ...}.
    virtual nlohmann::json start() { return nlohmann::json::object(); }

    void answer(const nlohmann::json& id, const HubReply& reply);
    void answer(const nlohmann::json& id, nlohmann::json result);
    void close(int code);

    // Wraps a hub answer's handler, so that it does nothing once this window is gone.
    template<class F> auto while_open(F f)
    {
        return [alive = m_alive, f = std::move(f)](auto&&... args) mutable {
            if (alive->load())
                f(std::forward<decltype(args)>(args)...);
        };
    }

    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
};

// "Connect to your hub": a setup code, a link or an address, then the person's own browser.
class HubConnectDialog : public HubDialog
{
public:
    // `first_run`: the window the app opens with the first time, which offers to go on without a hub.
    HubConnectDialog(wxWindow* parent, bool first_run);
    ~HubConnectDialog() override;
    // Opened with a code or link the person already gave (openprinthq://...).
    void prefill(const std::string& text) { m_text = text; }

private:
    bool           on_command(const std::string& command, const nlohmann::json& payload) override;
    nlohmann::json start() override;

    bool        m_first_run;
    std::string m_text;
};

// "Send to hub": where the sliced plates go.
class HubSendDialog : public HubDialog
{
public:
    // `plate`: the plate the button stood for, or -1 for all of them. `project_only`: opened to save the project.
    HubSendDialog(wxWindow* parent, int plate, bool project_only = false);
    // What the hub took, for the app to say once the window is closed; empty when nothing went.
    const wxString& sent() const { return m_sent; }

private:
    bool           on_command(const std::string& command, const nlohmann::json& payload) override;
    nlohmann::json start() override;
    void           upload(const nlohmann::json& payload);

    int                                  m_plate;
    bool                                 m_project_only;
    std::string                          m_kind; // the printer model the settings are kept for
    wxString                             m_sent;
    std::map<int, boost::filesystem::path> m_files; // each plate's sliced file, made once
};

// "Sync filament": which loaded filament each of the project's takes, as OrcaSlicer's window for its own sync asks it
// (SyncAmsInfoDialog): matched by color, or the list overwritten in the order of the slots.
class HubSyncDialog : public HubDialog
{
public:
    // `loaded`: what the hub says the printer has. `slots`: the same as PresetBundle::filament_ams_list.
    HubSyncDialog(wxWindow* parent, const std::string& printer, const nlohmann::json& loaded, const std::map<int, DynamicPrintConfig>& slots);

    // The person's choice: the list overwritten, or for each project filament (by its 0-based index) the slot it takes,
    // empty where it stays as it is.
    bool                             overwrite() const { return m_overwrite; }
    const std::map<int, AMSMapInfo>& picked() const { return m_picked; }

private:
    bool           on_command(const std::string& command, const nlohmann::json& payload) override;
    nlohmann::json start() override;

    std::string               m_printer;
    nlohmann::json            m_loaded;
    nlohmann::json            m_order = nlohmann::json::array(); // the slots in the order an overwritten list has them
    bool                      m_overwrite{false};
    std::map<int, AMSMapInfo> m_picked;
};

// "Open", "Add models" and "Save": the hub's files, or this computer's.
class HubFilesDialog : public HubDialog
{
public:
    enum class Mode { Open, Add, Save };
    HubFilesDialog(wxWindow* parent, Mode mode, const std::string& name = {});

    bool                                        computer() const { return m_computer; } // the person took "this computer"
    const std::vector<boost::filesystem::path>& files() const { return m_files; }       // downloaded, ready to load
    // Save: where in the hub. {project_id or project_name, name}
    const nlohmann::json& place() const { return m_place; }

private:
    bool           on_command(const std::string& command, const nlohmann::json& payload) override;
    nlohmann::json start() override;
    void           fetch(std::vector<nlohmann::json> wanted, const nlohmann::json& id);

    Mode                                 m_mode;
    std::string                          m_name;
    bool                                 m_computer{false};
    std::vector<boost::filesystem::path> m_files;
    nlohmann::json                       m_place;
};

// About, with OrcaSlicer's credit and license.
class HubAboutDialog : public HubDialog
{
public:
    explicit HubAboutDialog(wxWindow* parent);

private:
    bool           on_command(const std::string& command, const nlohmann::json& payload) override;
    nlohmann::json start() override;
};

}} // namespace Slic3r::GUI

#endif
