#ifndef slic3r_GUI_OpenPrintHQ_HubClient_hpp_
#define slic3r_GUI_OpenPrintHQ_HubClient_hpp_

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <boost/filesystem/path.hpp>
#include <nlohmann/json.hpp>
#include <wx/event.h>

#include "libslic3r/OpenPrintHQ/HubCode.hpp"

namespace Slic3r { namespace GUI {

// Sent to the app (wxGetApp()) when who is signed in, or what the hub says about them, changed.
wxDECLARE_EVENT(EVT_HUB_CHANGED, wxCommandEvent);

struct HubReply
{
    unsigned    status{0}; // 0: the hub did not answer
    std::string body;
    std::string error;     // why it did not answer

    bool           ok() const { return status >= 200 && status < 300; }
    nlohmann::json json() const; // null when the body isn't JSON
    std::string    why() const;  // the hub's own words for a refusal, or that it did not answer; UTF-8
    // Somebody is at the address, and the app can't be sure that it is the hub: why() says what is wrong.
    OpenPrintHQ::HubTrouble trouble() const { return status == 0 ? OpenPrintHQ::hub_trouble(error) : OpenPrintHQ::HubTrouble::None; }
};
// What a person reads about it. For None: that the hub isn't answering.
std::string hub_trouble_text(OpenPrintHQ::HubTrouble trouble);
using HubDone     = std::function<void(const HubReply&)>;
using HubProgress = std::function<void(int percent)>;

// The one hub this app is signed in to. Everything here runs on the UI thread; requests run in the background and
// answer on the UI thread. The hub's key is kept where only this person can read it, and never leaves this class.
class HubClient
{
public:
    static HubClient& get();

    // A hub is known. Without signed_in() its sign-in ended or the person signed out.
    bool known() const { return !m_hub.empty(); }
    bool signed_in() const { return known() && !m_key.empty() && !m_ended; }
    // The last request reached the hub.
    bool reachable() const { return m_reachable; }
    // When it didn't: what stood in the way.
    OpenPrintHQ::HubTrouble trouble() const { return m_trouble; }
    bool ended() const { return m_ended; }

    const std::string& hub() const { return m_hub; }       // https://host[:port]
    std::string        host() const;                       // host[:port]
    const std::string& person() const { return m_person; } // who is signed in, as the hub names them
    bool               may(const std::string& permission) const;
    // The hub has the desktop app's own pages (/api/mobile/v1/desktop): projects, versions, setup codes and holds.
    bool               desktop() const { return m_desktop.is_object(); }

    // What the app's pages show of the sign-in: {state: "none|in|out|ended|away", hub, host, person, team, may: {...},
    // desktop: bool, why: what to say about a hub that is away}
    nlohmann::json state() const;

    // Asks the hub who this is and what it can do; EVT_HUB_CHANGED when that changed.
    void refresh();

    // `path` is below /api/mobile/v1 ("/printers"). `body` is sent as JSON unless it is null.
    void request(const std::string& method, const std::string& path, const nlohmann::json& body, HubDone done);
    // A file, as the multipart field "file", with `fields` beside it.
    // A file is on its way to the hub or from it now.
    bool transferring() const { return m_transfers > 0; }
    void upload(const std::string& path, const boost::filesystem::path& file, const std::string& name,
                const std::vector<std::pair<std::string, std::string>>& fields, HubProgress progress, HubDone done);
    // The answer's body written to `to`, which exists afterwards only when the reply is ok().
    void download(const std::string& path, const boost::filesystem::path& to, HubProgress progress, HubDone done);

    // Signing in. `done` gets an empty text once signed in, else why not.
    using Signed = std::function<void(const std::string& why)>;
    // With the link of the hub's "Connect a phone" page, which every hub has.
    void sign_in_with_link(const OpenPrintHQ::HubInvite& invite, Signed done);
    // With the person's own browser: opens the hub's page and waits for their answer there. `code`: a setup code's
    // secret, or empty. A second call, or cancel_browser_sign_in(), ends the first one's wait.
    void sign_in_with_browser(const std::string& hub, const std::string& code, Signed done);
    void cancel_browser_sign_in();
    // What a link would sign in to, before it does: /pair/<code>.
    void look_at_link(const OpenPrintHQ::HubInvite& invite, HubDone done);
    // Whether `hub` is a hub, and one with the desktop app's pages: /desktop/hello.
    void look_at_hub(const std::string& hub, HubDone done);

    // Forgets the key here, and has the hub drop it where it can. The hub's address stays for the next sign-in.
    void sign_out();
    // Forgets the hub too.
    void forget();

    // This computer's name, as the hub lists it.
    static std::string computer();

private:
    HubClient();

    struct Call;
    void send(Call call, HubDone done);
    void keep(const std::string& hub, const std::string& key, const std::string& person);
    void changed();
    void answered(const HubReply& reply);
    void poll_browser(int serial, const std::string& hub, const std::string& request, const std::string& verifier, int tries, Signed done);
    void load_key();
    bool store_key(const std::string& key);

    std::string    m_hub, m_key, m_person, m_install;
    nlohmann::json m_me, m_desktop;
    bool           m_ended{false}, m_reachable{true};
    OpenPrintHQ::HubTrouble m_trouble{OpenPrintHQ::HubTrouble::None};
    int            m_browser_serial{0};
    int            m_transfers{0};
    int            m_generation{0}; // a sign-in's number: an answer to an older one's request changes nothing
};

}} // namespace Slic3r::GUI

#endif
