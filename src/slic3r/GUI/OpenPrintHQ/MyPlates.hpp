#ifndef slic3r_GUI_OpenPrintHQ_MyPlates_hpp_
#define slic3r_GUI_OpenPrintHQ_MyPlates_hpp_

#include <string>
#include <vector>

#include <wx/string.h>

#include "libslic3r/PrintConfig.hpp"

namespace Slic3r {

class Preset;

namespace GUI {

// What the plate picker offers: one of the printer's own plate types, or another maker's plate that prints as one of them.
struct PlateChoice
{
    BedType     type{btDefault};
    std::string plate; // its id in libslic3r/BuildPlates, or empty

    std::string id() const; // one word for the settings: the plate's id, or the type's name
    wxString    label() const;
    std::string picture() const; // in resources/images, with "big_" before it for the large one
    bool        operator==(const PlateChoice& other) const { return plate == other.plate && (!plate.empty() || type == other.type); }
};

// The plates the person owns, and the one each printer starts with. Kept in the app's settings by printer and not by printer
// preset, so that a nozzle of another size keeps them. UI thread.
namespace MyPlates {

// Every plate is on the list until the person takes it off.
bool owned(const std::string& id);
void own(const std::string& id, bool on);

// The printer a preset is for: a hub printer whatever its nozzle, or else the printer's model.
std::string printer_key(const Preset& printer);
// The plates a printer takes; `all` with those the person doesn't own.
std::vector<PlateChoice> offered(const Preset& printer, bool all = false);

// The plate a printer starts with, by id; empty for the one used last.
std::string start_with(const std::string& printer);
void        start_with(const std::string& printer, const std::string& id);
// Remembers the plate the person picked for the selected printer.
void picked(const PlateChoice& choice);
// The same for a printer that has none yet, so that what other printers do no longer matters to it.
void first_seen(const PlateChoice& choice);
// What a project on the selected printer starts with.
PlateChoice start();

// A plate as the picker names it: a printer whose profiles know one type has "the printer's own plate".
wxString name(const PlateChoice& choice, const Preset& printer);

// The open project's plate.
PlateChoice current();
// The bed temperatures of the project's filaments on this plate, in a sentence; empty for the printer's own types.
wxString temperatures(const PlateChoice& choice);

} // namespace MyPlates

}} // namespace Slic3r::GUI

#endif
