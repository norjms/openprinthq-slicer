#include "OpenWork.hpp"

#include <algorithm>
#include <ctime>
#include <memory>
#include <utility>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>
#include <wx/evtloop.h>
#include <wx/stdpaths.h>
#include <wx/toplevel.h>
#include <wx/utils.h>

#ifndef _WIN32
#include <csignal>
#include <unistd.h>
#endif

#include "HubClient.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Format/ProjectStrategy.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/UpdateHandoff.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r_version.h"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/GUI_Init.hpp"
#include "slic3r/GUI/GLCanvas3D.hpp"
#include "slic3r/GUI/Gizmos/GLGizmosManager.hpp"
#include "slic3r/GUI/Jobs/Worker.hpp"
#include "slic3r/GUI/MainFrame.hpp"
#include "slic3r/GUI/Notebook.hpp"
#include "slic3r/GUI/PartPlate.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/PrintHostDialogs.hpp"
#include "slic3r/GUI/RunScriptPanel.hpp"
#include "slic3r/GUI/Tab.hpp"
#include "slic3r/Utils/Process.hpp"
#ifdef SLIC3R_CAD
#include "slic3r/GUI/CAD/DesignPanel.hpp"
#endif

namespace fs = boost::filesystem;

namespace Slic3r { namespace GUI { namespace OpenWork {

using json = nlohmann::json;

namespace {

constexpr const char* STATE   = "open.json"; // written last: a folder without it was never finished
constexpr const char* TAKEN   = ".opening";
constexpr const char* FAILED  = ".kept";

bool s_no_questions = false;

fs::path root() { return fs::path(data_dir()) / "open-work"; }
fs::path mine() { return root() / std::to_string(get_current_pid()); }

void drop(const fs::path& dir)
{
    boost::system::error_code ec;
    fs::remove_all(dir, ec);
    if (ec)
        BOOST_LOG_TRIVIAL(warning) << "Open work: could not remove " << dir.string() << ": " << ec.message();
    fs::remove(root(), ec); // only when it is empty
}

json counts(const Model& model, int plates)
{
    size_t parts = 0, copies = 0, painted = 0, triangles = 0;
    for (const ModelObject* object : model.objects) {
        copies += object->instances.size();
        for (const ModelVolume* part : object->volumes) {
            ++parts;
            triangles += part->mesh().facets_count();
            painted += !part->supported_facets.empty();
            painted += !part->seam_facets.empty();
            painted += !part->mmu_segmentation_facets.empty();
            painted += !part->fuzzy_skin_facets.empty();
        }
    }
    return json{{"objects", model.objects.size()}, {"parts", parts}, {"copies", copies}, {"painted", painted}, {"triangles", triangles},
                {"design", !model.cad_recipe.empty()}, {"plates", plates}};
}

json now_open() { return counts(wxGetApp().model(), wxGetApp().plater()->get_partplate_list().get_plate_count()); }

json values(const DynamicPrintConfig& config, const std::vector<std::string>& keys)
{
    json out = json::object();
    for (const std::string& key : keys)
        if (config.has(key))
            out[key] = config.opt_serialize(key);
    return out;
}

DynamicPrintConfig read_values(const json& in, const DynamicPrintConfig& like)
{
    DynamicPrintConfig        config;
    ConfigSubstitutionContext context(ForwardCompatibilitySubstitutionRule::EnableSilent);
    for (const auto& [key, value] : in.items()) {
        const ConfigOption* have = like.option(key);
        if (have == nullptr || !value.is_string())
            continue; // a setting this version no longer has
        config.set_key_value(key, have->clone());
        if (!config.set_deserialize_nothrow(key, value.get<std::string>(), context))
            config.erase(key);
    }
    return config;
}

constexpr std::pair<Preset::Type, const char*> KINDS[] = {{Preset::TYPE_PRINTER, "printer"}, {Preset::TYPE_FILAMENT, "filament"}, {Preset::TYPE_PRINT, "process"}};

// The presets that are picked, and what was changed in them and not saved.
json presets_now()
{
    json out = json::object();
    for (const auto& [type, name] : KINDS) {
        Tab* const tab = wxGetApp().get_tab(type);
        if (tab == nullptr)
            continue;
        const PresetCollection&  presets = *tab->get_presets();
        const Preset&            edited  = presets.get_edited_preset();
        json                     inside  = json::array();
        for (const Preset& preset : presets.get_presets())
            if (preset.is_project_embedded)
                inside.push_back(preset.name);
        out[name] = {{"name", edited.name}, {"inside", inside}, {"changed", values(edited.config, presets.get_selected_preset().config.diff(edited.config))}};
    }
    const PresetBundle& bundle = *wxGetApp().preset_bundle;
    out["filaments"] = bundle.filament_presets;
    out["project"]   = values(bundle.project_config, bundle.project_config.keys());
    return out;
}

// A project brings its presets with it. This puts back what it doesn't: a preset that opened under another name, and changes
// that are missing. For an empty plate that is all of it.
// Which preset is in which filament slot.
void filaments_back(const std::vector<std::string>& names)
{
    PresetBundle& bundle = *wxGetApp().preset_bundle;
    if (names.empty() || names == bundle.filament_presets ||
        std::any_of(names.begin(), names.end(), [&bundle](const std::string& name) { return bundle.filaments.find_preset(name, false) == nullptr; }))
        return;
    BOOST_LOG_TRIVIAL(info) << "Open work: filaments " << json(bundle.filament_presets).dump() << " back to " << json(names).dump();
    bundle.filament_presets = names;
}

// The project's own values, such as colors and nozzle flow types, which the app also remembers for each printer.
void project_values_back(const json& then)
{
    PresetBundle&            bundle  = *wxGetApp().preset_bundle;
    const DynamicPrintConfig was     = read_values(then, bundle.project_config);
    const auto               changed = bundle.project_config.diff(was);
    bool                     more    = false;
    for (const std::string& key : changed) {
        if (!was.has(key))
            continue;
        BOOST_LOG_TRIVIAL(info) << "Open work: project " << key << " back to " << was.opt_serialize(key);
        const auto* flows = key == "nozzle_volume_type" ? was.option<ConfigOptionEnumsGeneric>(key) : nullptr;
        auto*       tab   = dynamic_cast<TabPrinter*>(wxGetApp().get_tab(Preset::TYPE_PRINTER));
        if (flows != nullptr && tab != nullptr) {
            for (int extruder = 0; extruder < int(flows->values.size()); ++extruder) {
                const auto* now = bundle.project_config.option<ConfigOptionEnumsGeneric>(key);
                if (extruder < int(now->values.size()) && now->values[extruder] != flows->values[extruder])
                    tab->set_extruder_volume_type(extruder, NozzleVolumeType(flows->values[extruder]));
            }
        } else {
            bundle.project_config.set_key_value(key, was.option(key)->clone());
            more = true;
        }
    }
    if (more) {
        wxGetApp().plater()->update_filament_colors_in_full_config();
        wxGetApp().plater()->sidebar().update_all_preset_comboboxes();
        wxGetApp().plater()->on_config_change(bundle.full_config());
    }
}

void presets_back(const json& then, bool project_opened)
{
    PresetBundle& bundle = *wxGetApp().preset_bundle;
    filaments_back(then.value("filaments", std::vector<std::string>()));
    if (!project_opened) {
        const DynamicPrintConfig project = read_values(then.value("project", json::object()), bundle.project_config);
        for (const std::string& key : project.keys())
            bundle.project_config.set_key_value(key, project.option(key)->clone());
        wxGetApp().load_current_presets(false, false);
        wxGetApp().plater()->on_filament_count_change(bundle.filament_presets.size());
    }
    wxGetApp().plater()->sidebar().update_presets(Preset::TYPE_FILAMENT);
    for (const auto& [type, kind] : KINDS) {
        Tab*       tab  = wxGetApp().get_tab(type);
        const json was  = then.value(kind, json::object());
        const auto name = was.value("name", std::string());
        if (tab == nullptr || name.empty())
            continue;
        PresetCollection& presets = *tab->get_presets();
        if (const std::string now = presets.get_edited_preset().name; now != name) {
            if (presets.find_preset(name, false) == nullptr) {
                BOOST_LOG_TRIVIAL(warning) << "Open work: the " << kind << " preset " << name << " is not here; " << now << " stays";
                continue;
            }
            BOOST_LOG_TRIVIAL(info) << "Open work: " << kind << " preset " << now << " back to " << name;
            tab->select_preset(name, false, "", true, true);
        }
        // Opening the copy made a preset of its own out of one with unsaved changes. They go back into the real one.
        const auto               inside = was.value("inside", std::vector<std::string>());
        std::vector<std::string> extra;
        for (const Preset& preset : presets.get_presets())
            if (preset.is_project_embedded && preset.name != name && std::find(inside.begin(), inside.end(), preset.name) == inside.end() &&
                (type != Preset::TYPE_FILAMENT ||
                 std::find(bundle.filament_presets.begin(), bundle.filament_presets.end(), preset.name) == bundle.filament_presets.end()))
                extra.push_back(preset.name);
        for (const std::string& gone : extra) {
            BOOST_LOG_TRIVIAL(info) << "Open work: " << kind << " preset " << gone << " was only made by opening the copy";
            presets.delete_preset(gone, true);
        }
        if (!extra.empty()) {
            presets.select_preset_by_name(name, true); // the places in the list have moved
            tab->load_current_preset();
        }
        const DynamicPrintConfig changed = read_values(was.value("changed", json::object()), presets.get_edited_preset().config);
        if (const auto missing = presets.get_edited_preset().config.diff(changed); !changed.empty() && !missing.empty()) {
            for (const std::string& key : missing)
                BOOST_LOG_TRIVIAL(info) << "Open work: " << kind << " " << key << " back to " << changed.opt_serialize(key);
            tab->load_config(changed);
        }
    }
    if (project_opened)
        project_values_back(then.value("project", json::object()));
}

bool same_file(const json& then, const fs::path& file)
{
    boost::system::error_code ec;
    return !file.empty() && fs::is_regular_file(file, ec) && fs::file_size(file, ec) == then.value("size", uintmax_t(0)) &&
           int64_t(fs::last_write_time(file, ec)) == then.value("written", int64_t(0));
}

bool a_window_waits()
{
    if (const wxEventLoopBase* loop = wxEventLoopBase::GetActive(); loop != nullptr && !loop->IsMain())
        return true; // a window or menu that runs its own loop
    for (wxWindow* window : wxTopLevelWindows)
        if (auto* dialog = dynamic_cast<wxDialog*>(window); dialog != nullptr && dialog->IsShown() && dialog->IsModal())
            return true;
    return false;
}

} // namespace

bool runs(int pid)
{
    if (pid <= 0)
        return false;
    const std::string name = get_process_name(pid);
    return !name.empty() && name == get_process_name(0);
}

std::string in_the_way()
{
    GUI_App&   app    = wxGetApp();
    Plater*    plater = app.plater();
    MainFrame* frame  = app.mainframe;
    if (plater == nullptr || frame == nullptr || app.is_closing() || app.is_recreating_gui())
        return "the app is starting or closing";
    if (a_window_waits())
        return "a window is open that waits for an answer";
    if (plater->is_slicing_any())
        return "a slice is running";
    if (plater->is_export_gcode_scheduled())
        return "an export is running";
    if (plater->is_loading_project() || !plater->get_ui_job_worker().is_idle())
        return "a job is running";
    std::vector<std::pair<std::string, std::string>> uploads;
    if (PrintHostQueueDialog* queue = frame->printhost_queue_dlg())
        queue->get_active_jobs(uploads);
    if (!uploads.empty())
        return "an upload is running";
    if (HubClient::get().transferring())
        return "a file is on its way to or from the hub";
    if (plater->get_view3D_canvas3D()->get_gizmos_manager().is_in_editing_mode())
        return "a tool of the 3D view is in the middle of an edit";
    if (const RunScriptPanel* script = app.run_script_panel_if_built(); script != nullptr && script->in_use())
        return "a script is running or was not saved";
#ifdef SLIC3R_CAD
    if (const DesignPanel* design = DesignPanel::if_built())
        if (const char* tool = design->mcp_open_tool())
            return std::string("the Design tab has a tool open: ") + tool;
#endif
    return {};
}

bool keep(std::string& error)
{
    Plater& plater = *wxGetApp().plater();
    Model&  model  = plater.model();
    forget();
    const fs::path dir = mine();
    try {
        fs::create_directories(dir);
        json state{{"format", 1}, {"version", OPHQ_VERSION}, {"time", int64_t(std::time(nullptr))}};

        const bool previewed = plater.only_gcode_mode(), sliced = plater.using_exported_file();
        if (previewed || sliced) {
            const fs::path file = previewed ? into_path(plater.get_last_loaded_gcode()) : fs::path(plater.get_3mf_filename());
            const fs::path copy = std::string(previewed ? "open" : "sliced") + file.extension().string();
            fs::copy_file(file, dir / copy);
            state["what"]    = previewed ? "gcode" : "sliced";
            state["copy"]    = copy.string();
            state["file"]    = file.string();
            state["size"]    = fs::file_size(file);
            state["written"] = int64_t(fs::last_write_time(file));
        } else {
#ifdef SLIC3R_CAD
            if (DesignPanel* design = DesignPanel::if_built()) {
                design->sync_recipe_to_model();
                json placed = json::array();
                for (int body = 0; body < int(design->mcp_doc().bodies.size()); ++body) {
                    const Transform3d at = design->mcp_body_placement(body);
                    placed.push_back(std::vector<double>(at.data(), at.data() + 16));
                }
                state["placed"] = placed;
            }
#endif
            plater.exit_gizmo();
            const bool something = !model.objects.empty() || !model.cad_recipe.empty();
            state["what"]    = something ? "project" : "nothing";
            state["file"]    = into_u8(plater.get_project_filename(".3mf"));
            state["name"]    = into_u8(plater.get_project_name());
            // By the project's own name, which the presets inside it carry.
            const std::string named = into_path(plater.get_project_filename(".3mf")).filename().string();
            const std::string copy  = named.empty() ? "project.3mf" : named;
            state["copy"]           = copy;
            // A save asks about `changed`; the mark in the title is `unsaved`, except where only the presets have changes.
            const bool changed = something && !plater.up_to_date(false, false);
            state["changed"]   = changed;
            state["unsaved"]   = plater.is_project_dirty() && (changed || !plater.is_presets_dirty());
            state["counts"]  = now_open();
            if (something &&
                plater.export_3mf(dir / copy, SaveStrategy::SplitModel | SaveStrategy::ShareMesh | SaveStrategy::Silence | SaveStrategy::FullPathSources) < 0)
                throw std::runtime_error("the project could not be written");
        }
        state["plate"]   = plater.get_partplate_list().get_curr_plate_index();
        state["tab"]     = into_u8(wxGetApp().mainframe->m_tabpanel->GetSelectedPageName());
        state["presets"] = presets_now();

        const fs::path      part = dir / (std::string(STATE) + ".part");
        boost::nowide::ofstream out(part.string(), std::ios::trunc | std::ios::binary);
        out << state.dump(1, ' ', false, json::error_handler_t::replace);
        out.close();
        if (!out)
            throw std::runtime_error("the disk may be full");
        fs::rename(part, dir / STATE);
        BOOST_LOG_TRIVIAL(info) << "Open work: kept " << state["what"] << " in " << dir.string() << ", " << state.value("counts", json()).dump();
        return true;
    } catch (const std::exception& ex) {
        error = ex.what();
        BOOST_LOG_TRIVIAL(error) << "Open work: not kept: " << error;
        drop(dir);
        return false;
    }
}

void forget()
{
    boost::system::error_code ec;
    if (fs::exists(mine(), ec))
        drop(mine());
}

void close_without_questions(bool on) { s_no_questions = on; }
bool closes_without_questions() { return s_no_questions; }

fs::path started_mark() { return fs::path(updater_cache_dir()) / ("started-" + std::to_string(std::hash<std::string>()(data_dir())) + ".txt"); }

void mark_started()
{
    boost::system::error_code ec;
    fs::create_directories(started_mark().parent_path(), ec);
    boost::nowide::ofstream(started_mark().string(), std::ios::trunc) << OPHQ_VERSION;
}

bool waits()
{
    boost::system::error_code ec;
    for (const fs::directory_entry& entry : fs::directory_iterator(root(), ec))
        if (entry.path().extension().empty() && fs::exists(entry.path() / STATE, ec) && !runs(std::atoi(entry.path().filename().string().c_str())))
            return true;
    return false;
}

bool start_again_after_exit(const std::string& program, const std::string& before)
{
#ifdef _WIN32
    // The update helper does this for an update. For a restart alone, a command window nobody sees waits for this process.
    wxString exe = wxStandardPaths::Get().GetExecutablePath();
    exe.Replace("'", "''");
    return wxExecute(wxString::Format("powershell -NoProfile -WindowStyle Hidden -Command \"Wait-Process -Id %lu -ErrorAction SilentlyContinue; "
                                      "Start-Process -FilePath '%s'\"", wxGetProcessId(), exe),
                     wxEXEC_ASYNC | wxEXEC_HIDE_CONSOLE) > 0;
#else
#ifdef __APPLE__
    const std::string again = "exec /usr/bin/open -n \"$2\"";
    const std::string what  = into_path(wxStandardPaths::Get().GetExecutablePath()).parent_path().parent_path().parent_path().string();
#else
    const char*       image = std::getenv("APPIMAGE");
    // After an update, a version that ends before it has said that it runs is taken out again: the one before it is put
    // back in the same place and started.
    const std::string again = before.empty() ?
                                  "exec \"$2\"" :
                                  "\"$2\" & new=$!; for i in $(seq 180); do [ -e \"$4\" ] && exit 0; kill -0 $new 2>/dev/null || break; sleep 1; done; "
                                  "[ -e \"$4\" ] && exit 0; kill -0 $new 2>/dev/null && exit 0; "
                                  "cp \"$3\" \"$2.back\" && chmod +x \"$2.back\" && mv \"$2.back\" \"$2\"; exec \"$2\"";
    const std::string what  = !program.empty()                 ? program :
                              image != nullptr && *image != 0 ? std::string(image) :
                                                                (into_path(wxStandardPaths::Get().GetExecutablePath()).parent_path() / "orca-slicer").string();
#endif
    const std::string script = "while kill -0 \"$1\" 2>/dev/null; do sleep 0.2; done; " + again;
    const std::string pid    = std::to_string(::getpid());
    const std::string mark   = started_mark().string();
    const char* const args[] = {"/bin/sh", "-c", script.c_str(), "sh", pid.c_str(), what.c_str(), before.c_str(), mark.c_str(), nullptr};
    const pid_t       child  = ::fork();
    if (child == 0) {
        ::setsid();
        if (::chdir("/") != 0) // not in an AppImage that wants to be unmounted
            ::_exit(127);
        for (int fd = 3; fd < 1024; ++fd)
            ::close(fd);
        ::execv(args[0], const_cast<char* const*>(args));
        ::_exit(127);
    }
    BOOST_LOG_TRIVIAL(info) << "Open work: " << what << " starts again after process " << pid;
    return child > 0;
#endif
}

bool restart(std::string& error)
{
    error = in_the_way();
    if (!error.empty() || !keep(error))
        return false;
    if (!start_again_after_exit()) {
        forget();
        error = "the app could not be started again";
        return false;
    }
    close_without_questions(true);
    wxGetApp().CallAfter([] { wxGetApp().mainframe->Close(true); });
    return true;
}

std::optional<Back> bring_back()
{
    boost::system::error_code ec;
    if (!fs::is_directory(root(), ec))
        return std::nullopt;
    std::vector<fs::path> waiting;
    std::optional<Back>   back;
    for (const fs::directory_entry& entry : fs::directory_iterator(root(), ec)) {
        const std::string name = entry.path().filename().string();
        const int         pid  = std::atoi(name.c_str());
        if (entry.path().extension() == FAILED)
            continue;
        if (!fs::is_directory(entry.path(), ec)) {
            // G-code opened from its copy, see below. Another window may still show it.
            if (std::time(nullptr) - fs::last_write_time(entry.path(), ec) > 7 * 24 * 3600)
                drop(entry.path());
            continue;
        }
        if (entry.path().extension() == TAKEN) {
            // An app that ended while it opened this one. The same version doesn't try it again, so that it can't stop
            // every start; the version from before a bad update does.
            if (const std::string by = entry.path().stem().extension().string(); by.size() > 1 && runs(std::atoi(by.c_str() + 1)))
                continue;
            if (!fs::exists(entry.path() / ("tried-" OPHQ_VERSION), ec)) {
                waiting.push_back(entry.path());
                continue;
            }
            const fs::path kept = root() / (std::to_string(std::time(nullptr)) + "-" + name.substr(0, name.find('.')) + FAILED);
            fs::rename(entry.path(), kept, ec);
            back = Back{};
            back->failed = kept.string();
            continue;
        }
        if (pid == int(get_current_pid()) || runs(pid))
            continue; // written by a window that is still closing, or by the other window that is
        if (fs::exists(entry.path() / STATE, ec) && json::parse(boost::nowide::ifstream((entry.path() / STATE).string())).value("version", "") == OPHQ_VERSION)
            waiting.push_back(entry.path());
        else
            drop(entry.path());
    }
    if (waiting.empty())
        return back;
    std::sort(waiting.begin(), waiting.end());

    // A start with a file to open is that file's window. What was open comes back in a window of its own.
    const GUI_InitParams* params = wxGetApp().init_params;
    if (params != nullptr && !params->input_files.empty()) {
        start_new_slicer();
        return back;
    }

    const fs::path dir = root() / (waiting.front().stem().stem().string() + "." + std::to_string(get_current_pid()) + TAKEN);
    fs::rename(waiting.front(), dir, ec);
    if (ec)
        return back; // another window was quicker
    boost::nowide::ofstream((dir / ("tried-" OPHQ_VERSION)).string()) << '\n';
    if (waiting.size() > 1)
        start_new_slicer();

    json state;
    {
        boost::nowide::ifstream in((dir / STATE).string(), std::ios::binary);
        state = json::parse(in, nullptr, false);
    }
    Plater&     plater = *wxGetApp().plater();
    AppConfig&  config = *wxGetApp().app_config;
    std::string trouble;
    Back        result;
    try {
        if (!state.is_object() || state.value("format", 0) != 1)
            throw std::runtime_error("it was written by a version this one can't read");
        result.version          = state.value("version", "");
        const std::string what  = state.value("what", "");
        const fs::path    file  = fs::path(state.value("file", ""));
        const wxString    shown = from_u8(state.value("file", ""));
        result.project          = what != "nothing";
        // The person saw this project's own G-code before the restart.
        const std::string asks = config.get("no_warn_when_modified_gcodes");
        config.set("no_warn_when_modified_gcodes", "true");
        const auto ask_again = std::shared_ptr<void>(nullptr, [&](void*) { config.set("no_warn_when_modified_gcodes", asks); });

        if (what == "gcode") {
            // The preview reads its file while it is shown, so a copy that is opened stays until the next restart.
            const bool there = same_file(state, file);
            fs::path   open  = file;
            if (!there) {
                open = root() / (file.stem().string() + file.extension().string());
                fs::copy_file(dir / state.value("copy", ""), open, fs::copy_option::overwrite_if_exists);
            }
            plater.load_gcode(from_path(open));
            if (!plater.only_gcode_mode())
                throw std::runtime_error("the G-code did not open");
        } else if (what == "sliced") {
            if (!plater.load_kept(same_file(state, file) ? shown : from_path(dir / state.value("copy", "")), shown, wxString()))
                throw std::runtime_error("the sliced file did not open");
        } else if (what == "nothing") {
            plater.new_project(Ops::Prompts::Skip, /*silent=*/true, wxString(), /*reload_presets=*/false);
        } else if (what == "project") {
            if (!plater.load_kept(from_path(dir / state.value("copy", "")), shown, from_u8(state.value("name", ""))))
                throw std::runtime_error("the project did not open");
            const json then = state.value("counts", json()), now = now_open();
            BOOST_LOG_TRIVIAL(info) << "Open work: was " << then.dump() << ", is " << now.dump();
            if (then != now)
                throw std::runtime_error("something is missing: was " + then.dump() + ", is " + now.dump());
        }
        if (what == "project" || what == "nothing") {
            result.unsaved = state.value("unsaved", false);
            presets_back(state.value("presets", json::object()), what == "project");
        }
#ifdef SLIC3R_CAD
        if (const json placed = state.value("placed", json::array()); !placed.empty())
            if (DesignPanel* design = DesignPanel::if_built()) {
                design->hydrate_from_model();
                for (int body = 0; body < int(std::min(placed.size(), design->mcp_doc().bodies.size())); ++body) {
                    Transform3d at;
                    const auto  numbers = placed[body].get<std::vector<double>>();
                    if (numbers.size() == 16) {
                        std::copy(numbers.begin(), numbers.end(), at.data());
                        design->set_body_placement(body, at);
                    }
                }
            }
#endif
        if (what != "gcode") {
            if (const int plate = state.value("plate", 0); plate > 0 && plate < plater.get_partplate_list().get_plate_count())
                plater.select_plate(plate);
            if (const std::string tab = state.value("tab", ""); !tab.empty())
                // The slice itself isn't kept, so the preview would be empty.
                wxGetApp().mainframe->select_tab(what != "sliced" && tab == TAB_ID_PREVIEW ? wxString(TAB_ID_PREPARE) : from_u8(tab));
        }
        if (what == "project" || what == "nothing")
            plater.mark_kept(result.unsaved, state.value("changed", false));
    } catch (const std::exception& ex) {
        trouble = ex.what();
    }
    if (trouble.empty()) {
        drop(dir);
        BOOST_LOG_TRIVIAL(info) << "Open work: back as it was; the copy is removed";
        return result;
    }
    const fs::path kept = root() / (std::to_string(std::time(nullptr)) + FAILED);
    fs::rename(dir, kept, ec);
    result.failed = (ec ? dir : kept).string();
    BOOST_LOG_TRIVIAL(error) << "Open work: " << trouble << ". The copy stays in " << result.failed;
    return result;
}

}}} // namespace Slic3r::GUI::OpenWork
