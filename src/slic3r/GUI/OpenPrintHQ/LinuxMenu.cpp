#include "LinuxMenu.hpp"

#ifdef __linux__

#include <cstdlib>
#include <sstream>

#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <boost/nowide/fstream.hpp>
#include <wx/filename.h>
#include <wx/utils.h>

#include "libslic3r/Utils.hpp"
#include "libslic3r_version.h"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_Utils.hpp"

namespace fs = boost::filesystem;

namespace {

// A path inside the double quotes of an Exec line, as the desktop entry specification has it: the quoting of the line
// itself, and a doubled backslash for the string that holds it.
std::string quoted(const std::string& path)
{
    std::string out = "\"";
    for (const char c : path) {
        if (c == '\\')
            out += "\\\\\\\\";
        else if (c == '"' || c == '`' || c == '$')
            (out += "\\\\") += c;
        else if (c == '%')
            out += "%%";
        else
            out += c;
    }
    return out + "\"";
}

std::string text_of(const fs::path& path)
{
    boost::nowide::ifstream file(path.string());
    std::stringstream       text;
    text << file.rdbuf();
    return text.str();
}

} // namespace

void Slic3r::GUI::LinuxMenu::keep()
{
    if (!is_running_in_appimage())
        return;
    try {
        const char*    data = std::getenv("XDG_DATA_HOME");
        const fs::path root = data != nullptr && data[0] == '/' ? fs::path(data) : fs::path(into_u8(wxFileName::GetHomeDir())) / ".local" / "share";
        const fs::path app  = fs::canonical(std::getenv("APPIMAGE"));
        const fs::path menu = root / "applications" / OPHQ_BUNDLE_ID ".desktop";
        const fs::path icon = root / "icons" / "hicolor" / "192x192" / "apps" / OPHQ_BUNDLE_ID ".png";
        const std::string entry = "[Desktop Entry]\nType=Application\nName=" OPHQ_APP_NAME "\nGenericName=3D printing slicer\n"
                                  "Icon=" OPHQ_BUNDLE_ID "\nTryExec=" + app.string() + "\nExec=" + quoted(app.string()) + " %U\nTerminal=false\n"
                                  "Categories=Graphics;3DGraphics;Engineering;\nStartupWMClass=orca-slicer\n"
                                  "MimeType=model/3mf;application/vnd.ms-3mfdocument;model/stl;model/step;x-scheme-handler/" OPHQ_URL_SCHEME ";\n";
        if (!fs::exists(icon)) {
            fs::create_directories(icon.parent_path());
            fs::copy_file(fs::path(resources_dir()) / "images" / "OrcaSlicer_192px.png", icon);
        }
        if (text_of(menu) == entry)
            return;
        fs::create_directories(menu.parent_path());
        {
            boost::nowide::ofstream file(menu.string(), std::ios::trunc);
            file << entry;
            if (!file.flush())
                throw std::runtime_error("the menu entry could not be written");
        }
        BOOST_LOG_TRIVIAL(info) << "The desktop's menu starts " << app.string();
        // Neither is on every desktop, and both only speed things up: a desktop finds the entry by itself.
        wxExecute(from_u8("sh -c 'xdg-mime default " OPHQ_BUNDLE_ID ".desktop x-scheme-handler/" OPHQ_URL_SCHEME " >/dev/null 2>&1; "
                          "update-desktop-database \"${XDG_DATA_HOME:-$HOME/.local/share}/applications\" >/dev/null 2>&1'"), wxEXEC_ASYNC);
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "The app is not in the desktop's menu: " << e.what();
    }
}

#else

void Slic3r::GUI::LinuxMenu::keep() {}

#endif
