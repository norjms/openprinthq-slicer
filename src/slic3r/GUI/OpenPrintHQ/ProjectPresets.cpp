#include "ProjectPresets.hpp"

#include <algorithm>

#include <boost/log/trivial.hpp>

#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "slic3r/GUI/NotificationManager.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/format.hpp"

namespace Slic3r::GUI::ProjectPresets {

void warn_about_missing(wxWindow* parent, const std::vector<OpenPrintHQ::MissingPreset>& missing, bool silent)
{
    if (missing.empty())
        return;

    wxString list, line;
    for (const OpenPrintHQ::MissingPreset& preset : missing) {
        const wxString what = preset.type == Preset::TYPE_FILAMENT ? format_wxstr(_L("Filament %1%"), preset.filament + 1) :
                              preset.type == Preset::TYPE_PRINT    ? _L("Process") :
                                                                     _L("Printer");
        list += "\n" + what + ": " + (preset.name.empty() ? _L("not named in the file") : from_u8(preset.name));
        line += (line.empty() ? "" : ", ") + what;
    }
    const bool filament = std::any_of(missing.begin(), missing.end(),
                                      [](const OpenPrintHQ::MissingPreset& preset) { return preset.type == Preset::TYPE_FILAMENT; });

    wxString text = _L("This project leaves out the settings of these, and OpenPrintHQ doesn't have them:") + "\n" + list + "\n\n";
    text += filament ? _L("They open with basic settings instead, such as 200\u2103" /* °C */ " at the nozzle and no weight, so don't print with those. "
                          "On Prepare, pick each one from its list before you slice.") :
                       _L("They open with basic settings instead. On Prepare, pick each one from its list before you slice.");

    BOOST_LOG_TRIVIAL(warning) << "The project counts on presets that are not here: " << into_u8(text);
    wxGetApp().plater()->get_notification_manager()->bbl_show_3mf_warn_notification(
        into_u8(format_wxstr(_L("The project's settings are missing for: %1%. Pick each one from its list before you slice."), line)),
        NotificationManager::NotificationLevel::WarningNotificationLevel);
    if (!silent)
        show_info(parent, text, _L("Settings are missing"));
}

} // namespace Slic3r::GUI::ProjectPresets
