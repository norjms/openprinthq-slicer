#include "HubClient.hpp"

#include <algorithm>
#include <fstream>
#include <random>

#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <wx/secretstore.h>
#include <wx/timer.h>
#include <wx/utils.h>

#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r_version.h"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "slic3r/GUI/format.hpp"
#include "slic3r/Utils/Http.hpp"

namespace Slic3r { namespace GUI {

wxDEFINE_EVENT(EVT_HUB_CHANGED, wxCommandEvent);

using json = nlohmann::json;

namespace {

constexpr const char* SECTION = "openprinthq";
constexpr const char* API     = "/api/mobile/v1";
constexpr size_t      BIGGEST = size_t(1) << 30;

wxString secret_service() { return OPHQ_APP_NAME "/Hub"; }

std::string setting(const char* key) { return wxGetApp().app_config->get(SECTION, key); }
void        setting(const char* key, const std::string& value) { wxGetApp().app_config->set(SECTION, key, value); }

std::string random_hex(size_t bytes)
{
    std::vector<unsigned char> data(bytes);
    if (RAND_bytes(data.data(), int(bytes)) != 1) {
        std::random_device device;
        for (unsigned char& byte : data)
            byte = (unsigned char) device();
    }
    static const char* hex = "0123456789abcdef";
    std::string        out;
    for (unsigned char byte : data) {
        out += hex[byte >> 4];
        out += hex[byte & 15];
    }
    return out;
}

std::string sha256_hex(const std::string& text)
{
    unsigned char hash[EVP_MAX_MD_SIZE];
    unsigned int  size = 0;
    EVP_Digest(text.data(), text.size(), hash, &size, EVP_sha256(), nullptr);
    static const char* hex = "0123456789abcdef";
    std::string        out;
    for (unsigned int i = 0; i < size; ++i) {
        out += hex[hash[i] >> 4];
        out += hex[hash[i] & 15];
    }
    return out;
}

// Runs `work` on the UI thread after `ms`.
void later(int ms, std::function<void()> work)
{
    class Once : public wxTimer
    {
    public:
        explicit Once(std::function<void()> work) : m_work(std::move(work)) {}
        void Notify() override
        {
            const std::function<void()> work = std::move(m_work);
            wxGetApp().CallAfter([this] { delete this; });
            work();
        }

    private:
        std::function<void()> m_work;
    };
    (new Once(std::move(work)))->StartOnce(ms);
}

} // namespace

json HubReply::json() const { return nlohmann::json::parse(body, nullptr, false); }

std::string hub_trouble_text(OpenPrintHQ::HubTrouble trouble)
{
    using Trouble = OpenPrintHQ::HubTrouble;
    switch (trouble) {
    case Trouble::UnknownCertificate: return _u8L("This computer doesn't trust your hub's certificate yet. Install the certificate on this computer, then try again.");
    case Trouble::Expired: return _u8L("Your hub's certificate has run out. Renew it on the hub, and check that this computer's date is right.");
    case Trouble::NotYetValid: return _u8L("Your hub's certificate isn't valid yet. Check that this computer's date and time are right.");
    case Trouble::OtherName: return _u8L("The certificate at this address is for another name. Use the address that your browser shows when your hub is open.");
    case Trouble::NotSecure: return _u8L("Something answers at this address, but not over a secure connection. Check the address and its port.");
    case Trouble::None: break;
    }
    return _u8L("Your hub isn't answering.");
}

std::string HubReply::why() const
{
    if (status == 0)
        return hub_trouble_text(trouble());
    const nlohmann::json reply = json();
    if (reply.is_object()) {
        const auto detail = reply.find("detail");
        if (detail != reply.end() && detail->is_string() && !detail->get_ref<const std::string&>().empty()) {
            std::string text = detail->get<std::string>();
            text[0]          = char(std::toupper((unsigned char) text[0]));
            if (const char last = text.back(); last != '.' && last != '!' && last != '?')
                text += '.';
            return text;
        }
    }
    if (status == 401)
        return _u8L("Your sign-in ended. Sign in again to go on.");
    if (status == 403)
        return _u8L("Your account may not do this on the hub.");
    if (status == 404)
        return _u8L("Your hub doesn't have this.");
    if (status == 413)
        return _u8L("That file is too big for your hub.");
    return Slic3r::format(_u8L("Your hub answered with error %1%."), status);
}

struct HubClient::Call
{
    std::string                                      method{"GET"}, url, body, key, verifier;
    boost::filesystem::path                          file, to;
    std::string                                      name;
    std::vector<std::pair<std::string, std::string>> fields;
    HubProgress                                      progress;
    long                                             timeout{30};
};

HubClient& HubClient::get()
{
    static HubClient client;
    return client;
}

HubClient::HubClient()
{
    m_hub     = OpenPrintHQ::hub_address(setting("hub"));
    m_person  = setting("person");
    m_install = setting("install");
    if (m_install.size() < 16) {
        m_install = "desktop-" + random_hex(16);
        setting("install", m_install);
    }
    if (known())
        load_key();
}

std::string HubClient::host() const
{
    const size_t slashes = m_hub.find("://");
    return slashes == std::string::npos ? m_hub : m_hub.substr(slashes + 3);
}

std::string HubClient::computer()
{
    wxString name = wxGetHostName().BeforeFirst('.');
    name.Replace("-", " ");
    return name.empty() ? std::string("Computer") : into_u8(name);
}

bool HubClient::may(const std::string& permission) const
{
    const auto perms = m_me.is_object() ? m_me.find("perms") : m_me.end();
    if (!m_me.is_object() || perms == m_me.end())
        return false;
    if (perms->is_array())
        return std::find(perms->begin(), perms->end(), permission) != perms->end();
    return perms->is_object() && perms->value(permission, false);
}

json HubClient::state() const
{
    const char* state = !known() ? "none" : m_ended ? "ended" : m_key.empty() ? "out" : !m_reachable ? "away" : "in";
    json        out{{"state", state}, {"hub", m_hub}, {"host", host()}, {"person", m_person}, {"desktop", desktop()},
                    {"computer", computer()}, {"version", OPHQ_VERSION}, {"known", m_me.is_object()}};
    if (!m_reachable)
        out["why"] = hub_trouble_text(m_trouble), out["trouble"] = m_trouble != OpenPrintHQ::HubTrouble::None;
    out["may"] = {{"queue", may("farm_queue")}, {"control", may("farm_control")}};
    if (m_me.is_object()) {
        if (const auto team = m_me.find("team"); team != m_me.end() && team->is_object())
            out["team"] = team->value("name", "");
        out["no_printers"] = m_me.value("no_printers", false);
    }
    if (m_desktop.is_object())
        out["name"] = m_desktop.value("name", "");
    out["spools"] = m_desktop.is_object() && m_desktop.value("spools", false);
    out["settings"] = m_desktop.is_object() && m_desktop.value("settings", false);
    out["any_spool"] = m_desktop.is_object() && m_desktop.value("any_spool", false);
    return out;
}

void HubClient::changed()
{
    wxCommandEvent event(EVT_HUB_CHANGED);
    wxGetApp().ProcessEvent(event);
}

// ---- The key ----

// Connecting is done once, so the key has to outlive every update of the app. On Windows and Linux the system's password
// store does that. A Mac's keychain gives an entry only to the signature that made it, and asks for the Mac's password after
// an update that is signed another way; there, and on a Linux desktop without a store, it is a file only this person can read.
#ifdef __APPLE__
constexpr bool KEY_IN_STORE = false;
#else
constexpr bool KEY_IN_STORE = true;
#endif

static boost::filesystem::path key_file() { return boost::filesystem::path(data_dir()) / "hub-key"; }

static bool write_key_file(const std::string& hub, const std::string& key)
{
    // Written beside it and moved in place: an app that is closed halfway leaves the old one.
    const boost::filesystem::path file = key_file(), fresh = file.string() + ".new";
    { std::ofstream(fresh.string(), std::ios::trunc); }
    boost::system::error_code ec;
    boost::filesystem::permissions(fresh, boost::filesystem::owner_read | boost::filesystem::owner_write, ec);
    if (ec)
        return false;
    {
        std::ofstream out(fresh.string(), std::ios::trunc);
        out << hub << "\n" << key << "\n";
        out.close();
        if (!out.good())
            return false;
    }
    boost::filesystem::rename(fresh, file, ec);
    return !ec;
}

void HubClient::load_key()
{
    m_key.clear();
#ifndef _WIN32
    std::ifstream in(key_file().string());
    std::string   hub, key;
    if (std::getline(in, hub) && std::getline(in, key) && hub == m_hub)
        m_key = key;
#endif
    if (!m_key.empty())
        return;
    wxString      user;
    wxSecretValue secret;
    wxSecretStore store = wxSecretStore::GetDefault();
    if (!store.IsOk() || !store.Load(secret_service(), user, secret) || !secret.IsOk() || into_u8(user) != m_hub)
        return;
    m_key.assign(static_cast<const char*>(secret.GetData()), secret.GetSize());
    if (!KEY_IN_STORE && write_key_file(m_hub, m_key))    // it was kept there before
        store.Delete(secret_service());
}

bool HubClient::store_key(const std::string& key)
{
    wxSecretStore store = wxSecretStore::GetDefault();
    if (key.empty()) {
        if (KEY_IN_STORE && store.IsOk())
            store.Delete(secret_service());
        boost::system::error_code ec;
        boost::filesystem::remove(key_file(), ec);
        return true;
    }
    if (KEY_IN_STORE && store.IsOk() && store.Save(secret_service(), from_u8(m_hub), wxSecretValue(from_u8(key))))
        return true;
#ifndef _WIN32
    if (write_key_file(m_hub, key))
        return true;
#endif
    BOOST_LOG_TRIVIAL(warning) << "HubClient: the sign-in could not be stored, so it lasts until the app closes";
    return false;
}

void HubClient::keep(const std::string& hub, const std::string& key, const std::string& person)
{
    ++m_generation;
    m_hub       = hub;
    m_key       = key;
    m_person    = person;
    m_me        = nullptr;
    m_desktop   = nullptr;
    m_ended     = false;
    m_reachable = true;
    m_trouble   = OpenPrintHQ::HubTrouble::None;
    setting("hub", m_hub);
    setting("person", m_person);
    store_key(key);
    wxGetApp().app_config->save();
    changed();
    if (!key.empty())
        refresh();
}

void HubClient::sign_out()
{
    cancel_browser_sign_in();
    if (signed_in() && desktop())
        request("POST", "/desktop/signout", json::object(), nullptr);
    keep(m_hub, "", "");
}

void HubClient::forget()
{
    sign_out();
    keep("", "", "");
}

// ---- Requests ----

void HubClient::send(Call call, HubDone done)
{
    if (!done)
        done = [](const HubReply&) {};
    Http http = call.method == "GET" ? Http::get(call.url) : call.method == "DELETE" ? Http::del(call.url) :
                call.method == "PUT" ? Http::put2(call.url) : Http::post(call.url);
    // The key goes nowhere but to the hub, so the hub has to prove that it is the one.
    http.tls_verify(true).timeout_connect(15).timeout_max(call.timeout).size_limit(BIGGEST);
    http.header("User-Agent", OPHQ_APP_NAME "-Desktop/" OPHQ_VERSION).header("X-Hub-Instance", m_install);
    if (!call.key.empty())
        http.header("Authorization", "Bearer " + call.key);
    if (!call.file.empty()) {
        for (const auto& field : call.fields)
            http.form_add(field.first, field.second);
        http.form_add_file("file", call.file, call.name);
    } else if (!call.body.empty())
        http.header("Content-Type", "application/json").set_post_body(call.body);

    auto finish = [done, to = call.to](HubReply reply) {
        if (!to.empty() && reply.ok()) {
            std::ofstream out(to.string(), std::ios::binary | std::ios::trunc);
            out.write(reply.body.data(), std::streamsize(reply.body.size()));
            out.close();
            reply.body.clear();
            if (!out)
                reply = HubReply{507, R"({"detail": "The file could not be written on this computer"})", ""};
        }
        wxGetApp().CallAfter([done, reply = std::move(reply)] { done(reply); });
    };
    http.on_complete([finish](std::string body, unsigned status) { finish(HubReply{status, std::move(body), ""}); });
    http.on_error([finish](std::string body, std::string error, unsigned status) { finish(HubReply{status, std::move(body), std::move(error)}); });
    if (call.progress) {
        auto last = std::make_shared<int>(-1);
        http.on_progress([progress = call.progress, last, up = !call.file.empty()](Http::Progress now, bool&) {
            const size_t total = up ? now.ultotal : now.dltotal, sent = up ? now.ulnow : now.dlnow;
            const int    percent = total == 0 ? 0 : int(sent * 100 / total);
            if (percent == *last)
                return;
            *last = percent;
            wxGetApp().CallAfter([progress, percent] { progress(percent); });
        });
    }
    http.perform();
}

void HubClient::answered(const HubReply& reply)
{
    const bool reachable = reply.status != 0 && reply.status != 502 && reply.status != 503 && reply.status != 504;
    const bool ended     = reply.status == 401;
    // A 502 is also the hub's word that its farm did not answer; a page shows that where it matters.
    const bool away = reply.status == 0;
    if (ended == m_ended && away == !m_reachable && reply.trouble() == m_trouble)
        return;
    if (!ended && m_ended && !reachable)
        return;
    m_ended     = ended;
    m_reachable = !away;
    m_trouble   = reply.trouble();
    changed();
}

void HubClient::request(const std::string& method, const std::string& path, const json& body, HubDone done)
{
    Call call;
    call.method = method;
    call.url    = m_hub + API + path;
    call.key    = m_key;
    if (!body.is_null())
        call.body = body.dump(-1, ' ', false, json::error_handler_t::replace);
    else if (method != "GET" && method != "DELETE")
        call.body = "{}";
    send(std::move(call), [this, generation = m_generation, done = std::move(done)](const HubReply& reply) {
        if (generation == m_generation)
            answered(reply);
        if (done)
            done(reply);
    });
}

void HubClient::upload(const std::string& path, const boost::filesystem::path& file, const std::string& name,
                       const std::vector<std::pair<std::string, std::string>>& fields, HubProgress progress, HubDone done)
{
    Call call;
    call.method   = "POST";
    call.url      = m_hub + API + path;
    call.key      = m_key;
    call.file     = file;
    call.name     = name;
    call.fields   = fields;
    call.progress = std::move(progress);
    call.timeout  = 3600;
    ++m_transfers;
    send(std::move(call), [this, generation = m_generation, done = std::move(done)](const HubReply& reply) {
        --m_transfers;
        if (generation == m_generation)
            answered(reply);
        if (done)
            done(reply);
    });
}

void HubClient::download(const std::string& path, const boost::filesystem::path& to, HubProgress progress, HubDone done)
{
    Call call;
    call.url      = m_hub + API + path;
    call.key      = m_key;
    call.to       = to;
    call.progress = std::move(progress);
    call.timeout  = 3600;
    ++m_transfers;
    send(std::move(call), [this, generation = m_generation, done = std::move(done)](const HubReply& reply) {
        --m_transfers;
        if (generation == m_generation)
            answered(reply);
        if (done)
            done(reply);
    });
}

void HubClient::refresh()
{
    if (m_key.empty())
        return;
    const int generation = m_generation;
    request("GET", "/me", nullptr, [this, generation](const HubReply& me) {
        if (generation != m_generation || !me.ok())
            return;
        const json who = me.json();
        request("GET", "/desktop", nullptr, [this, generation, who](const HubReply& desktop) {
            if (generation != m_generation)
                return;
            const json own    = desktop.ok() ? desktop.json() : json();
            const json now    = own.is_object() && own.contains("api") ? own : json();
            const bool differ = m_me != who || m_desktop != now;
            m_me              = who;
            m_desktop         = now;
            if (now.is_object() && !now.value("person", "").empty() && now.value("person", "") != m_person) {
                m_person = now.value("person", "");
                setting("person", m_person);
            }
            if (differ)
                changed();
        });
    });
}

// ---- Signing in ----

void HubClient::look_at_link(const OpenPrintHQ::HubInvite& invite, HubDone done)
{
    Call call;
    call.url = invite.hub + API + "/pair/" + Http::url_encode(invite.secret);
    send(std::move(call), std::move(done));
}

void HubClient::look_at_hub(const std::string& hub, HubDone done)
{
    Call call;
    call.url = hub + API + "/desktop/hello";
    send(std::move(call), std::move(done));
}

void HubClient::sign_in_with_link(const OpenPrintHQ::HubInvite& invite, Signed done)
{
    look_at_link(invite, [this, invite, done](const HubReply& look) {
        if (!look.ok()) {
            done(look.why());
            return;
        }
        std::string person = look.json().value("made_by", json()).is_string() ? look.json()["made_by"].get<std::string>() : "";
        Call        call;
        call.method = "POST";
        call.url    = invite.hub + API + "/pair/" + Http::url_encode(invite.secret) + "/claim";
        call.body   = json{{"device", computer() + ", desktop app"}}.dump(-1, ' ', false, json::error_handler_t::replace);
        send(std::move(call), [this, invite, done, person](const HubReply& claim) {
            const json reply = claim.json();
            if (!claim.ok() || !reply.is_object() || !reply.contains("key") || !reply["key"].is_string()) {
                done(claim.ok() ? _u8L("The hub's answer could not be read.") : claim.why());
                return;
            }
            keep(invite.hub, reply["key"].get<std::string>(), person);
            done("");
        });
    });
}

void HubClient::cancel_browser_sign_in() { ++m_browser_serial; }

void HubClient::sign_in_with_browser(const std::string& hub, const std::string& code, Signed done)
{
    const int         serial   = ++m_browser_serial;
    const std::string verifier = random_hex(32);
    Call              call;
    call.method = "POST";
    call.url    = hub + API + "/desktop/signin/start";
    call.body   = json{{"computer", computer()}, {"system", std::string(wxGetOsDescription().utf8_str())}, {"version", OPHQ_VERSION},
                       {"challenge", sha256_hex(verifier)}, {"code", code}}
                    .dump(-1, ' ', false, json::error_handler_t::replace);
    send(std::move(call), [this, serial, hub, verifier, done](const HubReply& started) {
        if (serial != m_browser_serial)
            return;
        const json reply = started.json();
        if (!started.ok() || !reply.is_object() || !reply.contains("request")) {
            done(started.status == 404 ? _u8L("This hub can't sign in the desktop app this way yet. Paste the phone link from its Devices page instead.") :
                                         started.why());
            return;
        }
        const std::string request = reply.value("request", ""), page = reply.value("page", "");
        // The page is one of the hub's own: nothing else opens in the person's browser here.
        if (page.empty() || page[0] != '/' || (page.size() > 1 && page[1] == '/')) {
            done(_u8L("The hub's answer could not be read."));
            return;
        }
        wxLaunchDefaultBrowser(from_u8(hub + page));
        poll_browser(serial, hub, request, verifier, 0, done);
    });
}

void HubClient::poll_browser(int serial, const std::string& hub, const std::string& request, const std::string& verifier, int tries, Signed done)
{
    later(2000, [this, serial, hub, request, verifier, tries, done] {
        if (serial != m_browser_serial)
            return;
        Call call;
        call.method = "POST";
        call.url    = hub + API + "/desktop/signin/poll";
        call.body   = json{{"request", request}, {"verifier", verifier}}.dump();
        send(std::move(call), [this, serial, hub, request, verifier, tries, done](const HubReply& reply) {
            if (serial != m_browser_serial)
                return;
            const json answer = reply.json();
            if (reply.ok() && answer.is_object() && answer.value("state", "") == "ready" && answer.contains("key")) {
                keep(hub, answer["key"].get<std::string>(), answer.value("person", ""));
                done("");
                return;
            }
            // Ten minutes, the time the hub gives an answer, through a hub that is away for a moment too.
            const bool waiting = (reply.ok() && answer.is_object() && answer.value("state", "") == "pending") || reply.status == 0 || reply.status >= 500;
            if (waiting && tries < 300) {
                poll_browser(serial, hub, request, verifier, tries + 1, done);
                return;
            }
            done(waiting ? _u8L("Nobody answered in the browser. Try again when you're ready.") : reply.why());
        });
    });
}

}} // namespace Slic3r::GUI
