#ifndef slic3r_GUI_OpenPrintHQ_HubFilaments_hpp_
#define slic3r_GUI_OpenPrintHQ_HubFilaments_hpp_

#include <functional>
#include <string>

#include <nlohmann/json.hpp>
#include <wx/timer.h>

namespace Slic3r { namespace GUI {

// The filaments of the hub's Filament page, as system filaments of the slicer (libslic3r/OpenPrintHQ/HubVendor.hpp). They
// come with the filament id the hub gave them, which is the one the printers report, so what is loaded finds its preset.
// UI thread.
class HubFilaments
{
public:
    static HubFilaments& get();

    // Asks the hub whether they changed, and takes them over when they did. While presets have unsaved changes or a plate
    // is being sliced they wait for the next time. One that the hub no longer has stays while a plate or a preset uses it. `then` runs in any case, with whether there is something new.
    void refresh(std::function<void(bool changed)> then = {});
    // Keeps asking, every few minutes, while the person is signed in.
    void keep_up();

private:
    bool take(nlohmann::json answer);

    wxTimer m_timer;
    bool    m_asking{false};
};

}} // namespace Slic3r::GUI

#endif
