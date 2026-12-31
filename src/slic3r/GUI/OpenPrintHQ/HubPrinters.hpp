#ifndef slic3r_GUI_OpenPrintHQ_HubPrinters_hpp_
#define slic3r_GUI_OpenPrintHQ_HubPrinters_hpp_

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>
#include <wx/string.h>

namespace Slic3r {

// The filament sync reads the hub and not the printer.
constexpr bool HUB_SYNCS_FILAMENT = true;

class Preset;

namespace GUI {

// The hub's printers as the slicer uses them: a printer preset for each, named as the hub names the printer, and the
// filament each has loaded. UI thread.
class HubPrinters
{
public:
    static HubPrinters& get();

    // The hub's own list, as /printers gives it; empty before the first answer.
    const nlohmann::json& list() const { return m_list; }
    // Reads the list again, then makes the presets it lacks. `then` runs in any case.
    void refresh(std::function<void()> then = {});

    // The slicer's printer model a hub printer is ("Bambu Lab H2D"), or empty where the slicer has none for it.
    static std::string slicer_model(const nlohmann::json& printer);

    // Whether a hub printer is this slicer model. One the hub knows only loosely ("Voron 2.4", with no size) counts when it
    // names the maker: the person picks its profile themselves.
    static bool is_a(const nlohmann::json& printer, const std::string& model);
    // Whether the hub has a printer whose profile the person has to pick.
    bool some_unknown() const;
    // Whether a shipped printer of this model stays in the selector: it may stand for a printer the hub knows only loosely.
    bool picked_by_hand(const std::string& model) const;

    // Whether the printer selector lists the hub's printers and nothing else.
    bool in_charge() const;
    bool is_hub_preset(const std::string& preset) const;
    // The hub printer a preset is for, also one of the slicer's own presets for its model, from what the app remembers and
    // not from the hub; empty where that doesn't tell.
    static std::string id_of_preset(const Preset& preset);
    // The hub printer the selected printer preset stands for, or null.
    const nlohmann::json* selected() const;

    // Sets the plate up for the nozzles the selected printer has, its nozzle rack's too: when the person picked the printer,
    // picked a nozzle size or opened a project (that size then stays), or asked for it. A message says what changed and what doesn't fit.
    enum class Nozzles { Picked, ThisSize, Asked };
    void sync_nozzles(Nozzles why);

    // The hub preset whose printer is selected through one of the slicer's own presets, or empty: a printer with nozzles of
    // another size than its preset takes the slicer's preset for that size.
    std::string own_preset_stands_for() const;

    // Matches the project's filaments to what the selected printer has loaded, or fills the list with it: a project with parts
    // on its plates is asked which (HubSyncDialog). A message says why not.
    void sync_filaments();

private:
    void make_presets();
    // The preset made for this hub printer under another name than `name`, or empty.
    std::string preset_of(const std::string& id, const std::string& name, const std::string& model) const;
    // Moves presets to the names the hub gives their printers now. `selected` follows. Whether one moved.
    bool rename_presets(const std::vector<std::pair<std::string, std::string>>& renamed, std::string& selected);
    void apply_loaded(const nlohmann::json& loaded, const std::string& printer);
    void apply_nozzles(const nlohmann::json& held, const std::string& printer, Nozzles why);

    nlohmann::json m_list = nlohmann::json::array();
    bool           m_making{false};
    bool           m_asking{false}; // the sync's window is open
};

}} // namespace Slic3r::GUI

#endif
