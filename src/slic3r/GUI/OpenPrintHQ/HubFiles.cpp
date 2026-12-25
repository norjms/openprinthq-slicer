#include "HubFiles.hpp"

#include <fstream>

#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>

#include "HubClient.hpp"
#include "HubDialogs.hpp"
#include "HubTabPanel.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "slic3r/GUI/MainFrame.hpp"
#include "slic3r/GUI/NotificationManager.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/format.hpp"

namespace Slic3r { namespace GUI { namespace HubFiles {

namespace fs = boost::filesystem;
using json   = nlohmann::json;

namespace {

fs::path folder() { return fs::path(data_dir()) / "hub" / "files"; }
fs::path note_path(const fs::path& file) { return fs::path(file.string() + ".hub.json"); }

json read(const fs::path& path)
{
    std::ifstream in(path.string());
    const json    note = json::parse(in, nullptr, false);
    return note.is_object() ? note : json();
}

void write(const fs::path& file, const json& note)
{
    std::ofstream out(note_path(file).string(), std::ios::trunc);
    out << note.dump(1, ' ', false, json::error_handler_t::replace);
}

void tell(const wxString& message, bool warning = false, const std::string& page = {})
{
    Plater* plater = wxGetApp().plater();
    if (plater == nullptr)
        return;
    const auto level = warning ? NotificationManager::NotificationLevel::WarningNotificationLevel : NotificationManager::NotificationLevel::RegularNotificationLevel;
    if (page.empty())
        plater->get_notification_manager()->push_notification(NotificationType::CustomNotification, level, into_u8(message));
    else
        plater->get_notification_manager()->push_notification(NotificationType::CustomNotification, level, into_u8(message) + "\n", _u8L("Open it on the hub"),
                                                              [page](wxEvtHandler*) {
                                                                  if (MainFrame* frame = wxGetApp().mainframe) {
                                                                      frame->select_tab(TAB_ID_HUB);
                                                                      if (HubTabPanel* tab = HubTabPanel::ensure())
                                                                          tab->go(page);
                                                                  }
                                                                  return true;
                                                              });
}

std::string text(const json& object, const char* key)
{
    const auto it = object.is_object() ? object.find(key) : object.end();
    return object.is_object() && it != object.end() && it->is_string() ? it->get<std::string>() : std::string();
}

void send(const fs::path& file, json note)
{
    HubClient& hub = HubClient::get();
    if (text(note, "hub") != hub.hub() || !hub.signed_in()) {
        note["waiting"] = true;
        write(file, note);
        tell(_L("Saved on this computer. It goes to your hub once you're signed in again."), true);
        return;
    }
    if (!note.value("may_save", true)) {
        tell(_L("Saved on this computer. You can look at this project on the hub, but not change it."), true);
        return;
    }
    std::vector<std::pair<std::string, std::string>> fields;
    if (const int project = note.value("project_id", 0); project > 0)
        fields.emplace_back("project_id", std::to_string(project));
    else
        fields.emplace_back("project_name", text(note, "project_name"));
    if (const int version = note.value("version_id", 0); version > 0) {
        fields.emplace_back("base_version_id", std::to_string(version));
        // One sitting is one version: the next save goes into the version the first one made.
        if (note.value("own_version", false))
            fields.emplace_back("into_version_id", std::to_string(version));
    }
    hub.upload("/desktop/files", file, file.filename().string(), fields, nullptr, [file, note](const HubReply& reply) mutable {
        const json answer = reply.json();
        if (!reply.ok() || !answer.is_object()) {
            note["waiting"] = reply.status == 0 || reply.status == 401 || reply.status >= 500;
            write(file, note);
            tell(note["waiting"].get<bool>() ? _L("Saved on this computer. It goes to your hub when the hub answers.") :
                                               _L("Saved on this computer, but not on the hub:") + " " + from_u8(reply.why()),
                 true);
            return;
        }
        for (const char* key : {"project_id", "project_name", "version_id", "version_name", "file_id"})
            if (answer.contains(key))
                note[key] = answer[key];
        note["own_version"] = true;
        note["waiting"]     = false;
        write(file, note);
        const std::string page = "/projects/" + std::to_string(note.value("project_id", 0));
        if (!text(answer, "conflict").empty())
            tell(format_wxstr(_L("Someone else saved %1% first. Yours is saved as %2%, and both are kept."), from_u8(text(answer, "conflict")),
                              from_u8(text(answer, "version_name"))),
                 true, page);
        else
            tell(format_wxstr(_L("Saved to the hub as %1%."), from_u8(text(answer, "version_name"))), false, page);
    });
}

} // namespace

bool offered() { return HubClient::get().signed_in() && HubClient::get().desktop(); }

Asked ask_open(wxWindow* parent, wxString& file)
{
    if (!offered())
        return Asked::NotAsked;
    HubFilesDialog dialog(parent, HubFilesDialog::Mode::Open);
    if (dialog.ShowModal() != wxID_OK)
        return Asked::Cancelled;
    if (dialog.computer())
        return Asked::NotAsked;
    if (dialog.files().empty())
        return Asked::Cancelled;
    file = from_path(dialog.files().front());
    return Asked::Given;
}

Asked ask_add(wxWindow* parent, wxArrayString& files)
{
    if (!offered())
        return Asked::NotAsked;
    HubFilesDialog dialog(parent, HubFilesDialog::Mode::Add);
    if (dialog.ShowModal() != wxID_OK)
        return Asked::Cancelled;
    if (dialog.computer())
        return Asked::NotAsked;
    for (const fs::path& path : dialog.files())
        files.Add(from_path(path));
    return files.empty() ? Asked::Cancelled : Asked::Given;
}

Asked ask_save(wxWindow* parent, const wxString& name, wxString& file)
{
    if (!offered())
        return Asked::NotAsked;
    HubFilesDialog dialog(parent, HubFilesDialog::Mode::Save, into_u8(name));
    if (dialog.ShowModal() != wxID_OK)
        return Asked::Cancelled;
    if (dialog.computer())
        return Asked::NotAsked;
    json      where = dialog.place();
    std::string own = text(where, "name");
    if (own.empty())
        own = into_u8(name);
    if (own.size() < 4 || own.compare(own.size() - 4, 4, ".3mf") != 0)
        own += ".3mf";
    file = from_path(place(where, own));
    return Asked::Given;
}

json note(const wxString& file)
{
    if (file.empty())
        return nullptr;
    const fs::path path = into_path(file);
    boost::system::error_code ec;
    return fs::exists(note_path(path), ec) ? read(note_path(path)) : json();
}

fs::path place(const json& note, const std::string& name)
{
    std::string safe = fs::path(name).filename().string();
    for (char& c : safe)
        if (std::string("<>:\"/\\|?*").find(c) != std::string::npos || (unsigned char) c < 32)
            c = '_';
    if (safe.empty() || safe == "." || safe == "..")
        safe = "Project.3mf";
    const int                 project = note.is_object() ? note.value("project_id", 0) : 0;
    const fs::path            inside  = folder() / (project > 0 ? std::to_string(project) : note.is_object() ? fs::unique_path("new-%%%%%%").string() : std::string("models"));
    boost::system::error_code ec;
    fs::create_directories(inside, ec);
    const fs::path path = inside / safe;
    if (note.is_object()) {
        json own           = note;
        own["hub"]         = HubClient::get().hub();
        own["own_version"] = false;
        own["waiting"]     = false;
        write(path, own);
    } else
        fs::remove(note_path(path), ec);
    return path;
}

void saved(const wxString& file)
{
    if (const json own = note(file); own.is_object())
        send(into_path(file), own);
}

void send_waiting()
{
    if (!offered())
        return;
    boost::system::error_code ec;
    for (fs::recursive_directory_iterator it(folder(), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string path = it->path().string();
        constexpr const char* tail = ".hub.json";
        if (path.size() < 10 || path.compare(path.size() - 9, 9, tail) != 0)
            continue;
        const fs::path file(path.substr(0, path.size() - 9));
        json           own = read(it->path());
        if (own.is_object() && own.value("waiting", false) && text(own, "hub") == HubClient::get().hub() && fs::exists(file)) {
            own["waiting"] = false;
            send(file, own);
        }
    }
}

}}} // namespace Slic3r::GUI::HubFiles
