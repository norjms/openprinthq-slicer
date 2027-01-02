#include "HubUpdates.hpp"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

#include <boost/dll/runtime_symbol_info.hpp>
#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <boost/nowide/fstream.hpp>
#include <openssl/evp.h>
#include <wx/app.h>
#include <wx/datetime.h>
#include <wx/timer.h>
#include <wx/window.h>

#ifdef _WIN32
#include <Windows.h>
#elif defined(__linux__)
#include <gtk/gtk.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <ApplicationServices/ApplicationServices.h>
#include <unistd.h>
#include "MacSparkle.hpp"
#endif

#include "HubApp.hpp"
#include "HubDialogs.hpp"
#include "OpenWork.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/OpenPrintHQ/Updates.hpp"
#include "libslic3r/Platform.hpp"
#include "libslic3r/UpdateChannel.hpp"
#include "libslic3r/UpdateHandoff.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r_version.h"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/GUI_Utils.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "slic3r/GUI/MainFrame.hpp"
#include "slic3r/GUI/MsgDialog.hpp"
#include "slic3r/GUI/NotificationManager.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/Preferences.hpp"
#include "slic3r/GUI/format.hpp"
#include "slic3r/UpdateHelper/HttpDownloader.hpp"
#include "slic3r/UpdateHelper/ReleaseSignature.hpp"
#include "slic3r/Utils/Http.hpp"
#include "slic3r/Utils/PresetUpdater.hpp"
#include "slic3r/Utils/Process.hpp"

namespace fs = boost::filesystem;

namespace Slic3r { namespace GUI { namespace HubUpdates {

using json = nlohmann::json;
using OpenPrintHQ::UpdateBranch;

namespace {

constexpr const char* SECTION = "openprinthq_updates";
constexpr int         TICK_MS = 30 * 1000;
constexpr int         SOON_MS = 2 * 1000; // while windows of the app wait for each other

AppConfig&  config() { return *wxGetApp().app_config; }
std::string kept(const char* key) { return config().get(SECTION, key); }
void        keep(const char* key, const std::string& value) { config().set(SECTION, key, value); }
int64_t     kept_number(const char* key) { return std::atoll(kept(key).c_str()); }

int64_t now_s() { return int64_t(std::time(nullptr)); }

std::atomic<int64_t> s_used{0};

UpdateBranch follows() { return OpenPrintHQ::branch_from_key(config().get(BRANCH)); }
bool         by_itself() { return config().get(BY_ITSELF) == "true"; }

std::string  answer() { return std::string(by_itself() ? "yes " : "no ") + OpenPrintHQ::branch_key(follows()); }

wxString branch_name(UpdateBranch branch)
{
    return branch == UpdateBranch::Release ? _L("Release") : branch == UpdateBranch::Beta ? _L("Beta") : _L("Nightly");
}

std::string clock(int64_t at)
{
    std::string text = into_u8(wxDateTime(time_t(at)).Format("%I:%M %p"));
    return !text.empty() && text[0] == '0' ? text.substr(1) : text;
}

// "at 7:05 AM", "tonight at 11:30 PM", "on January 4 at 2:00 AM"
std::string when(int64_t at)
{
    const wxDateTime day = wxDateTime(time_t(at)), today = wxDateTime::Now();
    if (day.IsSameDate(today))
        return day.GetHour() >= 18 && today.GetHour() < 18 ? format(_u8L("tonight at %1%"), clock(at)) : format(_u8L("at %1%"), clock(at));
    if (day.IsSameDate(today + wxTimeSpan::Day()))
        return format(_u8L("tomorrow at %1%"), clock(at));
    return format(_u8L("on %1% at %2%"), into_u8(day.Format("%B ")) + std::to_string(day.GetDay()), clock(at));
}

// ---- Is anybody there? ----

// Input the app itself sees leaves out what goes to the web pages in it, so while the app is in front the system's own
// count is asked as well.
int64_t system_idle_s()
{
#ifdef _WIN32
    LASTINPUTINFO last{sizeof(LASTINPUTINFO), 0};
    return ::GetLastInputInfo(&last) ? int64_t(::GetTickCount() - last.dwTime) / 1000 : INT64_MAX;
#elif defined(__APPLE__)
    return int64_t(CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateCombinedSessionState, kCGAnyInputEventType));
#else
    return INT64_MAX;
#endif
}

#ifdef __linux__
// GTK gives every widget's input to these, the web pages' too.
int64_t s_input = 0;

void watch_input()
{
    s_input = now_s();
    for (const char* signal : {"button-press-event", "key-press-event", "motion-notify-event", "scroll-event", "touch-event"})
        if (const guint id = g_signal_lookup(signal, GTK_TYPE_WIDGET); id != 0)
            g_signal_add_emission_hook(
                id, 0,
                [](GSignalInvocationHint*, guint, const GValue*, gpointer) -> gboolean {
                    s_input = now_s();
                    return TRUE;
                },
                nullptr, nullptr);
}
#endif

int64_t idle_s()
{
    int64_t idle = std::min<int64_t>(wxGetApp().input_idle_ms() / 1000, std::max<int64_t>(0, now_s() - s_used));
#ifdef __linux__
    idle = std::min(idle, now_s() - s_input);
#endif
    return wxTheApp->IsActive() ? std::min(idle, system_idle_s()) : idle;
}

// ---- The download ----

#ifndef __APPLE__
std::string read_all(const fs::path& path)
{
    boost::nowide::ifstream in(path.string(), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string sha256(const std::string& content)
{
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int  size = 0;
    if (EVP_Digest(content.data(), content.size(), digest, &size, EVP_sha256(), nullptr) != 1)
        return {};
    std::string text = "sha256:";
    for (unsigned int i = 0; i < size; ++i) {
        text += "0123456789abcdef"[digest[i] >> 4];
        text += "0123456789abcdef"[digest[i] & 15];
    }
    return text;
}

// The file, its checksum and its signature, into the folder the Windows helper takes it from. Empty when all is well,
// otherwise why not. On a thread of its own.
std::string fetch(const UpdateCandidate& found, const std::string& dir, const std::atomic<bool>& stop, const std::function<void(int)>& progress)
{
    const UpdateAsset&  asset = found.asset;
    const DownloadPaths paths = download_paths(dir, asset.name);
    prepare_download_dir(dir, asset.name, asset.digest, asset.size);
    if (download_is_verified(dir, asset.name, asset.digest, asset.size))
        return {};
    boost::system::error_code ec;
    if (!fs::exists(paths.artifact, ec) || int64_t(fs::file_size(paths.artifact, ec)) != asset.size) {
        int        shown = -1;
        const auto got   = Updater::HttpDownloader().download(
            asset.url, paths.part,
            [&](int64_t done, int64_t total) {
                const int percent = total > 0 ? int(done * 100 / total) : 0;
                if (percent != shown)
                    progress(shown = percent);
            },
            stop, asset.size);
        if (!got.ok)
            return got.cancelled ? "stopped" : got.error;
        fs::rename(paths.part, paths.artifact, ec);
        if (ec)
            return ec.message();
    }
    const std::string sig = paths.artifact + ".sig";
    fs::remove(sig, ec);
    if (const auto got = Updater::HttpDownloader().download(asset.url + ".sig", sig, nullptr, stop, 200); !got.ok)
        return "no signature: " + got.error;
    const std::string certificate = OpenPrintHQ::update_certificate(found.version), by_certificate = paths.artifact + ".p7s";
    fs::remove(by_certificate, ec);
    if (!certificate.empty())
        if (const auto got = Updater::HttpDownloader().download(asset.url + ".p7s", by_certificate, nullptr, stop, Updater::CERTIFICATE_SIGNATURE_MAX); !got.ok)
            return "no signature by the certificate: " + got.error;
    const std::string content = read_all(paths.artifact);
    const bool        whole   = sha256(content) == asset.digest;
    if (!whole || !Updater::made_by_us(content, read_all(sig), OpenPrintHQ::update_keys(found.version), certificate.empty() ? std::string() : read_all(by_certificate), certificate)) {
        discard_download(dir, asset.name);
        return whole ? "the file is not signed by " OPHQ_APP_NAME : "the file is damaged";
    }
    return mark_download_verified(dir, asset.name, asset.digest) ? std::string() : "the download could not be recorded";
}
#endif

// ---- Putting it in ----

#ifdef __linux__
fs::path appimage()
{
    const char* path = std::getenv("APPIMAGE");
    if (path == nullptr || *path == 0)
        return {};
    boost::system::error_code ec;
    const fs::path            real = fs::canonical(path, ec);
    return ec ? fs::path(path) : real;
}
#endif

bool can_install_here()
{
#ifdef __linux__
    const fs::path app = appimage();
    return current_install_flavour() == InstallFlavour::LinuxAppImage && !app.empty() && ::access(app.parent_path().c_str(), W_OK) == 0 && ::access(app.c_str(), W_OK) == 0;
#else
    return in_app_install_supported(current_install_flavour());
#endif
}

// ---- The windows ----

// "Look now" is in Preferences: the line beside it says what came of it, and a version that is offered needs that window
// closed.
wxDialog* preferences()
{
    for (wxWindow* window : wxTopLevelWindows)
        if (auto* dialog = dynamic_cast<PreferencesDialog*>(window); dialog != nullptr && dialog->IsModal())
            return dialog;
    return nullptr;
}

void tell(const wxString& text)
{
    if (preferences() == nullptr)
        MessageDialog(wxGetApp().mainframe, text, _L("Update"), wxOK | wxICON_INFORMATION).ShowModal();
}

// The question at the first start, and the window that offers a version. Its page is update.html.
class UpdateDialog : public HubDialog
{
public:
    enum class Mode { Question, Offer };
    UpdateDialog(wxWindow* parent, Mode mode, json about)
        : HubDialog(parent, "update.html", mode == Mode::Question ? wxString(OPHQ_APP_NAME) : _L("Update"), wxSize(820, mode == Mode::Question ? 520 : 600),
                    wxSize(700, 460))
        , m_about(std::move(about))
    {
        m_about["mode"] = mode == Mode::Question ? "question" : "offer";
    }
    void tell(const json& message) { call_web_handler(message); }
    json answer; // what was chosen; null when the window was closed without

private:
    nlohmann::json start() override { return m_about; }
    bool           on_command(const std::string& command, const json& payload) override
    {
        if (command == "choose") {
            answer = payload;
            close(wxID_OK);
        } else if (command == "page")
            wxLaunchDefaultBrowser(from_u8(m_about.value("page", "")));
        else
            return false;
        return true;
    }

    json m_about;
};

} // namespace

namespace {

#ifdef _WIN32
// Windows installs over what is there, so the way back is the installer of the version that runs now. It has a folder
// of its own: the download's is emptied when an update is in.
std::string way_back_dir() { return (fs::path(updater_cache_dir()) / ("previous-" + install_identity_hex(updater_install_root()))).string(); }

UpdateCandidate own_release(const std::string& releases)
{
    json own = json::array();
    if (const json all = json::parse(releases, nullptr, false); all.is_array())
        for (const json& release : all)
            if (release.is_object() && release.value("tag_name", "").find(OPHQ_VERSION) != std::string::npos)
                own.push_back(release);
    UpdateCandidate found = resolve_update(own.dump(), UpdateChannel::PreRelease, "", update_channel_key(UpdateChannel::PreRelease), "0.0.0", current_install_flavour(), platform_architecture());
    return found.version == OPHQ_VERSION ? found : UpdateCandidate();
}
#endif

// Windows and the Mac ask for permission when this user can't write where the app is, and that needs somebody there.
bool needs_permission()
{
#ifdef __linux__
    return false; // can_install_here() asks for both
#elif defined(__APPLE__)
    // The binary is in <app>.app/Contents/MacOS.
    boost::system::error_code ec;
    const fs::path            app = boost::dll::program_location(ec).parent_path().parent_path().parent_path();
    return ::access(app.c_str(), W_OK) != 0 || ::access(app.parent_path().c_str(), W_OK) != 0;
#else
    static const bool needs = [] {
        boost::system::error_code ec;
        const fs::path            folder = boost::dll::program_location(ec).parent_path();
        const fs::path            probe  = folder / (".write-test-" + std::to_string(get_current_pid()));
        const bool                may    = bool(boost::nowide::ofstream(probe.string()));
        fs::remove(probe, ec);
        return !may;
    }();
    return needs;
#endif
}

std::optional<OpenWork::Back> s_back;
bool                          s_back_asked = false;
} // namespace

// ---- The one that does it all ----

class Updates : public wxEvtHandler
{
public:
    static Updates& get()
    {
        static Updates* updates = new Updates();
        return *updates;
    }

    void start();
    void look(bool by_user);
    void settings_changed();
    void tick();
    // `now`: somebody asked for it, so no window has to be idle first.
    bool install(bool unattended, bool now, std::string& error);
    void offer();
    json state() const;
    const UpdateCandidate& own() const { return m_own; }

    std::string                                             said() const;
    std::vector<std::pair<wxWindow*, std::function<void()>>> watchers;
    bool                                                    nobody = false;

private:
    enum class Got { Nothing, Fetching, Ready };

    Updates() : m_timer(this), m_again(this)
    {
        Bind(wxEVT_TIMER, [this](wxTimerEvent& event) {
            if (&event.GetTimer() == &m_again)
                offer();
            else
                tick();
        });
    }
    void found(const std::string& body, bool by_user);
    void fetch_it();
    void fetched(const std::string& why);
    void failed(const std::string& why);
    void ask_question();
    void what_became_of_it();
    void say(const std::string& what)
    {
        m_said = what;
        changed();
    }
    void changed()
    {
        for (const auto& [window, tell] : watchers)
            tell();
    }
    bool put_in(std::string& error);
    // Other windows of the app.
    bool others_are_closed(bool when_idle);
    void answer_others();
    void withdraw();

    wxTimer                            m_timer, m_again;
    int                                m_tries = 0;
    UpdateCandidate                    m_found, m_own;
    Got                                m_got = Got::Nothing;
    std::shared_ptr<std::atomic<bool>> m_stop;
    int                                m_percent = 0;
    std::string                        m_said, m_waits_for;
    int64_t                            m_looked = 0, m_started = 0, m_asked_others = 0;
    bool                               m_now = false, m_looking = false, m_first = true, m_wants_offer = false, m_install_when_ready = false;
    UpdateDialog*                      m_window = nullptr;
};

#ifdef __linux__
// Before a window is on the screen, wxWidgets guesses how thick its frame will be, and this one has none: it comes up
// smaller than it was, by that much at each start. An app that restarts by itself would shrink day by day.
static void size_as_it_was()
{
    MainFrame* frame = wxGetApp().mainframe;
    const auto was   = WindowMetrics::deserialize(config().get("window_mainframe"));
    if (!was || was->get_maximized() || frame->IsMaximized() || frame->IsFullScreen())
        return;
    const wxSize size = was->get_rect().GetSize(), now = frame->GetSize();
    if (size != now && std::abs(size.x - now.x) < 80 && std::abs(size.y - now.y) < 80)
        frame->SetSize(size);
}
#endif

void Updates::start()
{
    if (!s_back_asked) {
        // What was open comes back first.
        m_timer.StartOnce(300);
        return;
    }
    m_started = now_s();
    m_looked  = kept_number("looked");
#ifdef __linux__
    watch_input();
    size_as_it_was();
    // The folder an AppImage runs from is another one at every start; its file is what stays.
    wxGetApp().prepare_updates();
    set_updater_install_root(appimage().string());
#endif
    what_became_of_it();
    ask_question();
    m_timer.Start(TICK_MS);
    answer_others(); // says that this window is here
    if (wxGetApp().get_preset_updater()->settings_went_in())
        wxGetApp().plater()->get_notification_manager()->push_notification(
            NotificationType::PresetUpdateFinished, NotificationManager::NotificationLevel::ImportantNotificationLevel, _u8L("New filament and printer settings are in."));
    look(false);
}

// ---- Looking ----

void Updates::look(bool by_user)
{
    wxGetApp().get_preset_updater()->look_for_settings();
    if (m_looking)
        return;
    m_looking = true;
    say(_u8L("Looking for a new version..."));
    Http http = Http::get(config().version_check_url());
    http.header("accept", "application/vnd.github+json")
        .tls_verify(true)
        .timeout_connect(10)
        .timeout_max(30)
        .on_error([this, by_user](std::string, std::string error, unsigned status) {
            BOOST_LOG_TRIVIAL(warning) << "Updates: GitHub did not answer: HTTP " << status << ", " << error;
            CallAfter([this, by_user] {
                m_looking = false;
                m_looked  = now_s(); // and again in an hour
                say(_u8L("GitHub did not answer. It is asked again in an hour."));
                if (by_user)
                    tell(_L("GitHub did not answer. Check the internet connection and try again."));
            });
        })
        .on_complete([this, by_user](std::string body, unsigned) { CallAfter([this, by_user, body = std::move(body)] { found(body, by_user); }); });
    http.perform();
}

void Updates::found(const std::string& body, bool by_user)
{
    m_looking          = false;
    m_looked           = now_s();
    const auto  follow = follows();
    // What each computer gets is decided by releases_for(); this picks the newest of those and the file for this computer.
    UpdateCandidate now = resolve_update(OpenPrintHQ::releases_for(body, follow), UpdateChannel::PreRelease, "", update_channel_key(UpdateChannel::PreRelease), OPHQ_VERSION,
                                         current_install_flavour(), platform_architecture());
    keep("looked", std::to_string(m_looked));
    if (now.reason == "unreadable") {
        BOOST_LOG_TRIVIAL(warning) << "Updates: what GitHub sent is not a list of releases";
        say(_u8L("GitHub did not answer. It is asked again in an hour."));
        return;
    }
    if (!now.available) {
        BOOST_LOG_TRIVIAL(info) << "Updates: nothing newer than " OPHQ_VERSION " for " << OpenPrintHQ::branch_key(follow) << " (" << now.reason << ")";
        m_found = UpdateCandidate();
        m_got   = Got::Nothing;
        if (m_stop)
            *m_stop = true;
        say(format(_u8L("Last looked %1%. No newer version."), when(m_looked)));
        if (by_user)
            tell(format_wxstr(_L("This is the newest version: %1%."), OPHQ_VERSION));
        return;
    }
    const bool skipped = kept("skip") == now.version;
    BOOST_LOG_TRIVIAL(info) << "Updates: " << now.version << " is out" << (skipped ? ", and was skipped" : "");
    if (now.version != m_found.version) {
        if (m_stop)
            *m_stop = true;
        m_found = now;
        m_got   = Got::Nothing;
#ifdef _WIN32
        m_own = own_release(body);
#endif
    }
    if (skipped && !by_user) {
        m_found = UpdateCandidate();
        say(format(_u8L("Last looked %1%. You skipped %2%."), when(m_looked), now.version));
        return;
    }
    if (can_install_here() && m_got == Got::Nothing)
        fetch_it();
    changed();
    // Asked: always. Not asked: at the start, unless it goes in by itself or at a time that was picked.
    const bool alone = can_install_here() && ((by_itself() && !needs_permission()) || kept_number("set_for") > 0);
    if (by_user || (m_first && !alone))
        m_wants_offer = true;
    m_first = false;
    if (wxDialog* dialog = by_user ? preferences() : nullptr)
        dialog->EndModal(wxID_OK);
    if (m_wants_offer)
        CallAfter([this] { offer(); });
}

void Updates::fetch_it()
{
#ifdef __APPLE__
    // The Mac app can be practiced with against another list of releases ("version_check_url"), whose files are where the
    // list is. What decides is the signature.
    const bool from_there = is_release_download_url(m_found.asset.url, m_found.asset.name) || !config().get("version_check_url").empty();
#else
    const bool from_there = is_release_download_url(m_found.asset.url, m_found.asset.name);
#endif
    if (!from_there || m_found.asset.digest.empty() || OpenPrintHQ::version_in_file_name(m_found.asset.name) != m_found.version) {
        failed("the release has no file this computer can use");
        return;
    }
    m_got     = Got::Fetching;
    m_percent = 0;
    m_stop    = std::make_shared<std::atomic<bool>>(false);
    // From other threads, for the version that was asked for and no other.
    const auto progress = [this, stop = m_stop](int percent) {
        CallAfter([this, stop, percent] {
            if (*stop)
                return;
            m_percent = percent;
            if (m_window != nullptr)
                m_window->tell(json{{"command", "fetching"}, {"percent", percent}});
        });
    };
    const auto done = [this, stop = m_stop](const std::string& why) {
        CallAfter([this, stop, why] {
            if (!*stop)
                fetched(why);
        });
    };
#ifdef __APPLE__
    wxGetApp().prepare_updates();
    MacSparkle::fetch(m_found.version, m_found.asset.url, progress, done);
#else
    std::thread([found = m_found, own = m_own, dir = updater_download_dir(), lock = updater_download_lock_path(), stop = m_stop, progress, done] {
        std::string why = "another window is downloading it";
        if (acquire_install_lock(lock)) {
            try {
#ifdef _WIN32
                boost::system::error_code ec;
                for (const fs::directory_entry& entry : fs::directory_iterator(way_back_dir(), ec))
                    if (own.version.empty() || entry.path().filename().string().find(own.asset.name) != 0)
                        fs::remove(entry.path(), ec);
                const std::string missing = own.version.empty() ? "it is not on GitHub" : fetch(own, way_back_dir(), *stop, [](int) {});
                if (!missing.empty())
                    BOOST_LOG_TRIVIAL(warning) << "Updates: no way back to " OPHQ_VERSION ": " << missing;
#endif
                why = fetch(found, dir, *stop, progress);
            } catch (const std::exception& ex) {
                why = ex.what();
            }
            release_install_lock(lock);
        }
        done(why);
    }).detach();
#endif
}

void Updates::fetched(const std::string& why)
{
    if (!why.empty()) {
        // It isn't in, so nothing is lost: the next look tries again.
        BOOST_LOG_TRIVIAL(warning) << "Updates: " << m_found.version << " was not downloaded: " << why;
        m_got = Got::Nothing;
        if (m_window != nullptr)
            m_window->tell(json{{"command", "fetching"}, {"why", why}});
        changed();
        return;
    }
    BOOST_LOG_TRIVIAL(info) << "Updates: " << m_found.version << " is here and its signature is good";
    m_got = Got::Ready;
    if (m_window != nullptr)
        m_window->tell(json{{"command", "fetching"}, {"percent", 100}});
    changed();
    if (m_install_when_ready) {
        m_install_when_ready = false;
        std::string error;
        if (!install(false, true, error))
            MessageDialog(wxGetApp().mainframe, from_u8(error), _L("Update"), wxOK | wxICON_INFORMATION).ShowModal();
        return;
    }
    // The time that was picked came while the app was closed: now, before anything is started in it.
    if (const int64_t set = kept_number("set_for"); set > 0 && set <= now_s() && now_s() - m_started < 120 && OpenWork::in_the_way().empty()) {
        std::string error;
        install(true, false, error);
    }
}

std::string Updates::said() const
{
    if (m_looking || m_found.version.empty())
        return m_said.empty() ? _u8L("It has not looked for a new version yet.") : m_said;
    const int64_t set = kept_number("set_for");
    if (!can_install_here())
        return format(_u8L("%1% is out. Get it from the download page."), m_found.version);
    if (m_got == Got::Fetching)
        return format(_u8L("%1% is out and downloading."), m_found.version);
    if (m_got == Got::Nothing)
        return format(_u8L("%1% is out, but it could not be downloaded. It is tried again at the next look."), m_found.version);
    if (set > 0)
        return format(_u8L("%1% goes in %2%."), m_found.version, when(set));
    if (by_itself() && kept("failed") == m_found.version)
        return format(_u8L("%1% could not be installed. It is tried again later."), m_found.version);
    if (by_itself() && needs_permission())
        return format(_u8L("%1% is out. This computer asks for permission to install it, so it waits for you."), m_found.version);
    if (by_itself())
        return format(_u8L("%1% goes in when nobody has used the app for 15 minutes."), m_found.version);
    return format(_u8L("%1% is out."), m_found.version);
}

// ---- Asking ----

void Updates::ask_question()
{
    const std::string from_setup = HubApp::take_updates_answer(); // the Windows installer has asked already
    if (from_setup.empty()) {
        if (!config().get(BY_ITSELF).empty())
            return;
        UpdateDialog dialog(wxGetApp().mainframe, UpdateDialog::Mode::Question, json{{"follow", OpenPrintHQ::branch_key(follows())}, {"has_release", OPHQ_VERSION[0] != '0'}});
        dialog.ShowModal();
        // Closed without an answer: nothing goes in by itself, and the question comes again at the next start.
        if (!dialog.answer.is_object())
            return;
        config().set(BY_ITSELF, dialog.answer.value("by_itself", false) ? "true" : "false");
        config().set(BRANCH, OpenPrintHQ::branch_key(OpenPrintHQ::branch_from_key(dialog.answer.value("branch", ""))));
    } else {
        config().set(BY_ITSELF, from_setup.compare(0, 3, "yes") == 0 ? "true" : "false");
        config().set(BRANCH, OpenPrintHQ::branch_key(OpenPrintHQ::branch_from_key(from_setup.substr(from_setup.find(' ') + 1))));
    }
    config().save();
    HubApp::show_installer_updates(answer());
}

void Updates::offer()
{
    if (m_found.version.empty() || m_window != nullptr)
        return;
    if (!OpenWork::in_the_way().empty()) {
        // Preferences are still closing after "Look now": half a second is enough. tick() tries again after longer.
        if (m_tries++ < 10)
            m_again.StartOnce(500);
        return;
    }
    m_wants_offer = false;
    m_tries       = 0;
    json chosen;
    {
        const auto   branch = OpenPrintHQ::branch_of_version(m_found.version);
        UpdateDialog dialog(wxGetApp().mainframe, UpdateDialog::Mode::Offer,
                            json{{"version", m_found.version},
                                 {"branch", into_u8(branch_name(branch.value_or(UpdateBranch::Beta)))},
                                 {"have", OPHQ_VERSION},
                                 {"notes", m_found.release_notes},
                                 {"page", m_found.release_url},
                                 {"here", can_install_here()},
                                 {"set_for", kept_number("set_for")}});
        m_window = &dialog;
        dialog.ShowModal();
        m_window = nullptr;
        chosen   = dialog.answer;
    }
    const std::string what = chosen.is_object() ? chosen.value("what", "") : std::string();
    if (what == "skip") {
        keep("skip", m_found.version);
        keep("set_for", "");
        if (m_stop)
            *m_stop = true;
        remove_download(updater_download_dir(), m_found.asset.name);
        say(format(_u8L("You skipped %1%."), m_found.version));
        m_found = UpdateCandidate();
        m_got   = Got::Nothing;
    } else if (what == "time") {
        keep("set_for", std::to_string(chosen.value("at", int64_t(0))));
        keep("skip", "");
    } else if (what == "now") {
        keep("skip", "");
        std::string error;
        if (m_got == Got::Ready) {
            if (!install(false, true, error))
                MessageDialog(wxGetApp().mainframe, from_u8(error), _L("Update"), wxOK | wxICON_INFORMATION).ShowModal();
        } else {
            m_install_when_ready = true;
            if (m_got == Got::Nothing)
                fetch_it();
        }
        return;
    }
    config().save();
    changed();
}

void Updates::settings_changed()
{
    HubApp::show_installer_updates(answer());
    // A version that was skipped or a time that was picked belongs to the answer from before.
    m_first = false;
    m_found = UpdateCandidate();
    m_got   = Got::Nothing;
    if (m_stop)
        *m_stop = true;
    keep("skip", "");
    if (by_itself())
        keep("set_for", "");
    look(false);
}

// ---- Installing ----

void Updates::tick()
{
    if (m_started == 0) {
        start();
        return;
    }
    answer_others();
    if (by_itself() && OpenPrintHQ::look_is_due(now_s(), m_looked))
        look(false);
    if (m_wants_offer)
        offer();
    // New filament and printer settings need no restart, only that nobody is in the middle of something.
    if (PresetUpdater& settings = *wxGetApp().get_preset_updater();
        settings.settings_wait() && by_itself() && idle_s() >= OpenPrintHQ::UPDATE_IDLE_S && m_window == nullptr && OpenWork::in_the_way().empty())
        settings.install_settings();
    if (m_got != Got::Ready || m_window != nullptr)
        return;
    OpenPrintHQ::UpdateMoment moment;
    moment.now       = now_s();
    moment.by_itself = by_itself() && !needs_permission();
    moment.set_for   = kept_number("set_for");
    moment.idle_s    = idle_s();
    if (kept("failed") == m_found.version) {
        moment.failures  = int(kept_number("failures"));
        moment.failed_at = kept_number("failed_at");
    }
    if (m_now && m_asked_others > 0 && now_s() - m_asked_others > 60) {
        withdraw();
        wxGetApp().plater()->get_notification_manager()->push_notification(
            NotificationType::CustomNotification, NotificationManager::NotificationLevel::WarningNotificationLevel,
            _u8L("Another window of the app is busy, so the update did not go in. Close that window and try again."));
    }
    if (!m_now && !OpenPrintHQ::update_may_start(moment)) {
        withdraw();
        return;
    }
    if (const std::string why = OpenWork::in_the_way(); !why.empty()) {
        if (why != m_waits_for)
            BOOST_LOG_TRIVIAL(info) << "Updates: " << m_found.version << " waits: " << why;
        m_waits_for = why;
        withdraw();
        return;
    }
    m_waits_for.clear();
    std::string error;
    install(true, m_now, error);
}

bool Updates::install(bool unattended, bool now, std::string& error)
{
    if (const std::string why = OpenWork::in_the_way(); !why.empty()) {
        BOOST_LOG_TRIVIAL(info) << "Updates: not now: " << why;
        error = _u8L("Something is still running in the app. Try again when it is finished.");
        return false;
    }
    m_now = now;
    if (!others_are_closed(!now))
        return true; // tick() goes on when they are
    m_now = false;
    if (!OpenWork::keep(error)) {
        failed(error);
        error = format(_u8L("What you have open could not be saved, so nothing was changed. %1%"), error);
        return false;
    }
    BOOST_LOG_TRIVIAL(info) << "Updates: installing " << m_found.version << (unattended ? ", with nobody there" : "");
    keep("installing", json{{"version", m_found.version}, {"from", OPHQ_VERSION}, {"time", now_s()}, {"page", m_found.release_url}}.dump());
    config().save();
    OpenWork::close_without_questions(true);
    nobody        = unattended;
    const bool in = put_in(error);
    nobody        = false;
    if (in)
        return true; // the app is on its way out
    OpenWork::close_without_questions(false);
    OpenWork::forget();
    keep("installing", "");
    failed(error);
    error = _u8L("The update could not be installed. Nothing was changed.");
    return false;
}

void Updates::failed(const std::string& why)
{
    BOOST_LOG_TRIVIAL(error) << "Updates: " << m_found.version << " did not go in: " << why;
    const int before = kept("failed") == m_found.version ? int(kept_number("failures")) : 0;
    keep("failed", m_found.version);
    keep("failures", std::to_string(before + 1));
    keep("failed_at", std::to_string(now_s()));
    config().save();
    changed();
}

bool Updates::put_in(std::string& error)
{
#ifdef __APPLE__
    return MacSparkle::install(error);
#elif defined(_WIN32)
    if (wxGetApp().install_update(m_found))
        return true;
    error = "the helper did not start";
    return false;
#else
    try {
        const fs::path app = appimage(), from = download_paths(updater_download_dir(), m_found.asset.name).artifact;
        const fs::path before = fs::path(updater_cache_dir()) / "previous" / app.filename();
        const fs::path fresh  = app.parent_path() / ("." + app.filename().string() + ".new");
        const auto     rights = fs::status(app).permissions() | fs::perms::owner_exe;
        // The version that works is the way back, until the next update.
        fs::create_directories(before.parent_path());
        fs::copy_file(app, before, fs::copy_options::overwrite_existing);
        fs::copy_file(from, fresh, fs::copy_options::overwrite_existing);
        fs::permissions(fresh, rights);
        fs::rename(fresh, app); // in one step: the file is always one version or the other
        fs::remove(OpenWork::started_mark());
        if (!OpenWork::start_again_after_exit(app.string(), before.string())) {
            fs::rename(app, fresh);
            fs::copy_file(before, app);
            fs::permissions(app, rights);
            fs::remove(fresh);
            error = "the app could not be started again";
            return false;
        }
        remove_download(updater_download_dir(), m_found.asset.name);
    } catch (const std::exception& ex) {
        error = ex.what();
        return false;
    }
    wxGetApp().CallAfter([] { wxGetApp().mainframe->Close(true); });
    return true;
#endif
}

// ---- After it ----

void Updates::what_became_of_it()
{
    const json was = json::parse(kept("installing"), nullptr, false);
    OpenWork::mark_started();
    NotificationManager& notes   = *wxGetApp().plater()->get_notification_manager();
    std::string          project = !s_back || !s_back->project || !s_back->failed.empty() ? std::string() :
                                   s_back->unsaved                                       ? _u8L("Your unsaved project is back as you left it. Slice it again before you print.") :
                                                                                           _u8L("Your project is back as you left it. Slice it again before you print.");
    if (s_back && !s_back->failed.empty())
        notes.push_notification(NotificationType::CustomNotification, NotificationManager::NotificationLevel::WarningNotificationLevel,
                                _u8L("What you had open before the restart did not open again. A copy of it is kept on this computer.") + "\n", _u8L("Show the copy"),
                                [folder = s_back->failed](wxEvtHandler*) {
                                    desktop_open_any_folder(folder);
                                    return false;
                                });
    if (!was.is_object()) {
        if (!project.empty())
            notes.push_notification(NotificationType::CustomNotification, NotificationManager::NotificationLevel::RegularNotificationLevel, project);
        return;
    }
    keep("installing", "");
    const std::string version = was.value("version", "");
    if (version == OPHQ_VERSION) {
        BOOST_LOG_TRIVIAL(info) << "Updates: this is " << version << ", from " << was.value("from", "");
        keep("set_for", "");
        keep("failed", "");
        keep("failures", "");
        const std::string page = was.value("page", "");
        // It stays until it is closed: with nobody there, nobody would have seen it.
        notes.push_notification(NotificationType::AppUpdateReady, NotificationManager::NotificationLevel::ImportantNotificationLevel,
                                format(_u8L("Updated to %1% %2%"), version, when(now_s())) + (project.empty() ? "" : "\n" + project) + "\n", _u8L("What's new"), [page](wxEvtHandler*) {
                                    wxLaunchDefaultBrowser(from_u8(page));
                                    return true;
                                });
    } else {
        m_found.version = version;
        failed("the app that started again is " OPHQ_VERSION);
        m_found = UpdateCandidate();
        notes.push_notification(NotificationType::CustomNotification, NotificationManager::NotificationLevel::WarningNotificationLevel,
                                format(_u8L("%1% could not be installed, so this is still %2%. It is tried again later."), version, OPHQ_VERSION) + (project.empty() ? "" : "\n" + project));
        remove_update_failure();
    }
    config().save();
}

// ---- More than one window ----

// Each window of the app is a program of its own. The one that wants to install asks the others through a file in the
// data folder; each says when it is free, and all close together. What each had open comes back in a window of its own.
namespace {

fs::path windows_dir() { return fs::path(data_dir()) / "open-windows"; }

json read_json(const fs::path& path)
{
    boost::nowide::ifstream in(path.string(), std::ios::binary);
    return in ? json::parse(in, nullptr, false) : json();
}

void write_json(const fs::path& path, const json& value)
{
    boost::system::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    const fs::path part = path.string() + "." + std::to_string(get_current_pid());
    {
        boost::nowide::ofstream out(part.string(), std::ios::trunc | std::ios::binary);
        out << value.dump();
    }
    fs::rename(part, path, ec);
}

std::vector<fs::path> other_windows()
{
    std::vector<fs::path>     others;
    boost::system::error_code ec;
    for (const fs::directory_entry& entry : fs::directory_iterator(windows_dir(), ec)) {
        const int pid = std::atoi(entry.path().stem().string().c_str());
        if (pid <= 0 || pid == int(get_current_pid()) || entry.path().extension() != ".json")
            continue;
        if (OpenWork::runs(pid))
            others.push_back(entry.path());
        else
            fs::remove(entry.path(), ec);
    }
    return others;
}

} // namespace

bool Updates::others_are_closed(bool when_idle)
{
    const auto others = other_windows();
    const auto ask    = windows_dir() / "install.request";
    if (others.empty()) {
        boost::system::error_code ec;
        fs::remove(ask, ec);
        m_asked_others = 0;
        return true;
    }
    if (m_asked_others == 0) {
        m_asked_others = now_s();
        BOOST_LOG_TRIVIAL(info) << "Updates: asks " << others.size() << " other windows";
    }
    const std::string turn = std::to_string(get_current_pid()) + "-" + std::to_string(m_asked_others);
    const bool        free = std::all_of(others.begin(), others.end(), [&](const fs::path& window) { return read_json(window).value("free", "") == turn; });
    write_json(ask, json{{"pid", get_current_pid()}, {"turn", turn}, {"time", now_s()}, {"close", free}, {"idle", when_idle}});
    m_timer.Start(SOON_MS);
    return false;
}

void Updates::withdraw()
{
    m_now = false;
    if (m_asked_others == 0)
        return;
    m_asked_others = 0;
    boost::system::error_code ec;
    fs::remove(windows_dir() / "install.request", ec);
    m_timer.Start(TICK_MS);
    if (OpenWork::waits())
        start_new_slicer(); // for the windows that have closed already
}

void Updates::answer_others()
{
    const fs::path own = windows_dir() / (std::to_string(get_current_pid()) + ".json");
    const json     ask = read_json(windows_dir() / "install.request");
    if (!ask.is_object() || ask.value("pid", 0) == int(get_current_pid()) || now_s() - ask.value("time", int64_t(0)) > 120 || !OpenWork::runs(ask.value("pid", 0))) {
        boost::system::error_code ec;
        if (!fs::exists(own, ec))
            write_json(own, json::object());
        if (m_asked_others == 0 && m_timer.GetInterval() != TICK_MS)
            m_timer.Start(TICK_MS);
        return;
    }
    m_timer.Start(SOON_MS);
    const bool free = OpenWork::in_the_way().empty() && m_window == nullptr && (!ask.value("idle", true) || idle_s() >= OpenPrintHQ::UPDATE_IDLE_SET_S);
    write_json(own, json{{"free", free ? ask.value("turn", "") : std::string()}});
    std::string error;
    if (free && ask.value("close", false) && OpenWork::keep(error)) {
        BOOST_LOG_TRIVIAL(info) << "Updates: closes for the update another window installs";
        OpenWork::close_without_questions(true);
        wxGetApp().CallAfter([] { wxGetApp().mainframe->Close(true); });
    }
}

json Updates::state() const
{
    return json{{"version", OPHQ_VERSION},
                {"branch", OpenPrintHQ::branch_key(follows())},
                {"by_itself", config().get(BY_ITSELF)},
                {"found", m_found.version},
                {"downloaded", m_got == Got::Ready},
                {"downloading", m_got == Got::Fetching},
                {"looking", m_looking},
                {"looked", m_looked},
                {"skip", kept("skip")},
                {"set_for", kept_number("set_for")},
                {"failures", kept_number("failures")},
                {"idle_s", idle_s()},
                {"in_the_way", OpenWork::in_the_way()},
                {"can_install_here", can_install_here()},
                {"settings_wait", wxGetApp().get_preset_updater()->settings_wait()},
                {"says", said()}};
}

// ---- What the rest of the app calls ----

bool bring_back()
{
    s_back       = OpenWork::bring_back();
    s_back_asked = true;
    return s_back && s_back->failed.empty();
}

void start()
{
    if (!wxGetApp().launched_for_run())
        Updates::get().start();
}

void used() { s_used = now_s(); }
void look(bool by_user) { Updates::get().look(by_user); }
void settings_changed() { Updates::get().settings_changed(); }
void way_back([[maybe_unused]] UpdateHandoff& handoff)
{
#ifdef _WIN32
    const UpdateCandidate& own = Updates::get().own();
    if (own.version.empty() || !download_is_verified(way_back_dir(), own.asset.name, own.asset.digest, own.asset.size))
        return;
    boost::system::error_code ec;
    fs::remove(OpenWork::started_mark(), ec);
    handoff.way_back     = download_paths(way_back_dir(), own.asset.name).artifact;
    handoff.started_mark = OpenWork::started_mark().string();
#endif
}
bool nobody_is_there() { return Updates::get().nobody; }
json state() { return Updates::get().state(); }
bool install_now(std::string& error) { return Updates::get().install(true, true, error); }
bool install_settings() { return wxGetApp().get_preset_updater()->install_settings(); }

std::string last_look() { return Updates::get().said(); }

void watch(wxWindow* window, std::function<void()> changed)
{
    auto& watchers = Updates::get().watchers;
    watchers.emplace_back(window, std::move(changed));
    window->Bind(wxEVT_DESTROY, [window](wxWindowDestroyEvent& event) {
        event.Skip();
        auto& all = Updates::get().watchers;
        all.erase(std::remove_if(all.begin(), all.end(), [window](const auto& one) { return one.first == window; }), all.end());
    });
}

}}} // namespace Slic3r::GUI::HubUpdates
